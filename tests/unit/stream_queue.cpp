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
 * Description: Unit tests for the M8 fixed-depth message ring.
 * History:     2026-12-24  B07  initial ring coverage tests.
 **********************************************************************/
#include "stream_queue.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>
#include <zmq.hpp>

#include "support/ports.hpp"

namespace
{
/* Zero disables the one-shot allocation fault for the current thread. */
thread_local std::size_t gs_failBytes = 0U;
}  // namespace

extern "C" void *__real__Znwm(std::size_t bytes);

/*
 * Function Name:    __wrap__Znwm
 * Input:            bytes - size requested by scalar operator new.
 * Output:           none
 * Returns:          Original allocation unless the armed size matches.
 * Description:      Simulate slot allocation failure only in this test.
 */
extern "C" void *__wrap__Znwm(std::size_t bytes)
{
    if ((0U != gs_failBytes) && (gs_failBytes == bytes))
    {
        gs_failBytes = 0U;
        throw std::bad_alloc();
    }
    return __real__Znwm(bytes);
}

namespace
{
/*
 * Function Name:    makeMessage
 * Input:            payload - bytes copied into a new ZeroMQ message.
 * Output:           none
 * Returns:          Message owning a copy of the payload.
 * Description:      Build a test message from a byte vector.
 */
zmq::message_t makeMessage(const std::vector<std::uint8_t> &payload)
{
    zmq::message_t message(payload.size());
    if (!payload.empty())
    {
        std::memcpy(message.data(), payload.data(), payload.size());
    }
    return message;
}

/*
 * Function Name:    makeText
 * Input:            text - ASCII text used as message payload.
 * Output:           none
 * Returns:          Message owning the text bytes.
 * Description:      Build a test message from ASCII text.
 */
zmq::message_t makeText(const std::string &text)
{
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    return makeMessage(bytes);
}

/*
 * Function Name:    pushText
 * Input:            ring - ring receiving a new text message;
 *                   text - ASCII payload for the new message.
 * Output:           ring - updated when accepted or replaced.
 * Returns:          True when an oldest message was dropped.
 * Description:      Build one message and move it into the ring.
 */
bool pushText(ibcs::internal::IBCS_MESSAGE_RING_T &ring,
              const std::string &text)
{
    zmq::message_t message = makeText(text);
    return ring.push(message);
}

/*
 * Function Name:    readText
 * Input:            message - ZeroMQ message to inspect.
 * Output:           none
 * Returns:          Message bytes as text.
 * Description:      Copy message bytes into a std::string for comparison.
 */
std::string readText(const zmq::message_t &message)
{
    const char *const pData = static_cast<const char *>(message.data());
    if (0U == message.size())
    {
        return std::string();
    }
    return std::string(pData, message.size());
}
}  // namespace

/* Verify capacity, occupancy and FIFO order of retained messages. */
TEST(StreamQueueRing, CapacityAndOrder)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(3U);
    zmq::message_t out;

    EXPECT_EQ(ring.capacity(), 3U);
    EXPECT_EQ(ring.size(), 0U);
    EXPECT_TRUE(ring.empty());
    EXPECT_EQ(ring.head(), nullptr);
    EXPECT_FALSE(ring.pop(out));

    zmq::message_t first = makeText("one");
    zmq::message_t second = makeText("two");
    zmq::message_t third = makeText("three");
    EXPECT_FALSE(ring.push(first));
    EXPECT_FALSE(ring.push(second));
    EXPECT_FALSE(ring.push(third));
    EXPECT_EQ(ring.size(), 3U);
    EXPECT_FALSE(ring.empty());
    ASSERT_NE(ring.head(), nullptr);
    EXPECT_EQ(readText(*ring.head()), "one");

    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "one");
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "two");
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "three");
    EXPECT_TRUE(ring.empty());
    EXPECT_EQ(ring.head(), nullptr);
    EXPECT_FALSE(ring.pop(out));
}

/* Verify that a full ring drops the oldest message and keeps FIFO order. */
TEST(StreamQueueRing, DropOldest)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(3U);
    zmq::message_t out;

    EXPECT_FALSE(pushText(ring, "1"));
    EXPECT_FALSE(pushText(ring, "2"));
    EXPECT_FALSE(pushText(ring, "3"));
    EXPECT_TRUE(pushText(ring, "4"));
    EXPECT_TRUE(pushText(ring, "5"));
    EXPECT_EQ(ring.size(), 3U);
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "3");
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "4");
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "5");
    EXPECT_TRUE(ring.empty());
}

/* Verify N=1 keeps only the latest message across wraps. */
TEST(StreamQueueRing, SingleSlotLatest)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(1U);
    zmq::message_t out;

    EXPECT_FALSE(pushText(ring, "first"));
    EXPECT_TRUE(pushText(ring, "second"));
    EXPECT_TRUE(pushText(ring, "third"));
    EXPECT_EQ(ring.size(), 1U);
    EXPECT_TRUE(ring.pop(out));
    EXPECT_EQ(readText(out), "third");
    EXPECT_TRUE(ring.empty());
}

/* Verify zero-length and embedded zero bytes survive moves unchanged. */
TEST(StreamQueueRing, PayloadBytesAndZero)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(2U);
    zmq::message_t out;
    const std::vector<std::uint8_t> embedded = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::vector<std::uint8_t> large(4096U, 0x5AU);

    zmq::message_t emptyMessage = makeMessage(std::vector<std::uint8_t>());
    zmq::message_t embeddedMessage = makeMessage(embedded);
    zmq::message_t largeMessage = makeMessage(large);
    EXPECT_FALSE(ring.push(emptyMessage));
    EXPECT_FALSE(ring.push(embeddedMessage));
    EXPECT_TRUE(ring.push(largeMessage));
    EXPECT_EQ(ring.size(), 2U);

    EXPECT_TRUE(ring.pop(out));
    ASSERT_EQ(out.size(), embedded.size());
    EXPECT_EQ(std::memcmp(out.data(), embedded.data(), embedded.size()), 0);
    EXPECT_TRUE(ring.pop(out));
    ASSERT_EQ(out.size(), large.size());
    EXPECT_EQ(std::memcmp(out.data(), large.data(), large.size()), 0);
    EXPECT_TRUE(ring.empty());
}

/* Verify head/popHead mirror a libzmq send that resets the slot message. */
TEST(StreamQueueRing, HeadPopConsumesSlot)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(2U);
    zmq::message_t out;

    EXPECT_FALSE(pushText(ring, "head"));
    EXPECT_FALSE(pushText(ring, "tail"));
    ASSERT_NE(ring.head(), nullptr);
    EXPECT_EQ(readText(*ring.head()), "head");
    /* Successful zmq_msg_send leaves the source message reset. */
    ring.head()->rebuild();
    ring.popHead();
    ASSERT_NE(ring.head(), nullptr);
    EXPECT_EQ(readText(*ring.head()), "tail");
    ring.popHead();
    EXPECT_TRUE(ring.empty());
    EXPECT_EQ(ring.head(), nullptr);
    ring.popHead();
    EXPECT_TRUE(ring.pop(out) == false);
}

/* Verify repeated full wraps keep exactly the latest capacity messages. */
TEST(StreamQueueRing, WrapAround)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(4U);
    zmq::message_t out;

    for (std::uint32_t index = 1U; index <= 10U; ++index)
    {
        const bool dropped = pushText(ring, std::to_string(index));
        EXPECT_EQ(dropped, (index > 4U));
    }
    EXPECT_EQ(ring.size(), 4U);
    for (std::uint32_t expected = 7U; expected <= 10U; ++expected)
    {
        EXPECT_TRUE(ring.pop(out));
        EXPECT_EQ(readText(out), std::to_string(expected));
    }
    EXPECT_TRUE(ring.empty());
}

/* The queue factory must translate slot allocation failure and recover. */
TEST(StreamQueueRing, SlotAllocationFailure)
{
    constexpr std::uint32_t depth = 37U;
    zmq::context_t context;
    auto socket =
        std::make_unique<zmq::socket_t>(context, zmq::socket_type::push);
    std::unique_ptr<ibcs::internal::IBCS_STREAM_QUEUE_T> queue;
    gs_failBytes = sizeof(zmq::message_t) * depth;
    const auto status = ibcs::internal::IBCS_STREAM_QUEUE_T::open(
        IBCS_STREAM_TX, depth, std::move(socket), queue);
    const bool injected = (0U == gs_failBytes);
    gs_failBytes = 0U;
    ASSERT_TRUE(injected);
    EXPECT_EQ(status, IBCS_NOMEM);
    ASSERT_FALSE(queue);
    socket = std::make_unique<zmq::socket_t>(context, zmq::socket_type::push);
    ASSERT_EQ(ibcs::internal::IBCS_STREAM_QUEUE_T::open(
                  IBCS_STREAM_TX, depth, std::move(socket), queue),
              IBCS_OK);
    ASSERT_TRUE(queue);
    EXPECT_EQ(queue->closeNormal(), IBCS_OK);
}

/* Large messages keep their backing storage across overwrite and pop. */
TEST(StreamQueueRing, SwapOwnership)
{
    ibcs::internal::IBCS_MESSAGE_RING_T ring(1U);
    zmq::message_t first(4096U);
    zmq::message_t second(4096U);
    const void *const oldBytes = first.data();
    const void *const newBytes = second.data();
    EXPECT_FALSE(ring.push(first));
    EXPECT_TRUE(ring.push(second));
    EXPECT_EQ(second.data(), oldBytes);
    zmq::message_t out(4096U);
    ASSERT_TRUE(ring.pop(out));
    EXPECT_EQ(out.data(), newBytes);
    zmq::message_t third(4096U);
    EXPECT_FALSE(ring.push(third));
    EXPECT_EQ(third.size(), 0U);
}

/* Inject a local slot failure through the public entry and retry safely. */
TEST(StreamQueueRing, OpenRollback)
{
    constexpr std::uint32_t depth = 37U;
    char uri[32] = {};
    std::uint16_t port = 0U;
    ASSERT_TRUE(ibcstest::allocateEndpointText(uri, sizeof(uri), port));
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T config = {IBCS_STREAM_RX, uri,
                                  IBCS_QUEUE_POLICY_DROP_OLDEST, depth};

    /* RX connects asynchronously and needs no live peer for this check. */
    gs_failBytes = sizeof(zmq::message_t) * depth;
    const auto status = ibcsOpen(&channel, &config);
    const bool injected = (0U == gs_failBytes);
    gs_failBytes = 0U;
    EXPECT_TRUE(injected);
    EXPECT_EQ(status, IBCS_NOMEM);
    EXPECT_EQ(channel, nullptr);
    EXPECT_EQ(ibcsOpen(&channel, &config), IBCS_OK);
    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    EXPECT_EQ(channel, nullptr);
}
