/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        socket_open.cpp
 * Author:      IBCS Team
 * Description: Unit tests for M3 socket creation, direction and rollback.
 * History:     2026-12-23  T006  initial socket open and close tests.
 *              2026-12-23  T017  local internal endpoint allocation helper.
 **********************************************************************/
/*
 * Tests validate four-role socket direction, duplicate bind rollback, offline
 * connect opens, destructor cleanup and failure close behavior.
 */
#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <zmq.hpp>

#include "context.hpp"
#include "endpoint.hpp"
#include "support/ports.hpp"
#include "transport.hpp"

namespace
{
using ibcs::internal::getContext;
using ibcs::internal::IBCS_ENDPOINT_T;
using ibcs::internal::IBCS_SOCKET_T;

/* Bounded wait for a closed listener port to be released by libzmq. */
constexpr std::uint32_t IBCS_TEST_RELEASE_ATTEMPTS = 100U;
/* Delay between release rebind attempts in milliseconds. */
constexpr std::int32_t IBCS_TEST_RELEASE_SLEEP_MS = 10;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           endpoint - validated fixed-buffer loopback endpoint.
 * Returns:          True when a canonical endpoint was allocated.
 * Description:      Allocate a free loopback port and parse its endpoint
 *                   into the internal fixed-size representation.
 */
bool allocateLoopbackEndpoint(IBCS_ENDPOINT_T &endpoint) noexcept
{
    char text[ibcs::internal::IBCS_ENDPOINT_MAX_LEN] = {};
    std::uint16_t port = 0U;
    if (!ibcstest::allocateEndpointText(
            text, ibcs::internal::IBCS_ENDPOINT_MAX_LEN, port))
    {
        return false;
    }
    return ibcs::internal::parseEndpoint(text, endpoint);
}

/*
 * Function Name:    openFreshEndpoint
 * Input:            openFunction - callable returning IBCS_STATUS_E for an
 *                                  endpoint;
 *                   attempts - maximum number of fresh port selections.
 * Output:           endpoint - endpoint selected by the helper.
 * Returns:          Result of the last openFunction call.
 * Description:      Select fresh OS loopback ports and retry the open only
 *                   on IBCS_IO, covering bind races with a bounded count.
 */
template <typename OpenFunction>
IBCS_STATUS_E openFreshEndpoint(
    OpenFunction &&openFunction, IBCS_ENDPOINT_T &endpoint,
    std::uint32_t attempts = ibcstest::IBCS_TEST_PORT_ATTEMPTS) noexcept
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < attempts; ++attempt)
    {
        if (!allocateLoopbackEndpoint(endpoint))
        {
            status = IBCS_IO;
            continue;
        }
        status = openFunction(endpoint);
        if ((IBCS_OK == status) || (IBCS_IO != status))
        {
            return status;
        }
    }
    return status;
}

/*
 * Function Name:    openFresh
 * Input:            role - channel role to open;
 *                   socket - receives the socket owner on success.
 * Output:           endpoint - endpoint selected by the helper.
 * Returns:          Status of the last open attempt.
 * Description:      Open a role on a fresh OS port; race retries are bounded.
 */
IBCS_STATUS_E openFresh(IBCS_ROLE_E role, IBCS_ENDPOINT_T &endpoint,
                        std::unique_ptr<IBCS_SOCKET_T> &socket) noexcept
{
    return openFreshEndpoint(
        [role, &socket](const IBCS_ENDPOINT_T &candidate) {
            return IBCS_SOCKET_T::open(role, candidate, socket);
        },
        endpoint);
}

/*
 * Function Name:    rawBindResult
 * Input:            text - endpoint text to bind;
 *                   type - ZeroMQ socket type of the raw probe.
 * Output:           none
 * Returns:          0 on bind success, errno value on zmq error, -1
 *                   otherwise.
 * Description:      Try binding an independent raw socket to an endpoint.
 */
int rawBindResult(const char *text, zmq::socket_type type) noexcept
{
    try
    {
        zmq::socket_t rawSocket(getContext(), type);
        rawSocket.set(zmq::sockopt::linger, 0);
        rawSocket.bind(text);
        rawSocket.close();
        return 0;
    }
    catch (const zmq::error_t &error)
    {
        return error.num();
    }
    catch (const std::exception &)
    {
        return -1;
    }
    catch (...)
    {
        return -1;
    }
}

/*
 * Function Name:    openReleasedBind
 * Input:            role - bind role to reopen;
 *                   endpoint - endpoint released by a previous close;
 *                   socket - receives the socket owner on success.
 * Output:           socket - new owner when the open succeeds.
 * Returns:          Status of the last open attempt.
 * Description:      Reopen the same endpoint with a bounded wait for the
 *                   previous listener to be released.
 */
IBCS_STATUS_E openReleasedBind(IBCS_ROLE_E role,
                               const IBCS_ENDPOINT_T &endpoint,
                               std::unique_ptr<IBCS_SOCKET_T> &socket) noexcept
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_RELEASE_ATTEMPTS;
         ++attempt)
    {
        status = IBCS_SOCKET_T::open(role, endpoint, socket);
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

/* A duplicate bind fails, leaves the output empty and keeps the first. */
TEST(SocketOpen, Rollback)
{
    IBCS_ENDPOINT_T endpoint{};
    std::unique_ptr<IBCS_SOCKET_T> firstSocket{};
    std::unique_ptr<IBCS_SOCKET_T> secondSocket{};
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, endpoint, firstSocket), IBCS_OK);
    ASSERT_TRUE(firstSocket);

    /* The second bind on the same endpoint is a deliberate conflict. */
    EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_RPC_SERVER, endpoint, secondSocket),
              IBCS_IO);
    EXPECT_FALSE(secondSocket);
    ASSERT_TRUE(firstSocket);
    EXPECT_EQ(firstSocket->closeNormal(), IBCS_OK);
    firstSocket.reset();

    /* The failed open left no claim; the endpoint is reusable after close. */
    EXPECT_EQ(openReleasedBind(IBCS_RPC_SERVER, endpoint, secondSocket),
              IBCS_OK);
    ASSERT_TRUE(secondSocket);
    EXPECT_EQ(secondSocket->closeNormal(), IBCS_OK);
    secondSocket.reset();
}

/* Fresh endpoint helper reselects on IO with a bounded attempt count. */
TEST(SocketOpen, PortReselect)
{
    IBCS_ENDPOINT_T endpoint{};
    std::uint32_t attempts = 0U;
    const IBCS_STATUS_E retried = openFreshEndpoint(
        [&attempts](const IBCS_ENDPOINT_T &) {
            ++attempts;
            return (1U == attempts) ? IBCS_IO : IBCS_OK;
        },
        endpoint, 4U);
    EXPECT_EQ(retried, IBCS_OK);
    EXPECT_EQ(attempts, 2U);

    attempts = 0U;
    const IBCS_STATUS_E exhausted = openFreshEndpoint(
        [&attempts](const IBCS_ENDPOINT_T &) {
            ++attempts;
            return IBCS_IO;
        },
        endpoint, 3U);
    EXPECT_EQ(exhausted, IBCS_IO);
    EXPECT_EQ(attempts, 3U);

    attempts = 0U;
    const IBCS_STATUS_E stopped = openFreshEndpoint(
        [&attempts](const IBCS_ENDPOINT_T &) {
            ++attempts;
            return IBCS_NOMEM;
        },
        endpoint, 3U);
    EXPECT_EQ(stopped, IBCS_NOMEM);
    EXPECT_EQ(attempts, 1U);
}

/* Card-side roles bind and reject deliberate duplicate binds. */
TEST(SocketOpen, BindRoles)
{
    IBCS_ENDPOINT_T rpcEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> serverSocket{};
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, rpcEndpoint, serverSocket), IBCS_OK);
    ASSERT_TRUE(serverSocket);
    EXPECT_EQ(EADDRINUSE,
              rawBindResult(rpcEndpoint.sText, zmq::socket_type::rep));

    std::unique_ptr<IBCS_SOCKET_T> duplicateSocket{};
    EXPECT_EQ(
        IBCS_SOCKET_T::open(IBCS_RPC_SERVER, rpcEndpoint, duplicateSocket),
        IBCS_IO);
    EXPECT_FALSE(duplicateSocket);
    EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_STREAM_TX, rpcEndpoint, duplicateSocket),
              IBCS_IO);
    EXPECT_FALSE(duplicateSocket);
    EXPECT_EQ(serverSocket->closeNormal(), IBCS_OK);
    serverSocket.reset();

    IBCS_ENDPOINT_T streamEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> streamSocket{};
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, streamEndpoint, streamSocket), IBCS_OK);
    ASSERT_TRUE(streamSocket);
    EXPECT_EQ(EADDRINUSE,
              rawBindResult(streamEndpoint.sText, zmq::socket_type::push));

    std::unique_ptr<IBCS_SOCKET_T> duplicateStream{};
    EXPECT_EQ(
        IBCS_SOCKET_T::open(IBCS_STREAM_TX, streamEndpoint, duplicateStream),
        IBCS_IO);
    EXPECT_FALSE(duplicateStream);
    EXPECT_EQ(
        IBCS_SOCKET_T::open(IBCS_RPC_SERVER, streamEndpoint, duplicateStream),
        IBCS_IO);
    EXPECT_FALSE(duplicateStream);
    EXPECT_EQ(streamSocket->closeNormal(), IBCS_OK);
    streamSocket.reset();
}

/* Host-side roles connect and open offline without claiming the port. */
TEST(SocketOpen, ConnectRoles)
{
    IBCS_ENDPOINT_T clientEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> clientSocket{};
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, clientEndpoint, clientSocket),
              IBCS_OK);
    ASSERT_TRUE(clientSocket);
    EXPECT_EQ(0, rawBindResult(clientEndpoint.sText, zmq::socket_type::rep));
    EXPECT_EQ(clientSocket->closeNormal(), IBCS_OK);
    clientSocket.reset();

    IBCS_ENDPOINT_T rxEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> rxSocket{};
    ASSERT_EQ(openFresh(IBCS_STREAM_RX, rxEndpoint, rxSocket), IBCS_OK);
    ASSERT_TRUE(rxSocket);
    EXPECT_EQ(0, rawBindResult(rxEndpoint.sText, zmq::socket_type::push));
    EXPECT_EQ(rxSocket->closeNormal(), IBCS_OK);
    rxSocket.reset();
}

/* Complementary roles open on one endpoint for both RPC and stream pairs. */
TEST(SocketOpen, RolePairs)
{
    IBCS_ENDPOINT_T rpcEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> serverSocket{};
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, rpcEndpoint, serverSocket), IBCS_OK);
    std::unique_ptr<IBCS_SOCKET_T> clientSocket{};
    EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_RPC_CLIENT, rpcEndpoint, clientSocket),
              IBCS_OK);
    ASSERT_TRUE(clientSocket);
    EXPECT_EQ(clientSocket->closeNormal(), IBCS_OK);
    clientSocket.reset();
    EXPECT_EQ(serverSocket->closeNormal(), IBCS_OK);
    serverSocket.reset();

    IBCS_ENDPOINT_T streamEndpoint{};
    std::unique_ptr<IBCS_SOCKET_T> txSocket{};
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, streamEndpoint, txSocket), IBCS_OK);
    std::unique_ptr<IBCS_SOCKET_T> rxSocket{};
    EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_STREAM_RX, streamEndpoint, rxSocket),
              IBCS_OK);
    ASSERT_TRUE(rxSocket);
    EXPECT_EQ(rxSocket->closeNormal(), IBCS_OK);
    rxSocket.reset();
    EXPECT_EQ(txSocket->closeNormal(), IBCS_OK);
    txSocket.reset();
}

/* A bind failure against an occupied port rolls back without residue. */
TEST(SocketOpen, FailureRollback)
{
    IBCS_ENDPOINT_T endpoint{};
    ASSERT_TRUE(allocateLoopbackEndpoint(endpoint));
    zmq::socket_t blockerSocket(getContext(), zmq::socket_type::rep);
    blockerSocket.set(zmq::sockopt::linger, 0);
    blockerSocket.bind(endpoint.sText);

    std::unique_ptr<IBCS_SOCKET_T> failedSocket{};
    EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_RPC_SERVER, endpoint, failedSocket),
              IBCS_IO);
    EXPECT_FALSE(failedSocket);
    blockerSocket.close();

    /* Once the blocker closes, the failed open left no partial socket. */
    std::unique_ptr<IBCS_SOCKET_T> retrySocket{};
    EXPECT_EQ(openReleasedBind(IBCS_RPC_SERVER, endpoint, retrySocket),
              IBCS_OK);
    ASSERT_TRUE(retrySocket);
    EXPECT_EQ(retrySocket->closeNormal(), IBCS_OK);
    retrySocket.reset();
}

/* Destructor, failure close and normal close each release the endpoint. */
TEST(SocketOpen, CloseCleanup)
{
    IBCS_ENDPOINT_T endpoint{};
    std::unique_ptr<IBCS_SOCKET_T> firstSocket{};
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, endpoint, firstSocket), IBCS_OK);
    ASSERT_TRUE(firstSocket);
    firstSocket.reset();

    std::unique_ptr<IBCS_SOCKET_T> reboundSocket{};
    EXPECT_EQ(openReleasedBind(IBCS_STREAM_TX, endpoint, reboundSocket),
              IBCS_OK);
    ASSERT_TRUE(reboundSocket);
    reboundSocket->closeFailure();
    reboundSocket.reset();

    std::unique_ptr<IBCS_SOCKET_T> afterFailureSocket{};
    EXPECT_EQ(openReleasedBind(IBCS_STREAM_TX, endpoint, afterFailureSocket),
              IBCS_OK);
    ASSERT_TRUE(afterFailureSocket);
    EXPECT_EQ(afterFailureSocket->closeNormal(), IBCS_OK);
    afterFailureSocket.reset();
}

/* An unknown role is rejected with IO and keeps the endpoint unbound. */
TEST(SocketOpen, InvalidRole)
{
    IBCS_ENDPOINT_T endpoint{};
    ASSERT_TRUE(allocateLoopbackEndpoint(endpoint));
    std::unique_ptr<IBCS_SOCKET_T> socket{};
    const IBCS_ROLE_E invalidRole = static_cast<IBCS_ROLE_E>(0);
    EXPECT_EQ(IBCS_SOCKET_T::open(invalidRole, endpoint, socket), IBCS_IO);
    EXPECT_FALSE(socket);
    EXPECT_EQ(0, rawBindResult(endpoint.sText, zmq::socket_type::rep));
}
