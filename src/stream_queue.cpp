/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream_queue.cpp
 * Author:      IBCS Team
 * Description: M8 drop-oldest stream ring and worker implementation.
 * History:     2026-12-24  B07  initial fixed-depth stream queue.
 **********************************************************************/
#include "stream_queue.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <new>
#include <utility>

#include "config.hpp"

namespace
{
/* Bounded worker poll slice in milliseconds (design 06 section 8.3). */
constexpr std::int32_t IBCS_STREAM_POLL_SLICE_MS = 5;
/* Zero-based indices use an unsigned 32-bit slot counter. */
constexpr std::uint32_t IBCS_STREAM_SLOT_INDEX_ONE = 1U;

/*
 * Function Name:    mapStreamError
 * Input:            errorNumber - errno value from a ZeroMQ error.
 * Output:           none
 * Returns:          IBCS_NOMEM for ENOMEM; otherwise IBCS_IO.
 * Description:      Map unrecoverable worker transport errors to status.
 */
IBCS_STATUS_E mapStreamError(int errorNumber) noexcept
{
    if (ENOMEM == errorNumber)
    {
        return IBCS_NOMEM;
    }
    return IBCS_IO;
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    IBCS_MESSAGE_RING_T
 * Input:            depth - number of pre-allocated empty message slots.
 * Output:           none
 * Returns:          none
 * Description:      Allocate the fixed slot array and initialize the
 *                   empty ring head and occupancy.
 */
IBCS_MESSAGE_RING_T::IBCS_MESSAGE_RING_T(std::uint32_t depth)
    : slots(static_cast<std::size_t>(depth)), headIndex(0U), count(0U)
{}

/*
 * Function Name:    capacity
 * Input:            none
 * Output:           none
 * Returns:          Configured number of slots.
 * Description:      Return the fixed ring capacity as a 32-bit count.
 */
std::uint32_t IBCS_MESSAGE_RING_T::capacity() const noexcept
{
    return static_cast<std::uint32_t>(slots.size());
}

/*
 * Function Name:    size
 * Input:            none
 * Output:           none
 * Returns:          Number of retained messages.
 * Description:      Return the current ring occupancy.
 */
std::uint32_t IBCS_MESSAGE_RING_T::size() const noexcept
{
    return count;
}

/*
 * Function Name:    empty
 * Input:            none
 * Output:           none
 * Returns:          True when no message is retained.
 * Description:      Report whether the ring has no retained message.
 */
bool IBCS_MESSAGE_RING_T::empty() const noexcept
{
    return 0U == count;
}

/*
 * Function Name:    push
 * Input:            message - message ownership to move into the ring.
 * Output:           message - receives the evicted slot, else empty.
 * Returns:          True when an oldest message was dropped.
 * Description:      Move the new message into the next tail slot, or
 *                   replace the oldest slot in place when full and
 *                   advance the head. Both paths are O(1) and never
 *                   copy payload bytes.
 */
bool IBCS_MESSAGE_RING_T::push(zmq::message_t &message) noexcept
{
    if (slots.empty())
    {
        return false;
    }
    const std::uint32_t capacityValue = capacity();
    if (count == capacityValue)
    {
        /* The oldest slot is reused for the newest message. */
        slots[headIndex].swap(message);
        headIndex = (headIndex + IBCS_STREAM_SLOT_INDEX_ONE) % capacityValue;
        return true;
    }
    const std::uint32_t tailIndex = (headIndex + count) % capacityValue;
    slots[tailIndex].swap(message);
    ++count;
    return false;
}

/*
 * Function Name:    head
 * Input:            none
 * Output:           none
 * Returns:          Oldest slot pointer, or NULL when the ring is empty.
 * Description:      Expose the oldest slot for a non-blocking send
 *                   attempt while the caller holds the queue mutex.
 */
zmq::message_t *IBCS_MESSAGE_RING_T::head() noexcept
{
    if (0U == count)
    {
        return nullptr;
    }
    return &slots[headIndex];
}

/*
 * Function Name:    popHead
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Advance the head and decrease occupancy after the
 *                   oldest message was consumed or dropped.
 */
void IBCS_MESSAGE_RING_T::popHead() noexcept
{
    if (0U == count)
    {
        return;
    }
    /* A reused pop output may have swapped its old buffer into the slot. */
    zmq::message_t discarded;
    slots[headIndex].swap(discarded);
    headIndex = (headIndex + IBCS_STREAM_SLOT_INDEX_ONE) % capacity();
    --count;
}

/*
 * Function Name:    pop
 * Input:            out - receives the oldest message ownership.
 * Output:           out - oldest message on success; unchanged if empty.
 * Returns:          True when a message was removed.
 * Description:      Move the oldest message out and advance the head.
 */
bool IBCS_MESSAGE_RING_T::pop(zmq::message_t &out) noexcept
{
    if (0U == count)
    {
        return false;
    }
    out.swap(slots[headIndex]);
    popHead();
    return true;
}

/*
 * Function Name:    IBCS_STREAM_QUEUE_T
 * Input:            roleValue - STREAM_TX or STREAM_RX;
 *                   depth - runtime queue depth N;
 *                   socket - configured socket ownership.
 * Output:           none
 * Returns:          none
 * Description:      Initialize an inactive queue owner before its worker
 *                   thread starts. Slot allocation may throw and must
 *                   reach the exception handler in open().
 */
IBCS_STREAM_QUEUE_T::IBCS_STREAM_QUEUE_T(IBCS_ROLE_E roleValue,
                                         std::uint32_t depth,
                                         std::unique_ptr<zmq::socket_t> socket)
    : role(roleValue),
      ring(depth),
      pSocket(std::move(socket)),
      worker(),
      mutex(),
      condition(),
      stopRequested(false),
      failureStatus(IBCS_OK)
{}

/*
 * Function Name:    open
 * Input:            role - IBCS_STREAM_TX or IBCS_STREAM_RX;
 *                   depth - runtime queue depth N, 1..1024;
 *                   socket - configured bound or connected socket.
 * Output:           out - receives the queue owner only on success.
 * Returns:          IBCS_OK, or IBCS_INVALID/IBCS_IO/IBCS_NOMEM with
 *                   out empty and the socket released on failure.
 * Description:      Validate role and depth, allocate the ring through
 *                   the constructor, start the worker and transfer
 *                   ownership only after the thread exists.
 */
IBCS_STATUS_E IBCS_STREAM_QUEUE_T::open(
    IBCS_ROLE_E role, std::uint32_t depth,
    std::unique_ptr<zmq::socket_t> socket,
    std::unique_ptr<IBCS_STREAM_QUEUE_T> &out) noexcept
{
    if ((IBCS_STREAM_TX != role) && (IBCS_STREAM_RX != role))
    {
        return IBCS_INVALID;
    }
    if ((0U == depth) || (depth > static_cast<std::uint32_t>(
                                      IBCS_CONFIG_STREAM_QUEUE_MAX_DEPTH)))
    {
        return IBCS_INVALID;
    }
    if (!socket)
    {
        return IBCS_IO;
    }

    try
    {
        std::unique_ptr<IBCS_STREAM_QUEUE_T> pQueue(
            new IBCS_STREAM_QUEUE_T(role, depth, std::move(socket)));
        pQueue->worker =
            std::thread(&IBCS_STREAM_QUEUE_T::runWorker, pQueue.get());
        out = std::move(pQueue);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapStreamError(error.num());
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
 * Function Name:    send
 * Input:            data - message bytes;
 *                   len - message length already checked by M2;
 *                   deadline - unused for non-blocking enqueue.
 * Output:           none
 * Returns:          IBCS_OK/STATE/IO/NOMEM.
 * Description:      TX only. Allocate one ZeroMQ message, copy caller
 *                   bytes once, then enqueue it under the queue mutex;
 *                   when full the ring drops its oldest message. The
 *                   deadline is intentionally ignored because enqueue
 *                   never waits.
 */
IBCS_STATUS_E IBCS_STREAM_QUEUE_T::send(
    const void *data, std::uint32_t len,
    const IBCS_DEADLINE_T &deadline) noexcept
{
    static_cast<void>(deadline);
    if (IBCS_STREAM_TX != role)
    {
        return IBCS_STATE;
    }

    try
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (IBCS_OK != failureStatus)
            {
                return failureStatus;
            }
            if (stopRequested)
            {
                return IBCS_IO;
            }
        }

        zmq::message_t message(static_cast<std::size_t>(len));
        if (0U < len)
        {
            std::memcpy(message.data(), data, static_cast<std::size_t>(len));
        }

        std::lock_guard<std::mutex> lock(mutex);
        if (IBCS_OK != failureStatus)
        {
            return failureStatus;
        }
        if (stopRequested)
        {
            return IBCS_IO;
        }
        static_cast<void>(ring.push(message));
        condition.notify_all();
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        recordFailure(IBCS_NOMEM);
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        const IBCS_STATUS_E status = mapStreamError(error.num());
        recordFailure(status);
        return status;
    }
    catch (const std::exception &)
    {
        recordFailure(IBCS_IO);
        return IBCS_IO;
    }
    catch (...)
    {
        recordFailure(IBCS_IO);
        return IBCS_IO;
    }
}

/*
 * Function Name:    recv
 * Input:            buffer - destination storage;
 *                   cap - destination capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           actualLen - required or received length;
 *                   buffer - received bytes only on OK.
 * Returns:          IBCS_OK/STATE/TOO_SMALL/TIMEOUT/PROTOCOL/IO/NOMEM.
 * Description:      RX only. Pop the oldest retained message under the
 *                   queue mutex, waiting on the condition variable with
 *                   the same monotonic budget while empty, then release
 *                   the mutex before checking capacity and copying once
 *                   into the caller buffer.
 */
IBCS_STATUS_E IBCS_STREAM_QUEUE_T::recv(
    void *buffer, std::uint32_t cap, std::uint32_t &actualLen,
    const IBCS_DEADLINE_T &deadline) noexcept
{
    if (IBCS_STREAM_RX != role)
    {
        return IBCS_STATE;
    }

    try
    {
        zmq::message_t message;
        {
            std::unique_lock<std::mutex> lock(mutex);
            for (;;)
            {
                if (IBCS_OK != failureStatus)
                {
                    return failureStatus;
                }
                if (!ring.empty())
                {
                    if (!ring.pop(message))
                    {
                        return IBCS_IO;
                    }
                    break;
                }
                if (stopRequested)
                {
                    return IBCS_IO;
                }
                if (deadline.immediate())
                {
                    return IBCS_TIMEOUT;
                }
                const std::uint64_t nowNs = IBCS_DEADLINE_T::nowNs();
                if (deadline.expired(nowNs))
                {
                    return IBCS_TIMEOUT;
                }
                const std::int32_t waitMs = deadline.remainingMs(nowNs);
                if (waitMs <= 0)
                {
                    return IBCS_TIMEOUT;
                }
                condition.wait_for(lock, std::chrono::milliseconds(waitMs));
            }
        }

        const std::size_t messageLen = message.size();
        if (messageLen > static_cast<std::size_t>(cap))
        {
            actualLen = static_cast<std::uint32_t>(messageLen);
            return IBCS_TOO_SMALL;
        }
        if (0U < messageLen)
        {
            std::memcpy(buffer, message.data(), messageLen);
        }
        actualLen = static_cast<std::uint32_t>(messageLen);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        recordFailure(IBCS_NOMEM);
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        const IBCS_STATUS_E status = mapStreamError(error.num());
        recordFailure(status);
        return status;
    }
    catch (const std::exception &)
    {
        recordFailure(IBCS_IO);
        return IBCS_IO;
    }
    catch (...)
    {
        recordFailure(IBCS_IO);
        return IBCS_IO;
    }
}

/*
 * Function Name:    pollEvents
 * Input:            events - ZeroMQ poll event mask (POLLIN/POLLOUT).
 * Output:           none
 * Returns:          IBCS_OK after readiness, slice timeout or EINTR;
 *                   IBCS_IO/IBCS_NOMEM on fatal poll errors.
 * Description:      Wait one bounded slice for socket readiness without
 *                   holding the queue mutex so a stop request stays
 *                   responsive within the slice.
 */
IBCS_STATUS_E IBCS_STREAM_QUEUE_T::pollEvents(std::int16_t events) noexcept
{
    if (!pSocket)
    {
        return IBCS_IO;
    }
    std::array<zmq::pollitem_t, 1U> items = {
        zmq::pollitem_t{pSocket->handle(), 0, static_cast<short>(events), 0}};
    try
    {
        static_cast<void>(zmq::poll(
            items, std::chrono::milliseconds(IBCS_STREAM_POLL_SLICE_MS)));
        return IBCS_OK;
    }
    catch (const zmq::error_t &error)
    {
        if (EINTR == error.num())
        {
            return IBCS_OK;
        }
        return mapStreamError(error.num());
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
 * Function Name:    workerLoopTx
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Wait on the condition variable while the ring is
 *                   empty; when non-empty, try a non-blocking message
 *                   send under the queue mutex and poll for POLLOUT
 *                   outside the mutex after EAGAIN. On success libzmq
 *                   has taken the message buffer and reset the slot.
 */
void IBCS_STREAM_QUEUE_T::workerLoopTx()
{
    for (;;)
    {
        IBCS_STATUS_E failure = IBCS_OK;
        bool needPoll = false;
        {
            std::unique_lock<std::mutex> lock(mutex);
            if (stopRequested)
            {
                return;
            }
            if (ring.empty())
            {
                condition.wait(
                    lock, [this] { return stopRequested || !ring.empty(); });
                continue;
            }
            zmq::message_t *pHead = ring.head();
            if (nullptr == pHead)
            {
                continue;
            }
            try
            {
                const zmq::send_result_t result =
                    pSocket->send(*pHead, zmq::send_flags::dontwait);
                if (result.has_value())
                {
                    ring.popHead();
                    continue;
                }
                needPoll = true;
            }
            catch (const zmq::error_t &error)
            {
                if (EINTR != error.num())
                {
                    failure = mapStreamError(error.num());
                }
            }
            catch (const std::bad_alloc &)
            {
                failure = IBCS_NOMEM;
            }
            catch (const std::exception &)
            {
                failure = IBCS_IO;
            }
            catch (...)
            {
                failure = IBCS_IO;
            }
        }
        if (IBCS_OK != failure)
        {
            recordFailure(failure);
            return;
        }
        if (needPoll)
        {
            const IBCS_STATUS_E pollStatus =
                pollEvents(static_cast<std::int16_t>(ZMQ_POLLOUT));
            if (IBCS_OK != pollStatus)
            {
                recordFailure(pollStatus);
                return;
            }
        }
    }
}

/*
 * Function Name:    workerLoopRx
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Continuously try a non-blocking receive; a complete
 *                   single frame is moved into the ring, replacing the
 *                   oldest when full, and wakes application waiters.
 *                   Multipart input records PROTOCOL and ends the worker.
 */
void IBCS_STREAM_QUEUE_T::workerLoopRx()
{
    for (;;)
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (stopRequested)
            {
                return;
            }
        }

        zmq::message_t message;
        bool received = false;
        IBCS_STATUS_E failure = IBCS_OK;
        try
        {
            const zmq::recv_result_t result =
                pSocket->recv(message, zmq::recv_flags::dontwait);
            received = result.has_value();
        }
        catch (const zmq::error_t &error)
        {
            if (EINTR != error.num())
            {
                failure = mapStreamError(error.num());
            }
        }
        catch (const std::bad_alloc &)
        {
            failure = IBCS_NOMEM;
        }
        catch (const std::exception &)
        {
            failure = IBCS_IO;
        }
        catch (...)
        {
            failure = IBCS_IO;
        }
        if (IBCS_OK != failure)
        {
            recordFailure(failure);
            return;
        }

        if (received)
        {
            if (message.more())
            {
                recordFailure(IBCS_PROTOCOL);
                return;
            }
            bool stopped = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (stopRequested)
                {
                    stopped = true;
                }
                else
                {
                    static_cast<void>(ring.push(message));
                    condition.notify_all();
                }
            }
            if (stopped)
            {
                return;
            }
            continue;
        }

        const IBCS_STATUS_E pollStatus =
            pollEvents(static_cast<std::int16_t>(ZMQ_POLLIN));
        if (IBCS_OK != pollStatus)
        {
            recordFailure(pollStatus);
            return;
        }
    }
}

/*
 * Function Name:    runWorker
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Dispatch the TX or RX loop and convert any escape
 *                   exception into a recorded fatal worker status.
 */
void IBCS_STREAM_QUEUE_T::runWorker() noexcept
{
    try
    {
        if (IBCS_STREAM_TX == role)
        {
            workerLoopTx();
        }
        else
        {
            workerLoopRx();
        }
    }
    catch (const std::bad_alloc &)
    {
        recordFailure(IBCS_NOMEM);
    }
    catch (const zmq::error_t &error)
    {
        recordFailure(mapStreamError(error.num()));
    }
    catch (const std::exception &)
    {
        recordFailure(IBCS_IO);
    }
    catch (...)
    {
        recordFailure(IBCS_IO);
    }
}

/*
 * Function Name:    recordFailure
 * Input:            status - fatal worker status to record first.
 * Output:           none
 * Returns:          none
 * Description:      Store the first fatal status under the queue mutex
 *                   and wake any waiting application receiver.
 */
void IBCS_STREAM_QUEUE_T::recordFailure(IBCS_STATUS_E status) noexcept
{
    std::lock_guard<std::mutex> lock(mutex);
    if (IBCS_OK == failureStatus)
    {
        failureStatus = status;
    }
    condition.notify_all();
}

/*
 * Function Name:    stopWorker
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Request the worker to stop, wake waits and join it.
 */
void IBCS_STREAM_QUEUE_T::stopWorker() noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        stopRequested = true;
    }
    condition.notify_all();
    if (worker.joinable())
    {
        worker.join();
    }
}

/*
 * Function Name:    closeNormal
 * Input:            none
 * Output:           none
 * Returns:          IBCS_OK, or IBCS_IO when setting finite LINGER failed
 *                   while the socket was still closed.
 * Description:      Stop and join the worker, discard ring messages,
 *                   set the finite normal-close LINGER and close once.
 */
IBCS_STATUS_E IBCS_STREAM_QUEUE_T::closeNormal() noexcept
{
    stopWorker();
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
 * Description:      Stop and join the worker and close the socket with
 *                   the existing zero LINGER.
 */
void IBCS_STREAM_QUEUE_T::closeFailure() noexcept
{
    stopWorker();
    if (pSocket)
    {
        pSocket->close();
        pSocket.reset();
    }
}

/*
 * Function Name:    ~IBCS_STREAM_QUEUE_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Release the worker thread and any still-held socket.
 */
IBCS_STREAM_QUEUE_T::~IBCS_STREAM_QUEUE_T() noexcept
{
    closeFailure();
}

}  // namespace ibcs::internal
