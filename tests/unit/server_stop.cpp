/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        server_stop.cpp
 * Author:      IBCS Team
 * Description: Worker stop fault test.
 * History:     2026-12-24  T401  callback service contract.
 **********************************************************************/
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <string>

#include "channel.hpp"

/*
 * Function Name:    __wrap_write
 * Input:            fd - notification descriptor; bytes - token; length - size.
 * Output:           No bytes submitted.
 * Returns:          Simulated notification failure.
 * Description:      Only this test target overrides notification writes.
 */
extern "C" ssize_t __wrap_write(std::int32_t, const void *, std::size_t)
{
    errno = EIO;
    return -1;
}

namespace
{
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

/* A failed wakeup must still join an idle worker without a peer. */
TEST(ServerStop, FailedNotification)
{
    IBCS_CHANNEL_T *server = nullptr;
    const auto uri = allocateLoopbackEndpoint();
    const IBCS_CONFIG_T config = {IBCS_RPC_SERVER, uri.c_str(),
                                  IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(IBCS_OK, ibcsOpen(&server, &config));
    ASSERT_EQ(IBCS_OK, ibcsSetRequestHandler(
                           server,
                           [](const IBCS_INPUT_T *, IBCS_OUTPUT_T *, void *) {
                               return IBCS_IO;
                           },
                           nullptr));
    ASSERT_EQ(IBCS_OK, ibcsStartServer(server));
    EXPECT_EQ(IBCS_IO, ibcsClose(&server));
    EXPECT_EQ(nullptr, server);
}
}  // namespace
