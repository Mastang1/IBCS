/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream_queue.hpp
 * Author:      IBCS Team
 * Description: M8 drop-oldest stream ring and worker declarations.
 * History:     2026-12-24  B07  initial fixed-depth stream queue.
 **********************************************************************/
#ifndef IBCS_SRC_STREAM_QUEUE_HPP
#define IBCS_SRC_STREAM_QUEUE_HPP

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <zmq.hpp>

#include "deadline.hpp"
#include "ibcs.h"

namespace ibcs::internal
{
/*
 * Fixed-depth FIFO ring of zmq::message_t slots. Push moves a message into
 * the newest slot and, when full, replaces the oldest slot in O(1) without
 * copying payload bytes. Slots pre-allocate only the empty message handles.
 */
class IBCS_MESSAGE_RING_T
{
public:
    /*
     * Function Name:    IBCS_MESSAGE_RING_T
     * Input:            depth - number of pre-allocated ring slots.
     * Output:           none
     * Returns:          none
     * Description:      Create an empty fixed-depth message ring.
     */
    explicit IBCS_MESSAGE_RING_T(std::uint32_t depth);

    /*
     * Function Name:    capacity
     * Input:            none
     * Output:           none
     * Returns:          Number of configured slots.
     * Description:      Read the fixed ring capacity.
     */
    std::uint32_t capacity() const noexcept;

    /*
     * Function Name:    size
     * Input:            none
     * Output:           none
     * Returns:          Number of retained messages.
     * Description:      Read the current ring occupancy.
     */
    std::uint32_t size() const noexcept;

    /*
     * Function Name:    empty
     * Input:            none
     * Output:           none
     * Returns:          True when no message is retained.
     * Description:      Check whether the ring is empty.
     */
    bool empty() const noexcept;

    /*
     * Function Name:    push
     * Input:            message - message ownership moved into the ring.
     * Output:           message - left empty after the move.
     * Returns:          True when the oldest message was dropped.
     * Description:      Move a message into the newest slot; when full,
     *                   replace the oldest slot and advance the head.
     */
    bool push(zmq::message_t &message) noexcept;

    /*
     * Function Name:    head
     * Input:            none
     * Output:           none
     * Returns:          Oldest slot pointer, or NULL when empty.
     * Description:      Expose the oldest message for a non-blocking send.
     */
    zmq::message_t *head() noexcept;

    /*
     * Function Name:    popHead
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Remove the oldest slot after its message was
     *                   consumed by libzmq or dropped.
     */
    void popHead() noexcept;

    /*
     * Function Name:    pop
     * Input:            out - receives the oldest message ownership.
     * Output:           out - oldest message on success; unchanged when
     *                         the ring is empty.
     * Returns:          True when a message was removed.
     * Description:      Move the oldest message out of the ring.
     */
    bool pop(zmq::message_t &out) noexcept;

private:
    std::vector<zmq::message_t> slots; /* Fixed-depth message slots. */
    std::uint32_t headIndex;           /* Oldest occupied slot index. */
    std::uint32_t count;               /* Number of occupied slots. */
};

/*
 * Drop-oldest STREAM queue with one internal worker thread owning the
 * configured ZeroMQ socket. Created only by IBCS_SOCKET_T::openQueued.
 */
class IBCS_STREAM_QUEUE_T
{
public:
    /*
     * Function Name:    open
     * Input:            role - IBCS_STREAM_TX or IBCS_STREAM_RX;
     *                   depth - runtime queue depth N, 1..1024;
     *                   socket - configured, bound or connected socket.
     * Output:           out - receives the queue owner only on success.
     * Returns:          IBCS_OK, or IBCS_INVALID/IBCS_IO/IBCS_NOMEM with
     *                   out empty and the socket released on failure.
     * Description:      Allocate N ring slots, take ownership of the
     *                   configured socket and start the worker thread.
     */
    static IBCS_STATUS_E open(
        IBCS_ROLE_E role, std::uint32_t depth,
        std::unique_ptr<zmq::socket_t> socket,
        std::unique_ptr<IBCS_STREAM_QUEUE_T> &out) noexcept;

    /*
     * Function Name:    send
     * Input:            data - message bytes;
     *                   len - message length already checked by M2;
     *                   deadline - unused for a non-blocking enqueue.
     * Output:           none
     * Returns:          IBCS_OK/STATE/IO/NOMEM.
     * Description:      TX only. Copy data once into a zmq::message_t
     *                   and enqueue it; when full, drop the oldest.
     */
    IBCS_STATUS_E send(const void *data, std::uint32_t len,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * Function Name:    recv
     * Input:            buffer - destination storage;
     *                   cap - destination capacity in bytes;
     *                   deadline - shared monotonic wait budget.
     * Output:           actualLen - required or received length;
     *                   buffer - received bytes only on OK.
     * Returns:          IBCS_OK/STATE/TOO_SMALL/TIMEOUT/PROTOCOL/IO/NOMEM.
     * Description:      RX only. Dequeue the oldest retained message in
     *                   FIFO order within the budget and copy it once to
     *                   the caller buffer.
     */
    IBCS_STATUS_E recv(void *buffer, std::uint32_t cap,
                       std::uint32_t &actualLen,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * Function Name:    closeNormal
     * Input:            none
     * Output:           none
     * Returns:          IBCS_OK, or IBCS_IO when setting finite LINGER
     *                   failed while the socket was still closed.
     * Description:      Stop and join the worker, discard queued
     *                   messages, set finite LINGER and close the socket.
     */
    IBCS_STATUS_E closeNormal() noexcept;

    /*
     * Function Name:    closeFailure
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Stop and join the worker and close the socket
     *                   with the existing zero LINGER.
     */
    void closeFailure() noexcept;

    /*
     * Function Name:    ~IBCS_STREAM_QUEUE_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Release the worker and still-held socket.
     */
    ~IBCS_STREAM_QUEUE_T() noexcept;

    IBCS_STREAM_QUEUE_T(const IBCS_STREAM_QUEUE_T &) = delete;
    IBCS_STREAM_QUEUE_T &operator=(const IBCS_STREAM_QUEUE_T &) = delete;

private:
    /*
     * Function Name:    IBCS_STREAM_QUEUE_T
     * Input:            roleValue - STREAM_TX or STREAM_RX;
     *                   depth - runtime queue depth N;
     *                   socket - configured socket ownership.
     * Output:           none
     * Returns:          none
     * Description:      Build the queue state before the worker starts.
     */
    IBCS_STREAM_QUEUE_T(IBCS_ROLE_E roleValue, std::uint32_t depth,
                        std::unique_ptr<zmq::socket_t> socket)
    noexcept;

    /*
     * Function Name:    runWorker
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Worker thread entry selecting TX or RX loop and
     *                   recording any unexpected failure.
     */
    void runWorker() noexcept;

    /*
     * Function Name:    workerLoopTx
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Drain the ring head to the PUSH socket without
     *                   holding the socket lock across poll waits.
     */
    void workerLoopTx() noexcept;

    /*
     * Function Name:    workerLoopRx
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Continuously pull single frames from the PULL
     *                   socket into the ring, dropping the oldest.
     */
    void workerLoopRx() noexcept;

    /*
     * Function Name:    pollEvents
     * Input:            events - ZeroMQ poll event mask (POLLIN/POLLOUT).
     * Output:           none
     * Returns:          IBCS_OK after a ready event, timeout slice or
     *                   EINTR; IBCS_IO/IBCS_NOMEM on fatal poll errors.
     * Description:      Wait one bounded slice for socket readiness so
     *                   the worker can observe stop requests.
     */
    IBCS_STATUS_E pollEvents(std::int16_t events) noexcept;

    /*
     * Function Name:    recordFailure
     * Input:            status - first fatal worker status.
     * Output:           none
     * Returns:          none
     * Description:      Store the first fatal status and wake waiters.
     */
    void recordFailure(IBCS_STATUS_E status) noexcept;

    /*
     * Function Name:    stopWorker
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Set the stop flag, wake the worker and join it.
     */
    void stopWorker() noexcept;

    IBCS_ROLE_E role;                       /* Stream direction role. */
    IBCS_MESSAGE_RING_T ring;               /* Pre-allocated message ring. */
    std::unique_ptr<zmq::socket_t> pSocket; /* Worker-owned socket. */
    std::thread worker;                     /* Per-channel worker thread. */
    std::mutex mutex;                       /* Guards ring and status fields. */
    std::condition_variable condition;      /* Wakes worker and receivers. */
    bool stopRequested;                     /* Set on close or destruction. */
    IBCS_STATUS_E failureStatus;            /* First worker failure status. */
};

}  // namespace ibcs::internal

#endif  // IBCS_SRC_STREAM_QUEUE_HPP
