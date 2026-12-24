/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        wire.cpp
 * Author:      IBCS Team
 * Description: Integration tests for transparent single-frame transfer.
 * History:     2026-12-23  T012  initial independent peer wire tests.
 **********************************************************************/
/*
 * Tests pair each IBCS role with the independent cppzmq peer executable
 * and compare payload bytes, lengths and MORE flags in both directions.
 * They consume only the public C header and shared library on the IBCS
 * side; the peer process does not link IBCS.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ibcs.h"
#include "support/peer_process.hpp"

#ifndef IBCS_PEER_PATH
#error "IBCS_PEER_PATH must point to the ibcs_peer executable"
#endif

namespace
{
/* Length constant of the longest transparent test vector in bytes. */
constexpr std::uint32_t IBCS_WIRE_MAX_VECTOR = 300U;
/* Finite send, receive and process-exit budget for loopback tests. */
constexpr std::uint32_t IBCS_WIRE_TIMEOUT_MS = 5000U;
/* Bounded attempts when a fresh loopback port races with another binder. */
constexpr std::uint32_t IBCS_WIRE_PORT_ATTEMPTS = 16U;
/* Sentinel byte used to verify untouched trailing output storage. */
constexpr std::uint8_t IBCS_WIRE_SENTINEL = 0xA5U;
/* XOR mask producing reply bytes distinct from request bytes. */
constexpr std::uint8_t IBCS_WIRE_REPLY_MASK = 0xA5U;
/* Pattern generator multiplier and offset for length test vectors. */
constexpr std::uint32_t IBCS_WIRE_PATTERN_MULTIPLIER = 37U;
constexpr std::uint32_t IBCS_WIRE_PATTERN_OFFSET = 11U;
constexpr std::uint32_t IBCS_WIRE_BYTE_MASK = 0xFFU;
/* Test vector sizes required by T012: 0, 1, 255, 256 and 300 bytes. */
constexpr std::uint32_t IBCS_WIRE_LEN_255 = 255U;
constexpr std::uint32_t IBCS_WIRE_LEN_256 = 256U;
constexpr std::uint32_t IBCS_WIRE_LEN_300 = 300U;
/* Path of the independently built cppzmq peer executable. */
constexpr char IBCS_TEST_PEER_PATH[] = IBCS_PEER_PATH;

/* Byte vector used as a test payload or observation. */
using IBCS_TEST_BYTES_T = std::vector<std::uint8_t>;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical tcp://127.0.0.1:<port> text, or an empty
 *                   string when no ephemeral loopback port was obtained.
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
 * Function Name:    openFresh
 * Input:            role - bind-side role to open on a fresh endpoint;
 *                   channel - empty slot receiving the handle on success.
 * Output:           uri - endpoint text selected by the helper;
 *                   channel - new handle only when the open succeeds.
 * Returns:          Result of the last ibcsOpen attempt.
 * Description:      Allocate fresh loopback ports and retry only on
 *                   IBCS_IO, covering bind races with a bounded count.
 */
IBCS_STATUS_E openFresh(IBCS_ROLE_E role, IBCS_CHANNEL_T *&channel,
                        std::string &uri)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_WIRE_PORT_ATTEMPTS;
         ++attempt)
    {
        uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            status = IBCS_IO;
            continue;
        }
        const IBCS_CONFIG_T options = {role, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        status = ibcsOpen(&channel, &options);
        if ((IBCS_OK == status) || (IBCS_IO != status))
        {
            return status;
        }
    }
    return status;
}

/*
 * Function Name:    makePattern
 * Input:            length - desired vector length in bytes.
 * Output:           none
 * Returns:          Deterministic byte pattern of the given length.
 * Description:      Fill a vector with a spreading byte pattern that
 *                   includes zero and 0xFF bytes for long vectors.
 */
IBCS_TEST_BYTES_T makePattern(std::uint32_t length)
{
    IBCS_TEST_BYTES_T payload(length, 0U);
    for (std::uint32_t index = 0U; index < length; ++index)
    {
        payload[index] =
            static_cast<std::uint8_t>(((index * IBCS_WIRE_PATTERN_MULTIPLIER) +
                                       IBCS_WIRE_PATTERN_OFFSET) &
                                      IBCS_WIRE_BYTE_MASK);
    }
    return payload;
}

/*
 * Function Name:    makeVectors
 * Input:            none
 * Output:           none
 * Returns:          Test vectors of lengths 0, 1, 255, 256 and 300 bytes
 *                   plus a short vector with an embedded zero byte.
 * Description:      Build the shared transparency test vector set.
 */
std::vector<IBCS_TEST_BYTES_T> makeVectors()
{
    std::vector<IBCS_TEST_BYTES_T> vectors;
    vectors.push_back(IBCS_TEST_BYTES_T{});
    vectors.push_back(IBCS_TEST_BYTES_T{0x5AU});
    vectors.push_back(IBCS_TEST_BYTES_T{0x41U, 0x00U, 0xFFU, 0x42U});
    vectors.push_back(makePattern(IBCS_WIRE_LEN_255));
    vectors.push_back(makePattern(IBCS_WIRE_LEN_256));
    vectors.push_back(makePattern(IBCS_WIRE_LEN_300));
    return vectors;
}

/*
 * Function Name:    makeReplies
 * Input:            requests - request vectors used as reply lengths.
 * Output:           none
 * Returns:          Reply vectors with bytes distinct from each request.
 * Description:      Produce one distinct reply vector per request so the
 *                   independent peer return bytes are not derived from
 *                   the request content.
 */
std::vector<IBCS_TEST_BYTES_T> makeReplies(
    const std::vector<IBCS_TEST_BYTES_T> &requests)
{
    std::vector<IBCS_TEST_BYTES_T> replies;
    replies.reserve(requests.size());
    for (const IBCS_TEST_BYTES_T &request : requests)
    {
        IBCS_TEST_BYTES_T reply(request.size(), 0U);
        for (std::size_t index = 0U; index < request.size(); ++index)
        {
            reply[index] = static_cast<std::uint8_t>(request[index] ^
                                                     IBCS_WIRE_REPLY_MASK);
        }
        replies.push_back(reply);
    }
    return replies;
}

/*
 * Function Name:    expectPayload
 * Input:            buffer - received byte storage;
 *                   length - reported received length;
 *                   expected - expected payload bytes.
 * Output:           none
 * Returns:          none
 * Description:      Check received length, bytes and trailing sentinel.
 */
void expectPayload(const std::array<std::uint8_t, IBCS_WIRE_MAX_VECTOR> &buffer,
                   std::uint32_t length, const IBCS_TEST_BYTES_T &expected)
{
    EXPECT_EQ(length, static_cast<std::uint32_t>(expected.size()));
    EXPECT_TRUE(std::equal(expected.begin(), expected.end(), buffer.begin()));
    if (expected.size() < buffer.size())
    {
        EXPECT_EQ(buffer[expected.size()], IBCS_WIRE_SENTINEL);
    }
}

/*
 * Function Name:    expectObservation
 * Input:            peer - running independent peer process;
 *                   input - expected observed payload bytes.
 * Output:           none
 * Returns:          none
 * Description:      Read one peer observation and compare its payload,
 *                   length and MORE flag with the expected vector.
 */
void expectObservation(ibcstest::IBCS_PEER_PROCESS_T &peer,
                       const IBCS_TEST_BYTES_T &input)
{
    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_WIRE_TIMEOUT_MS));
    const IBCS_TEST_BYTES_T &observed = observation.payload;
    const bool more = observation.more;
    EXPECT_EQ(observed, input);
    EXPECT_FALSE(more);
    EXPECT_EQ(observed.size(), input.size());
}

/*
 * Function Name:    expectPeerExit
 * Input:            peer - running independent peer process.
 * Output:           none
 * Returns:          none
 * Description:      Wait for child exit within the test budget and
 *                   require exit code zero.
 */
void expectPeerExit(ibcstest::IBCS_PEER_PROCESS_T &peer)
{
    std::int32_t exitCode = -1;
    ASSERT_TRUE(peer.waitExit(exitCode, IBCS_WIRE_TIMEOUT_MS));
    EXPECT_EQ(exitCode, 0);
}

/*
 * Function Name:    sendPeerVectors
 * Input:            peer - running independent peer process;
 *                   vectors - test vectors to send on peer stdin.
 * Output:           none
 * Returns:          none
 * Description:      Write every test vector to the peer stdin pipe.
 */
void sendPeerVectors(ibcstest::IBCS_PEER_PROCESS_T &peer,
                     const std::vector<IBCS_TEST_BYTES_T> &vectors)
{
    for (const IBCS_TEST_BYTES_T &vector : vectors)
    {
        ASSERT_TRUE(peer.sendVector(vector));
    }
}

}  // namespace

/* IBCS RPC client against independent cppzmq REP echo, no envelope. */
TEST(Wire, NoEnvelope)
{
    const std::vector<IBCS_TEST_BYTES_T> inputs = makeVectors();
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_TEST_PEER_PATH, "rep", uri, "echo"));

    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);

    for (const IBCS_TEST_BYTES_T &input : inputs)
    {
        std::array<std::uint8_t, IBCS_WIRE_MAX_VECTOR> replyBuffer{};
        replyBuffer.fill(IBCS_WIRE_SENTINEL);
        std::uint32_t replyLen = 0U;
        const void *requestData = input.empty() ? nullptr : input.data();
        const IBCS_INPUT_T requestView = {
            requestData, static_cast<std::uint32_t>(input.size())};
        IBCS_OUTPUT_T replyView = {replyBuffer.data(), IBCS_WIRE_MAX_VECTOR,
                                   replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView, &replyView, IBCS_WIRE_TIMEOUT_MS),
            IBCS_OK);
        replyLen = replyView.len;
        expectPayload(replyBuffer, replyLen, input);

        ibcstest::IBCS_PEER_OBSERVATION_T observation{};
        ASSERT_TRUE(peer.readObservation(observation, IBCS_WIRE_TIMEOUT_MS));
        const IBCS_TEST_BYTES_T &observed = observation.payload;
        const bool more = observation.more;
        EXPECT_EQ(observed, input);
        EXPECT_FALSE(more);
        EXPECT_EQ(observed.size(), input.size());
    }

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.closeInput();
    expectPeerExit(peer);
}

/* IBCS RPC client receives distinct bytes injected by peer REP. */
TEST(Wire, RpcInjectedReply)
{
    const std::vector<IBCS_TEST_BYTES_T> requests = makeVectors();
    const std::vector<IBCS_TEST_BYTES_T> replies = makeReplies(requests);
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_TEST_PEER_PATH, "rep", uri, "inject"));
    sendPeerVectors(peer, replies);
    peer.closeInput();

    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);

    for (std::size_t index = 0U; index < requests.size(); ++index)
    {
        std::array<std::uint8_t, IBCS_WIRE_MAX_VECTOR> replyBuffer{};
        replyBuffer.fill(IBCS_WIRE_SENTINEL);
        std::uint32_t replyLen = 0U;
        const IBCS_TEST_BYTES_T &request = requests[index];
        const void *requestData = request.empty() ? nullptr : request.data();
        const IBCS_INPUT_T requestView = {
            requestData, static_cast<std::uint32_t>(request.size())};
        IBCS_OUTPUT_T replyView = {replyBuffer.data(), IBCS_WIRE_MAX_VECTOR,
                                   replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView, &replyView, IBCS_WIRE_TIMEOUT_MS),
            IBCS_OK);
        replyLen = replyView.len;
        expectPayload(replyBuffer, replyLen, replies[index]);
        expectObservation(peer, request);
    }

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    expectPeerExit(peer);
}

/* Independent cppzmq REQ injects requests to IBCS RPC server replies. */
TEST(Wire, RpcServerWithPeerClient)
{
    const std::vector<IBCS_TEST_BYTES_T> requests = makeVectors();
    const std::vector<IBCS_TEST_BYTES_T> replies = makeReplies(requests);
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_NE(server, nullptr);

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_TEST_PEER_PATH, "req", uri, "inject"));
    sendPeerVectors(peer, requests);
    peer.closeInput();

    for (std::size_t index = 0U; index < requests.size(); ++index)
    {
        std::array<std::uint8_t, IBCS_WIRE_MAX_VECTOR> requestBuffer{};
        requestBuffer.fill(IBCS_WIRE_SENTINEL);
        std::uint32_t actualLen = 999U;
        IBCS_OUTPUT_T outputView = {requestBuffer.data(), IBCS_WIRE_MAX_VECTOR,
                                    actualLen};
        ASSERT_EQ(ibcsRecv(server, &outputView, IBCS_WIRE_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView.len;
        expectPayload(requestBuffer, actualLen, requests[index]);

        const IBCS_TEST_BYTES_T &reply = replies[index];
        const void *replyData = reply.empty() ? nullptr : reply.data();
        const IBCS_INPUT_T inputView = {
            replyData, static_cast<std::uint32_t>(reply.size())};
        ASSERT_EQ(ibcsSend(server, &inputView, IBCS_WIRE_TIMEOUT_MS), IBCS_OK);
    }
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);

    for (const IBCS_TEST_BYTES_T &reply : replies)
    {
        expectObservation(peer, reply);
    }
    expectPeerExit(peer);
}

/* IBCS stream sender frames are captured byte-accurately by peer PULL. */
TEST(Wire, StreamTxWithPeerPull)
{
    const std::vector<IBCS_TEST_BYTES_T> inputs = makeVectors();
    IBCS_CHANNEL_T *tx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_TEST_PEER_PATH, "pull", uri, "capture"));

    for (const IBCS_TEST_BYTES_T &input : inputs)
    {
        const void *data = input.empty() ? nullptr : input.data();
        const IBCS_INPUT_T inputView = {
            data, static_cast<std::uint32_t>(input.size())};
        ASSERT_EQ(ibcsSend(tx, &inputView, IBCS_WIRE_TIMEOUT_MS), IBCS_OK);
    }
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    for (const IBCS_TEST_BYTES_T &input : inputs)
    {
        expectObservation(peer, input);
    }
    peer.closeInput();
    expectPeerExit(peer);
}

/* Independent cppzmq PUSH injects frames into an IBCS stream receiver. */
TEST(Wire, StreamRxWithPeerPush)
{
    const std::vector<IBCS_TEST_BYTES_T> inputs = makeVectors();
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_TEST_PEER_PATH, "push", uri, "inject"));
    sendPeerVectors(peer, inputs);
    peer.closeInput();

    IBCS_CHANNEL_T *rx = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);

    for (const IBCS_TEST_BYTES_T &input : inputs)
    {
        std::array<std::uint8_t, IBCS_WIRE_MAX_VECTOR> buffer{};
        buffer.fill(IBCS_WIRE_SENTINEL);
        std::uint32_t actualLen = 999U;
        IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_WIRE_MAX_VECTOR,
                                    actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_WIRE_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView.len;
        expectPayload(buffer, actualLen, input);
    }
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    expectPeerExit(peer);
}
