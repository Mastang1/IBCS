/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        deadline.hpp
 * Author:      IBCS Team
 * Description: Internal M5 monotonic wait budget.
 * History:     2026-12-23  T004  initial deadline interface.
 **********************************************************************/
#ifndef IBCS_SRC_DEADLINE_HPP
#define IBCS_SRC_DEADLINE_HPP

#include <cstdint>

namespace ibcs::internal
{
/*
 * Single monotonic wait budget with a saturated deadline.
 */
class IBCS_DEADLINE_T
{
public:
    /*
     * Create a budget from the current monotonic clock; timeoutMs == 0
     * performs one immediate attempt.
     */
    explicit IBCS_DEADLINE_T(std::uint32_t timeoutMs) noexcept;

    /*
     * Create a budget from an explicit start time for internal tests;
     * this constructor does not read the real clock.
     */
    IBCS_DEADLINE_T(std::uint64_t nowNs, std::uint32_t timeoutMs) noexcept;

    /* Return true when the budget was created with timeoutMs == 0. */
    bool immediate() const noexcept;

    /* Return true when nowNs has reached or passed the deadline. */
    bool expired(std::uint64_t nowNs) const noexcept;

    /*
     * Return 0 when expired, otherwise remaining milliseconds rounded up
     * and clamped to INT32_MAX.
     */
    std::int32_t remainingMs(std::uint64_t nowNs) const noexcept;

    /* Convert steady_clock to nanoseconds. */
    static std::uint64_t nowNs() noexcept;

private:
    std::uint64_t deadlineNs; /* Saturated monotonic deadline in ns. */
    bool immediateOnly;       /* True when timeoutMs was explicitly 0. */
};

}  // namespace ibcs::internal

#endif  // IBCS_SRC_DEADLINE_HPP
