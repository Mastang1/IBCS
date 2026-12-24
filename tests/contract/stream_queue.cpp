/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE of Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream_queue.cpp
 * Author:      IBCS Team
 * Description: Contract tests for the B07 Stream queue policy.
 * History:     2026-12-24  B07  initial public queue contract tests.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * configured open, policy/depth validation, default compatibility, TX/RX
 * drop-oldest retention and capacity/direction semantics.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_TEST_PORT_ATTEMPTS = 16U;
/* Finite receive budget for local loopback transfer checks. */
constexpr std::uint32_t IBCS_TEST_TIMEOUT_MS = 2000U;
/* Short budget used to assert an empty queue returns TIMEOUT. */
constexpr std::uint32_t IBCS_TEST_EMPTY_MS = 20U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_TEST_SENTINEL = 0xA5U;
/* Bounded settle wait after a TX burst before RX queue assertions. */
constexpr std::uint32_t IBCS_TEST_SETTLE_MS = 200U;
/* Highest legal runtime queue depth from the public contract. */
constexpr std::uint32_t IBCS_TEST_MAX_DEPTH = 1024U;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical tcp://127.0.0.1:<port> text, or empty text
 *                   when no ephemeral loopback port was obtained.
 * Description:      Ask the OS for a loopback TCP port, release the
 *                   temporary socket and format the endpoint text.
 */
std::string allocateLoopbackEndpoint()
{
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0)
    {
        return std::string();
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(0);
    if (::bind(socketFd, reinterpret_cast<sockaddr *>(&address),
               sizeof(address)) != 0)
    {
        static_cast<void>(::close(socketFd));
        return std::string();
    }

    sockaddr_in assigned{};
    socklen_t assignedLength = sizeof(assigned);
    if (::getsockname(socketFd, reinterpret_cast<sockaddr *>(&assigned),
                      &assignedLength) != 0)
    {
        static_cast<void>(::close(socketFd));
        return std::string();
    }

    const std::uint16_t selectedPort = ntohs(assigned.sin_port);
    if ((::close(socketFd) != 0) || (0U == selectedPort))
    {
        return std::string();
    }
    return std::string("tcp://127.0.0.1:") + std::to_string(selectedPort);
}

/*
 * Function Name:    openConfigured
 * Input:            role - channel role to open;
 *                   config - optional queue configuration;
 *                   channel - empty output slot;
 *                   uri - endpoint text selected on success.
 * Output:           channel - opened handle on success;
 *                   uri - endpoint text used for the final attempt.
 * Returns:          Result of the last ibcsOpen call.
 * Description:      Allocate fresh loopback ports and retry only on
 *                   IBCS_IO, covering bind races with a bounded count.
 */
IBCS_STATUS_E openConfigured(IBCS_ROLE_E role, const IBCS_CONFIG_T *config,
                             IBCS_CHANNEL_T *&channel, std::string &uri)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_PORT_ATTEMPTS;
         ++attempt)
    {
        uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            status = IBCS_IO;
            continue;
        }
        IBCS_CONFIG_T options = {};
        if (nullptr != config)
        {
            options = *config;
        }
        options.role = role;
        options.endpoint = uri.c_str();
        status = ibcsOpen(&channel, &options);
        if ((IBCS_OK == status) || (IBCS_IO != status))
        {
            return status;
        }
    }
    return status;
}

/*
 * Function Name:    dropOldest
 * Input:            depth - runtime queue depth N.
 * Output:           none
 * Returns:          Configuration with the drop-oldest policy.
 * Description:      Build a public channel configuration value.
 */
IBCS_CONFIG_T dropOldest(std::uint32_t depth)
{
    IBCS_CONFIG_T config = {};
    config.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
    config.queueDepth = depth;
    return config;
}

/*
 * Function Name:    defaultPolicy
 * Input:            depth - ignored depth field for default policy.
 * Output:           none
 * Returns:          Configuration with the default policy.
 * Description:      Build a default-policy configuration with a depth.
 */
IBCS_CONFIG_T defaultPolicy(std::uint32_t depth)
{
    IBCS_CONFIG_T config = {};
    config.queuePolicy = IBCS_QUEUE_POLICY_DEFAULT;
    config.queueDepth = depth;
    return config;
}

/*
 * Function Name:    makeSequencePayload
 * Input:            sequence - message sequence number.
 * Output:           none
 * Returns:          Eight-byte payload containing zero and sequence.
 * Description:      Build a distinguishable payload with embedded zero
 *                   and network-order sequence bytes.
 */
std::vector<std::uint8_t> makeSequencePayload(std::uint32_t sequence)
{
    return std::vector<std::uint8_t>{
        0x5AU,
        0x00U,
        static_cast<std::uint8_t>((sequence >> 24U) & 0xFFU),
        static_cast<std::uint8_t>((sequence >> 16U) & 0xFFU),
        static_cast<std::uint8_t>((sequence >> 8U) & 0xFFU),
        static_cast<std::uint8_t>(sequence & 0xFFU),
        0xFFU,
        0x42U};
}

/*
 * Function Name:    sendSequence
 * Input:            channel - STREAM_TX handle;
 *                   start - first sequence number to send;
 *                   count - number of messages to send;
 *                   timeoutMs - send budget passed to public API.
 * Output:           none
 * Returns:          True when every send returned IBCS_OK.
 * Description:      Send consecutive sequence payloads.
 */
bool sendSequence(IBCS_CHANNEL_T *channel, std::uint32_t start,
                  std::uint32_t count, std::uint32_t timeoutMs)
{
    for (std::uint32_t offset = 0U; offset < count; ++offset)
    {
        const std::vector<std::uint8_t> payload =
            makeSequencePayload(start + offset);
        const IBCS_INPUT_T inputView = {
            payload.data(), static_cast<std::uint32_t>(payload.size())};
        if (IBCS_OK != ibcsSend(channel, &inputView, timeoutMs))
        {
            return false;
        }
    }
    return true;
}

/*
 * Function Name:    expectSequence
 * Input:            channel - STREAM_RX handle;
 *                   sequence - expected sequence number;
 *                   timeoutMs - receive budget.
 * Output:           none
 * Returns:          True when one matching message was received.
 * Description:      Receive one message and compare exact bytes.
 */
bool expectSequence(IBCS_CHANNEL_T *channel, std::uint32_t sequence,
                    std::uint32_t timeoutMs)
{
    std::vector<std::uint8_t> buffer(64U, 0U);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    const IBCS_STATUS_E status = ibcsRecv(channel, &outputView, timeoutMs);
    actualLen = outputView.len;
    if ((IBCS_OK != status) || (actualLen != 8U))
    {
        return false;
    }
    buffer.resize(actualLen);
    return buffer == makeSequencePayload(sequence);
}

/*
 * Function Name:    closeHandle
 * Input:            channel - handle slot to close.
 * Output:           channel - cleared by the public close entry.
 * Returns:          True when close returned IBCS_OK and cleared the slot.
 * Description:      Close one channel and verify the output slot.
 */
bool closeHandle(IBCS_CHANNEL_T *&channel)
{
    const IBCS_STATUS_E status = ibcsClose(&channel);
    return (IBCS_OK == status) && (nullptr == channel);
}

/* Verify invalid policy, role and depth are rejected without side effects. */
TEST(StreamQueue, ConfigValidation)
{
    IBCS_CHANNEL_T *channel = nullptr;
    std::string uri;

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, nullptr, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    ASSERT_TRUE(closeHandle(channel));

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, nullptr, channel, uri), IBCS_OK);
    IBCS_CHANNEL_T *existing = channel;
    IBCS_CONFIG_T dropOne = dropOldest(1U);
    IBCS_CHANNEL_T *occupied = existing;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   dropOne.queuePolicy, dropOne.queueDepth};
    EXPECT_EQ(ibcsOpen(&occupied, &options), IBCS_INVALID);
    EXPECT_EQ(occupied, existing);
    ASSERT_TRUE(closeHandle(channel));

    const IBCS_CONFIG_T invalidOptions[] = {
        {IBCS_STREAM_TX, uri.c_str(), IBCS_QUEUE_POLICY_DROP_OLDEST, 0U},
        {IBCS_STREAM_RX, uri.c_str(), IBCS_QUEUE_POLICY_DROP_OLDEST,
         IBCS_TEST_MAX_DEPTH + 1U},
        {IBCS_RPC_CLIENT, uri.c_str(), IBCS_QUEUE_POLICY_DROP_OLDEST, 1U},
        {IBCS_RPC_SERVER, uri.c_str(), IBCS_QUEUE_POLICY_DROP_OLDEST, 1U},
        {IBCS_STREAM_RX, "bad", IBCS_QUEUE_POLICY_DROP_OLDEST, 1U}};
    for (const auto &invalid : invalidOptions)
    {
        EXPECT_EQ(ibcsOpen(&channel, &invalid), IBCS_INVALID);
        EXPECT_EQ(channel, nullptr);
    }
    IBCS_CONFIG_T badPolicy = options;
    const std::underlying_type_t<IBCS_QUEUE_POLICY_E> unknown = 2U;
    std::memcpy(&badPolicy.queuePolicy, &unknown, sizeof(unknown));
    EXPECT_EQ(ibcsOpen(&channel, &badPolicy), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    EXPECT_EQ(ibcsOpen(nullptr, &options), IBCS_INVALID);

    IBCS_CONFIG_T defaults = defaultPolicy(99U);
    ASSERT_EQ(openConfigured(IBCS_RPC_CLIENT, &defaults, channel, uri),
              IBCS_OK);
    ASSERT_NE(channel, nullptr);
    ASSERT_TRUE(closeHandle(channel));

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &dropOne, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    ASSERT_TRUE(closeHandle(channel));

    IBCS_CONFIG_T maxDepth = dropOldest(IBCS_TEST_MAX_DEPTH);
    ASSERT_EQ(openConfigured(IBCS_STREAM_RX, &maxDepth, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    ASSERT_TRUE(closeHandle(channel));
}

/* Verify default policy with any depth keeps existing blocking behavior. */
TEST(StreamQueue, DefaultBehaviorUnchanged)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T defaults = defaultPolicy(7U);
    const std::vector<std::uint8_t> payload = {0x41U, 0x00U, 0xFFU, 0x42U};

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &defaults, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    const IBCS_INPUT_T inputView = {payload.data(),
                                    static_cast<std::uint32_t>(payload.size())};
    EXPECT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_TIMEOUT);

    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    const IBCS_INPUT_T inputView2 = {
        payload.data(), static_cast<std::uint32_t>(payload.size())};
    EXPECT_EQ(ibcsSend(tx, &inputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    std::vector<std::uint8_t> received(16U, 0U);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {received.data(),
                                static_cast<std::uint32_t>(received.size()),
                                actualLen};
    ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, payload.size());
    received.resize(actualLen);
    EXPECT_EQ(received, payload);
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}

/* Verify TX drop-oldest keeps exactly the latest N messages in FIFO order. */
TEST(StreamQueue, TxDropOldest)
{
    const struct
    {
        std::uint32_t depth;
        std::uint32_t total;
    } cases[] = {{1U, 4U}, {3U, 7U}, {6U, 10U}};

    for (const auto &entry : cases)
    {
        IBCS_CHANNEL_T *tx = nullptr;
        IBCS_CHANNEL_T *rx = nullptr;
        std::string uri;
        IBCS_CONFIG_T config = dropOldest(entry.depth);
        ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
        ASSERT_NE(tx, nullptr);

        /* No peer is connected: enqueue must still return OK immediately. */
        ASSERT_TRUE(sendSequence(tx, 1U, entry.total, 0U));

        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        const std::uint32_t first = entry.total - entry.depth + 1U;
        for (std::uint32_t sequence = first; sequence <= entry.total;
             ++sequence)
        {
            EXPECT_TRUE(expectSequence(rx, sequence, IBCS_TEST_TIMEOUT_MS));
        }
        std::vector<std::uint8_t> buffer(16U, IBCS_TEST_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    static_cast<std::uint32_t>(buffer.size()),
                                    actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, 0U), IBCS_TIMEOUT);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer[0], IBCS_TEST_SENTINEL);
        EXPECT_TRUE(closeHandle(rx));
        EXPECT_TRUE(closeHandle(tx));
    }
}

/* Verify RX drop-oldest while paused retains the latest N in FIFO order. */
TEST(StreamQueue, RxDropOldestWhilePaused)
{
    const struct
    {
        std::uint32_t depth;
        std::uint32_t total;
    } cases[] = {{1U, 5U}, {3U, 10U}};

    for (const auto &entry : cases)
    {
        IBCS_CHANNEL_T *tx = nullptr;
        IBCS_CHANNEL_T *rx = nullptr;
        std::string uri;
        IBCS_CONFIG_T config = dropOldest(entry.depth);

        ASSERT_EQ(openConfigured(IBCS_STREAM_TX, nullptr, tx, uri), IBCS_OK);
        ASSERT_NE(tx, nullptr);
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       config.queuePolicy, config.queueDepth};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);

        ASSERT_TRUE(sendSequence(tx, 1U, entry.total, IBCS_TEST_TIMEOUT_MS));
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_TEST_SETTLE_MS));

        const std::uint32_t first = entry.total - entry.depth + 1U;
        for (std::uint32_t sequence = first; sequence <= entry.total;
             ++sequence)
        {
            EXPECT_TRUE(expectSequence(rx, sequence, IBCS_TEST_TIMEOUT_MS));
        }
        std::vector<std::uint8_t> buffer(16U, IBCS_TEST_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    static_cast<std::uint32_t>(buffer.size()),
                                    actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_EMPTY_MS), IBCS_TIMEOUT);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer[0], IBCS_TEST_SENTINEL);

        /* A newer arrival after the queue drained is delivered normally. */
        ASSERT_TRUE(
            sendSequence(tx, entry.total + 1U, 1U, IBCS_TEST_TIMEOUT_MS));
        EXPECT_TRUE(expectSequence(rx, entry.total + 1U, IBCS_TEST_TIMEOUT_MS));
        EXPECT_TRUE(closeHandle(tx));
        EXPECT_TRUE(closeHandle(rx));
    }
}

/* Verify zero-length and embedded zero payloads keep their exact bytes. */
TEST(StreamQueue, ZeroAndEmbeddedZeroPayloads)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldest(2U);
    const std::vector<std::uint8_t> first = {0x5AU, 0x01U, 0x00U, 0x02U};

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    const IBCS_INPUT_T inputView = {first.data(),
                                    static_cast<std::uint32_t>(first.size())};
    ASSERT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_OK);
    const IBCS_INPUT_T inputView2 = {nullptr, 0U};
    ASSERT_EQ(ibcsSend(tx, &inputView2, 0U), IBCS_OK);

    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);

    std::vector<std::uint8_t> buffer(16U, IBCS_TEST_SENTINEL);
    std::uint32_t actualLen = 99U;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, first.size());
    buffer.resize(actualLen);
    EXPECT_EQ(buffer, first);

    buffer.assign(16U, IBCS_TEST_SENTINEL);
    actualLen = 99U;
    IBCS_OUTPUT_T outputView2 = {nullptr, 0U, actualLen};
    ASSERT_EQ(ibcsRecv(rx, &outputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView2.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}

/* Verify capacity, direction and limit rules in drop-oldest mode. */
TEST(StreamQueue, DirectionLimitsAndTooSmall)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldest(2U);
    const std::vector<std::uint8_t> payload = {0x01U, 0x00U, 0x02U, 0x03U};

    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    std::vector<std::uint8_t> buffer(16U, 0U);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(tx, &outputView, 0U), IBCS_STATE);
    actualLen = outputView.len;
    const IBCS_INPUT_T inputView = {nullptr, 1U};
    EXPECT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_INVALID);

    const std::size_t overLimit =
        static_cast<std::size_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    std::vector<std::uint8_t> tooLarge(overLimit, 0x11U);
    const IBCS_INPUT_T inputView2 = {tooLarge.data(),
                                     static_cast<std::uint32_t>(overLimit)};
    EXPECT_EQ(ibcsSend(tx, &inputView2, 0U), IBCS_LIMIT);
    const IBCS_INPUT_T inputView3 = {
        payload.data(), static_cast<std::uint32_t>(payload.size())};
    ASSERT_EQ(ibcsSend(tx, &inputView3, 0U), IBCS_OK);

    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   config.queuePolicy, config.queueDepth};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    const IBCS_INPUT_T inputView4 = {
        payload.data(), static_cast<std::uint32_t>(payload.size())};
    EXPECT_EQ(ibcsSend(rx, &inputView4, 0U), IBCS_STATE);
    EXPECT_EQ(ibcsRecv(rx, nullptr, 0U), IBCS_INVALID);
    IBCS_OUTPUT_T outputView2 = {nullptr, 1U, actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_INVALID);
    actualLen = outputView2.len;

    /* The valid message queued before the invalid operation is retained. */
    std::vector<std::uint8_t> small(2U, IBCS_TEST_SENTINEL);
    std::uint32_t required = 0U;
    IBCS_OUTPUT_T outputView3 = {
        small.data(), static_cast<std::uint32_t>(small.size()), required};
    EXPECT_EQ(ibcsRecv(rx, &outputView3, IBCS_TEST_TIMEOUT_MS), IBCS_TOO_SMALL);
    required = outputView3.len;
    EXPECT_EQ(required, payload.size());
    EXPECT_EQ(small[0], IBCS_TEST_SENTINEL);
    EXPECT_EQ(small[1], IBCS_TEST_SENTINEL);
    IBCS_OUTPUT_T outputView4 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView4, 0U), IBCS_TIMEOUT);
    actualLen = outputView4.len;
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}

}  // namespace

/* Each endpoint snapshots its own depth and borrows data only for send. */
TEST(StreamQueue, IndependentDepthAndBufferLifetime)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldest(3U);
    ASSERT_EQ(openConfigured(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
    config = dropOldest(5U);

    /* Before a peer connects, only the last three TX messages survive. */
    std::uint8_t value = 0U;
    for (std::uint8_t index = 1U; index <= 10U; ++index)
    {
        value = index;
        const IBCS_INPUT_T inputView = {&value, 1U};
        ASSERT_EQ(ibcsSend(tx, &inputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    }
    value = IBCS_TEST_SENTINEL;
    const IBCS_INPUT_T inputView2 = {nullptr, 1U};
    EXPECT_EQ(ibcsSend(tx, &inputView2, 0U), IBCS_INVALID);

    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   config.queuePolicy, config.queueDepth};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    config = dropOldest(0U);
    std::uint32_t length = 0U;
    for (std::uint8_t expected = 8U; expected <= 10U; ++expected)
    {
        IBCS_OUTPUT_T outputView = {&value, 1U, length};
        ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
        length = outputView.len;
        EXPECT_EQ(length, 1U);
        EXPECT_EQ(value, expected);
    }
    IBCS_OUTPUT_T outputView2 = {&value, 1U, length};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, IBCS_TEST_EMPTY_MS), IBCS_TIMEOUT);
    length = outputView2.len;
    EXPECT_EQ(length, 0U);
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}
