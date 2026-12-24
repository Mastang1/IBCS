/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        server.cpp
 * Author:      IBCS Team
 * Description: Asynchronous single-owner REP service.
 * History:     2026-12-24  T401  callback server lifecycle.
 **********************************************************************/
#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <memory>
#include <new>
#include <thread>
#include <zmq.hpp>

#include "channel.hpp"
#include "config.hpp"

namespace ibcs::internal
{
namespace
{
/*
 * Let an immediately preceding REP submission reach the I/O thread.
 * This bounded shutdown grace is not a peer acknowledgement.
 */
constexpr std::chrono::milliseconds IBCS_SERVER_DRAIN_MS{10};

/* Self-close must not access a thread object while its owner joins it. */
thread_local const IBCS_CHANNEL_T *gs_ibcsActiveServer = nullptr;

/*
 * Function Name:    dispatchRequest
 * Input:            server - handler state; frame - complete request;
 *                   socket - exclusive REP transport.
 * Output:           storage - lazily allocated reply workspace.
 * Returns:          Handler, validation or transport status.
 * Description:      Loan both buffers for one callback, then send once.
 */
IBCS_STATUS_E dispatchRequest(IBCS_SERVER_T &server, zmq::message_t &frame,
                              IBCS_SOCKET_T &socket,
                              std::unique_ptr<std::uint8_t[]> &storage)
{
    constexpr std::uint32_t capacity = IBCS_CONFIG_MAX_MESSAGE_BYTES;
    if (frame.more() || (frame.size() > capacity))
    {
        return IBCS_PROTOCOL;
    }
    if (!storage)
    {
        storage.reset(new std::uint8_t[capacity]);
    }
    const IBCS_INPUT_T request{frame.data(),
                               static_cast<std::uint32_t>(frame.size())};
    IBCS_OUTPUT_T reply{storage.get(), capacity, 0U};
    IBCS_STATUS_E result = IBCS_IO;
    try
    {
        result = server.handler(&request, &reply, server.userData);
    }
    catch (...)
    {
        return IBCS_IO;
    }
    if (IBCS_OK != result)
    {
        return result;
    }
    if ((reply.data != storage.get()) || (reply.capacity != capacity))
    {
        return IBCS_INVALID;
    }
    if (reply.len > capacity)
    {
        return IBCS_LIMIT;
    }
    const IBCS_DEADLINE_T deadline(IBCS_DEFAULT_TIMEOUT_MS);
    return socket.send(storage.get(), reply.len, deadline);
}

/*
 * Function Name:    runWorker
 * Input:            channel - owner kept alive until join.
 * Output:           server result, read only after join.
 * Returns:          None.
 * Description:      Own the REP socket from thread start to final close.
 */
void runWorker(IBCS_CHANNEL_T *channel) noexcept
{
    gs_ibcsActiveServer = channel;
    auto &server = *channel->pServer;
    server.result = channel->pSocket->runServer(server);
    if (IBCS_OK == server.result)
    {
        server.result = channel->pSocket->closeNormal();
    }
    else
    {
        channel->pSocket->closeFailure();
    }
    gs_ibcsActiveServer = nullptr;
}
}  // namespace

/*
 * Function Name:    runServer
 * Input:            server - stable registration and private stop event.
 * Output:           None.
 * Returns:          OK on stop, first failure otherwise.
 * Description:      Block without a timer. Prefer stop when both are ready.
 */
IBCS_STATUS_E IBCS_SOCKET_T::runServer(IBCS_SERVER_T &server) noexcept
{
    try
    {
        std::unique_ptr<std::uint8_t[]> storage;
        auto drainUntil = std::chrono::steady_clock::time_point::min();
        std::array<zmq::pollitem_t, 2U> items = {
            zmq::pollitem_t{pSocket->handle(), 0, ZMQ_POLLIN, 0},
            zmq::pollitem_t{nullptr, server.stopPipe[0], ZMQ_POLLIN, 0}};
        for (;;)
        {
            try
            {
                static_cast<void>(
                    zmq::poll(items, std::chrono::milliseconds(-1)));
                if (0 != items[1].revents)
                {
                    if (std::chrono::steady_clock::now() < drainUntil)
                    {
                        std::this_thread::sleep_until(drainUntil);
                    }
                    const auto events =
                        static_cast<std::uint32_t>(items[1].revents);
                    return (0U !=
                            (events & static_cast<std::uint32_t>(ZMQ_POLLIN)))
                               ? IBCS_OK
                               : IBCS_IO;
                }
                if (0U == (static_cast<std::uint32_t>(items[0].revents) &
                           static_cast<std::uint32_t>(ZMQ_POLLIN)))
                {
                    return IBCS_IO;
                }
                zmq::message_t frame;
                if (!pSocket->recv(frame, zmq::recv_flags::dontwait))
                {
                    continue;
                }
                const auto status =
                    dispatchRequest(server, frame, *this, storage);
                if (IBCS_OK != status)
                {
                    return status;
                }
                drainUntil =
                    std::chrono::steady_clock::now() + IBCS_SERVER_DRAIN_MS;
            }
            catch (const zmq::error_t &error)
            {
                if (EINTR != error.num())
                {
                    return (ENOMEM == error.num()) ? IBCS_NOMEM : IBCS_IO;
                }
            }
        }
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    setRequestHandler
 * Input:            channel - RPC server; handler - required callback;
 *                   userData - optional borrowed context.
 * Output:           Registration on the channel.
 * Returns:          OK, INVALID, STATE or NOMEM.
 * Description:      Install or replace the callback before startup.
 */
IBCS_STATUS_E setRequestHandler(IBCS_CHANNEL_T *channel,
                                IBCS_REQUEST_HANDLER_T handler,
                                void *userData) noexcept
{
    if ((nullptr == channel) || (nullptr == handler))
    {
        return IBCS_INVALID;
    }
    if (IBCS_CHANNEL_PHASE_SERVER_IDLE != channel->phase)
    {
        return IBCS_STATE;
    }
    if (!channel->pServer)
    {
        channel->pServer.reset(new (std::nothrow) IBCS_SERVER_T());
        if (!channel->pServer)
        {
            return IBCS_NOMEM;
        }
    }
    channel->pServer->handler = handler;
    channel->pServer->userData = userData;
    return IBCS_OK;
}

/*
 * Function Name:    startServer
 * Input:            channel - registered server.
 * Output:           A running worker on success.
 * Returns:          OK, INVALID, STATE, IO or NOMEM.
 * Description:      Hand off the bound socket with thread-start ordering.
 */
IBCS_STATUS_E startServer(IBCS_CHANNEL_T *channel) noexcept
{
    if (nullptr == channel)
    {
        return IBCS_INVALID;
    }
    if ((IBCS_CHANNEL_PHASE_SERVER_IDLE != channel->phase) || !channel->pServer)
    {
        return IBCS_STATE;
    }
    auto &server = *channel->pServer;
    if (0 != ::pipe2(server.stopPipe.data(), O_CLOEXEC))
    {
        return (ENOMEM == errno) ? IBCS_NOMEM : IBCS_IO;
    }
    channel->phase = IBCS_CHANNEL_PHASE_SERVER_RUNNING;
    IBCS_STATUS_E status = IBCS_IO;
    try
    {
        server.worker = std::thread(runWorker, channel);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        status = IBCS_NOMEM;
    }
    catch (...)
    {
        status = IBCS_IO;
    }
    channel->phase = IBCS_CHANNEL_PHASE_SERVER_IDLE;
    static_cast<void>(::close(server.stopPipe[0]));
    static_cast<void>(::close(server.stopPipe[1]));
    return status;
}

/*
 * Function Name:    stopServer
 * Input:            channel - running server.
 * Output:           Joined worker and released stop event.
 * Returns:          OK or first worker failure.
 * Description:      Wait for an in-flight callback and its bounded reply.
 */
IBCS_STATUS_E stopServer(IBCS_CHANNEL_T &channel) noexcept
{
    auto &server = *channel.pServer;
    /*
     * One byte fits in the empty private pipe. Retain its reader until
     * join, including after an early worker exit. Closing the sole writer
     * also wakes poll on HUP if the notification write failed.
     */
    const std::uint8_t token = 1U;
    ssize_t count = 0;
    do
    {
        count = ::write(server.stopPipe[1], &token, sizeof(token));
    } while ((count < 0) && (EINTR == errno));
    const auto writerStatus = ::close(server.stopPipe[1]);
    server.worker.join();
    const auto readerStatus = ::close(server.stopPipe[0]);
    if (IBCS_OK != server.result)
    {
        return server.result;
    }
    return ((1 == count) && (0 == writerStatus) && (0 == readerStatus))
               ? IBCS_OK
               : IBCS_IO;
}

/*
 * Function Name:    inOwnCallback
 * Input:            channel - handle being closed.
 * Output:           None.
 * Returns:          True if this worker would join itself.
 * Description:      Check thread-local identity without reading worker state.
 */
bool inOwnCallback(const IBCS_CHANNEL_T *channel) noexcept
{
    return gs_ibcsActiveServer == channel;
}
}  // namespace ibcs::internal
