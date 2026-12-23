/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        context.cpp
 * Author:      IBCS Team
 * Description: Unit tests for M6 process-wide context sharing.
 * History:     2026-12-23  T005  initial context tests.
 **********************************************************************/
/*
 * Tests validate concurrent first use returns one stable context reference
 * and that per-thread sockets keep the shared context reference stable
 * after one socket is closed.
 */
#include "context.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace
{
using ibcs::internal::getContext;

/* Number of threads that participate in each test barrier. */
constexpr std::uint32_t IBCS_TEST_THREAD_COUNT = 2U;

/*
 * Function Name:    IBCS_CONTEXT_BARRIER_T
 * Input:            count - number of participating threads.
 * Output:           none
 * Returns:          none
 * Description:      Initialize a reusable barrier for count threads.
 */
class IBCS_CONTEXT_BARRIER_T
{
public:
    explicit IBCS_CONTEXT_BARRIER_T(std::uint32_t count) noexcept
        : threshold(count), arrived(0U), generation(0U)
    {}

    /*
     * Function Name:    arriveAndWait
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Block until all participants arrive, then release.
     */
    void arriveAndWait()
    {
        std::unique_lock<std::mutex> guard(mutexGuard);
        const std::uint32_t currentGeneration = generation;
        ++arrived;
        if (arrived == threshold)
        {
            arrived = 0U;
            ++generation;
            conditionSignal.notify_all();
            return;
        }
        conditionSignal.wait(guard, [this, currentGeneration]() {
            return generation != currentGeneration;
        });
    }

private:
    std::mutex mutexGuard;                   /* Protects barrier state. */
    std::condition_variable conditionSignal; /* Wakes waiting threads. */
    std::uint32_t threshold;  /* Number of participating threads. */
    std::uint32_t arrived;    /* Threads arrived in this round. */
    std::uint32_t generation; /* Barrier round generation. */
};
}  // namespace

/* Concurrent first use returns one stable process-wide context reference. */
TEST(Context, FirstUse)
{
    IBCS_CONTEXT_BARRIER_T barrier(IBCS_TEST_THREAD_COUNT);
    std::atomic<zmq::context_t *> addressA(nullptr);
    std::atomic<zmq::context_t *> addressB(nullptr);

    std::thread threadA([&barrier, &addressA]() {
        barrier.arriveAndWait();
        addressA.store(&getContext());
    });
    std::thread threadB([&barrier, &addressB]() {
        barrier.arriveAndWait();
        addressB.store(&getContext());
    });
    threadA.join();
    threadB.join();

    ASSERT_NE(addressA.load(), nullptr);
    ASSERT_NE(addressB.load(), nullptr);
    EXPECT_EQ(addressA.load(), addressB.load());
    EXPECT_EQ(addressA.load(), &getContext());
}

/*
 * Two threads open their own sockets on the shared context; closing one
 * socket leaves the context reference stable for the other.
 */
TEST(Context, IndependentSockets)
{
    zmq::context_t *const pOriginal = &getContext();
    IBCS_CONTEXT_BARRIER_T openedBarrier(IBCS_TEST_THREAD_COUNT);
    IBCS_CONTEXT_BARRIER_T closedBarrier(IBCS_TEST_THREAD_COUNT);
    std::atomic<bool> openedA(false);
    std::atomic<bool> openedB(false);
    std::atomic<void *> handleA(nullptr);
    std::atomic<void *> handleB(nullptr);
    std::atomic<zmq::context_t *> addressAfterCloseA(nullptr);
    std::atomic<zmq::context_t *> addressWithSocketB(nullptr);

    std::thread threadA([&]() {
        zmq::socket_t socketA(getContext(), zmq::socket_type::pair);
        openedA.store(true);
        handleA.store(socketA.handle());
        openedBarrier.arriveAndWait();
        socketA.close();
        addressAfterCloseA.store(&getContext());
        closedBarrier.arriveAndWait();
    });
    std::thread threadB([&]() {
        zmq::socket_t socketB(getContext(), zmq::socket_type::pair);
        openedB.store(true);
        handleB.store(socketB.handle());
        openedBarrier.arriveAndWait();
        closedBarrier.arriveAndWait();
        addressWithSocketB.store(&getContext());
        socketB.close();
    });
    threadA.join();
    threadB.join();

    EXPECT_TRUE(openedA.load());
    EXPECT_TRUE(openedB.load());
    EXPECT_NE(handleA.load(), nullptr);
    EXPECT_NE(handleB.load(), nullptr);
    EXPECT_NE(handleA.load(), handleB.load());
    EXPECT_EQ(addressAfterCloseA.load(), pOriginal);
    EXPECT_EQ(addressWithSocketB.load(), pOriginal);
    EXPECT_EQ(&getContext(), pOriginal);
}
