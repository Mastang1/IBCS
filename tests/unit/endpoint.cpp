/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        endpoint.cpp
 * Author:      IBCS Team
 * Description: Unit tests for M4 endpoint parsing and copying.
 * History:     2026-12-23  T003  initial endpoint tests.
 **********************************************************************/
/*
 * Tests validate canonical IPv4 endpoint parsing, fixed-buffer copying and
 * rejection of malformed addresses without modifying the output.
 */
#include "endpoint.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>

namespace
{
using ibcs::internal::IBCS_ENDPOINT_MAX_LEN;
using ibcs::internal::IBCS_ENDPOINT_T;
using ibcs::internal::parseEndpoint;

/* Fill the output buffer with a known sentinel byte. */
void fillSentinel(IBCS_ENDPOINT_T &endpoint) noexcept
{
    for (std::uint32_t i = 0U; i < IBCS_ENDPOINT_MAX_LEN; ++i)
    {
        endpoint.sText[i] = static_cast<char>(0xA5);
    }
}

/* Snapshot the fixed endpoint buffer for byte-by-byte comparison. */
std::array<char, IBCS_ENDPOINT_MAX_LEN> snapshot(
    const IBCS_ENDPOINT_T &endpoint) noexcept
{
    std::array<char, IBCS_ENDPOINT_MAX_LEN> bytes{};
    for (std::uint32_t i = 0U; i < IBCS_ENDPOINT_MAX_LEN; ++i)
    {
        bytes[i] = endpoint.sText[i];
    }
    return bytes;
}

/* Return true when the endpoint buffer still matches the saved bytes. */
bool unchanged(const IBCS_ENDPOINT_T &endpoint,
               const std::array<char, IBCS_ENDPOINT_MAX_LEN> &saved) noexcept
{
    for (std::uint32_t i = 0U; i < IBCS_ENDPOINT_MAX_LEN; ++i)
    {
        if (endpoint.sText[i] != saved[i])
        {
            return false;
        }
    }
    return true;
}
}  // namespace

/* Valid endpoint is copied into an independent fixed buffer. */
TEST(IBCS_ENDPOINT_T, Copy)
{
    IBCS_ENDPOINT_T endpoint{};
    char text[] = "tcp://223.255.255.254:65535";
    ASSERT_TRUE(parseEndpoint(text, endpoint));
    EXPECT_STREQ(endpoint.sText, "tcp://223.255.255.254:65535");
    EXPECT_NE(endpoint.sText, text);
    EXPECT_EQ('\0', endpoint.sText[27]);
    const std::array<char, IBCS_ENDPOINT_MAX_LEN> saved = snapshot(endpoint);

    /* Overwriting the caller text must not change the copied endpoint. */
    std::memset(text, 'X', sizeof(text) - 1U);
    text[sizeof(text) - 1U] = '\0';
    EXPECT_TRUE(unchanged(endpoint, saved));

    /* A rejected endpoint must leave every output byte unchanged. */
    EXPECT_FALSE(parseEndpoint("tcp://010.0.0.1:80", endpoint));
    EXPECT_TRUE(unchanged(endpoint, saved));
}

/* Malformed or reserved endpoint texts are rejected without side effects. */
TEST(IBCS_ENDPOINT_T, RejectTable)
{
    const char *const cases[] = {
        "",
        "tcp://",
        "tcp://0.0.0.1:80",
        "tcp://224.0.0.1:80",
        "tcp://224.255.255.255:65535",
        "tcp://239.1.1.1:80",
        "tcp://255.255.255.255:65535",
        "tcp://*:5555",
        "tcp://0.0.0.0:5555",
        "tcp://localhost:5555",
        "tcp://[::1]:5555",
        "tcp://::1:5555",
        "tcp://1.2.3.256:80",
        "tcp://1.2.3.4:0",
        "tcp://1.2.3.4:080",
        "tcp://1.2.3.4:00080",
        "tcp://1.2.3.4:65536",
        "tcp://1.2.3.4:123456",
        "tcp://010.0.0.1:80",
        "tcp://01.2.3.4:80",
        "tcp://1.02.3.4:80",
        "tcp://1.2.03.4:80",
        "tcp://1.2.3.04:80",
        "tcp://1.2.3:80",
        "tcp://1.2.3.4.5:80",
        "tcp://1..3.4:80",
        "tcp://1.2.3.4",
        "tcp://1.2.3.4:",
        "tcp://1.2.3.4:80x",
        "tcp://1.2.3.4:80 ",
        " tcp://1.2.3.4:80",
        "TCP://1.2.3.4:80",
        "tcp:/1.2.3.4:80",
        "source_endpoint",
        "tcp://1.2.3.4:+80",
        "tcp://1.2.3.4:-80",
        "tcp://1.2.3.4:80/extra",
        "tcp://1.2.3.4:80\n",
        "tcp://1.2.3.4:655351",
        "tcp://223.255.255.254:655350",
        "tcp://1.2.3.4.:80",
        "tcp://1.2.3.4:65535abc",
        "tcp://1.2.3.4:6 5",
        "tcp://1 .2.3.4:80",
    };
    for (const char *entry : cases)
    {
        IBCS_ENDPOINT_T endpoint{};
        fillSentinel(endpoint);
        const std::array<char, IBCS_ENDPOINT_MAX_LEN> saved =
            snapshot(endpoint);
        SCOPED_TRACE(entry);
        EXPECT_FALSE(parseEndpoint(entry, endpoint));
        EXPECT_TRUE(unchanged(endpoint, saved));
    }

    /* Input without a terminator within the inspected bytes is rejected. */
    std::array<char, IBCS_ENDPOINT_MAX_LEN + 8U> unterminated{};
    unterminated.fill('t');
    IBCS_ENDPOINT_T endpoint{};
    fillSentinel(endpoint);
    const std::array<char, IBCS_ENDPOINT_MAX_LEN> saved = snapshot(endpoint);
    EXPECT_FALSE(parseEndpoint(unterminated.data(), endpoint));
    EXPECT_TRUE(unchanged(endpoint, saved));
}

/* Canonical IPv4 endpoints including loopback and boundary values pass. */
TEST(IBCS_ENDPOINT_T, AcceptTable)
{
    const char *const cases[] = {
        "tcp://127.0.0.1:1",           "tcp://127.0.0.1:65535",
        "tcp://127.255.255.254:5555",  "tcp://1.2.3.4:80",
        "tcp://10.0.0.255:65535",      "tcp://172.16.0.1:55555",
        "tcp://192.168.1.255:80",      "tcp://1.0.0.0:1",
        "tcp://223.0.0.1:1",           "tcp://223.255.255.254:65535",
        "tcp://223.255.255.255:12345",
    };
    for (const char *entry : cases)
    {
        IBCS_ENDPOINT_T endpoint{};
        fillSentinel(endpoint);
        SCOPED_TRACE(entry);
        ASSERT_TRUE(parseEndpoint(entry, endpoint));
        EXPECT_STREQ(endpoint.sText, entry);
        EXPECT_NE(endpoint.sText, entry);
        EXPECT_EQ('\0', endpoint.sText[std::strlen(entry)]);
    }
}
