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
 *              2026-12-23  T009  RPC call flow and server reply phases.
 *              2026-12-24  B07   stream queue configuration and open.
 **********************************************************************/
#include "channel.hpp"

#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <utility>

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
 * Function Name:    releaseSocket
 * Input:            channel - open channel handle whose socket is released.
 * Output:           channel - socket closed with zero LINGER and cleared.
 * Returns:          none
 * Description:      Close the owned socket with the existing failure zero
 *                   LINGER and release it, leaving the phase to the caller.
 */
void releaseSocket(IBCS_CHANNEL_T &channel) noexcept
{
    if (channel.pSocket)
    {
        channel.pSocket->closeFailure();
    }
    channel.pSocket.reset();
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
    releaseSocket(channel);
    channel.phase = ibcs::internal::IBCS_CHANNEL_PHASE_INVALID;
}

/*
 * Function Name:    markNeedsRebuild
 * Input:            channel - RPC client handle whose committed request
 *                   timed out.
 * Output:           channel - old REQ socket released and phase set to
 *                   needs-rebuild.
 * Returns:          none
 * Description:      Discard the old REQ socket so a late reply cannot
 *                   reach a later call; the next call rebuilds it using
 *                   the copied endpoint and options.
 */
void markNeedsRebuild(IBCS_CHANNEL_T &channel) noexcept
{
    releaseSocket(channel);
    channel.phase = ibcs::internal::IBCS_CHANNEL_PHASE_NEEDS_REBUILD;
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    openChannel
 * Input:            role - channel role to open;
 *                   endpoint - NUL-terminated tcp://<IPv4>:<port> text;
 *                   config - optional queue configuration; NULL uses
 *                            the default policy.
 * Output:           out - receives the new handle only on success.
 * Returns:          IBCS_OK on success; IBCS_INVALID, IBCS_IO or
 *                   IBCS_NOMEM on failure with out unchanged.
 * Description:      Validate role, endpoint and configuration and
 *                   create a channel handle with one owned socket. The
 *                   local handle keeps ownership until the socket (or
 *                   queued stream worker) is ready and only then is it
 *                   transferred to the caller slot.
 */
IBCS_STATUS_E openChannel(IBCS_ROLE_E role, const char *endpoint,
                          const IBCS_CHANNEL_CONFIG_T *config,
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

        /* Validate optional queue policy before allocating any resource. */
        bool queued = false;
        std::uint32_t depth = 0U;
        if (nullptr != config)
        {
            if (IBCS_QUEUE_POLICY_DEFAULT == config->queuePolicy)
            {
                /* The depth field is ignored for the default policy. */
            }
            else if (IBCS_QUEUE_POLICY_DROP_OLDEST == config->queuePolicy)
            {
                const bool streamRole =
                    (IBCS_STREAM_TX == role) || (IBCS_STREAM_RX == role);
                const bool validDepth =
                    (0U < config->queueDepth) &&
                    (config->queueDepth <=
                     static_cast<std::uint32_t>(
                         IBCS_CONFIG_STREAM_QUEUE_MAX_DEPTH));
                if ((!streamRole) || (!validDepth))
                {
                    return IBCS_INVALID;
                }
                queued = true;
                depth = config->queueDepth;
            }
            else
            {
                return IBCS_INVALID;
            }
        }

        /* The local handle owns the socket until the slot is updated. */
        std::unique_ptr<IBCS_CHANNEL_T> pHandle(new IBCS_CHANNEL_T());
        pHandle->endpoint = endpointCopy;
        pHandle->role = role;
        pHandle->phase = phase;
        const IBCS_STATUS_E status =
            queued ? IBCS_SOCKET_T::openQueued(role, endpointCopy, depth,
                                               pHandle->pSocket)
                   : IBCS_SOCKET_T::open(role, endpointCopy, pHandle->pSocket);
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
 * Function Name:    callChannel
 * Input:            channel - open RPC client handle;
 *                   request - request bytes;
 *                   requestLen - request length in bytes;
 *                   reply - reply destination buffer;
 *                   replyCap - reply capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           replyLen - required or received reply length;
 *                   reply - reply bytes only when status is OK.
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/TOO_SMALL/LIMIT/IO/
 *                   PROTOCOL/NOMEM.
 * Description:      Perform one request/reply exchange within one budget.
 *                   Rebuild a needed REQ socket first, treat an accepted
 *                   M3 send as the commit boundary, keep the ready phase
 *                   on an uncommitted timeout, discard the old REQ socket
 *                   after a committed reply timeout and invalidate on
 *                   other failures. A TOO_SMALL reply is already consumed.
 */
IBCS_STATUS_E callChannel(IBCS_CHANNEL_T *channel, const void *request,
                          std::uint32_t requestLen, void *reply,
                          std::uint32_t replyCap, std::uint32_t *replyLen,
                          const IBCS_DEADLINE_T &deadline) noexcept
{
    if ((nullptr == channel) || (nullptr == replyLen) ||
        ((0U < requestLen) && (nullptr == request)) ||
        ((0U < replyCap) && (nullptr == reply)))
    {
        return IBCS_INVALID;
    }
    if (IBCS_RPC_CLIENT != channel->role)
    {
        return IBCS_STATE;
    }
    const bool needsRebuild =
        (IBCS_CHANNEL_PHASE_NEEDS_REBUILD == channel->phase);
    if (!needsRebuild && (IBCS_CHANNEL_PHASE_READY != channel->phase))
    {
        return IBCS_STATE;
    }
    if (requestLen > static_cast<std::uint32_t>(IBCS_CONFIG_MAX_MESSAGE_BYTES))
    {
        return IBCS_LIMIT;
    }

    try
    {
        if (needsRebuild)
        {
            std::unique_ptr<IBCS_SOCKET_T> pRebuilt;
            const IBCS_STATUS_E openStatus = IBCS_SOCKET_T::open(
                IBCS_RPC_CLIENT, channel->endpoint, pRebuilt);
            if (IBCS_OK != openStatus)
            {
                invalidateChannel(*channel);
                return openStatus;
            }
            channel->pSocket = std::move(pRebuilt);
            channel->phase = IBCS_CHANNEL_PHASE_READY;
        }

        const IBCS_STATUS_E sendStatus =
            (nullptr == channel->pSocket)
                ? IBCS_IO
                : channel->pSocket->send(request, requestLen, deadline);
        if (IBCS_OK != sendStatus)
        {
            if (IBCS_TIMEOUT != sendStatus)
            {
                invalidateChannel(*channel);
            }
            return sendStatus;
        }

        /* M3 send success commits the request; wait for its reply. */
        std::uint32_t receivedLen = 0U;
        const IBCS_STATUS_E recvStatus =
            channel->pSocket->recv(reply, replyCap, receivedLen, deadline);
        if ((IBCS_OK == recvStatus) || (IBCS_TOO_SMALL == recvStatus))
        {
            *replyLen = receivedLen;
            channel->phase = IBCS_CHANNEL_PHASE_READY;
        }
        else if (IBCS_TIMEOUT == recvStatus)
        {
            /* Discard the old REQ so a late reply cannot reach a new call. */
            markNeedsRebuild(*channel);
        }
        else
        {
            invalidateChannel(*channel);
        }
        return recvStatus;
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
 * Function Name:    sendMessage
 * Input:            channel - open STREAM_TX or RPC_SERVER handle;
 *                   data - message bytes;
 *                   len - message length in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           none
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/LIMIT/IO/NOMEM.
 * Description:      Check role, phase and the local length limit, then
 *                   send one single-frame message. Stream sender remains
 *                   sendable after TIMEOUT and invalidates on IO/NOMEM.
 *                   Server reply send returns to awaiting receive after
 *                   OK and invalidates after TIMEOUT, IO or NOMEM; invalid
 *                   argument or limit errors keep awaiting a reply.
 */
IBCS_STATUS_E sendMessage(IBCS_CHANNEL_T *channel, const void *data,
                          std::uint32_t len,
                          const IBCS_DEADLINE_T &deadline) noexcept
{
    if ((nullptr == channel) || ((0U < len) && (nullptr == data)))
    {
        return IBCS_INVALID;
    }
    const bool streamSender = (IBCS_STREAM_TX == channel->role) &&
                              (IBCS_CHANNEL_PHASE_SENDABLE == channel->phase);
    const bool rpcReplier = (IBCS_RPC_SERVER == channel->role) &&
                            (IBCS_CHANNEL_PHASE_AWAIT_REPLY == channel->phase);
    if (!streamSender && !rpcReplier)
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
        if (rpcReplier)
        {
            if (IBCS_OK == status)
            {
                channel->phase = IBCS_CHANNEL_PHASE_AWAIT_RECV;
            }
            else
            {
                /* Reply timeout or transport failure invalidates server. */
                invalidateChannel(*channel);
            }
        }
        else if ((IBCS_OK != status) && (IBCS_TIMEOUT != status))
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
 * Input:            channel - open STREAM_RX or RPC_SERVER handle;
 *                   data - destination buffer;
 *                   cap - destination capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           actualLen - required or received length;
 *                   data - received bytes only when status is OK.
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/TOO_SMALL/IO/PROTOCOL/
 *                   NOMEM.
 * Description:      Check role and phase, then consume one single frame.
 *                   Stream receiver stays receivable after TIMEOUT and
 *                   consumed frames. Server enters awaiting reply after
 *                   OK or TOO_SMALL, stays awaiting receive after TIMEOUT
 *                   and invalidates after PROTOCOL, IO or NOMEM.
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
    const bool streamReceiver =
        (IBCS_STREAM_RX == channel->role) &&
        (IBCS_CHANNEL_PHASE_RECEIVABLE == channel->phase);
    const bool rpcReceiver = (IBCS_RPC_SERVER == channel->role) &&
                             (IBCS_CHANNEL_PHASE_AWAIT_RECV == channel->phase);
    if (!streamReceiver && !rpcReceiver)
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
            /* A timeout keeps the current receive phase. */
        }
        else if ((IBCS_OK == status) || (IBCS_TOO_SMALL == status))
        {
            *actualLen = receivedLen;
            if (rpcReceiver)
            {
                channel->phase = IBCS_CHANNEL_PHASE_AWAIT_REPLY;
            }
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
