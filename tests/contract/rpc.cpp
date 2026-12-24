/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public RPC request/reply behavior.
 * History:     2026-12-23  T009  initial RPC contract tests.
 *              2026-12-24  T401  callback-driven RPC servers.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * request/reply round trips, automatic replies, reply capacity errors,
 * committed-timeout rebuild and unconnected client timeouts.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <future>
#include <string>

#include "../support/rpc_test.hpp"
#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_RPC_PORT_ATTEMPTS = 16U;
/* Finite budget for local loopback request/reply tests. */
constexpr std::uint32_t IBCS_RPC_TIMEOUT_MS = 2000U;
/* Short positive budget for a committed request awaiting its reply. */
constexpr std::uint32_t IBCS_RPC_REPLY_WAIT_MS = 100U;
/* Short positive budget for an unconnected request client. */
constexpr std::uint32_t IBCS_RPC_UNCONNECTED_MS = 20U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_RPC_SENTINEL = 0xA5U;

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
 * Input:            role - role to open on a new loopback endpoint;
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
    for (std::uint32_t attempt = 0U; attempt < IBCS_RPC_PORT_ATTEMPTS;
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
 * Function Name:    isAllSentinel
 * Input:            buffer - output storage to inspect.
 * Output:           none
 * Returns:          True when every byte still holds the sentinel value.
 * Description:      Check that a failed call left its output unchanged.
 */
template <std::size_t N>
bool isAllSentinel(const std::array<std::uint8_t, N> &buffer)
{
    return std::all_of(buffer.begin(), buffer.end(), [](std::uint8_t value) {
        return IBCS_RPC_SENTINEL == value;
    });
}

}  // namespace

/* The handler can decline a complete request with a business reply. */
TEST(Rpc, ShortRequest)
{
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {{{0x11U, 0x00U, 0x22U, 0x33U}, {0x7FU}},
                        {{0x05U, 0x00U, 0x06U}, {0x42U, 0x00U, 0x43U, 0x44U}}};
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request[] = {0x11U, 0x00U, 0x22U, 0x33U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 777U;
    const IBCS_INPUT_T requestView = {
        request, static_cast<std::uint32_t>(sizeof(request))};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 1U);
    EXPECT_EQ(reply[0], 0x7FU);
    for (std::size_t i = 1U; i < reply.size(); ++i)
    {
        EXPECT_EQ(reply[i], IBCS_RPC_SENTINEL);
    }

    const std::uint8_t request2[] = {0x05U, 0x00U, 0x06U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x43U);
    EXPECT_EQ(reply[3], 0x44U);
    for (std::size_t i = 4U; i < reply.size(); ++i)
    {
        EXPECT_EQ(reply[i], IBCS_RPC_SENTINEL);
    }

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* Basic call entry guards reject bad pointers and clear the length slot. */
TEST(Rpc, EntryGuards)
{
    IBCS_CHANNEL_T *client = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, client, uri), IBCS_OK);
    ASSERT_NE(client, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U};
    std::array<std::uint8_t, 4U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 55U;

    const IBCS_INPUT_T requestView = {request, 2U};
    EXPECT_EQ(ibcsCall(client, &requestView, nullptr, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = 55U;
    const IBCS_INPUT_T requestView2 = {request, 2U};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(nullptr, &requestView2, &replyView, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 0U);
    replyLen = 55U;
    const IBCS_INPUT_T requestView3 = {nullptr, 2U};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView2, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    replyLen = 55U;
    const IBCS_INPUT_T requestView4 = {request, 2U};
    IBCS_OUTPUT_T replyView3 = {nullptr, 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView4, &replyView3, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
}

/* Manual operations never consume a request or inject a reply. */
TEST(Rpc, ServerPhase)
{
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {{{0x01U, 0x00U, 0x02U}, {0x7EU, 0x00U}},
                        {{0x03U}, {0x41U, 0x00U, 0x42U}}};
    const IBCS_INPUT_T empty = {nullptr, 0U};
    EXPECT_EQ(ibcsSend(server.channel, &empty, 0U), IBCS_STATE);
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request[] = {0x01U, 0x00U, 0x02U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 555U;
    const IBCS_INPUT_T requestView = {
        request, static_cast<std::uint32_t>(sizeof(request))};
    IBCS_OUTPUT_T replyView = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 2U);
    EXPECT_EQ(reply[0], 0x7EU);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], IBCS_RPC_SENTINEL);

    /* A rejected direct operation cannot disrupt the next callback. */
    EXPECT_EQ(ibcsSend(server.channel, &empty, 0U), IBCS_STATE);
    IBCS_OUTPUT_T output = {nullptr, 0U, 1U};
    EXPECT_EQ(ibcsRecv(server.channel, &output, 0U), IBCS_STATE);
    EXPECT_EQ(output.len, 0U);

    const std::uint8_t request2[] = {0x03U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 444U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 3U);
    EXPECT_EQ(reply[0], 0x41U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x42U);
    EXPECT_EQ(reply[3], IBCS_RPC_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* A one-byte-short client reply buffer cannot re-fetch the consumed reply. */
TEST(Rpc, ReplyTooSmall)
{
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {{{0x01U, 0x00U}, {0x10U, 0x00U, 0x20U, 0x30U, 0x40U}},
                        {{0x02U, 0x00U, 0x03U}, {0x51U, 0x00U, 0x52U}}};
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request1[] = {0x01U, 0x00U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 777U;
    const IBCS_INPUT_T requestView = {
        request1, static_cast<std::uint32_t>(sizeof(request1))};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_TOO_SMALL);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 5U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* The next new request yields its own reply, not the consumed one. */
    const std::uint8_t request2[] = {0x02U, 0x00U, 0x03U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 3U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 3U);
    EXPECT_EQ(reply[0], 0x51U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x52U);
    EXPECT_EQ(reply[3], IBCS_RPC_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* Unconnected call timeouts keep no request and a later peer gets only new. */
TEST(Rpc, UnconnectedTimeout)
{
    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    const std::uint8_t requestB[] = {0x0CU, 0x00U, 0x0DU, 0x0EU};
    IBCS_STATUS_E clientOpen = IBCS_IO;
    IBCS_STATUS_E firstStatus = IBCS_IO;
    std::uint32_t firstLen = 999U;
    std::array<std::uint8_t, 8U> firstReply = {};
    IBCS_STATUS_E secondStatus = IBCS_IO;
    std::uint32_t secondLen = 999U;
    std::array<std::uint8_t, 8U> secondReply = {};
    IBCS_STATUS_E callStatus = IBCS_IO;
    std::uint32_t replyLen = 999U;
    std::array<std::uint8_t, 8U> callReply = {};
    bool ran = false;

    for (std::uint32_t attempt = 0U; attempt < IBCS_RPC_PORT_ATTEMPTS;
         ++attempt)
    {
        IBCS_CHANNEL_T *client = nullptr;
        std::string uri;
        clientOpen = openFresh(IBCS_RPC_CLIENT, client, uri);
        if (IBCS_OK != clientOpen)
        {
            break;
        }

        firstReply.fill(IBCS_RPC_SENTINEL);
        firstLen = 999U;
        const IBCS_INPUT_T requestView = {
            requestA, static_cast<std::uint32_t>(sizeof(requestA))};
        IBCS_OUTPUT_T replyView = {firstReply.data(), 8U, firstLen};
        firstStatus = ibcsCall(client, &requestView, &replyView, 0U);
        firstLen = replyView.len;
        secondReply.fill(IBCS_RPC_SENTINEL);
        secondLen = 999U;
        const IBCS_INPUT_T requestView2 = {
            requestA, static_cast<std::uint32_t>(sizeof(requestA))};
        IBCS_OUTPUT_T replyView2 = {secondReply.data(), 8U, secondLen};
        secondStatus = ibcsCall(client, &requestView2, &replyView2,
                                IBCS_RPC_UNCONNECTED_MS);
        secondLen = replyView2.len;

        ibcstest::IBCS_TEST_SERVER_T server{};
        server.exchanges = {
            {{0x0CU, 0x00U, 0x0DU, 0x0EU}, {0x61U, 0x00U, 0x62U, 0x63U}}};
        const IBCS_CONFIG_T config = {IBCS_RPC_SERVER, uri.c_str(),
                                      IBCS_QUEUE_POLICY_DEFAULT, 0U};
        const IBCS_STATUS_E serverOpen = ibcsOpen(&server.channel, &config);
        if (IBCS_OK != serverOpen)
        {
            static_cast<void>(ibcsClose(&client));
            if (IBCS_IO == serverOpen)
            {
                continue;
            }
            clientOpen = serverOpen;
            break;
        }

        EXPECT_EQ(server.start(), IBCS_OK);
        callReply.fill(IBCS_RPC_SENTINEL);
        replyLen = 999U;
        const IBCS_INPUT_T requestView3 = {
            requestB, static_cast<std::uint32_t>(sizeof(requestB))};
        IBCS_OUTPUT_T replyView3 = {callReply.data(), 8U, replyLen};
        callStatus =
            ibcsCall(client, &requestView3, &replyView3, IBCS_RPC_TIMEOUT_MS);
        replyLen = replyView3.len;
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
        server.expectClose();
        ran = true;
        break;
    }

    ASSERT_TRUE(ran);
    EXPECT_EQ(clientOpen, IBCS_OK);
    EXPECT_EQ(firstStatus, IBCS_TIMEOUT);
    EXPECT_EQ(firstLen, 0U);
    EXPECT_TRUE(isAllSentinel(firstReply));
    EXPECT_EQ(secondStatus, IBCS_TIMEOUT);
    EXPECT_EQ(secondLen, 0U);
    EXPECT_TRUE(isAllSentinel(secondReply));
    EXPECT_EQ(callStatus, IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(callReply[0], 0x61U);
    EXPECT_EQ(callReply[1], 0x00U);
    EXPECT_EQ(callReply[2], 0x62U);
    EXPECT_EQ(callReply[3], 0x63U);
    EXPECT_EQ(callReply[4], IBCS_RPC_SENTINEL);
}

/* A committed timeout discards the old REQ and next call rebuilds it. */
TEST(Rpc, TimeoutRebuild)
{
    std::promise<void> release;
    auto gate = release.get_future();
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {
        {{0x50U, 0x49U, 0x4EU, 0x47U}, {0x50U, 0x4FU, 0x4EU, 0x47U}},
        {{0x0AU, 0x00U, 0x0BU}, {0x4CU, 0x41U, 0x54U, 0x45U}, &gate},
        {{0x0BU, 0x00U, 0x0CU, 0x0DU}, {0x42U, 0x00U, 0x4FU, 0x4BU}}};
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t ping[] = {0x50U, 0x49U, 0x4EU, 0x47U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 123U;
    const IBCS_INPUT_T requestView = {ping,
                                      static_cast<std::uint32_t>(sizeof(ping))};
    IBCS_OUTPUT_T replyView = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x50U);
    EXPECT_EQ(reply[1], 0x4FU);
    EXPECT_EQ(reply[2], 0x4EU);
    EXPECT_EQ(reply[3], 0x47U);
    EXPECT_EQ(reply[4], IBCS_RPC_SENTINEL);

    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 777U;
    const IBCS_INPUT_T requestView2 = {
        requestA, static_cast<std::uint32_t>(sizeof(requestA))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(
        ibcsCall(client, &requestView2, &replyView2, IBCS_RPC_REPLY_WAIT_MS),
        IBCS_TIMEOUT);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Release the held late reply before the next call rebuilds. */
    release.set_value();

    const std::uint8_t requestB[] = {0x0BU, 0x00U, 0x0CU, 0x0DU};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView3 = {
        requestB, static_cast<std::uint32_t>(sizeof(requestB))};
    IBCS_OUTPUT_T replyView3 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView3, ms), IBCS_OK);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x4FU);
    EXPECT_EQ(reply[3], 0x4BU);
    EXPECT_EQ(reply[4], IBCS_RPC_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}
