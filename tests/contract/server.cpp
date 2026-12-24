/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        server.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public RPC request/reply behavior.
 * History:     2026-12-24  T401  callback service contract.
 **********************************************************************/
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_RPC_PORT_ATTEMPTS = 16U;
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
    const std::int32_t socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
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

struct IBCS_PROBE_T
{
    IBCS_CHANNEL_T *server;  /* Worker alias for self-close test. */
    std::thread::id owner;   /* Original application thread. */
    std::uint32_t count;     /* Invocations before join. */
    IBCS_STATUS_E selfClose; /* Must reject self-close. */
    bool worker;             /* Distinct callback thread. */
};

/*
 * Function Name:    observeRequest
 * Input:            request - borrowed frame; userData - test context.
 * Output:           reply - byte preserving echo or invalid output.
 * Returns:          Callback completion status.
 * Description:      Exercise worker ownership, validation and self-close.
 */
IBCS_STATUS_E observeRequest(const IBCS_INPUT_T *request, IBCS_OUTPUT_T *reply,
                             void *userData)
{
    auto &probe = *static_cast<IBCS_PROBE_T *>(userData);
    ++probe.count;
    probe.worker = std::this_thread::get_id() != probe.owner;
    auto *alias = probe.server;
    probe.selfClose = ibcsClose(&alias);
    if ((reply->capacity != IBCS_MAX_MESSAGE_BYTES) || (0U != reply->len))
    {
        return IBCS_INVALID;
    }
    if (1U == request->len)
    {
        const auto code = *static_cast<const std::uint8_t *>(request->data);
        if (1U == code)
        {
            ++reply->capacity;
        }
        else if (2U == code)
        {
            reply->len = reply->capacity + 1U;
        }
        else if (3U == code)
        {
            throw std::runtime_error("handler");
        }
        else if (4U == code)
        {
            reply->data = nullptr;
        }
        else
        {
            return IBCS_PROTOCOL;
        }
        return IBCS_OK;
    }
    if (request->len > 0U)
    {
        std::memcpy(reply->data, request->data, request->len);
    }
    reply->len = request->len;
    return IBCS_OK;
}

/* A server cannot double as a Stream sender or receiver. */
TEST(Server, RejectStreams)
{
    for (const auto role : {IBCS_STREAM_TX, IBCS_STREAM_RX})
    {
        std::string uri;
        IBCS_CHANNEL_T *stream = nullptr;
        ASSERT_EQ(IBCS_OK, openFresh(role, stream, uri));
        EXPECT_EQ(IBCS_STATE, ibcsStartServer(stream));
        EXPECT_EQ(IBCS_STATE,
                  ibcsSetRequestHandler(stream, observeRequest, nullptr));
        EXPECT_EQ(IBCS_OK, ibcsClose(&stream));
    }
}

/* Bind, replace before startup, then reject reconfiguration and reentry. */
TEST(Server, Lifecycle)
{
    std::string uri;
    IBCS_CHANNEL_T *server = nullptr;
    IBCS_CHANNEL_T *client = nullptr;
    ASSERT_EQ(IBCS_OK, openFresh(IBCS_RPC_SERVER, server, uri));
    const IBCS_CONFIG_T cfg = {IBCS_RPC_CLIENT, uri.c_str(),
                               IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(IBCS_OK, ibcsOpen(&client, &cfg));
    IBCS_PROBE_T probe{server, std::this_thread::get_id(), 0U, IBCS_OK, false};
    const IBCS_INPUT_T empty{nullptr, 0U};
    IBCS_OUTPUT_T out{nullptr, 0U, 88U};
    EXPECT_EQ(IBCS_STATE, ibcsSend(server, &empty, 0U));
    EXPECT_EQ(IBCS_STATE, ibcsRecv(server, &out, 0U));
    EXPECT_EQ(0U, out.len);
    EXPECT_EQ(IBCS_INVALID, ibcsStartServer(nullptr));
    EXPECT_EQ(IBCS_INVALID,
              ibcsSetRequestHandler(nullptr, observeRequest, nullptr));
    EXPECT_EQ(IBCS_INVALID, ibcsSetRequestHandler(server, nullptr, nullptr));
    EXPECT_EQ(IBCS_STATE, ibcsStartServer(client));
    EXPECT_EQ(IBCS_STATE,
              ibcsSetRequestHandler(client, observeRequest, nullptr));
    EXPECT_EQ(IBCS_STATE, ibcsStartServer(server));
    EXPECT_EQ(IBCS_OK, ibcsSetRequestHandler(server, observeRequest, nullptr));
    EXPECT_EQ(IBCS_OK, ibcsSetRequestHandler(server, observeRequest, &probe));
    ASSERT_EQ(IBCS_OK, ibcsStartServer(server));
    EXPECT_EQ(IBCS_STATE, ibcsStartServer(server));
    EXPECT_EQ(IBCS_STATE,
              ibcsSetRequestHandler(server, observeRequest, nullptr));
    EXPECT_EQ(IBCS_STATE, ibcsRecv(server, &out, 0U));
    EXPECT_EQ(IBCS_STATE, ibcsSend(server, &empty, 0U));
    EXPECT_EQ(IBCS_OK, ibcsCall(client, &empty, &out, 2000U));
    EXPECT_EQ(IBCS_OK, ibcsClose(&server));
    EXPECT_EQ(nullptr, server);
    EXPECT_EQ(IBCS_OK, ibcsClose(&server));
    EXPECT_EQ(IBCS_OK, ibcsClose(&client));
    EXPECT_TRUE(probe.worker);
    EXPECT_EQ(IBCS_STATE, probe.selfClose);
    EXPECT_EQ(1U, probe.count);
}

/* No private error frames. The client times out and close reports why. */
TEST(Server, WorkerFailure)
{
    const std::array<IBCS_STATUS_E, 5U> errors = {
        IBCS_INVALID, IBCS_LIMIT, IBCS_IO, IBCS_INVALID, IBCS_PROTOCOL};
    std::uint8_t code = 0U;
    for (const auto expected : errors)
    {
        ++code;
        std::string uri;
        IBCS_CHANNEL_T *server = nullptr;
        IBCS_CHANNEL_T *client = nullptr;
        ASSERT_EQ(IBCS_OK, openFresh(IBCS_RPC_SERVER, server, uri));
        IBCS_PROBE_T probe{server, std::this_thread::get_id(), 0U, IBCS_OK,
                           false};
        ASSERT_EQ(IBCS_OK,
                  ibcsSetRequestHandler(server, observeRequest, &probe));
        ASSERT_EQ(IBCS_OK, ibcsStartServer(server));
        const IBCS_CONFIG_T cfg = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(IBCS_OK, ibcsOpen(&client, &cfg));
        const IBCS_INPUT_T input{&code, 1U};
        IBCS_OUTPUT_T out{nullptr, 0U, 0U};
        EXPECT_EQ(IBCS_TIMEOUT, ibcsCall(client, &input, &out, 350U));
        EXPECT_EQ(expected, ibcsClose(&server));
        EXPECT_EQ(nullptr, server);
        EXPECT_EQ(1U, probe.count);
        EXPECT_EQ(IBCS_OK, ibcsClose(&client));
    }
}

struct IBCS_GATE_T
{
    std::mutex mutex; /* Synchronize callback entry and release. */
    std::condition_variable changed; /* Wake owner or callback. */
    bool entered = false;            /* Request borrowed by worker. */
    bool release = false;            /* Allow the reply to be generated. */
    bool finished = false;           /* Observed after worker join. */
};

/*
 * Function Name:    waitForRelease
 * Input:            userData - bounded callback gate.
 * Output:           reply - one byte after release.
 * Returns:          OK when released before the watchdog.
 * Description:      Keep the callback in flight while its owner closes.
 */
IBCS_STATUS_E waitForRelease(const IBCS_INPUT_T *, IBCS_OUTPUT_T *reply,
                             void *userData)
{
    auto &gate = *static_cast<IBCS_GATE_T *>(userData);
    std::unique_lock<std::mutex> lock(gate.mutex);
    gate.entered = true;
    gate.changed.notify_all();
    if (!gate.changed.wait_for(lock, std::chrono::seconds(3),
                               [&gate]() { return gate.release; }))
    {
        return IBCS_TIMEOUT;
    }
    *static_cast<std::uint8_t *>(reply->data) = 42U;
    reply->len = 1U;
    gate.finished = true;
    return IBCS_OK;
}

TEST(Server, InFlightClose)
{
    IBCS_GATE_T gate;
    std::string uri;
    IBCS_CHANNEL_T *server = nullptr;
    ASSERT_EQ(IBCS_OK, openFresh(IBCS_RPC_SERVER, server, uri));
    ASSERT_EQ(IBCS_OK, ibcsSetRequestHandler(server, waitForRelease, &gate));
    ASSERT_EQ(IBCS_OK, ibcsStartServer(server));
    std::thread requester([&uri]() {
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T cfg = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(IBCS_OK, ibcsOpen(&client, &cfg));
        std::uint8_t value = 0U;
        const IBCS_INPUT_T empty{nullptr, 0U};
        IBCS_OUTPUT_T out{&value, 1U, 0U};
        EXPECT_EQ(IBCS_OK, ibcsCall(client, &empty, &out, 5000U));
        EXPECT_EQ(1U, out.len);
        EXPECT_EQ(42U, value);
        EXPECT_EQ(IBCS_OK, ibcsClose(&client));
    });
    {
        std::unique_lock<std::mutex> lock(gate.mutex);
        EXPECT_TRUE(gate.changed.wait_for(lock, std::chrono::seconds(3),
                                          [&gate]() { return gate.entered; }));
    }
    std::thread unblock([&gate]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::lock_guard<std::mutex> lock(gate.mutex);
        gate.release = true;
        gate.changed.notify_all();
    });
    EXPECT_EQ(IBCS_OK, ibcsClose(&server));
    {
        std::lock_guard<std::mutex> lock(gate.mutex);
        EXPECT_TRUE(gate.finished);
    }
    EXPECT_EQ(nullptr, server);
    unblock.join();
    requester.join();
}

TEST(Server, IdleClose)
{
    for (std::uint32_t i = 0U; i < 16U; ++i)
    {
        std::string uri;
        IBCS_CHANNEL_T *server = nullptr;
        ASSERT_EQ(IBCS_OK, openFresh(IBCS_RPC_SERVER, server, uri));
        ASSERT_EQ(IBCS_OK,
                  ibcsSetRequestHandler(server, observeRequest, nullptr));
        ASSERT_EQ(IBCS_OK, ibcsStartServer(server));
        ASSERT_EQ(IBCS_OK, ibcsClose(&server));
        ASSERT_EQ(nullptr, server);
    }
}
}  // namespace
