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
 **********************************************************************/
#include "channel.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <new>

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
