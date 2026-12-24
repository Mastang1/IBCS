/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        lifetime.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public channel open and close behavior.
 * History:     2026-12-23  T007  initial handle lifetime contract tests.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * legal open and close, occupied slots, null pointers, repeated close,
 * invalid roles and endpoints, and bind-conflict failure isolation.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>

#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_TEST_PORT_ATTEMPTS = 16U;
/* Bounded wait for a closed listener port to be released by libzmq. */
constexpr std::uint32_t IBCS_TEST_RELEASE_ATTEMPTS = 100U;
/* Delay between release rebind attempts in milliseconds. */
constexpr std::int32_t IBCS_TEST_RELEASE_SLEEP_MS = 10;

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
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_PORT_ATTEMPTS;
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
 * Function Name:    openReleasedBind
 * Input:            uri - endpoint text released by a previous close;
 *                   channel - empty slot receiving the handle on success.
 * Output:           channel - new handle only when the open succeeds.
 * Returns:          Result of the last ibcsOpen attempt.
 * Description:      Reopen a bind role on a recently closed endpoint with
 *                   a bounded wait for the previous listener release.
 */
IBCS_STATUS_E openReleasedBind(const std::string &uri, IBCS_CHANNEL_T *&channel)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_RELEASE_ATTEMPTS;
         ++attempt)
    {
        const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        status = ibcsOpen(&channel, &options);
        if (IBCS_IO != status)
        {
            return status;
        }
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_TEST_RELEASE_SLEEP_MS));
    }
    return status;
}
}  // namespace

/* Each of the four roles opens on a fresh loopback endpoint and closes. */
TEST(Lifetime, OpenCloseAllRoles)
{
    const IBCS_ROLE_E roles[] = {IBCS_RPC_CLIENT, IBCS_RPC_SERVER,
                                 IBCS_STREAM_TX, IBCS_STREAM_RX};
    for (IBCS_ROLE_E role : roles)
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        ASSERT_EQ(openFresh(role, channel, uri), IBCS_OK);
        ASSERT_NE(channel, nullptr);

        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
    }
}

/* An occupied output slot is rejected without changing the saved handle. */
TEST(Lifetime, Occupied)
{
    IBCS_CHANNEL_T *channel = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    IBCS_CHANNEL_T *original = channel;

    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options), IBCS_INVALID);
    EXPECT_EQ(channel, original);
    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    EXPECT_EQ(channel, nullptr);
}

/* Null outer pointers are rejected without side effects. */
TEST(Lifetime, NullOuter)
{
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(nullptr, &options), IBCS_INVALID);
    EXPECT_EQ(ibcsClose(nullptr), IBCS_INVALID);
}

/* Closing an empty slot returns OK and can be repeated. */
TEST(Lifetime, EmptySlot)
{
    IBCS_CHANNEL_T *channel = nullptr;

    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    EXPECT_EQ(channel, nullptr);
    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    EXPECT_EQ(channel, nullptr);
}

/* Invalid roles and malformed endpoints fail without changing the slot. */
TEST(Lifetime, InvalidArguments)
{
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_ROLE_E invalidZero = static_cast<IBCS_ROLE_E>(0);
    const IBCS_ROLE_E invalidHigh = static_cast<IBCS_ROLE_E>(5);

    const IBCS_CONFIG_T options = {invalidZero, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    const IBCS_CONFIG_T options2 = {invalidHigh, uri.c_str(),
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options2), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    IBCS_CONFIG_T options3 = {IBCS_RPC_CLIENT, uri.c_str(),
                              IBCS_QUEUE_POLICY_DEFAULT, 0U};
    /* Simulate invalid C input without a C++ out-of-range enum cast. */
    std::memset(&options3.role, 0xFF, sizeof(options3.role));
    EXPECT_EQ(ibcsOpen(&channel, &options3), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);

    const IBCS_CONFIG_T options4 = {IBCS_RPC_CLIENT, nullptr,
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options4), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    const IBCS_CONFIG_T options5 = {IBCS_RPC_CLIENT, "",
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options5), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    const IBCS_CONFIG_T options6 = {IBCS_RPC_CLIENT, "udp://127.0.0.1:1",
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options6), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    const IBCS_CONFIG_T options7 = {IBCS_RPC_CLIENT, "TCP://127.0.0.1:1",
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options7), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
    const IBCS_CONFIG_T options8 = {IBCS_RPC_CLIENT, "tcp://127.0.0.1:1/extra",
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&channel, &options8), IBCS_INVALID);
    EXPECT_EQ(channel, nullptr);
}

/* A bind conflict fails into an empty slot and keeps the original usable. */
TEST(Lifetime, BindConflict)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_NE(server, nullptr);

    IBCS_CHANNEL_T *duplicate = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&duplicate, &options), IBCS_IO);
    EXPECT_EQ(duplicate, nullptr);

    /* A repeated conflict confirms the original socket still holds the port. */
    IBCS_CHANNEL_T *secondDuplicate = nullptr;
    const IBCS_CONFIG_T options2 = {IBCS_RPC_SERVER, uri.c_str(),
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&secondDuplicate, &options2), IBCS_IO);
    EXPECT_EQ(secondDuplicate, nullptr);

    /* The occupied slot check also keeps the original handle unchanged. */
    IBCS_CHANNEL_T *original = server;
    const IBCS_CONFIG_T options3 = {IBCS_RPC_SERVER, uri.c_str(),
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    EXPECT_EQ(ibcsOpen(&server, &options3), IBCS_INVALID);
    EXPECT_EQ(server, original);

    /* The original channel stayed healthy until it was explicitly closed. */
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);

    /* The failed duplicate left no claim; the endpoint rebinds after close. */
    EXPECT_EQ(openReleasedBind(uri, server), IBCS_OK);
    ASSERT_NE(server, nullptr);
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);
}
