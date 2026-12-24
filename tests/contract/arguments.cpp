/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        arguments.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public argument and postcondition matrix.
 * History:     2026-12-23  T010  initial argument and postcondition matrix.
 *              2026-12-24  T401  callback-driven RPC servers.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * M1 pointer, length-slot and handle guards, M2 role and phase guards across
 * all four roles, local M+1 rejection with valid buffers, zero/equal/short
 * receive capacity handling, length-slot clearing and phase preservation
 * after rejected operations.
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
#include <future>
#include <string>
#include <vector>

#include "../support/rpc_test.hpp"
#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_ARG_PORT_ATTEMPTS = 16U;
/* Finite loopback budget for legal request and reply transfers. */
constexpr std::uint32_t IBCS_ARG_TIMEOUT_MS = 2000U;
/* Short budget for a committed request awaiting a withheld reply. */
constexpr std::uint32_t IBCS_ARG_REPLY_WAIT_MS = 100U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_ARG_SENTINEL = 0xA5U;
/* Pre-set length value that every error path must clear to zero. */
constexpr std::uint32_t IBCS_ARG_PRESET_LEN = 99U;
/* Output storage large enough for every small matrix payload. */
constexpr std::uint32_t IBCS_ARG_BUFFER_BYTES = 8U;
/* Length of the five-byte capacity matrix payloads. */
constexpr std::uint32_t IBCS_ARG_PAYLOAD_BYTES = 5U;
/* Five-byte request payload used by the RPC capacity matrix cases. */
constexpr std::uint8_t IBCS_ARG_REQUEST_PATTERN[IBCS_ARG_PAYLOAD_BYTES] = {
    0x41U, 0x00U, 0xFFU, 0x42U, 0x10U};
/* Five-byte reply payload used by the RPC capacity matrix cases. */
constexpr std::uint8_t IBCS_ARG_REPLY_PATTERN[IBCS_ARG_PAYLOAD_BYTES] = {
    0x51U, 0x00U, 0x52U, 0x53U, 0x20U};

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
    for (std::uint32_t attempt = 0U; attempt < IBCS_ARG_PORT_ATTEMPTS;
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
 * Function Name:    openPair
 * Input:            none
 * Output:           tx - opened STREAM_TX handle on success;
 *                   rx - opened STREAM_RX handle on success;
 *                   uri - endpoint text selected by the helper.
 * Returns:          Result of the last open attempt.
 * Description:      Open a bound STREAM_TX handle on a fresh loopback
 *                   endpoint, then connect a STREAM_RX handle to it.
 */
IBCS_STATUS_E openPair(IBCS_CHANNEL_T *&tx, IBCS_CHANNEL_T *&rx,
                       std::string &uri)
{
    IBCS_STATUS_E status = openFresh(IBCS_STREAM_TX, tx, uri);
    if (IBCS_OK != status)
    {
        return status;
    }
    rx = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = ibcsOpen(&rx, &options);
    if (IBCS_OK != status)
    {
        static_cast<void>(ibcsClose(&tx));
        return status;
    }
    return IBCS_OK;
}

/*
 * Function Name:    isAllSentinel
 * Input:            buffer - output storage to inspect.
 * Output:           none
 * Returns:          True when every byte still holds the sentinel value.
 * Description:      Check that a failed or small-capacity receive left
 *                   its output storage unchanged.
 */
template <std::size_t N>
bool isAllSentinel(const std::array<std::uint8_t, N> &buffer)
{
    return std::all_of(buffer.begin(), buffer.end(), [](std::uint8_t value) {
        return IBCS_ARG_SENTINEL == value;
    });
}

/*
 * Probe both sides of startup and the interval between two requests.
 * A rejected call clears the output length without writing any bytes.
 */
void expectManualRejection(IBCS_CHANNEL_T *server)
{
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer{};
    buffer.fill(IBCS_ARG_SENTINEL);
    IBCS_OUTPUT_T out = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                         IBCS_ARG_PRESET_LEN};
    const IBCS_INPUT_T in = {IBCS_ARG_REQUEST_PATTERN, IBCS_ARG_PAYLOAD_BYTES};
    EXPECT_EQ(ibcsCall(server, &in, &out, 0U), IBCS_STATE);
    EXPECT_EQ(out.len, 0U);
    EXPECT_EQ(ibcsSend(server, &in, 0U), IBCS_STATE);
    out.len = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecv(server, &out, 0U), IBCS_STATE);
    EXPECT_EQ(out.len, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));

    /* Descriptor validation still precedes role validation. */
    const IBCS_INPUT_T bad = {nullptr, 1U};
    EXPECT_EQ(ibcsSend(server, &bad, 0U), IBCS_INVALID);
    IBCS_OUTPUT_T badOut = {nullptr, 1U, IBCS_ARG_PRESET_LEN};
    EXPECT_EQ(ibcsRecv(server, &badOut, 0U), IBCS_INVALID);
    EXPECT_EQ(badOut.len, 0U);
    IBCS_OUTPUT_T empty = {nullptr, 0U, IBCS_ARG_PRESET_LEN};
    EXPECT_EQ(ibcsRecv(server, &empty, 0U), IBCS_STATE);
    EXPECT_EQ(empty.len, 0U);
}

/* One role row of the illegal-operation guard matrix. */
struct IBCS_ARG_ROLE_CASE_T
{
    IBCS_ROLE_E role; /* Opened role under test. */
    bool callAllowed; /* True when call is legal in the initial phase. */
    bool sendAllowed; /* True when send is legal in the initial phase. */
    bool recvAllowed; /* True when recv is legal in the initial phase. */
};

/* One row of the request and reply capacity matrix. */
struct IBCS_ARG_CAPACITY_CASE_T
{
    std::uint32_t requestLen; /* Request payload length in bytes. */
    std::uint32_t replyLen;   /* Reply payload length in bytes. */
    std::uint32_t clientCap;  /* Client reply capacity in bytes. */
};

/* One row of the stream receive capacity matrix. */
struct IBCS_ARG_STREAM_CAP_T
{
    std::uint32_t payloadLen; /* Message payload length in bytes. */
    std::uint32_t cap;        /* Receiver capacity in bytes. */
};

}  // namespace

/* Illegal operations leave length slots zero and buffers untouched. */
TEST(Arguments, Guard)
{
    /*
     * Seed case: a stream sender handle rejects receive with a pre-set
     * length slot and a sentinel-filled buffer, and clears the slot.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);

    std::array<std::uint8_t, 4U> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {buffer.data(), 4U, actualLen};
    EXPECT_EQ(ibcsRecv(tx, &outputView, 0U), IBCS_STATE);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer[0], 0xA5U);
    EXPECT_TRUE(isAllSentinel(buffer));
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /* Four-role matrix of illegal operations and legal follow-up. */
    const IBCS_ARG_ROLE_CASE_T cases[] = {
        {IBCS_RPC_CLIENT, true, false, false},
        {IBCS_RPC_SERVER, false, false, false},
        {IBCS_STREAM_TX, false, true, false},
        {IBCS_STREAM_RX, false, false, true}};
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    for (const IBCS_ARG_ROLE_CASE_T &entry : cases)
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string endpoint;
        const IBCS_STATUS_E openStatus =
            openFresh(entry.role, channel, endpoint);
        EXPECT_EQ(openStatus, IBCS_OK);
        if (IBCS_OK != openStatus)
        {
            continue;
        }
        ASSERT_NE(channel, nullptr);

        /* Call is legal only for the RPC client. */
        if (!entry.callAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
            reply.fill(IBCS_ARG_SENTINEL);
            std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
            const IBCS_INPUT_T requestView = {payload, payloadSize};
            IBCS_OUTPUT_T replyView = {reply.data(), IBCS_ARG_BUFFER_BYTES,
                                       replyLen};
            EXPECT_EQ(ibcsCall(channel, &requestView, &replyView, 0U),
                      IBCS_STATE);
            replyLen = replyView.len;
            EXPECT_EQ(replyLen, 0U);
            EXPECT_TRUE(isAllSentinel(reply));
        }
        /* Send is legal only for the stream sender role. */
        if (!entry.sendAllowed)
        {
            const IBCS_INPUT_T inputView = {payload, payloadSize};
            EXPECT_EQ(ibcsSend(channel, &inputView, 0U), IBCS_STATE);
        }
        /* Recv is legal only for the stream receiver role. */
        if (!entry.recvAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> receive;
            receive.fill(IBCS_ARG_SENTINEL);
            std::uint32_t received = IBCS_ARG_PRESET_LEN;
            IBCS_OUTPUT_T outputView2 = {receive.data(), IBCS_ARG_BUFFER_BYTES,
                                         received};
            EXPECT_EQ(ibcsRecv(channel, &outputView2, 0U), IBCS_STATE);
            received = outputView2.len;
            EXPECT_EQ(received, 0U);
            EXPECT_TRUE(isAllSentinel(receive));
        }

        /*
         * After every rejection the legal operation still reaches the
         * transport and times out on an idle or unconnected channel,
         * proving that the handle kept its initial phase.
         */
        if (entry.callAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
            reply.fill(IBCS_ARG_SENTINEL);
            std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
            const IBCS_INPUT_T requestView2 = {payload, payloadSize};
            IBCS_OUTPUT_T replyView2 = {reply.data(), IBCS_ARG_BUFFER_BYTES,
                                        replyLen};
            EXPECT_EQ(ibcsCall(channel, &requestView2, &replyView2, 0U),
                      IBCS_TIMEOUT);
            replyLen = replyView2.len;
            EXPECT_EQ(replyLen, 0U);
            EXPECT_TRUE(isAllSentinel(reply));
        }
        if (entry.sendAllowed)
        {
            const IBCS_INPUT_T inputView2 = {payload, payloadSize};
            EXPECT_EQ(ibcsSend(channel, &inputView2, 0U), IBCS_TIMEOUT);
        }
        if (entry.recvAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> receive;
            receive.fill(IBCS_ARG_SENTINEL);
            std::uint32_t received = IBCS_ARG_PRESET_LEN;
            IBCS_OUTPUT_T outputView3 = {receive.data(), IBCS_ARG_BUFFER_BYTES,
                                         received};
            EXPECT_EQ(ibcsRecv(channel, &outputView3, 0U), IBCS_TIMEOUT);
            received = outputView3.len;
            EXPECT_EQ(received, 0U);
            EXPECT_TRUE(isAllSentinel(receive));
        }
        if (IBCS_RPC_SERVER == entry.role)
        {
            EXPECT_EQ(ibcsStartServer(channel), IBCS_STATE);
        }
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
    }
}

/* M1 handles, length slots, null data and zero-size null rules. */
TEST(Arguments, ParameterGuards)
{
    /* Open one handle per role on separate fresh endpoints. */
    IBCS_CHANNEL_T *client = nullptr;
    IBCS_CHANNEL_T *server = nullptr;
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, client, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_STREAM_RX, rx, uri), IBCS_OK);
    ASSERT_NE(client, nullptr);
    ASSERT_NE(server, nullptr);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U};
    const std::uint32_t requestSize =
        static_cast<std::uint32_t>(sizeof(request));
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;

    /* Null handle: entries reject and non-null length slots clear. */
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    /* The call entry clears its length slot before the handle check. */
    const IBCS_INPUT_T requestView = {request, requestSize};
    IBCS_OUTPUT_T replyView = {buffer.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(nullptr, &requestView, &replyView, 0U), IBCS_INVALID);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {nullptr, 0U};
    IBCS_OUTPUT_T replyView2 = {nullptr, 0U, replyLen};
    EXPECT_EQ(ibcsCall(nullptr, &requestView2, &replyView2, 0U), IBCS_INVALID);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    const IBCS_INPUT_T inputView = {request, requestSize};
    EXPECT_EQ(ibcsSend(nullptr, &inputView, 0U), IBCS_INVALID);
    const IBCS_INPUT_T inputView2 = {nullptr, 0U};
    EXPECT_EQ(ibcsSend(nullptr, &inputView2, 0U), IBCS_INVALID);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    /* The recv entry clears its length slot before the handle check. */
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                actualLen};
    EXPECT_EQ(ibcsRecv(nullptr, &outputView, 0U), IBCS_INVALID);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView2 = {nullptr, 0U, actualLen};
    EXPECT_EQ(ibcsRecv(nullptr, &outputView2, 0U), IBCS_INVALID);
    actualLen = outputView2.len;
    EXPECT_EQ(actualLen, 0U);

    /* An empty request still requires an output descriptor. */
    const IBCS_INPUT_T validRequest = {request, requestSize};
    const IBCS_INPUT_T emptyRequest = {nullptr, 0U};
    EXPECT_EQ(ibcsCall(client, &validRequest, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsCall(client, &emptyRequest, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsRecv(rx, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsRecv(server, nullptr, 0U), IBCS_INVALID);

    /*
     * Non-zero length with a null data pointer is INVALID per operation:
     * request, reply, send payload and receive buffers are each covered.
     */
    buffer.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView5 = {nullptr, 1U};
    IBCS_OUTPUT_T replyView3 = {buffer.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView5, &replyView3, 0U), IBCS_INVALID);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView6 = {request, requestSize};
    IBCS_OUTPUT_T replyView4 = {nullptr, IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView6, &replyView4, 0U), IBCS_INVALID);
    replyLen = replyView4.len;
    EXPECT_EQ(replyLen, 0U);
    const IBCS_INPUT_T inputView3 = {nullptr, 1U};
    EXPECT_EQ(ibcsSend(tx, &inputView3, 0U), IBCS_INVALID);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView3 = {nullptr, 1U, actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView3, 0U), IBCS_INVALID);
    actualLen = outputView3.len;
    EXPECT_EQ(actualLen, 0U);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView4 = {nullptr, 1U, actualLen};
    EXPECT_EQ(ibcsRecv(server, &outputView4, 0U), IBCS_INVALID);
    actualLen = outputView4.len;
    EXPECT_EQ(actualLen, 0U);

    /*
     * Zero length and zero capacity allow null pointers and reach M2:
     * idle stream and client operations time out. Manual server receive
     * fails its role check. All three leave the length slot clear.
     */
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView7 = {nullptr, 0U};
    IBCS_OUTPUT_T replyView5 = {nullptr, 0U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView7, &replyView5, 0U), IBCS_TIMEOUT);
    replyLen = replyView5.len;
    EXPECT_EQ(replyLen, 0U);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView8 = {request, requestSize};
    IBCS_OUTPUT_T replyView6 = {nullptr, 0U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView8, &replyView6, 0U), IBCS_TIMEOUT);
    replyLen = replyView6.len;
    EXPECT_EQ(replyLen, 0U);
    const IBCS_INPUT_T inputView4 = {nullptr, 0U};
    EXPECT_EQ(ibcsSend(tx, &inputView4, 0U), IBCS_TIMEOUT);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView5 = {nullptr, 0U, actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView5, 0U), IBCS_TIMEOUT);
    actualLen = outputView5.len;
    EXPECT_EQ(actualLen, 0U);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView6 = {nullptr, 0U, actualLen};
    EXPECT_EQ(ibcsRecv(server, &outputView6, 0U), IBCS_STATE);
    actualLen = outputView6.len;
    EXPECT_EQ(actualLen, 0U);

    /* Every handle closes cleanly after the local rejections. */
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
}

/* Illegal sequences keep phases and legal operations still work. */
TEST(Arguments, RoleSequences)
{
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {{{0x01U, 0x00U, 0x02U}, {0x52U, 0x00U, 0x51U, 0x53U}},
                        {{0x03U, 0x04U}, {0x41U}}};
    expectManualRejection(server.channel);
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    expectManualRejection(server.channel);
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;

    /* Client rejects send and receive before its first legal call. */
    const IBCS_INPUT_T inputView = {payload, 4U};
    EXPECT_EQ(ibcsSend(client, &inputView, 0U), IBCS_STATE);
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                actualLen};
    EXPECT_EQ(ibcsRecv(client, &outputView, 0U), IBCS_STATE);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));

    /* First legal call proves the server state machine survived its probes. */
    const std::uint8_t requestA[] = {0x01U, 0x00U, 0x02U};
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView = {requestA, 3U};
    IBCS_OUTPUT_T replyView = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x52U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x51U);
    EXPECT_EQ(reply[3], 0x53U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    expectManualRejection(server.channel);

    /* The client is ready again; rejected operations stay local. */
    const IBCS_INPUT_T inputView2 = {payload, 4U};
    EXPECT_EQ(ibcsSend(client, &inputView2, 0U), IBCS_STATE);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(client, &outputView2, 0U), IBCS_STATE);
    actualLen = outputView2.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));

    /* A second legal call proves the phase returned to ready and stayed. */
    const std::uint8_t requestB[] = {0x03U, 0x04U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {requestB, 2U};
    IBCS_OUTPUT_T replyView2 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 1U);
    EXPECT_EQ(reply[0], 0x41U);
    EXPECT_EQ(reply[1], IBCS_ARG_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();

    /*
     * Stream roles reject wrong operations locally and still transfer the
     * next legal payload on both directions of the paired handles.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string streamUri;
    ASSERT_EQ(openPair(tx, rx, streamUri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U, 0x03U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView3 = {request, 3U};
    IBCS_OUTPUT_T replyView3 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(tx, &requestView3, &replyView3, 0U), IBCS_STATE);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView3 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(tx, &outputView3, 0U), IBCS_STATE);
    actualLen = outputView3.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView4 = {request, 3U};
    IBCS_OUTPUT_T replyView4 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(rx, &requestView4, &replyView4, 0U), IBCS_STATE);
    replyLen = replyView4.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    const IBCS_INPUT_T inputView3 = {payload, 4U};
    EXPECT_EQ(ibcsSend(rx, &inputView3, 0U), IBCS_STATE);

    /* Rejected sends submitted nothing; both roles remain usable. */
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView4 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView4, 0U), IBCS_TIMEOUT);
    actualLen = outputView4.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    const IBCS_INPUT_T inputView4 = {payload, 4U};
    EXPECT_EQ(ibcsSend(tx, &inputView4, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView5 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView5, ms), IBCS_OK);
    actualLen = outputView5.len;
    EXPECT_EQ(actualLen, 4U);
    EXPECT_EQ(buffer[0], 0x41U);
    EXPECT_EQ(buffer[1], 0x00U);
    EXPECT_EQ(buffer[2], 0xFFU);
    EXPECT_EQ(buffer[3], 0x42U);
    EXPECT_EQ(buffer[4], IBCS_ARG_SENTINEL);

    /* Repeated legal operations still work after the rejected calls. */
    const std::uint8_t secondPayload[] = {0x10U, 0x20U};
    const IBCS_INPUT_T inputView5 = {secondPayload, 2U};
    EXPECT_EQ(ibcsSend(tx, &inputView5, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView6 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView6, ms), IBCS_OK);
    actualLen = outputView6.len;
    EXPECT_EQ(actualLen, 2U);
    EXPECT_EQ(buffer[0], 0x10U);
    EXPECT_EQ(buffer[1], 0x20U);
    EXPECT_EQ(buffer[2], IBCS_ARG_SENTINEL);

    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);
}

/* M+1 inputs are rejected locally with valid buffers across roles. */
TEST(Arguments, Limit)
{
    /*
     * Use a valid M+1 byte buffer so the local limit rejection never relies
     * on an undersized read or a freed pointer.
     */
    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    const std::vector<std::uint8_t> overLimitBuffer(overLimit,
                                                    IBCS_ARG_SENTINEL);
    ASSERT_EQ(overLimitBuffer.size(), overLimit);
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;

    /*
     * Stream pair: sender rejects M+1 locally with zero budget, while the
     * receiver direction and call rejections take precedence over M+1.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const IBCS_INPUT_T inputView = {overLimitBuffer.data(), overLimit};
    EXPECT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_LIMIT);
    const IBCS_INPUT_T inputView2 = {overLimitBuffer.data(), overLimit};
    EXPECT_EQ(ibcsSend(rx, &inputView2, 0U), IBCS_STATE);
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView = {overLimitBuffer.data(), overLimit};
    IBCS_OUTPUT_T replyView = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(tx, &requestView, &replyView, 0U), IBCS_STATE);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {overLimitBuffer.data(), overLimit};
    IBCS_OUTPUT_T replyView2 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(rx, &requestView2, &replyView2, 0U), IBCS_STATE);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Rejected M+1 sends submitted nothing ahead of the legal payload. */
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, 0U), IBCS_TIMEOUT);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_INPUT_T inputView3 = {payload, 4U};
    EXPECT_EQ(ibcsSend(tx, &inputView3, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView2 = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                 actualLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, ms), IBCS_OK);
    actualLen = outputView2.len;
    EXPECT_EQ(actualLen, 4U);
    EXPECT_EQ(buffer[0], 0x41U);
    EXPECT_EQ(buffer[4], IBCS_ARG_SENTINEL);
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /* Only the legal request may reach the callback. */
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    server.exchanges = {{{0x05U, 0x00U, 0x06U}, {0x61U, 0x00U, 0x62U, 0x63U}}};
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView3 = {overLimitBuffer.data(), overLimit};
    IBCS_OUTPUT_T replyView3 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView3, 0U), IBCS_LIMIT);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    const IBCS_INPUT_T inputView4 = {overLimitBuffer.data(), overLimit};
    EXPECT_EQ(ibcsSend(client, &inputView4, 0U), IBCS_STATE);
    EXPECT_EQ(ibcsSend(server.channel, &inputView4, 0U), IBCS_STATE);
    replyView3.len = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCall(server.channel, &requestView3, &replyView3, 0U),
              IBCS_STATE);
    EXPECT_EQ(replyView3.len, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    const std::uint8_t request[] = {0x05U, 0x00U, 0x06U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView4 = {request, 3U};
    IBCS_OUTPUT_T replyView4 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView4, &replyView4, ms), IBCS_OK);
    replyLen = replyView4.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x61U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x62U);
    EXPECT_EQ(reply[3], 0x63U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* Zero, equal, one-short and larger capacities consume whole frames. */
TEST(Arguments, Capacity)
{
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;

    /*
     * Stream receive capacity matrix: capacities cover zero, one short,
     * equal and larger than the payload, for five-byte and empty frames.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t streamPayload[IBCS_ARG_PAYLOAD_BYTES] = {
        0x10U, 0x00U, 0x20U, 0x30U, 0x40U};
    const IBCS_ARG_STREAM_CAP_T streamCases[] = {{5U, 0U}, {5U, 4U}, {5U, 5U},
                                                 {5U, 8U}, {0U, 0U}, {0U, 4U}};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    for (const IBCS_ARG_STREAM_CAP_T &entry : streamCases)
    {
        const void *sendData = nullptr;
        if (0U < entry.payloadLen)
        {
            sendData = streamPayload;
        }
        const IBCS_INPUT_T inputView = {sendData, entry.payloadLen};
        EXPECT_EQ(ibcsSend(tx, &inputView, ms), IBCS_OK);

        buffer.fill(IBCS_ARG_SENTINEL);
        std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
        void *receiveData = nullptr;
        if (0U < entry.cap)
        {
            receiveData = buffer.data();
        }
        const bool fits = (entry.payloadLen <= entry.cap);
        IBCS_OUTPUT_T outputView = {receiveData, entry.cap, actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, ms),
                  fits ? IBCS_OK : IBCS_TOO_SMALL);
        actualLen = outputView.len;
        EXPECT_EQ(actualLen, entry.payloadLen);
        if (fits)
        {
            for (std::uint32_t i = 0U; i < entry.payloadLen; ++i)
            {
                EXPECT_EQ(buffer[i], streamPayload[i]);
            }
            for (std::size_t i = entry.payloadLen; i < buffer.size(); ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_SENTINEL);
            }
        }
        else
        {
            EXPECT_TRUE(isAllSentinel(buffer));
        }

        /* The whole frame was consumed; no residue reaches the next read. */
        actualLen = IBCS_ARG_PRESET_LEN;
        IBCS_OUTPUT_T outputView2 = {nullptr, 0U, actualLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_TIMEOUT);
        actualLen = outputView2.len;
        EXPECT_EQ(actualLen, 0U);
    }
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /*
     * Every request reaches the handler in full. Only the client selects
     * its own receive capacity, including zero for an empty response.
     */
    const IBCS_ARG_CAPACITY_CASE_T cases[] = {{5U, 5U, 0U}, {5U, 5U, 4U},
                                              {5U, 5U, 5U}, {5U, 5U, 8U},
                                              {0U, 0U, 0U}, {0U, 0U, 4U}};
    ibcstest::IBCS_TEST_SERVER_T server{};
    std::string rpcUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server.channel, rpcUri), IBCS_OK);
    for (const auto &entry : cases)
    {
        server.exchanges.push_back(
            {{IBCS_ARG_REQUEST_PATTERN,
              IBCS_ARG_REQUEST_PATTERN + entry.requestLen},
             {IBCS_ARG_REPLY_PATTERN,
              IBCS_ARG_REPLY_PATTERN + entry.replyLen}});
    }
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(server.startPair(rpcUri, client), IBCS_OK);

    /* Reuse one descriptor across both successful and short replies. */
    IBCS_OUTPUT_T replyView = {nullptr, 0U, IBCS_ARG_PRESET_LEN};
    for (const IBCS_ARG_CAPACITY_CASE_T &entry : cases)
    {
        const void *requestData = nullptr;
        if (0U < entry.requestLen)
        {
            requestData = IBCS_ARG_REQUEST_PATTERN;
        }
        buffer.fill(IBCS_ARG_SENTINEL);
        void *replyData = nullptr;
        if (0U < entry.clientCap)
        {
            replyData = buffer.data();
        }
        const bool replyFits = (entry.replyLen <= entry.clientCap);
        const IBCS_INPUT_T requestView = {requestData, entry.requestLen};
        replyView.data = replyData;
        replyView.capacity = entry.clientCap;
        EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms),
                  replyFits ? IBCS_OK : IBCS_TOO_SMALL);
        EXPECT_EQ(replyView.data, replyData);
        EXPECT_EQ(replyView.capacity, entry.clientCap);
        EXPECT_EQ(replyView.len, entry.replyLen);
        if (replyFits)
        {
            for (std::uint32_t i = 0U; i < entry.replyLen; ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_REPLY_PATTERN[i]);
            }
            for (std::size_t i = entry.replyLen; i < buffer.size(); ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_SENTINEL);
            }
        }
        else
        {
            EXPECT_TRUE(isAllSentinel(buffer));
        }
    }
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* Errors on a needs-rebuild client keep phase and later call rebuilds. */
TEST(Arguments, RebuildPhase)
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

    /* Warmup proves the paired channel is connected before the timeout. */
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    const std::uint8_t ping[] = {0x50U, 0x49U, 0x4EU, 0x47U};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView = {ping, 4U};
    IBCS_OUTPUT_T replyView = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x50U);
    EXPECT_EQ(reply[1], 0x4FU);
    EXPECT_EQ(reply[2], 0x4EU);
    EXPECT_EQ(reply[3], 0x47U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    /* Withhold the reply so the committed call reaches TIMEOUT. */
    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {requestA, 3U};
    IBCS_OUTPUT_T replyView2 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(
        ibcsCall(client, &requestView2, &replyView2, IBCS_ARG_REPLY_WAIT_MS),
        IBCS_TIMEOUT);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* The handle needs rebuild: illegal calls clear slots, limit holds. */
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_INPUT_T inputView = {payload, 4U};
    EXPECT_EQ(ibcsSend(client, &inputView, 0U), IBCS_STATE);
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_ARG_BUFFER_BYTES,
                                actualLen};
    EXPECT_EQ(ibcsRecv(client, &outputView, 0U), IBCS_STATE);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView3 = {nullptr, 1U};
    IBCS_OUTPUT_T replyView3 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView3, 0U), IBCS_INVALID);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    const std::vector<std::uint8_t> overLimitBuffer(overLimit,
                                                    IBCS_ARG_SENTINEL);
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView4 = {overLimitBuffer.data(), overLimit};
    IBCS_OUTPUT_T replyView4 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView4, &replyView4, 0U), IBCS_LIMIT);
    replyLen = replyView4.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Release the late reply before the next call rebuilds the REQ socket. */
    release.set_value();
    const std::uint8_t requestB[] = {0x0BU, 0x00U, 0x0CU, 0x0DU};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    const IBCS_INPUT_T requestView5 = {requestB, 4U};
    IBCS_OUTPUT_T replyView5 = {reply.data(), IBCS_ARG_BUFFER_BYTES, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView5, &replyView5, ms), IBCS_OK);
    replyLen = replyView5.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x4FU);
    EXPECT_EQ(reply[3], 0x4BU);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.expectClose();
}

/* Check descriptor guards before any I/O, including length reset. */
TEST(Arguments, DescriptorGuards)
{
    IBCS_CHANNEL_T *channel = nullptr;
    EXPECT_EQ(ibcsOpen(&channel, nullptr), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, channel, uri), IBCS_OK);
    const IBCS_INPUT_T empty = {nullptr, 0U};
    std::uint8_t byte = IBCS_ARG_SENTINEL;
    IBCS_OUTPUT_T output = {&byte, 1U, IBCS_ARG_PRESET_LEN};
    EXPECT_EQ(ibcsCall(channel, nullptr, &output, 0U), IBCS_INVALID);
    EXPECT_EQ(output.len, 0U);
    EXPECT_EQ(output.capacity, 1U);
    EXPECT_EQ(output.data, &byte);
    EXPECT_EQ(byte, IBCS_ARG_SENTINEL);
    EXPECT_EQ(ibcsCall(channel, &empty, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsSend(channel, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsRecv(channel, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
}

/* Reuse the same descriptor across short, oversized and exact frames. */
TEST(Arguments, ReuseOutput)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    std::array<std::uint8_t, 4> bytes{};
    IBCS_OUTPUT_T out = {bytes.data(), 4U, 0U};
    for (const std::uint32_t len : {1U, 5U, 4U})
    {
        const IBCS_INPUT_T in = {IBCS_ARG_REQUEST_PATTERN, len};
        bytes.fill(IBCS_ARG_SENTINEL);
        ASSERT_EQ(ibcsSend(tx, &in, IBCS_ARG_TIMEOUT_MS), IBCS_OK);
        const auto status = ibcsRecv(rx, &out, IBCS_ARG_TIMEOUT_MS);
        EXPECT_EQ(out.data, bytes.data());
        EXPECT_EQ(out.capacity, 4U);
        EXPECT_EQ(out.len, len);
        if (len > bytes.size())
        {
            EXPECT_EQ(status, IBCS_TOO_SMALL);
            EXPECT_TRUE(isAllSentinel(bytes));
        }
        else
        {
            EXPECT_EQ(status, IBCS_OK);
            EXPECT_TRUE(std::equal(bytes.begin(), bytes.begin() + len,
                                   IBCS_ARG_REQUEST_PATTERN));
        }
    }
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
}
