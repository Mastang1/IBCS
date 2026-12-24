/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        frame.cpp
 * Author:      IBCS Team
 * Description: Integration tests for capacity boundaries and multipart.
 * History:     2026-12-23  T013  capacity and multipart boundary tests.
 **********************************************************************/
/*
 * Tests pair public IBCS roles with the independent cppzmq peer
 * executable. Generic boundary cases use the compiled message limit M so
 * the default tree checks its current M and the minimum-limit tree checks
 * 0, 38 and 39 byte boundaries. Hardcoded minimum-limit cases exist only
 * when IBCS_MAX_MESSAGE_BYTES is 38. Tests consume only the public C
 * header and shared library on the IBCS side; the peer does not link IBCS.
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
#include <thread>
#include <vector>

#include "ibcs.h"
#include "support/peer_process.hpp"

#ifndef IBCS_PEER_PATH
#error "IBCS_PEER_PATH must point to the ibcs_peer executable"
#endif

namespace
{
/* Effective single-frame message limit M compiled into the shared library. */
constexpr std::uint32_t IBCS_FRAME_LIMIT =
    static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES);
/* First boundary above the configured limit for inbound and local checks. */
constexpr std::uint32_t IBCS_FRAME_LIMIT_PLUS_ONE = IBCS_FRAME_LIMIT + 1U;
/* Finite wait budget for legal loopback transfers in milliseconds. */
constexpr std::uint32_t IBCS_FRAME_TIMEOUT_MS = 5000U;
/* Bounded wait for an incomplete multipart message to stay undelivered. */
constexpr std::uint32_t IBCS_FRAME_SHORT_WAIT_MS = 150U;
/* Bounded wait for an oversized inbound frame rejection to settle. */
constexpr std::uint32_t IBCS_FRAME_OVERSIZE_WAIT_MS = 500U;
/* Bounded attempts when a fresh loopback port races with another binder. */
constexpr std::uint32_t IBCS_FRAME_PORT_ATTEMPTS = 16U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_FRAME_SENTINEL = 0xA5U;
/* Pattern generator multiplier and offset for length test vectors. */
constexpr std::uint32_t IBCS_FRAME_PATTERN_MULTIPLIER = 37U;
constexpr std::uint32_t IBCS_FRAME_PATTERN_OFFSET = 11U;
constexpr std::uint32_t IBCS_FRAME_BYTE_MASK = 0xFFU;
/* Capacity and storage size used by the multipart priority case. */
constexpr std::uint32_t IBCS_FRAME_SMALL_CAP = 3U;
constexpr std::uint32_t IBCS_FRAME_SMALL_BUFFER_BYTES = 8U;
/* First frame length that exceeds the small capacity in the case. */
constexpr std::uint32_t IBCS_FRAME_FIRST_BYTES = 4U;
/* Path of the independently built cppzmq peer executable. */
constexpr char IBCS_FRAME_PEER_PATH[] = IBCS_PEER_PATH;

/* Byte vector used as a test payload or observation. */
using IBCS_FRAME_BYTES_T = std::vector<std::uint8_t>;

/* One observation read by a helper thread while the main thread calls. */
struct IBCS_FRAME_READER_T
{
    ibcstest::IBCS_PEER_OBSERVATION_T observation; /* Read record. */
    bool ok = false;                               /* True on read success. */
};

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
    for (std::uint32_t attempt = 0U; attempt < IBCS_FRAME_PORT_ATTEMPTS;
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
IBCS_FRAME_BYTES_T makePattern(std::uint32_t length)
{
    IBCS_FRAME_BYTES_T payload(length, 0U);
    for (std::uint32_t index = 0U; index < length; ++index)
    {
        const std::uint64_t mixed = (static_cast<std::uint64_t>(index) *
                                     IBCS_FRAME_PATTERN_MULTIPLIER) +
                                    IBCS_FRAME_PATTERN_OFFSET;
        payload[index] = static_cast<std::uint8_t>(
            mixed & static_cast<std::uint64_t>(IBCS_FRAME_BYTE_MASK));
    }
    return payload;
}

/*
 * Function Name:    allBytesEqual
 * Input:            buffer - storage to inspect;
 *                   value - expected byte value.
 * Output:           none
 * Returns:          True when every byte in the buffer equals value.
 * Description:      Check that a rejected receive left all sentinel
 *                   bytes unchanged without copying the storage.
 */
bool allBytesEqual(const std::vector<std::uint8_t> &buffer, std::uint8_t value)
{
    for (const std::uint8_t byte : buffer)
    {
        if (byte != value)
        {
            return false;
        }
    }
    return true;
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
void expectPayload(const std::vector<std::uint8_t> &buffer,
                   std::uint32_t length, const IBCS_FRAME_BYTES_T &expected)
{
    EXPECT_EQ(length, static_cast<std::uint32_t>(expected.size()));
    ASSERT_LE(expected.size(), buffer.size());
    EXPECT_TRUE(std::equal(expected.begin(), expected.end(), buffer.begin()));
    if (expected.size() < buffer.size())
    {
        EXPECT_EQ(buffer[expected.size()], IBCS_FRAME_SENTINEL);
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
                       const IBCS_FRAME_BYTES_T &input)
{
    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_FRAME_TIMEOUT_MS));
    const IBCS_FRAME_BYTES_T &observed = observation.payload;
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
    ASSERT_TRUE(peer.waitExit(exitCode, IBCS_FRAME_TIMEOUT_MS));
    EXPECT_EQ(exitCode, 0);
}

}  // namespace

/* Complete multipart is a protocol error before capacity and invalidates. */
TEST(Frame, MoreFirst)
{
    const IBCS_FRAME_BYTES_T first{0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_FRAME_BYTES_T tail{0xCDU, 0xDCU};
    const IBCS_FRAME_BYTES_T request{0x5AU};
    EXPECT_EQ(first.size(), static_cast<std::size_t>(IBCS_FRAME_FIRST_BYTES));

    std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_FRAME_SENTINEL);
    const std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> before =
        buffer;

    /* Stream receiver sees the 4-byte first frame with MORE set. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "multipart"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(first));
        ASSERT_TRUE(peer.sendVector(tail));
        peer.closeInput();

        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                    actualLen};
        const IBCS_STATUS_E rc =
            ibcsRecv(rx, &outputView, IBCS_FRAME_TIMEOUT_MS);
        actualLen = outputView.len;
        EXPECT_EQ(rc, IBCS_PROTOCOL);
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        actualLen = 99U;
        IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                     actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_STATE);
        actualLen = outputView2.len;
        EXPECT_EQ(actualLen, 0U);
        const IBCS_INPUT_T inputView = {buffer.data(), 1U};
        EXPECT_EQ(ibcsSend(rx, &inputView, 0U), IBCS_STATE);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        EXPECT_EQ(rx, nullptr);
        expectPeerExit(peer);
    }

    /* RPC server sees the 4-byte first request frame with MORE set. */
    {
        IBCS_CHANNEL_T *server = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
        ASSERT_NE(server, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "req", uri, "multipart"));
        ASSERT_TRUE(peer.sendVector(first));
        ASSERT_TRUE(peer.sendVector(tail));
        peer.closeInput();

        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView3 = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                     actualLen};
        const IBCS_STATUS_E rc =
            ibcsRecv(server, &outputView3, IBCS_FRAME_TIMEOUT_MS);
        actualLen = outputView3.len;
        EXPECT_EQ(rc, IBCS_PROTOCOL);
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        actualLen = 99U;
        IBCS_OUTPUT_T outputView4 = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                     actualLen};
        EXPECT_EQ(ibcsRecv(server, &outputView4, 0U), IBCS_STATE);
        actualLen = outputView4.len;
        EXPECT_EQ(actualLen, 0U);
        const IBCS_INPUT_T inputView2 = {buffer.data(), 1U};
        EXPECT_EQ(ibcsSend(server, &inputView2, 0U), IBCS_STATE);
        EXPECT_EQ(ibcsClose(&server), IBCS_OK);
        EXPECT_EQ(server, nullptr);
        peer.stop();
    }

    /* RPC client sees the 4-byte first reply frame with MORE set. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "rep", uri, "multipart"));
        ASSERT_TRUE(peer.sendVector(first));
        ASSERT_TRUE(peer.sendVector(tail));
        peer.closeInput();
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options2 = {IBCS_RPC_CLIENT, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options2), IBCS_OK);
        ASSERT_NE(client, nullptr);

        std::uint32_t replyLen = 99U;
        const IBCS_INPUT_T requestView = {request.data(), 1U};
        IBCS_OUTPUT_T replyView = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                   replyLen};
        const IBCS_STATUS_E rc =
            ibcsCall(client, &requestView, &replyView, IBCS_FRAME_TIMEOUT_MS);
        replyLen = replyView.len;
        EXPECT_EQ(rc, IBCS_PROTOCOL);
        EXPECT_EQ(replyLen, 0U);
        EXPECT_EQ(buffer, before);
        replyLen = 99U;
        const IBCS_INPUT_T requestView2 = {request.data(), 1U};
        IBCS_OUTPUT_T replyView2 = {buffer.data(), IBCS_FRAME_SMALL_CAP,
                                    replyLen};
        EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, 0U), IBCS_STATE);
        replyLen = replyView2.len;
        EXPECT_EQ(replyLen, 0U);
        const IBCS_INPUT_T inputView3 = {request.data(), 1U};
        EXPECT_EQ(ibcsSend(client, &inputView3, 0U), IBCS_STATE);
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
        expectPeerExit(peer);
    }
}

/* Incomplete multipart waits within the budget, then fails when complete. */
TEST(Frame, PartialFirstWait)
{
    const IBCS_FRAME_BYTES_T first{0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_FRAME_BYTES_T tail{0xCDU, 0xDCU};
    std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_FRAME_SENTINEL);
    const std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> before =
        buffer;

    /* Stream receiver: only the MORE frame arrives before the budget. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "multipart"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(first));

        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_FRAME_SHORT_WAIT_MS),
                  IBCS_TIMEOUT);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        ASSERT_TRUE(peer.sendVector(tail));
        peer.closeInput();
        actualLen = 99U;
        IBCS_OUTPUT_T outputView2 = {buffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView2, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_PROTOCOL);
        actualLen = outputView2.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        EXPECT_EQ(rx, nullptr);
        expectPeerExit(peer);
    }

    /* RPC server: only the MORE request frame arrives before the budget. */
    {
        IBCS_CHANNEL_T *server = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
        ASSERT_NE(server, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "req", uri, "multipart"));
        ASSERT_TRUE(peer.sendVector(first));

        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView3 = {buffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        EXPECT_EQ(ibcsRecv(server, &outputView3, IBCS_FRAME_SHORT_WAIT_MS),
                  IBCS_TIMEOUT);
        actualLen = outputView3.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        ASSERT_TRUE(peer.sendVector(tail));
        peer.closeInput();
        actualLen = 99U;
        IBCS_OUTPUT_T outputView4 = {buffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        EXPECT_EQ(ibcsRecv(server, &outputView4, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_PROTOCOL);
        actualLen = outputView4.len;
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        const IBCS_INPUT_T inputView = {buffer.data(), 1U};
        EXPECT_EQ(ibcsSend(server, &inputView, 0U), IBCS_STATE);
        EXPECT_EQ(ibcsClose(&server), IBCS_OK);
        EXPECT_EQ(server, nullptr);
        peer.stop();
    }
}

/* Stream mode checks inbound and local 0, M and M+1 boundaries. */
TEST(Frame, StreamSizes)
{
    const IBCS_FRAME_BYTES_T empty{};
    const IBCS_FRAME_BYTES_T payloadM = makePattern(IBCS_FRAME_LIMIT);
    const IBCS_FRAME_BYTES_T payloadOversize =
        makePattern(IBCS_FRAME_LIMIT_PLUS_ONE);
    const IBCS_FRAME_BYTES_T payloadOne{0x7EU};

    /* Inbound zero and M-size frames are delivered whole. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "oversize"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(empty));
        ASSERT_TRUE(peer.sendVector(payloadM));
        peer.closeInput();

        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {nullptr, 0U, actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, 0U);
        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
            IBCS_FRAME_SENTINEL);
        actualLen = 99U;
        IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_FRAME_LIMIT,
                                     actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView2.len;
        expectPayload(buffer, actualLen, payloadM);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        EXPECT_EQ(rx, nullptr);
        expectPeerExit(peer);
    }

    /* Local send accepts 0 and M, rejects M+1 and keeps sending afterward. */
    {
        IBCS_CHANNEL_T *tx = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
        ASSERT_NE(tx, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "pull", uri, "capture"));
        const IBCS_INPUT_T inputView = {nullptr, 0U};
        ASSERT_EQ(ibcsSend(tx, &inputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        const IBCS_INPUT_T inputView2 = {payloadM.data(), IBCS_FRAME_LIMIT};
        ASSERT_EQ(ibcsSend(tx, &inputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        const IBCS_INPUT_T inputView3 = {payloadOversize.data(),
                                         IBCS_FRAME_LIMIT_PLUS_ONE};
        ASSERT_EQ(ibcsSend(tx, &inputView3, IBCS_FRAME_TIMEOUT_MS), IBCS_LIMIT);
        const IBCS_INPUT_T inputView4 = {payloadOne.data(), 1U};
        ASSERT_EQ(ibcsSend(tx, &inputView4, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
        EXPECT_EQ(tx, nullptr);
        expectObservation(peer, empty);
        expectObservation(peer, payloadM);
        expectObservation(peer, payloadOne);
        peer.closeInput();
        expectPeerExit(peer);
    }

    /* Inbound M+1 is rejected by the decoder and never delivered. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "oversize"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options2 = {IBCS_STREAM_RX, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options2), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(payloadOversize));
        peer.closeInput();

        std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> buffer;
        buffer.fill(IBCS_FRAME_SENTINEL);
        const std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> before =
            buffer;
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView3 = {buffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        const IBCS_STATUS_E rc =
            ibcsRecv(rx, &outputView3, IBCS_FRAME_OVERSIZE_WAIT_MS);
        actualLen = outputView3.len;
        EXPECT_TRUE((rc == IBCS_IO) || (rc == IBCS_TIMEOUT));
        EXPECT_EQ(actualLen, 0U);
        EXPECT_EQ(buffer, before);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        EXPECT_EQ(rx, nullptr);
        expectPeerExit(peer);
    }
}

/* RPC client checks 0, M and M+1 request and reply boundaries. */
TEST(Frame, RpcClientSizes)
{
    const IBCS_FRAME_BYTES_T empty{};
    const IBCS_FRAME_BYTES_T payloadM = makePattern(IBCS_FRAME_LIMIT);
    const IBCS_FRAME_BYTES_T payloadOversize =
        makePattern(IBCS_FRAME_LIMIT_PLUS_ONE);
    const IBCS_FRAME_BYTES_T requestOne{0x5AU};
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "rep", uri, "oversize"));
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);

    /* Zero-byte request and reply plus one-byte observation record. */
    ASSERT_TRUE(peer.sendVector(empty));
    std::uint32_t replyLen = 99U;
    const IBCS_INPUT_T requestView = {nullptr, 0U};
    IBCS_OUTPUT_T replyView = {nullptr, 0U, replyLen};
    ASSERT_EQ(ibcsCall(client, &requestView, &replyView, IBCS_FRAME_TIMEOUT_MS),
              IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 0U);
    expectObservation(peer, empty);

    /* M-size request and reply are delivered whole. */
    ASSERT_TRUE(peer.sendVector(payloadM));
    std::vector<std::uint8_t> buffer(
        static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
        IBCS_FRAME_SENTINEL);
    IBCS_FRAME_READER_T reader{};
    std::thread readerThread([&peer, &reader]() {
        reader.ok =
            peer.readObservation(reader.observation, IBCS_FRAME_TIMEOUT_MS);
    });
    replyLen = 99U;
    const IBCS_INPUT_T requestView2 = {payloadM.data(), IBCS_FRAME_LIMIT};
    IBCS_OUTPUT_T replyView2 = {buffer.data(), IBCS_FRAME_LIMIT, replyLen};
    const IBCS_STATUS_E sizeStatus =
        ibcsCall(client, &requestView2, &replyView2, IBCS_FRAME_TIMEOUT_MS);
    replyLen = replyView2.len;
    readerThread.join();
    ASSERT_TRUE(reader.ok);
    EXPECT_EQ(reader.observation.payload, payloadM);
    EXPECT_FALSE(reader.observation.more);
    ASSERT_EQ(sizeStatus, IBCS_OK);
    expectPayload(buffer, replyLen, payloadM);

    /* Local M+1 request is rejected as LIMIT and never submitted. */
    ASSERT_TRUE(peer.sendVector(payloadOversize));
    std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> smallBuffer;
    smallBuffer.fill(IBCS_FRAME_SENTINEL);
    const std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> before =
        smallBuffer;
    replyLen = 99U;
    const IBCS_INPUT_T requestView3 = {payloadOversize.data(),
                                       IBCS_FRAME_LIMIT_PLUS_ONE};
    IBCS_OUTPUT_T replyView3 = {smallBuffer.data(),
                                IBCS_FRAME_SMALL_BUFFER_BYTES, replyLen};
    EXPECT_EQ(
        ibcsCall(client, &requestView3, &replyView3, IBCS_FRAME_TIMEOUT_MS),
        IBCS_LIMIT);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(smallBuffer, before);

    /* M+1 reply is rejected by the decoder and never delivered. */
    replyLen = 99U;
    const IBCS_INPUT_T requestView4 = {requestOne.data(), 1U};
    IBCS_OUTPUT_T replyView4 = {smallBuffer.data(),
                                IBCS_FRAME_SMALL_BUFFER_BYTES, replyLen};
    const IBCS_STATUS_E rc = ibcsCall(client, &requestView4, &replyView4,
                                      IBCS_FRAME_OVERSIZE_WAIT_MS);
    replyLen = replyView4.len;
    EXPECT_TRUE((rc == IBCS_IO) || (rc == IBCS_TIMEOUT));
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(smallBuffer, before);
    expectObservation(peer, requestOne);
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.closeInput();
    expectPeerExit(peer);
}

/* RPC server checks 0, M and M+1 request and reply boundaries. */
TEST(Frame, RpcServerSizes)
{
    const IBCS_FRAME_BYTES_T empty{};
    const IBCS_FRAME_BYTES_T payloadM = makePattern(IBCS_FRAME_LIMIT);
    const IBCS_FRAME_BYTES_T payloadOversize =
        makePattern(IBCS_FRAME_LIMIT_PLUS_ONE);
    const IBCS_FRAME_BYTES_T requestOne{0x5AU};
    const IBCS_FRAME_BYTES_T replyOne{0x01U};
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_NE(server, nullptr);
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "req", uri, "oversize"));

    /* Zero-byte request and reply are delivered whole. */
    ASSERT_TRUE(peer.sendVector(empty));
    std::uint32_t actualLen = 99U;
    IBCS_OUTPUT_T outputView = {nullptr, 0U, actualLen};
    ASSERT_EQ(ibcsRecv(server, &outputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    const IBCS_INPUT_T inputView = {nullptr, 0U};
    ASSERT_EQ(ibcsSend(server, &inputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    expectObservation(peer, empty);

    /* M-size request and reply are delivered whole. */
    ASSERT_TRUE(peer.sendVector(payloadM));
    std::vector<std::uint8_t> buffer(
        static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
        IBCS_FRAME_SENTINEL);
    actualLen = 99U;
    IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_FRAME_LIMIT, actualLen};
    ASSERT_EQ(ibcsRecv(server, &outputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView2.len;
    expectPayload(buffer, actualLen, payloadM);
    const IBCS_INPUT_T inputView2 = {payloadM.data(), IBCS_FRAME_LIMIT};
    ASSERT_EQ(ibcsSend(server, &inputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    expectObservation(peer, payloadM);

    /* Local M+1 reply is LIMIT, keeps the reply phase and a legal reply works.
     */
    ASSERT_TRUE(peer.sendVector(requestOne));
    std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> smallBuffer;
    smallBuffer.fill(IBCS_FRAME_SENTINEL);
    actualLen = 99U;
    IBCS_OUTPUT_T outputView3 = {smallBuffer.data(),
                                 IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
    ASSERT_EQ(ibcsRecv(server, &outputView3, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView3.len;
    EXPECT_EQ(actualLen, 1U);
    EXPECT_EQ(smallBuffer[0], requestOne[0]);
    EXPECT_EQ(smallBuffer[1], IBCS_FRAME_SENTINEL);
    const IBCS_INPUT_T inputView3 = {payloadOversize.data(),
                                     IBCS_FRAME_LIMIT_PLUS_ONE};
    EXPECT_EQ(ibcsSend(server, &inputView3, IBCS_FRAME_TIMEOUT_MS), IBCS_LIMIT);
    const IBCS_INPUT_T inputView4 = {replyOne.data(), 1U};
    ASSERT_EQ(ibcsSend(server, &inputView4, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
    expectObservation(peer, replyOne);

    /* Inbound M+1 request is rejected by the decoder and never delivered. */
    ASSERT_TRUE(peer.sendVector(payloadOversize));
    smallBuffer.fill(IBCS_FRAME_SENTINEL);
    const std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> before =
        smallBuffer;
    actualLen = 99U;
    IBCS_OUTPUT_T outputView4 = {smallBuffer.data(),
                                 IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
    const IBCS_STATUS_E rc =
        ibcsRecv(server, &outputView4, IBCS_FRAME_OVERSIZE_WAIT_MS);
    actualLen = outputView4.len;
    EXPECT_TRUE((rc == IBCS_IO) || (rc == IBCS_TIMEOUT));
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(smallBuffer, before);
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);
    peer.closeInput();
    peer.stop();
}

/* M-size frame into capacity M-1 reports TOO_SMALL and is fully consumed. */
TEST(Frame, TooSmallConsumes)
{
    const IBCS_FRAME_BYTES_T payloadM = makePattern(IBCS_FRAME_LIMIT);
    const IBCS_FRAME_BYTES_T payloadOne{0x7EU};
    const IBCS_FRAME_BYTES_T requestOne{0x5AU};
    const IBCS_FRAME_BYTES_T replyOne{0x01U};
    const std::uint32_t smallCap = IBCS_FRAME_LIMIT - 1U;

    /* Stream receiver consumes the oversized frame and receives the next. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "oversize"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(payloadM));
        ASSERT_TRUE(peer.sendVector(payloadOne));
        peer.closeInput();

        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT), IBCS_FRAME_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(), smallCap, actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_TOO_SMALL);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, IBCS_FRAME_LIMIT);
        EXPECT_TRUE(allBytesEqual(buffer, IBCS_FRAME_SENTINEL));
        std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> nextBuffer;
        nextBuffer.fill(IBCS_FRAME_SENTINEL);
        actualLen = 99U;
        IBCS_OUTPUT_T outputView2 = {nextBuffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView2.len;
        EXPECT_EQ(actualLen, 1U);
        EXPECT_EQ(nextBuffer[0], payloadOne[0]);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        EXPECT_EQ(rx, nullptr);
        expectPeerExit(peer);
    }

    /* RPC client consumes a short reply buffer and next call succeeds. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "rep", uri, "oversize"));
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options2 = {IBCS_RPC_CLIENT, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options2), IBCS_OK);
        ASSERT_NE(client, nullptr);

        ASSERT_TRUE(peer.sendVector(payloadM));
        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT), IBCS_FRAME_SENTINEL);
        std::uint32_t replyLen = 99U;
        const IBCS_INPUT_T requestView = {requestOne.data(), 1U};
        IBCS_OUTPUT_T replyView = {buffer.data(), smallCap, replyLen};
        EXPECT_EQ(
            ibcsCall(client, &requestView, &replyView, IBCS_FRAME_TIMEOUT_MS),
            IBCS_TOO_SMALL);
        replyLen = replyView.len;
        EXPECT_EQ(replyLen, IBCS_FRAME_LIMIT);
        EXPECT_TRUE(allBytesEqual(buffer, IBCS_FRAME_SENTINEL));
        expectObservation(peer, requestOne);

        ASSERT_TRUE(peer.sendVector(payloadOne));
        std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> nextBuffer;
        nextBuffer.fill(IBCS_FRAME_SENTINEL);
        replyLen = 99U;
        const IBCS_INPUT_T requestView2 = {requestOne.data(), 1U};
        IBCS_OUTPUT_T replyView2 = {nextBuffer.data(),
                                    IBCS_FRAME_SMALL_BUFFER_BYTES, replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView2, &replyView2, IBCS_FRAME_TIMEOUT_MS),
            IBCS_OK);
        replyLen = replyView2.len;
        EXPECT_EQ(replyLen, 1U);
        EXPECT_EQ(nextBuffer[0], payloadOne[0]);
        expectObservation(peer, requestOne);
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
        peer.closeInput();
        expectPeerExit(peer);
    }

    /* RPC server enters reply phase after TOO_SMALL and consumes the whole. */
    {
        IBCS_CHANNEL_T *server = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
        ASSERT_NE(server, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "req", uri, "oversize"));
        ASSERT_TRUE(peer.sendVector(payloadM));

        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT), IBCS_FRAME_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView3 = {buffer.data(), smallCap, actualLen};
        EXPECT_EQ(ibcsRecv(server, &outputView3, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_TOO_SMALL);
        actualLen = outputView3.len;
        EXPECT_EQ(actualLen, IBCS_FRAME_LIMIT);
        EXPECT_TRUE(allBytesEqual(buffer, IBCS_FRAME_SENTINEL));
        const IBCS_INPUT_T inputView = {replyOne.data(), 1U};
        ASSERT_EQ(ibcsSend(server, &inputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        expectObservation(peer, replyOne);

        ASSERT_TRUE(peer.sendVector(requestOne));
        std::array<std::uint8_t, IBCS_FRAME_SMALL_BUFFER_BYTES> nextBuffer;
        nextBuffer.fill(IBCS_FRAME_SENTINEL);
        actualLen = 99U;
        IBCS_OUTPUT_T outputView4 = {nextBuffer.data(),
                                     IBCS_FRAME_SMALL_BUFFER_BYTES, actualLen};
        ASSERT_EQ(ibcsRecv(server, &outputView4, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_OK);
        actualLen = outputView4.len;
        EXPECT_EQ(actualLen, 1U);
        EXPECT_EQ(nextBuffer[0], requestOne[0]);
        const IBCS_INPUT_T inputView2 = {replyOne.data(), 1U};
        ASSERT_EQ(ibcsSend(server, &inputView2, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_OK);
        expectObservation(peer, replyOne);
        EXPECT_EQ(ibcsClose(&server), IBCS_OK);
        EXPECT_EQ(server, nullptr);
        peer.closeInput();
        expectPeerExit(peer);
    }
}

#if (IBCS_MAX_MESSAGE_BYTES == 38)
/* Minimum M=38 handshake and 38-byte transfers on every IBCS role. */
TEST(Frame, MinimumHandshake)
{
    static_assert(IBCS_FRAME_LIMIT == 38U, "minimum limit build expected");
    EXPECT_EQ(IBCS_FRAME_LIMIT_PLUS_ONE, 39U);
    const IBCS_FRAME_BYTES_T payload = makePattern(IBCS_FRAME_LIMIT);

    /* RPC client against independent REP echo. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "rep", uri, "echo"));
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
        ASSERT_NE(client, nullptr);
        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
            IBCS_FRAME_SENTINEL);
        std::uint32_t replyLen = 99U;
        const IBCS_INPUT_T requestView = {payload.data(), IBCS_FRAME_LIMIT};
        IBCS_OUTPUT_T replyView = {buffer.data(), IBCS_FRAME_LIMIT, replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView, &replyView, IBCS_FRAME_TIMEOUT_MS),
            IBCS_OK);
        replyLen = replyView.len;
        expectPayload(buffer, replyLen, payload);
        expectObservation(peer, payload);
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        peer.closeInput();
        expectPeerExit(peer);
    }

    /* RPC server against independent REQ client. */
    {
        IBCS_CHANNEL_T *server = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
        ASSERT_NE(server, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "req", uri, "oversize"));
        ASSERT_TRUE(peer.sendVector(payload));
        peer.closeInput();
        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
            IBCS_FRAME_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_FRAME_LIMIT, actualLen};
        ASSERT_EQ(ibcsRecv(server, &outputView, IBCS_FRAME_TIMEOUT_MS),
                  IBCS_OK);
        actualLen = outputView.len;
        expectPayload(buffer, actualLen, payload);
        const IBCS_INPUT_T inputView = {payload.data(), IBCS_FRAME_LIMIT};
        ASSERT_EQ(ibcsSend(server, &inputView, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        expectObservation(peer, payload);
        EXPECT_EQ(ibcsClose(&server), IBCS_OK);
        expectPeerExit(peer);
    }

    /* Stream sender against independent PULL capture. */
    {
        IBCS_CHANNEL_T *tx = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
        ASSERT_NE(tx, nullptr);
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "pull", uri, "capture"));
        const IBCS_INPUT_T inputView2 = {payload.data(), IBCS_FRAME_LIMIT};
        ASSERT_EQ(ibcsSend(tx, &inputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
        expectObservation(peer, payload);
        peer.closeInput();
        expectPeerExit(peer);
    }

    /* Stream receiver against independent PUSH. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_FRAME_PEER_PATH, "push", uri, "oversize"));
        IBCS_CHANNEL_T *rx = nullptr;
        const IBCS_CONFIG_T options2 = {IBCS_STREAM_RX, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&rx, &options2), IBCS_OK);
        ASSERT_NE(rx, nullptr);
        ASSERT_TRUE(peer.sendVector(payload));
        peer.closeInput();
        std::vector<std::uint8_t> buffer(
            static_cast<std::size_t>(IBCS_FRAME_LIMIT_PLUS_ONE),
            IBCS_FRAME_SENTINEL);
        std::uint32_t actualLen = 99U;
        IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_FRAME_LIMIT,
                                     actualLen};
        ASSERT_EQ(ibcsRecv(rx, &outputView2, IBCS_FRAME_TIMEOUT_MS), IBCS_OK);
        actualLen = outputView2.len;
        expectPayload(buffer, actualLen, payload);
        EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
        expectPeerExit(peer);
    }
}
#endif
