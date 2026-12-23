/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        deps.cpp
 * Author:      IBCS Team
 * Description: Host dependency probe for CTest T001.
 * History:     2026-12-23  T001  initial cppzmq PUSH/PULL probe.
 *              2026-12-23  V0.3  align naming, comments and output style.
 **********************************************************************/
/*
 * Sends the three-byte payload over cppzmq PUSH/PULL on local TCP and checks
 * the received bytes. CTest T001 reuses this probe target.
 */
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <zmq.hpp>

namespace
{
/* Three-byte probe payload: 0x41, 0x00, 0x42. */
constexpr std::array<std::uint8_t, 3> IBCS_DEPS_PAYLOAD{0x41U, 0x00U, 0x42U};
/* Finite wait budget for the probe in milliseconds. */
constexpr auto IBCS_DEPS_TIMEOUT_MS = std::chrono::milliseconds(5000);
/* Single I/O thread and zero linger used by the probe sockets. */
constexpr std::int32_t IBCS_DEPS_IO_THREADS = 1;
constexpr std::int32_t IBCS_DEPS_LINGER_MS = 0;
/* Poll item count for the receive wait. */
constexpr std::uint32_t IBCS_DEPS_POLL_ITEMS = 1U;

}  // namespace

int main()
{
    try
    {
        /* Build both sockets on one local context and bind the receiver. */
        zmq::context_t context(IBCS_DEPS_IO_THREADS);
        zmq::socket_t pull(context, zmq::socket_type::pull);
        zmq::socket_t push(context, zmq::socket_type::push);
        pull.set(zmq::sockopt::linger, IBCS_DEPS_LINGER_MS);
        push.set(zmq::sockopt::linger, IBCS_DEPS_LINGER_MS);

        pull.bind("tcp://127.0.0.1:*");
        const std::string endpoint = pull.get(zmq::sockopt::last_endpoint);
        push.connect(endpoint);

        /* Send the fixed payload without waiting on the send side. */
        const auto sent =
            push.send(zmq::buffer(IBCS_DEPS_PAYLOAD), zmq::send_flags::none);
        if (!sent.has_value() || *sent != IBCS_DEPS_PAYLOAD.size())
        {
            std::cerr << "[deps.cpp] probe failed: send did not complete\n";
            return 1;
        }

        /* Wait for the payload to become readable within the budget. */
        std::array<zmq::pollitem_t, IBCS_DEPS_POLL_ITEMS> items{
            {zmq::pollitem_t{pull.handle(), 0, ZMQ_POLLIN, 0}}};
        const std::int32_t ready =
            static_cast<std::int32_t>(zmq::poll(items, IBCS_DEPS_TIMEOUT_MS));
        if (0 == ready)
        {
            std::cerr
                << "[deps.cpp] probe failed: timeout waiting for payload\n";
            return 1;
        }

        /* Receive one complete frame and verify its length and bytes. */
        zmq::message_t received{};
        const auto got = pull.recv(received, zmq::recv_flags::none);
        if (!got.has_value() || *got != IBCS_DEPS_PAYLOAD.size() ||
            received.size() != IBCS_DEPS_PAYLOAD.size())
        {
            std::cerr << "[deps.cpp] probe failed: received " << received.size()
                      << " bytes\n";
            return 1;
        }
        const std::uint8_t *bytes = received.data<std::uint8_t>();
        if (IBCS_DEPS_PAYLOAD[0] != bytes[0] ||
            IBCS_DEPS_PAYLOAD[1] != bytes[1] ||
            IBCS_DEPS_PAYLOAD[2] != bytes[2])
        {
            std::cerr << "[deps.cpp] probe failed: payload mismatch\n";
            return 1;
        }
        std::cout << "[deps.cpp] probe ok: 41 00 42 via " << endpoint << "\n";
        return 0;
    }
    catch (const zmq::error_t &error)
    {
        std::cerr << "[deps.cpp] probe failed: zmq error " << error.num()
                  << ": " << error.what() << "\n";
        return 1;
    }
}
