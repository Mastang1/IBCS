/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        transport.cpp
 * Author:      IBCS Team
 * Description: M3 cppzmq socket creation, options, transfer and close.
 * History:     2026-12-23  T006  initial socket open and close.
 *              2026-12-23  T008  single-frame send and receive with budget.
 *              2026-12-24  B07   queued stream open and delegation.
 **********************************************************************/
#include "transport.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <zmq.hpp>

#include "config.hpp"
#include "context.hpp"
#include "stream_queue.hpp"

namespace
{
/* Zero LINGER used before bind/connect and for failure or rollback close. */
constexpr std::int32_t IBCS_SOCKET_ZERO_LINGER_MS = 0;

/*
 * ZeroMQ socket configuration selected for one IBCS channel role.
 */
struct IBCS_TRANSPORT_ROLE_T
{
    zmq::socket_type socketType; /* ZeroMQ socket type for the role. */
    bool bindsEndpoint;          /* True when the card-side role binds. */
    bool needsImmediate;         /* True only for the request client. */
};

/*
 * Function Name:    resolveRole
 * Input:            role - IBCS channel role to resolve.
 * Output:           roleSpec - socket type, direction and immediate flag.
 * Returns:          True for one of the four supported roles.
 * Description:      Map IBCS roles to ZeroMQ socket type and direction.
 */
bool resolveRole(IBCS_ROLE_E role, IBCS_TRANSPORT_ROLE_T &roleSpec) noexcept
{
    if (IBCS_RPC_CLIENT == role)
    {
        roleSpec.socketType = zmq::socket_type::req;
        roleSpec.bindsEndpoint = false;
        roleSpec.needsImmediate = true;
        return true;
    }
    else if (IBCS_RPC_SERVER == role)
    {
        roleSpec.socketType = zmq::socket_type::rep;
        roleSpec.bindsEndpoint = true;
        roleSpec.needsImmediate = false;
        return true;
    }
    else if (IBCS_STREAM_TX == role)
    {
        roleSpec.socketType = zmq::socket_type::push;
        roleSpec.bindsEndpoint = true;
        roleSpec.needsImmediate = false;
        return true;
    }
    else if (IBCS_STREAM_RX == role)
    {
        roleSpec.socketType = zmq::socket_type::pull;
        roleSpec.bindsEndpoint = false;
        roleSpec.needsImmediate = false;
        return true;
    }
    else
    {
        return false;
    }
}

/*
 * Function Name:    mapZmqError
 * Input:            errorNumber - errno value from a ZeroMQ error.
 * Output:           none
 * Returns:          IBCS_NOMEM for ENOMEM; otherwise IBCS_IO.
 * Description:      Map unrecoverable ZeroMQ failures to status.
 */
IBCS_STATUS_E mapZmqError(int errorNumber) noexcept
{
    if (ENOMEM == errorNumber)
    {
        return IBCS_NOMEM;
    }
    return IBCS_IO;
}

/*
 * Function Name:    waitReady
 * Input:            socket - owned socket to wait on;
 *                   events - ZeroMQ poll event mask to wait for;
 *                   deadline - shared monotonic wait budget.
 * Output:           none
 * Returns:          IBCS_OK when the requested event is ready,
 *                   IBCS_TIMEOUT when the budget is exhausted, or
 *                   IBCS_IO/IBCS_NOMEM on an unrecoverable poll error.
 * Description:      Poll the socket using the chrono millisecond overload
 *                   with the remaining budget, recomputing the same
 *                   deadline after EINTR or a wait slice timeout.
 */
IBCS_STATUS_E waitReady(
    zmq::socket_t &socket, std::int16_t events,
    const ibcs::internal::IBCS_DEADLINE_T &deadline) noexcept
{
    std::array<zmq::pollitem_t, 1U> items = {
        zmq::pollitem_t{socket.handle(), 0, static_cast<short>(events), 0}};
    for (;;)
    {
        const std::uint64_t nowNs = ibcs::internal::IBCS_DEADLINE_T::nowNs();
        if (deadline.expired(nowNs))
        {
            return IBCS_TIMEOUT;
        }
        const std::int32_t waitMs = deadline.remainingMs(nowNs);
        if (waitMs <= 0)
        {
            return IBCS_TIMEOUT;
        }
        try
        {
            const std::int32_t ready = static_cast<std::int32_t>(
                zmq::poll(items, std::chrono::milliseconds(waitMs)));
            if (ready > 0)
            {
                return IBCS_OK;
            }
            /* Zero means this wait slice ended; retry within the budget. */
        }
        catch (const zmq::error_t &error)
        {
            if (EINTR != error.num())
            {
                return mapZmqError(error.num());
            }
            /* Interrupted wait: recompute the remaining budget. */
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
}

/*
 * Function Name:    configureSocket
 * Input:            socket - newly created socket before bind/connect;
 *                   needsImmediate - true only for IBCS_RPC_CLIENT.
 * Output:           none
 * Returns:          none
 * Description:      Set LINGER=0 first, then message size and both high
 *                   water marks, and enable IMMEDIATE only for the REQ
 *                   client. Any option failure throws zmq::error_t.
 */
void configureSocket(zmq::socket_t &socket, bool needsImmediate)
{
    socket.set(zmq::sockopt::linger,
               static_cast<int>(IBCS_SOCKET_ZERO_LINGER_MS));
    socket.set(zmq::sockopt::maxmsgsize,
               static_cast<std::int64_t>(
                   ibcs::internal::IBCS_CONFIG_MAX_MESSAGE_BYTES));
    socket.set(zmq::sockopt::sndhwm,
               static_cast<int>(ibcs::internal::IBCS_CONFIG_SNDHWM));
    socket.set(zmq::sockopt::rcvhwm,
               static_cast<int>(ibcs::internal::IBCS_CONFIG_RCVHWM));
    if (needsImmediate)
    {
        socket.set(zmq::sockopt::immediate, true);
    }
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    open
 * Input:            role - channel role selecting socket type and
 *                         bind/connect direction;
 *                   endpoint - validated fixed-buffer endpoint.
 * Output:           out - receives the socket owner only on success.
 * Returns:          IBCS_OK on success; IBCS_IO or IBCS_NOMEM on failure
 *                   with out left empty.
 * Description:      Create, configure and bind/connect a socket for role
 *                   and endpoint. Temporary ownership rolls back on any
 *                   failure before ownership is transferred to out.
 */
IBCS_STATUS_E IBCS_SOCKET_T::open(IBCS_ROLE_E role,
                                  const IBCS_ENDPOINT_T &endpoint,
                                  std::unique_ptr<IBCS_SOCKET_T> &out) noexcept
{
    try
    {
        IBCS_TRANSPORT_ROLE_T roleSpec = {};
        if (!resolveRole(role, roleSpec))
        {
            return IBCS_IO;
        }

        /* The local owner alone holds the socket until open succeeds. */
        std::unique_ptr<IBCS_SOCKET_T> pOwner(new IBCS_SOCKET_T());
        pOwner->pSocket =
            std::make_unique<zmq::socket_t>(getContext(), roleSpec.socketType);
        configureSocket(*pOwner->pSocket, roleSpec.needsImmediate);
        if (roleSpec.bindsEndpoint)
        {
            pOwner->pSocket->bind(endpoint.sText);
        }
        else
        {
            pOwner->pSocket->connect(endpoint.sText);
        }
        out = std::move(pOwner);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapZmqError(error.num());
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
 * Function Name:    openQueued
 * Input:            role - IBCS_STREAM_TX or IBCS_STREAM_RX;
 *                   endpoint - validated fixed-buffer endpoint;
 *                   depth - runtime queue depth N.
 * Output:           out - receives the socket owner only on success.
 * Returns:          IBCS_OK, or IBCS_INVALID/IO/NOMEM with out empty.
 * Description:      Reuse the default socket role mapping, option order
 *                   and bind/connect direction, then transfer the
 *                   configured socket to M8 together with N ring slots
 *                   and one worker thread. Any failure releases the
 *                   temporary socket before returning.
 */
IBCS_STATUS_E IBCS_SOCKET_T::openQueued(
    IBCS_ROLE_E role, const IBCS_ENDPOINT_T &endpoint, std::uint32_t depth,
    std::unique_ptr<IBCS_SOCKET_T> &out) noexcept
{
    try
    {
        if ((IBCS_STREAM_TX != role) && (IBCS_STREAM_RX != role))
        {
            return IBCS_INVALID;
        }
        IBCS_TRANSPORT_ROLE_T roleSpec = {};
        if (!resolveRole(role, roleSpec))
        {
            return IBCS_INVALID;
        }

        /* Build socket and queue before exposing the channel owner. */
        std::unique_ptr<IBCS_SOCKET_T> pOwner(new IBCS_SOCKET_T());
        std::unique_ptr<zmq::socket_t> pRawSocket =
            std::make_unique<zmq::socket_t>(getContext(), roleSpec.socketType);
        configureSocket(*pRawSocket, roleSpec.needsImmediate);
        if (roleSpec.bindsEndpoint)
        {
            pRawSocket->bind(endpoint.sText);
        }
        else
        {
            pRawSocket->connect(endpoint.sText);
        }

        std::unique_ptr<IBCS_STREAM_QUEUE_T> pStreamQueue;
        const IBCS_STATUS_E status = IBCS_STREAM_QUEUE_T::open(
            role, depth, std::move(pRawSocket), pStreamQueue);
        if (IBCS_OK != status)
        {
            return status;
        }
        pOwner->pQueue = std::move(pStreamQueue);
        out = std::move(pOwner);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapZmqError(error.num());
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
 * Function Name:    closeNormal
 * Input:            none
 * Output:           none
 * Returns:          IBCS_OK, or IBCS_IO when setting finite LINGER failed
 *                   while the socket was still closed.
 * Description:      Set the finite normal-close LINGER and close the
 *                   socket once. A failed option update keeps zero LINGER.
 */
IBCS_STATUS_E IBCS_SOCKET_T::closeNormal() noexcept
{
    if (pQueue)
    {
        const IBCS_STATUS_E status = pQueue->closeNormal();
        pQueue.reset();
        return status;
    }
    if (!pSocket)
    {
        return IBCS_OK;
    }

    IBCS_STATUS_E status = IBCS_OK;
    try
    {
        pSocket->set(zmq::sockopt::linger,
                     static_cast<int>(IBCS_CLOSE_LINGER_MS));
    }
    catch (const std::exception &)
    {
        status = IBCS_IO;
    }
    catch (...)
    {
        status = IBCS_IO;
    }
    pSocket->close();
    pSocket.reset();
    return status;
}

/*
 * Function Name:    closeFailure
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close with the existing zero LINGER without changing
 *                   socket options, preserving the triggering failure.
 */
void IBCS_SOCKET_T::closeFailure() noexcept
{
    if (pQueue)
    {
        pQueue->closeFailure();
        pQueue.reset();
    }
    if (pSocket)
    {
        pSocket->close();
        pSocket.reset();
    }
}

/*
 * Function Name:    ~IBCS_SOCKET_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Clean up a still-held socket through closeFailure.
 */
IBCS_SOCKET_T::~IBCS_SOCKET_T() noexcept
{
    closeFailure();
}

/*
 * Function Name:    send
 * Input:            data - message bytes;
 *                   len - message length already checked by M2;
 *                   deadline - shared monotonic wait budget.
 * Output:           none
 * Returns:          IBCS_OK/TIMEOUT/IO/NOMEM; REP OK only confirms local
 *                   completion.
 * Description:      Submit one single-frame message with dontwait, polling
 *                   for writability under the shared budget when EAGAIN.
 *                   An engaged zero length is still a successful send.
 */
IBCS_STATUS_E IBCS_SOCKET_T::send(const void *data, std::uint32_t len,
                                  const IBCS_DEADLINE_T &deadline) noexcept
{
    if (pQueue)
    {
        return pQueue->send(data, len, deadline);
    }
    if (!pSocket)
    {
        return IBCS_IO;
    }
    try
    {
        const bool immediateOnly = deadline.immediate();
        if (!immediateOnly && deadline.expired(IBCS_DEADLINE_T::nowNs()))
        {
            return IBCS_TIMEOUT;
        }

        for (;;)
        {
            bool submitted = false;
            try
            {
                /* An engaged result, including zero, means accepted. */
                const zmq::send_result_t result = pSocket->send(
                    zmq::const_buffer(data, static_cast<std::size_t>(len)),
                    zmq::send_flags::dontwait);
                submitted = result.has_value();
            }
            catch (const zmq::error_t &error)
            {
                if (EINTR != error.num())
                {
                    return mapZmqError(error.num());
                }
                /* Interrupted try: retry while the budget remains. */
            }
            if (submitted)
            {
                return IBCS_OK;
            }
            if (immediateOnly)
            {
                return IBCS_TIMEOUT;
            }

            const IBCS_STATUS_E waitStatus = waitReady(
                *pSocket, static_cast<std::int16_t>(ZMQ_POLLOUT), deadline);
            if (IBCS_OK != waitStatus)
            {
                return waitStatus;
            }
        }
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapZmqError(error.num());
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
 * Function Name:    recv
 * Input:            buffer - destination storage;
 *                   cap - destination capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           actualLen - required or received length;
 *                   buffer - received bytes only when status is OK.
 * Returns:          IBCS_OK/TOO_SMALL/PROTOCOL/TIMEOUT/IO/NOMEM.
 * Description:      Consume one complete single frame with dontwait,
 *                   polling for readability under the shared budget when
 *                   EAGAIN. Multipart is rejected before capacity checks,
 *                   and data is copied only on success.
 */
IBCS_STATUS_E IBCS_SOCKET_T::recv(void *buffer, std::uint32_t cap,
                                  std::uint32_t &actualLen,
                                  const IBCS_DEADLINE_T &deadline) noexcept
{
    if (pQueue)
    {
        return pQueue->recv(buffer, cap, actualLen, deadline);
    }
    if (!pSocket)
    {
        return IBCS_IO;
    }
    try
    {
        const bool immediateOnly = deadline.immediate();
        if (!immediateOnly && deadline.expired(IBCS_DEADLINE_T::nowNs()))
        {
            return IBCS_TIMEOUT;
        }

        for (;;)
        {
            zmq::message_t message;
            bool received = false;
            try
            {
                /* Zero-length frames are engaged zeros, not EAGAIN. */
                const zmq::recv_result_t result =
                    pSocket->recv(message, zmq::recv_flags::dontwait);
                received = result.has_value();
            }
            catch (const zmq::error_t &error)
            {
                if (EINTR != error.num())
                {
                    return mapZmqError(error.num());
                }
                /* Interrupted try: retry while the budget remains. */
            }
            if (received)
            {
                /* Multipart takes precedence over the capacity check. */
                if (message.more())
                {
                    return IBCS_PROTOCOL;
                }
                const std::uint32_t messageLen =
                    static_cast<std::uint32_t>(message.size());
                if (messageLen > cap)
                {
                    actualLen = messageLen;
                    return IBCS_TOO_SMALL;
                }
                if (0U < messageLen)
                {
                    std::memcpy(buffer, message.data(),
                                static_cast<std::size_t>(messageLen));
                }
                actualLen = messageLen;
                return IBCS_OK;
            }
            if (immediateOnly)
            {
                return IBCS_TIMEOUT;
            }

            const IBCS_STATUS_E waitStatus = waitReady(
                *pSocket, static_cast<std::int16_t>(ZMQ_POLLIN), deadline);
            if (IBCS_OK != waitStatus)
            {
                return waitStatus;
            }
        }
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapZmqError(error.num());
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
 * Function Name:    IBCS_SOCKET_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Construct an empty owner before a socket is assigned.
 */
IBCS_SOCKET_T::IBCS_SOCKET_T() noexcept : pSocket(), pQueue()
{}

}  // namespace ibcs::internal
