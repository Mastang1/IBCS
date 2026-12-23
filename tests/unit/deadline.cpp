/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        deadline.cpp
 * Author:      IBCS Team
 * Description: Unit tests for M5 monotonic wait budget arithmetic.
 * History:     2026-12-23  T004  initial deadline tests.
 **********************************************************************/
/*
 * Tests validate zero budgets, ceiling rounding, saturated deadlines and
 * repeated slices against injected monotonic timestamps.
 */
#include "deadline.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

namespace
{
using ibcs::internal::IBCS_DEADLINE_T;

/* Largest signed 32-bit millisecond value, used as the clamp bound. */
constexpr std::int32_t IBCS_TEST_REMAIN_MS_MAX =
    std::numeric_limits<std::int32_t>::max();
/* Largest unsigned 64-bit nanosecond value, used as the saturated bound. */
constexpr std::uint64_t IBCS_TEST_NS_MAX =
    std::numeric_limits<std::uint64_t>::max();
/* Largest unsigned 32-bit timeout value. */
constexpr std::uint32_t IBCS_TEST_TIMEOUT_MS_MAX =
    std::numeric_limits<std::uint32_t>::max();
/* Number of injected timestamps used by the interrupted-slice test. */
constexpr std::uint32_t IBCS_TEST_SLICE_COUNT = 7U;
}  // namespace

/* Remaining milliseconds round up and clamp, using the same deadline. */
TEST(IBCS_DEADLINE_T, Slice)
{
    EXPECT_EQ(IBCS_DEADLINE_T(0U, 100U).remainingMs(70000000U), 30);
    EXPECT_EQ(IBCS_DEADLINE_T(0U, IBCS_TEST_TIMEOUT_MS_MAX).remainingMs(0U),
              IBCS_TEST_REMAIN_MS_MAX);

    const IBCS_DEADLINE_T budget(0U, 100U);
    EXPECT_FALSE(budget.immediate());
    EXPECT_FALSE(budget.expired(0U));
    EXPECT_EQ(budget.remainingMs(0U), 100);
    EXPECT_EQ(budget.remainingMs(1U), 100);
    EXPECT_EQ(budget.remainingMs(25000000U), 75);
    EXPECT_EQ(budget.remainingMs(70000000U), 30);
    EXPECT_EQ(budget.remainingMs(99999999U), 1);
    EXPECT_FALSE(budget.expired(99999999U));
    EXPECT_EQ(budget.remainingMs(100000000U), 0);
    EXPECT_TRUE(budget.expired(100000000U));
    EXPECT_EQ(budget.remainingMs(150000000U), 0);
    EXPECT_TRUE(budget.expired(150000000U));
}

/* Repeated slices and interrupted waits keep one shared deadline. */
TEST(IBCS_DEADLINE_T, InterruptedSlices)
{
    const IBCS_DEADLINE_T budget(1000000000U, 50U);
    const std::uint64_t points[IBCS_TEST_SLICE_COUNT] = {
        1000000000U, 1000000001U, 1010000000U, 1025000000U,
        1049999999U, 1050000000U, 1100000000U};
    const std::int32_t expected[IBCS_TEST_SLICE_COUNT] = {50, 50, 40, 25,
                                                          1,  0,  0};
    std::int32_t previous = 50;
    for (std::uint32_t i = 0U; i < IBCS_TEST_SLICE_COUNT; ++i)
    {
        SCOPED_TRACE(points[i]);
        const std::int32_t remaining = budget.remainingMs(points[i]);
        EXPECT_EQ(remaining, expected[i]);
        EXPECT_LE(remaining, previous);
        EXPECT_EQ(budget.expired(points[i]), 0 == remaining);
        previous = remaining;
    }
}

/* Explicit zero budget is immediate while an expired positive one is not. */
TEST(IBCS_DEADLINE_T, ZeroBudget)
{
    const IBCS_DEADLINE_T zero(500U, 0U);
    EXPECT_TRUE(zero.immediate());
    EXPECT_TRUE(zero.expired(500U));
    EXPECT_EQ(zero.remainingMs(500U), 0);
    EXPECT_TRUE(zero.expired(501U));
    EXPECT_EQ(zero.remainingMs(501U), 0);

    const IBCS_DEADLINE_T positive(500U, 1U);
    EXPECT_FALSE(positive.immediate());
    EXPECT_FALSE(positive.expired(500U));
    EXPECT_EQ(positive.remainingMs(500U), 1);
    EXPECT_FALSE(positive.expired(1000499U));
    EXPECT_EQ(positive.remainingMs(1000499U), 1);
    EXPECT_TRUE(positive.expired(1000500U));
    EXPECT_EQ(positive.remainingMs(1000500U), 0);
    EXPECT_FALSE(positive.immediate());

    const IBCS_DEADLINE_T clockZero(0U);
    EXPECT_TRUE(clockZero.immediate());
    EXPECT_TRUE(clockZero.expired(IBCS_DEADLINE_T::nowNs()));
    EXPECT_EQ(clockZero.remainingMs(IBCS_DEADLINE_T::nowNs()), 0);
}

/* Saturating addition keeps deadlines near UINT64_MAX from wrapping. */
TEST(IBCS_DEADLINE_T, Saturate)
{
    const std::uint64_t start = IBCS_TEST_NS_MAX - 5U;
    const IBCS_DEADLINE_T budget(start, 100U);
    EXPECT_FALSE(budget.immediate());
    EXPECT_FALSE(budget.expired(start));
    EXPECT_EQ(budget.remainingMs(start), 1);
    EXPECT_FALSE(budget.expired(IBCS_TEST_NS_MAX - 1U));
    EXPECT_EQ(budget.remainingMs(IBCS_TEST_NS_MAX - 1U), 1);
    EXPECT_TRUE(budget.expired(IBCS_TEST_NS_MAX));
    EXPECT_EQ(budget.remainingMs(IBCS_TEST_NS_MAX), 0);

    const IBCS_DEADLINE_T huge(0U, IBCS_TEST_TIMEOUT_MS_MAX);
    EXPECT_FALSE(huge.expired(0U));
    EXPECT_EQ(huge.remainingMs(0U), IBCS_TEST_REMAIN_MS_MAX);
    EXPECT_EQ(huge.remainingMs(1U), IBCS_TEST_REMAIN_MS_MAX);
}

/* Real steady_clock conversion is non-decreasing and usable directly. */
TEST(IBCS_DEADLINE_T, MonotonicNow)
{
    const std::uint64_t first = IBCS_DEADLINE_T::nowNs();
    const std::uint64_t second = IBCS_DEADLINE_T::nowNs();
    EXPECT_LE(first, second);

    const IBCS_DEADLINE_T budget(60000U);
    EXPECT_FALSE(budget.immediate());
    EXPECT_FALSE(budget.expired(IBCS_DEADLINE_T::nowNs()));
    const std::int32_t remaining = budget.remainingMs(IBCS_DEADLINE_T::nowNs());
    EXPECT_GT(remaining, 0);
    EXPECT_LE(remaining, 60000);
}
