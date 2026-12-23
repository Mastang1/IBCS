/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        wire.cpp
 * Author:      IBCS Team
 * Description: Unit tests for the test-only scenario event wire fixture.
 * History:     2026-12-23  T018  initial scenario event wire tests.
 **********************************************************************/
/*
 * Tests verify the 46-byte network-order scenario header, exact payload
 * round trips including embedded zero bytes, and rejection of truncated
 * headers, forged lengths and overflowing length fields.
 */
#include "scenarios/wire.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace
{
using ibcstest::Bytes;
using ibcstest::decode;
using ibcstest::encode;
using ibcstest::Event;
using ibcstest::IBCS_SCENARIO_HEADER_BYTES;
using ibcstest::sameScenarioEvent;

/* Fill every event field with distinct values and a zero-bearing payload. */
Event makeSampleEvent()
{
    Event event{};
    event.kind = 0x12U;
    event.status = 0x34U;
    event.op = 0x0102030405060708ULL;
    event.instance = 0x1112131415161718ULL;
    event.run = 0x2122232425262728ULL;
    event.source = 0x3132333435363738ULL;
    event.seq = 0x4142434445464748ULL;
    event.data = {0x41U, 0x00U, 0xFFU, 0x42U};
    return event;
}

/* Check two events carry identical fixed fields and payload. */
bool sameEvent(const Event &left, const Event &right)
{
    return sameScenarioEvent(left, right);
}
}  // namespace

/* Wire fixture encodes, round-trips and rejects malformed frames. */
TEST(Fixture, Decode)
{
    const Event in = makeSampleEvent();
    const Bytes encoded = encode(in);
    ASSERT_EQ(
        encoded.size(),
        static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) + in.data.size());

    /* The fixed header must carry every field in network byte order. */
    const Bytes expected = {
        0x12U, 0x34U, 0x01U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U, 0x07U, 0x08U,
        0x11U, 0x12U, 0x13U, 0x14U, 0x15U, 0x16U, 0x17U, 0x18U, 0x21U, 0x22U,
        0x23U, 0x24U, 0x25U, 0x26U, 0x27U, 0x28U, 0x31U, 0x32U, 0x33U, 0x34U,
        0x35U, 0x36U, 0x37U, 0x38U, 0x41U, 0x42U, 0x43U, 0x44U, 0x45U, 0x46U,
        0x47U, 0x48U, 0x00U, 0x00U, 0x00U, 0x04U, 0x41U, 0x00U, 0xFFU, 0x42U};
    EXPECT_EQ(encoded, expected);

    Event out{};
    Bytes truncated(encoded.begin(),
                    encoded.begin() + IBCS_SCENARIO_HEADER_BYTES - 1U);
    EXPECT_FALSE(decode(truncated, out));
    ASSERT_TRUE(decode(encode(in), out));
    EXPECT_EQ(out.data, in.data);
    EXPECT_TRUE(sameEvent(out, in));

    /* A forged data_len one byte larger than the remainder is rejected. */
    Event unchanged{};
    unchanged.op = 0xDEADBEEFULL;
    const Event saved = unchanged;
    Bytes forged = encoded;
    forged[45] = 0x05U;
    EXPECT_FALSE(decode(forged, unchanged));
    EXPECT_EQ(unchanged.op, 0xDEADBEEFULL);

    /* Truncated headers and bodies are rejected without partial output. */
    const Bytes empty;
    EXPECT_FALSE(decode(empty, unchanged));
    Bytes shortHeader(encoded.begin(), encoded.begin() + 10U);
    EXPECT_FALSE(decode(shortHeader, unchanged));
    Bytes shortBody = encoded;
    shortBody.pop_back();
    EXPECT_FALSE(decode(shortBody, unchanged));
    Bytes trailing = encoded;
    trailing.push_back(0x5AU);
    EXPECT_FALSE(decode(trailing, unchanged));

    /* Overflowing dimensions never wrap into an accepted frame. */
    Bytes maxDimension(IBCS_SCENARIO_HEADER_BYTES, 0U);
    maxDimension[42] = 0xFFU;
    maxDimension[43] = 0xFFU;
    maxDimension[44] = 0xFFU;
    maxDimension[45] = 0xFFU;
    EXPECT_FALSE(decode(maxDimension, unchanged));
    Bytes wrapDimension(IBCS_SCENARIO_HEADER_BYTES, 0U);
    wrapDimension[42] = 0xFFU;
    wrapDimension[43] = 0xFFU;
    wrapDimension[44] = 0xFFU;
    wrapDimension[45] = 0xD6U;
    EXPECT_FALSE(decode(wrapDimension, unchanged));
    EXPECT_TRUE(sameEvent(unchanged, saved));

    /* All-zero fields and an empty payload round-trip as a 46-byte frame. */
    Event zeros{};
    const Bytes zeroFrame = encode(zeros);
    EXPECT_EQ(zeroFrame.size(),
              static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES));
    Event decodedZeros{};
    decodedZeros.kind = 0xFFU;
    ASSERT_TRUE(decode(zeroFrame, decodedZeros));
    EXPECT_TRUE(sameEvent(decodedZeros, zeros));
}
