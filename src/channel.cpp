/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        channel.cpp
 * Author:      IBCS Team
 * Description: M2 channel handle lifecycle and state machine.
 * History:     2026-12-23  T007  handle open and close implementation.
 *              2026-12-23  T008  stream send and receive transitions.
 **********************************************************************/
#include "channel.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <new>

#include "config.hpp"

namespace
{
/*
 * Function Name:    resolveRolePhase
 * Input:            role - channel role to validate.
 * Output:           phase - initial phase selected for the role.
 * Returns:          True for one of the four supported roles.
 * Description:      Validate the role value and map it to the initial
 *                   channel phase.
 */
bool resolveRolePhase(IBCS_ROLE_E role,
                      ibcs::internal::IBCS_CHANNEL_PHASE_E &phase) noexcept
{
    if (IBCS_RPC_CLIENT == role)
    {
        phase = ibcs::internal::IBCS_CHANNEL_PHASE_READY;
        return true;
    }
    else if (IBCS_RPC_SERVER == role)
    {
        phase = ibcs::internal::IBCS_CHANNEL_PHASE_AWAIT_RECV;
        return true;
    }
    else if (IBCS_STREAM_TX == role)
    {
        phase = ibcs::internal::IBCS_CHANNEL_PHASE_SENDABLE;
        return true;
    }
    else if (IBCS_STREAM_RX == role)
    {
        phase = ibcs::internal::IBCS_CHANNEL_PHASE_RECEIVABLE;
        return true;
    }
    else
    {
        return false;
    }
}

/*
 * Function Name:    invalidateChannel
 * Input:            channel - open channel handle to invalidate.
 * Output:           channel - socket released and phase set to invalid.
 * Returns:          none
 * Description:      Close the owned socket with the failure zero LINGER
 *                   and move the handle to the invalid phase, preserving
 *                   the triggering operation error.
 */
void invalidateChannel(IBCS_CHANNEL_T &channel) noexcept
{
    if (channel.pSocket)
    {
        channel.pSocket->closeFailure();
    }
    channel.pSocket.reset();
    channel.phase = ibcs::internal::IBCS_CHANNEL_PHASE_INVALID;
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    openChannel
 * Input:            role - channel role to open;
 *                   endpoint - NUL-terminated tcp://<IPv4>:<port> text.
 * Output:           out - receives the new handle only on success.
 * Returns:          IBCS_OK on success; IBCS_INVALID, IBCS_IO or
 *                   IBCS_NOMEM on failure with out unchanged.
 * Description:      Validate role and endpoint and create a channel
 *                   handle with one owned socket. The local handle keeps
 *                   ownership until the socket is ready and only then is
 *                   it transferred to the caller slot.
 */
IBCS_STATUS_E openChannel(IBCS_ROLE_E role, const char *endpoint,
                          IBCS_CHANNEL_T **out) noexcept
{
    try
    {
        if ((nullptr == out) || (nullptr != *out))
        {
            return IBCS_INVALID;
        }

        IBCS_CHANNEL_PHASE_E phase = IBCS_CHANNEL_PHASE_INVALID;
        if (!resolveRolePhase(role, phase))
        {
            return IBCS_INVALID;
        }

        IBCS_ENDPOINT_T endpointCopy = {};
        if (!parseEndpoint(endpoint, endpointCopy))
        {
            return IBCS_INVALID;
        }

        /* The local handle owns the socket until the slot is updated. */
        std::unique_ptr<IBCS_CHANNEL_T> pHandle(new IBCS_CHANNEL_T());
        pHandle->endpoint = endpointCopy;
        pHandle->role = role;
        pHandle->phase = phase;
        const IBCS_STATUS_E status =
            IBCS_SOCKET_T::open(role, endpointCopy, pHandle->pSocket);
        if (IBCS_OK != status)
        {
            return status;
        }

        *out = pHandle.release();
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    sendMessage
 * Input:            channel - open send-capable handle;
 *                   data - message bytes;
 *                   len - message length in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           none
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/LIMIT/IO/NOMEM.
 * Description:      Check direction, phase and the local length limit,
 *                   then send one single-frame message. Stream sender
 *                   remains sendable after TIMEOUT; IO/NOMEM invalidates.
 */
IBCS_STATUS_E sendMessage(IBCS_CHANNEL_T *channel, const void *data,
                          std::uint32_t len,
                          const IBCS_DEADLINE_T &deadline) noexcept
{
    if ((nullptr == channel) || ((0U < len) && (nullptr == data)))
    {
        return IBCS_INVALID;
    }
    if ((IBCS_STREAM_TX != channel->role) ||
        (IBCS_CHANNEL_PHASE_SENDABLE != channel->phase))
    {
        return IBCS_STATE;
    }
    if (len > static_cast<std::uint32_t>(IBCS_CONFIG_MAX_MESSAGE_BYTES))
    {
        return IBCS_LIMIT;
    }

    try
    {
        const IBCS_STATUS_E status =
            (nullptr == channel->pSocket)
                ? IBCS_IO
                : channel->pSocket->send(data, len, deadline);
        if ((IBCS_OK != status) && (IBCS_TIMEOUT != status))
        {
            invalidateChannel(*channel);
        }
        return status;
    }
    catch (const std::bad_alloc &)
    {
        invalidateChannel(*channel);
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        invalidateChannel(*channel);
        return IBCS_IO;
    }
    catch (...)
    {
        invalidateChannel(*channel);
        return IBCS_IO;
    }
}

/*
 * Function Name:    recvMessage
 * Input:            channel - open receive-capable handle;
 *                   data - destination buffer;
 *                   cap - destination capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           actualLen - required or received length;
 *                   data - received bytes only when status is OK.
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/TOO_SMALL/IO/PROTOCOL/
 *                   NOMEM.
 * Description:      Check direction and phase, then consume one single
 *                   frame. Stream receiver stays receivable after TIMEOUT,
 *                   TOO_SMALL and consumed messages; PROTOCOL/IO/NOMEM
 *                   invalidates the handle.
 */
IBCS_STATUS_E recvMessage(IBCS_CHANNEL_T *channel, void *data,
                          std::uint32_t cap, std::uint32_t *actualLen,
                          const IBCS_DEADLINE_T &deadline) noexcept
{
    if ((nullptr == channel) || (nullptr == actualLen) ||
        ((0U < cap) && (nullptr == data)))
    {
        return IBCS_INVALID;
    }
    if ((IBCS_STREAM_RX != channel->role) ||
        (IBCS_CHANNEL_PHASE_RECEIVABLE != channel->phase))
    {
        return IBCS_STATE;
    }

    try
    {
        std::uint32_t receivedLen = 0U;
        const IBCS_STATUS_E status =
            (nullptr == channel->pSocket)
                ? IBCS_IO
                : channel->pSocket->recv(data, cap, receivedLen, deadline);
        if (IBCS_TIMEOUT == status)
        {
            /* A timeout keeps the stream receiver usable. */
        }
        else if ((IBCS_OK == status) || (IBCS_TOO_SMALL == status))
        {
            *actualLen = receivedLen;
        }
        else
        {
            invalidateChannel(*channel);
        }
        return status;
    }
    catch (const std::bad_alloc &)
    {
        invalidateChannel(*channel);
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        invalidateChannel(*channel);
        return IBCS_IO;
    }
    catch (...)
    {
        invalidateChannel(*channel);
        return IBCS_IO;
    }
}

/*
 * Function Name:    closeChannel
 * Input:            channel - address of the handle pointer to close.
 * Output:           channel - set to NULL after the handle is released.
 * Returns:          IBCS_OK, or IBCS_IO when a healthy close failed while
 *                   still releasing the handle; IBCS_INVALID for a null
 *                   outer pointer.
 * Description:      Save the normal close status, release the handle and
 *                   clear the slot. An already empty slot returns OK.
 */
IBCS_STATUS_E closeChannel(IBCS_CHANNEL_T **channel) noexcept
{
    if (nullptr == channel)
    {
        return IBCS_INVALID;
    }
    if (nullptr == *channel)
    {
        return IBCS_OK;
    }

    IBCS_CHANNEL_T *const pHandle = *channel;
    IBCS_STATUS_E status = IBCS_OK;
    try
    {
        if (pHandle->pSocket)
        {
            status = pHandle->pSocket->closeNormal();
        }
    }
    catch (const std::bad_alloc &)
    {
        status = IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        status = IBCS_IO;
    }
    catch (...)
    {
        status = IBCS_IO;
    }

    delete pHandle;
    *channel = nullptr;
    return status;
}

}  // namespace ibcs::internal
