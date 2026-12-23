/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ports.cpp
 * Author:      IBCS Team
 * Description: Test-only local loopback port allocation implementation.
 * History:     2026-12-23  T006  initial port allocation helper.
 **********************************************************************/
#include "ports.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>

namespace
{
/* Maximum number of decimal digits in a 16-bit TCP port. */
constexpr std::uint32_t IBCS_TEST_PORT_DIGITS_MAX = 5U;
}  // namespace

namespace ibcstest
{
/*
 * Function Name:    allocateLoopbackPort
 * Input:            none
 * Output:           port - nonzero TCP port assigned by the OS on loopback.
 * Returns:          True when an ephemeral loopback port was obtained.
 * Description:      Bind a temporary TCP socket to 127.0.0.1:0, read the
 *                   assigned port, then close the temporary socket.
 */
bool allocateLoopbackPort(std::uint16_t &port) noexcept
{
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0)
    {
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(0);
    if (::bind(socketFd, reinterpret_cast<sockaddr *>(&address),
               sizeof(address)) != 0)
    {
        static_cast<void>(::close(socketFd));
        return false;
    }

    sockaddr_in assigned{};
    socklen_t assignedLength = sizeof(assigned);
    if (::getsockname(socketFd, reinterpret_cast<sockaddr *>(&assigned),
                      &assignedLength) != 0)
    {
        static_cast<void>(::close(socketFd));
        return false;
    }

    const std::uint16_t selectedPort = ntohs(assigned.sin_port);
    const int closeResult = ::close(socketFd);
    if ((0 != closeResult) || (0U == selectedPort))
    {
        return false;
    }
    port = selectedPort;
    return true;
}

/*
 * Function Name:    formatLoopbackEndpoint
 * Input:            port - TCP port in 1..65535;
 *                   capacity - destination buffer size in bytes.
 * Output:           text - NUL-terminated tcp://127.0.0.1:<port> text.
 * Returns:          True when the text fit into text.
 * Description:      Format the canonical loopback endpoint into a fixed
 *                   buffer without dynamic allocation.
 */
bool formatLoopbackEndpoint(std::uint16_t port, char *text,
                            std::uint32_t capacity) noexcept
{
    constexpr char prefix[] = "tcp://127.0.0.1:";
    constexpr std::uint32_t prefixLen =
        static_cast<std::uint32_t>(sizeof(prefix) - 1U);
    char digits[IBCS_TEST_PORT_DIGITS_MAX] = {};
    std::uint32_t digitCount = 0U;
    std::uint32_t value = static_cast<std::uint32_t>(port);
    while (value > 0U)
    {
        if (digitCount >= IBCS_TEST_PORT_DIGITS_MAX)
        {
            return false;
        }
        digits[digitCount] = static_cast<char>('0' + (value % 10U));
        value /= 10U;
        ++digitCount;
    }
    if ((nullptr == text) || (0U == digitCount) ||
        ((prefixLen + digitCount + 1U) > capacity))
    {
        return false;
    }

    for (std::uint32_t i = 0U; i < prefixLen; ++i)
    {
        text[i] = prefix[i];
    }
    for (std::uint32_t i = 0U; i < digitCount; ++i)
    {
        text[prefixLen + i] = digits[digitCount - 1U - i];
    }
    text[prefixLen + digitCount] = '\0';
    return true;
}

/*
 * Function Name:    allocateEndpointText
 * Input:            capacity - destination buffer size in bytes.
 * Output:           text - formatted loopback endpoint text;
 *                   port - TCP port assigned by the OS.
 * Returns:          True when a port was allocated and formatted.
 * Description:      Allocate one ephemeral loopback port and format its
 *                   canonical endpoint text.
 */
bool allocateEndpointText(char *text, std::uint32_t capacity,
                          std::uint16_t &port) noexcept
{
    std::uint16_t selectedPort = 0U;
    if (!allocateLoopbackPort(selectedPort))
    {
        return false;
    }
    if (!formatLoopbackEndpoint(selectedPort, text, capacity))
    {
        return false;
    }
    port = selectedPort;
    return true;
}

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           endpoint - validated fixed-buffer loopback endpoint.
 * Returns:          True when a canonical endpoint was allocated.
 * Description:      Allocate a free loopback port and parse its endpoint.
 */
bool allocateLoopbackEndpoint(
    ibcs::internal::IBCS_ENDPOINT_T &endpoint) noexcept
{
    char text[ibcs::internal::IBCS_ENDPOINT_MAX_LEN] = {};
    std::uint16_t port = 0U;
    if (!allocateEndpointText(text, ibcs::internal::IBCS_ENDPOINT_MAX_LEN,
                              port))
    {
        return false;
    }
    return ibcs::internal::parseEndpoint(text, endpoint);
}

}  // namespace ibcstest
