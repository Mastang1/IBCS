/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ports.hpp
 * Author:      IBCS Team
 * Description: Test-only local loopback port allocation declarations.
 * History:     2026-12-23  T006  initial port allocation helper.
 **********************************************************************/
#ifndef IBCS_TESTS_SUPPORT_PORTS_HPP
#define IBCS_TESTS_SUPPORT_PORTS_HPP

#include <cstdint>

#include "endpoint.hpp"

namespace ibcstest
{
/* Bounded attempts when a fresh port races with another local binder. */
inline constexpr std::uint32_t IBCS_TEST_PORT_ATTEMPTS = 16U;

/*
 * Function Name:    allocateLoopbackPort
 * Input:            none
 * Output:           port - nonzero TCP port assigned by the OS on loopback.
 * Returns:          True when an ephemeral loopback port was obtained.
 * Description:      Bind a temporary TCP socket to 127.0.0.1:0, read the
 *                   assigned port, then close the temporary socket.
 */
bool allocateLoopbackPort(std::uint16_t &port) noexcept;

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
                            std::uint32_t capacity) noexcept;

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
                          std::uint16_t &port) noexcept;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           endpoint - validated fixed-buffer loopback endpoint.
 * Returns:          True when a canonical endpoint was allocated.
 * Description:      Allocate a free loopback port and parse its endpoint.
 */
bool allocateLoopbackEndpoint(
    ibcs::internal::IBCS_ENDPOINT_T &endpoint) noexcept;

}  // namespace ibcstest

#endif  // IBCS_TESTS_SUPPORT_PORTS_HPP
