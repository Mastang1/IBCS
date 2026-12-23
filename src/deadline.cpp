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
 * Description: Monotonic wait budget arithmetic with saturation.
 * History:     2026-12-23  T004  initial M5 deadline implementation.
 **********************************************************************/
#include "deadline.hpp"

#include <chrono>
#include <limits>

namespace
{
/* Nanoseconds in one millisecond. */
constexpr std::uint64_t IBCS_DEADLINE_NS_PER_MS = 1000000ULL;
/* Largest remaining millisecond value returned as a positive int32. */
constexpr std::uint64_t IBCS_DEADLINE_REMAIN_MS_MAX =
    static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());

/*
 * Function Name:    saturatingAdd
 * Input:            baseNs - base nanosecond timestamp;
 *                   deltaNs - non-negative nanosecond increment.
 * Output:           none
 * Returns:          baseNs + deltaNs, or UINT64_MAX on overflow.
 * Description:      Add two nanosecond values without wrapping.
 */
std::uint64_t saturatingAdd(std::uint64_t baseNs,
                            std::uint64_t deltaNs) noexcept
{
    if (baseNs > (std::numeric_limits<std::uint64_t>::max() - deltaNs))
    {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return baseNs + deltaNs;
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    IBCS_DEADLINE_T
 * Input:            timeoutMs - wait budget in milliseconds.
 * Output:           none
 * Returns:          none
 * Description:      Create a budget starting at the current monotonic clock.
 */
IBCS_DEADLINE_T::IBCS_DEADLINE_T(std::uint32_t timeoutMs) noexcept
    : IBCS_DEADLINE_T(nowNs(), timeoutMs)
{}

/*
 * Function Name:    IBCS_DEADLINE_T
 * Input:            nowNs - explicit start time in nanoseconds;
 *                   timeoutMs - wait budget in milliseconds.
 * Output:           none
 * Returns:          none
 * Description:      Create a budget from an explicit start time, saturating
 *                   the deadline at UINT64_MAX.
 */
IBCS_DEADLINE_T::IBCS_DEADLINE_T(std::uint64_t nowNs,
                                 std::uint32_t timeoutMs) noexcept
    : deadlineNs(saturatingAdd(nowNs, static_cast<std::uint64_t>(timeoutMs) *
                                          IBCS_DEADLINE_NS_PER_MS)),
      immediateOnly(0U == timeoutMs)
{}

/*
 * Function Name:    immediate
 * Input:            none
 * Output:           none
 * Returns:          True when the budget was created with timeoutMs == 0.
 * Description:      Distinguish an explicit zero budget from an expired
 *                   positive budget.
 */
bool IBCS_DEADLINE_T::immediate() const noexcept
{
    return immediateOnly;
}

/*
 * Function Name:    expired
 * Input:            nowNs - current monotonic time in nanoseconds.
 * Output:           none
 * Returns:          True when nowNs has reached or passed the deadline.
 * Description:      Compare the current timestamp with the deadline.
 */
bool IBCS_DEADLINE_T::expired(std::uint64_t nowNs) const noexcept
{
    return nowNs >= deadlineNs;
}

/*
 * Function Name:    remainingMs
 * Input:            nowNs - current monotonic time in nanoseconds.
 * Output:           none
 * Returns:          Remaining milliseconds rounded up, clamped to INT32_MAX,
 *                   or 0 when expired.
 * Description:      Compute the remaining budget after comparing with the
 *                   deadline; divide first, then round up by the remainder.
 */
std::int32_t IBCS_DEADLINE_T::remainingMs(std::uint64_t nowNs) const noexcept
{
    if (nowNs >= deadlineNs)
    {
        return 0;
    }

    const std::uint64_t remainingNs = deadlineNs - nowNs;
    std::uint64_t msRemaining = remainingNs / IBCS_DEADLINE_NS_PER_MS;
    if (0U != (remainingNs % IBCS_DEADLINE_NS_PER_MS))
    {
        ++msRemaining;
    }
    if (msRemaining > IBCS_DEADLINE_REMAIN_MS_MAX)
    {
        msRemaining = IBCS_DEADLINE_REMAIN_MS_MAX;
    }
    return static_cast<std::int32_t>(msRemaining);
}

/*
 * Function Name:    nowNs
 * Input:            none
 * Output:           none
 * Returns:          Current steady_clock time in nanoseconds.
 * Description:      Convert the monotonic steady_clock to nanoseconds.
 */
std::uint64_t IBCS_DEADLINE_T::nowNs() noexcept
{
    const std::chrono::nanoseconds elapsed =
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch());
    const std::int64_t count = elapsed.count();
    if (count <= 0)
    {
        return 0U;
    }
    return static_cast<std::uint64_t>(count);
}

}  // namespace ibcs::internal
