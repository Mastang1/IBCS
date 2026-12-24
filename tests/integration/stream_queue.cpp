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
 * Description: Integration tests for B07 stream queues over real TCP.
 * History:     2026-12-24  B07  initial queue integration and perf tests.
 **********************************************************************/
/*
 * Tests pair public IBCS stream roles over local loopback TCP, use the
 * independent cppzmq peer for multipart protocol injection, and compare
 * drop-oldest TX enqueue overhead with an application-level naive queue.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"
#include "support/peer_process.hpp"

#ifndef IBCS_PEER_PATH
#error "IBCS_PEER_PATH must point to the ibcs_peer executable"
#endif

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_QUEUE_PORT_ATTEMPTS = 16U;
/* Finite transfer budget for loopback queue checks, in milliseconds. */
constexpr std::uint32_t IBCS_QUEUE_TIMEOUT_MS = 3000U;
/* Bounded settle wait after a burst before paused RX assertions. */
constexpr std::uint32_t IBCS_QUEUE_SETTLE_MS = 200U;
/* Close bound for worker stop and socket cleanup, in milliseconds. */
constexpr std::uint64_t IBCS_QUEUE_CLOSE_BOUND_MS = 1000U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_QUEUE_SENTINEL = 0xA5U;
/* Maximum expected close duration measured in milliseconds. */
constexpr std::uint64_t IBCS_QUEUE_CLOSE_LIMIT_MS = 1000U;
/* Pattern byte count for the medium performance payload. */
constexpr std::uint32_t IBCS_QUEUE_MEDIUM_BYTES = 4096U;
/* Pattern byte count for the small performance payload. */
constexpr std::uint32_t IBCS_QUEUE_SMALL_BYTES = 32U;
/* Iterations for each performance comparison size. */
constexpr std::uint32_t IBCS_QUEUE_PERF_ITERS_SMALL = 120000U;
constexpr std::uint32_t IBCS_QUEUE_PERF_ITERS_MEDIUM = 30000U;
/* Depth used by the drop-oldest performance producer. */
constexpr std::uint32_t IBCS_QUEUE_PERF_DEPTH = 4U;
/* Char path of the independently built cppzmq peer executable. */
constexpr char IBCS_QUEUE_PEER_PATH[] = IBCS_PEER_PATH;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical loopback endpoint text or empty text.
 * Description:      Ask the OS for a free loopback port and format it.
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
 * Function Name:    openOnFreshEndpoint
 * Input:            role - channel role to open;
 *                   config - optional queue configuration;
 *                   channel - empty output slot;
 *                   uri - endpoint selected on success.
 * Output:           channel - opened handle;
 *                   uri - accepted endpoint text.
 * Returns:          Result of the last open call.
 * Description:      Retry only on IBCS_IO with a fresh loopback port.
 */
IBCS_STATUS_E openOnFreshEndpoint(IBCS_ROLE_E role, const IBCS_CONFIG_T *config,
                                  IBCS_CHANNEL_T *&channel, std::string &uri)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_QUEUE_PORT_ATTEMPTS;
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
 * Function Name:    dropOldestConfig
 * Input:            depth - runtime queue depth N.
 * Output:           none
 * Returns:          Drop-oldest public channel configuration.
 * Description:      Build one queue configuration value.
 */
IBCS_CONFIG_T dropOldestConfig(std::uint32_t depth)
{
    IBCS_CONFIG_T config = {};
    config.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
    config.queueDepth = depth;
    return config;
}

/*
 * Function Name:    makeSequencePayload
 * Input:            sequence - message sequence number.
 * Output:           none
 * Returns:          Eight-byte payload with embedded zero and sequence.
 * Description:      Build an identifiable queue test payload.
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
 *                   start - first sequence number;
 *                   count - number of messages;
 *                   timeoutMs - send budget.
 * Output:           none
 * Returns:          True when every send returned OK.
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
 * Description:      Receive one message and compare its exact bytes.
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
 * Output:           channel - cleared by close.
 * Returns:          True when close returned OK and cleared the slot.
 * Description:      Close one channel and verify output clearing.
 */
bool closeHandle(IBCS_CHANNEL_T *&channel)
{
    const IBCS_STATUS_E status = ibcsClose(&channel);
    return (IBCS_OK == status) && (nullptr == channel);
}

/*
 * Function Name:    makePattern
 * Input:            length - payload length in bytes.
 * Output:           none
 * Returns:          Deterministic pattern payload.
 * Description:      Build a payload with embedded zero and all byte values.
 */
std::vector<std::uint8_t> makePattern(std::uint32_t length)
{
    std::vector<std::uint8_t> payload(static_cast<std::size_t>(length));
    for (std::uint32_t index = 0U; index < length; ++index)
    {
        payload[index] = static_cast<std::uint8_t>((index * 37U + 11U) & 0xFFU);
    }
    if (3U < length)
    {
        payload[1] = 0x00U;
        payload[2] = 0xFFU;
    }
    return payload;
}

/*
 * Function Name:    expectPeerExit
 * Input:            peer - running independent peer process.
 * Output:           none
 * Returns:          none
 * Description:      Wait for clean peer exit within the test budget.
 */
void expectPeerExit(ibcstest::IBCS_PEER_PROCESS_T &peer)
{
    std::int32_t exitCode = -1;
    ASSERT_TRUE(peer.waitExit(exitCode, IBCS_QUEUE_TIMEOUT_MS));
    EXPECT_EQ(exitCode, 0);
}
}  // namespace

/* Verify both drop-oldest directions exchange exact payload bytes. */
TEST(StreamQueueIo, BidirectionalPayloads)
{
    const std::vector<std::vector<std::uint8_t>> payloads = {
        {}, {0x41U, 0x00U, 0xFFU, 0x42U}, makePattern(IBCS_QUEUE_MEDIUM_BYTES)};
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldestConfig(2U);

    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   config.queuePolicy, config.queueDepth};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);

    for (const auto &payload : payloads)
    {
        const IBCS_INPUT_T inputView = {
            payload.empty() ? nullptr : payload.data(),
            static_cast<std::uint32_t>(payload.size())};
        EXPECT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_OK);
        std::vector<std::uint8_t> buffer(8192U, IBCS_QUEUE_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {
            payload.empty() ? nullptr : buffer.data(),
            static_cast<std::uint32_t>(payload.empty() ? 0U : buffer.size()),
            actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_QUEUE_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, payload.size());
        if (!payload.empty())
        {
            buffer.resize(actualLen);
            EXPECT_EQ(buffer, payload);
        }
    }
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}

/* Verify paused RX keeps only the latest N arrived messages in FIFO order. */
TEST(StreamQueueIo, PausedRxLatest)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldestConfig(3U);

    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_TX, nullptr, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   config.queuePolicy, config.queueDepth};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    ASSERT_TRUE(sendSequence(tx, 1U, 10U, IBCS_QUEUE_TIMEOUT_MS));
    std::this_thread::sleep_for(
        std::chrono::milliseconds(IBCS_QUEUE_SETTLE_MS));

    EXPECT_TRUE(expectSequence(rx, 8U, IBCS_QUEUE_TIMEOUT_MS));
    EXPECT_TRUE(expectSequence(rx, 9U, IBCS_QUEUE_TIMEOUT_MS));
    EXPECT_TRUE(expectSequence(rx, 10U, IBCS_QUEUE_TIMEOUT_MS));
    std::vector<std::uint8_t> buffer(16U, IBCS_QUEUE_SENTINEL);
    std::uint32_t actualLen = 99U;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, 0U), IBCS_TIMEOUT);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer[0], IBCS_QUEUE_SENTINEL);
    EXPECT_TRUE(closeHandle(rx));
    EXPECT_TRUE(closeHandle(tx));
}

/* Verify closing drop-oldest channels is bounded with queued messages. */
TEST(StreamQueueIo, CloseBounded)
{
    IBCS_CHANNEL_T *tx = nullptr;
    std::string uri;
    IBCS_CONFIG_T config = dropOldestConfig(4U);

    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_TX, &config, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_TRUE(sendSequence(tx, 1U, 8U, 0U));
    const auto closeStart = std::chrono::steady_clock::now();
    ASSERT_EQ(ibcsClose(&tx), IBCS_OK);
    const auto closeEnd = std::chrono::steady_clock::now();
    EXPECT_EQ(tx, nullptr);
    const std::uint64_t elapsedMs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(closeEnd -
                                                              closeStart)
            .count());
    EXPECT_LT(elapsedMs, IBCS_QUEUE_CLOSE_LIMIT_MS);

    IBCS_CHANNEL_T *rx = nullptr;
    std::string rxUri;
    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_RX, &config, rx, rxUri), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    const auto rxCloseStart = std::chrono::steady_clock::now();
    ASSERT_EQ(ibcsClose(&rx), IBCS_OK);
    const auto rxCloseEnd = std::chrono::steady_clock::now();
    EXPECT_EQ(rx, nullptr);
    const std::uint64_t rxElapsedMs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(rxCloseEnd -
                                                              rxCloseStart)
            .count());
    EXPECT_LT(rxElapsedMs, IBCS_QUEUE_CLOSE_LIMIT_MS);
    static_cast<void>(IBCS_QUEUE_CLOSE_BOUND_MS);
}

/* Verify a multipart inbound frame surfaces PROTOCOL and invalidates RX. */
TEST(StreamQueueIo, WorkerProtocolError)
{
    const std::vector<std::uint8_t> first = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::vector<std::uint8_t> tail = {0xCDU, 0xDCU};
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_QUEUE_PEER_PATH, "push", uri, "multipart"));

    IBCS_CHANNEL_T *rx = nullptr;
    IBCS_CONFIG_T config = dropOldestConfig(2U);
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   config.queuePolicy, config.queueDepth};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    ASSERT_TRUE(peer.sendVector(first));
    ASSERT_TRUE(peer.sendVector(tail));
    peer.closeInput();

    std::vector<std::uint8_t> buffer(16U, IBCS_QUEUE_SENTINEL);
    std::uint32_t actualLen = 99U;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_QUEUE_TIMEOUT_MS), IBCS_PROTOCOL);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer[0], IBCS_QUEUE_SENTINEL);
    actualLen = 99U;
    IBCS_OUTPUT_T outputView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_STATE);
    actualLen = outputView2.len;
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    expectPeerExit(peer);
}

/* Compare drop-oldest TX enqueue cost with an application naive queue. */
TEST(StreamQueuePerf, CompareNaive)
{
    IBCS_CHANNEL_T *txQueue = nullptr;
    IBCS_CHANNEL_T *txNaive = nullptr;
    std::string queueUri;
    std::string naiveUri;
    IBCS_CONFIG_T config = dropOldestConfig(IBCS_QUEUE_PERF_DEPTH);

    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_TX, &config, txQueue, queueUri),
              IBCS_OK);
    ASSERT_NE(txQueue, nullptr);
    ASSERT_EQ(openOnFreshEndpoint(IBCS_STREAM_TX, nullptr, txNaive, naiveUri),
              IBCS_OK);
    ASSERT_NE(txNaive, nullptr);

    const struct
    {
        std::uint32_t bytes;
        std::uint32_t iterations;
        const char *label;
    } cases[] = {
        {IBCS_QUEUE_SMALL_BYTES, IBCS_QUEUE_PERF_ITERS_SMALL, "small"},
        {IBCS_QUEUE_MEDIUM_BYTES, IBCS_QUEUE_PERF_ITERS_MEDIUM, "medium"}};

    for (const auto &entry : cases)
    {
        const std::vector<std::uint8_t> payload = makePattern(entry.bytes);
        const std::uint32_t len = entry.bytes;

        /* Warm both stacks before timing. */
        for (std::uint32_t index = 0U; index < 64U; ++index)
        {
            const IBCS_INPUT_T inputView = {payload.data(), len};
            static_cast<void>(ibcsSend(txQueue, &inputView, 0U));
            const IBCS_INPUT_T inputView2 = {payload.data(), len};
            static_cast<void>(ibcsSend(txNaive, &inputView2, 0U));
        }

        const auto queueStart = std::chrono::steady_clock::now();
        for (std::uint32_t index = 0U; index < entry.iterations; ++index)
        {
            const IBCS_INPUT_T inputView3 = {payload.data(), len};
            const IBCS_STATUS_E status = ibcsSend(txQueue, &inputView3, 0U);
            ASSERT_EQ(status, IBCS_OK);
        }
        const auto queueEnd = std::chrono::steady_clock::now();

        std::deque<std::vector<std::uint8_t>> naiveQueue;
        const auto naiveStart = std::chrono::steady_clock::now();
        for (std::uint32_t index = 0U; index < entry.iterations; ++index)
        {
            naiveQueue.emplace_back(payload.begin(), payload.end());
            if (naiveQueue.size() > IBCS_QUEUE_PERF_DEPTH)
            {
                naiveQueue.pop_front();
            }
            const IBCS_INPUT_T inputView4 = {
                naiveQueue.back().data(),
                static_cast<std::uint32_t>(naiveQueue.back().size())};
            const IBCS_STATUS_E status = ibcsSend(txNaive, &inputView4, 0U);
            ASSERT_EQ(status, IBCS_TIMEOUT);
        }
        const auto naiveEnd = std::chrono::steady_clock::now();

        const auto queueNs =
            std::chrono::duration_cast<std::chrono::nanoseconds>(queueEnd -
                                                                 queueStart)
                .count();
        const auto naiveNs =
            std::chrono::duration_cast<std::chrono::nanoseconds>(naiveEnd -
                                                                 naiveStart)
                .count();
        const double ratio =
            (naiveNs > 0)
                ? (static_cast<double>(queueNs) / static_cast<double>(naiveNs))
                : 1.0;
        std::cout << "STREAM_QUEUE_PERF label=" << entry.label
                  << " bytes=" << entry.bytes
                  << " iterations=" << entry.iterations
                  << " queue_ns=" << queueNs << " naive_ns=" << naiveNs
                  << " ratio=" << ratio << std::endl;
        RecordProperty(std::string("queue_").append(entry.label).append("_ns"),
                       std::to_string(queueNs));
        RecordProperty(std::string("naive_").append(entry.label).append("_ns"),
                       std::to_string(naiveNs));
        EXPECT_LT(queueNs, naiveNs);
    }

    EXPECT_TRUE(closeHandle(txNaive));
    EXPECT_TRUE(closeHandle(txQueue));
}
