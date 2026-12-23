/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        config.cpp
 * Author:      IBCS Team
 * Description: Explicit zero override compile unit for T002.
 * History:     2026-12-23  T002  initial zero override test.
 *              2026-12-23  V0.3  align names, comments and style.
 **********************************************************************/
/*
 * This unit is compiled only in the explicit zero override build configured
 * with -DIBCS_RESULT_PREFER_LATEST=0 and -DIBCS_DEFAULT_TIMEOUT_MS=0; its
 * static assertions verify that CMake propagated those definitions.
 */
#include "config.hpp"

#include <gtest/gtest.h>

#include "ibcs.h"

namespace
{
/* Compile-time checks for the propagated override values and M7 view. */
static_assert(IBCS_RESULT_PREFER_LATEST == 0, "RESULT_PREFER_LATEST must be 0");
static_assert(IBCS_DEFAULT_TIMEOUT_MS == 0, "DEFAULT_TIMEOUT_MS must be 0");
static_assert(ibcs::internal::IBCS_CONFIG_MAX_MESSAGE_BYTES ==
                  static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES),
              "IBCS_CONFIG_MAX_MESSAGE_BYTES mismatch");
static_assert(ibcs::internal::IBCS_CONFIG_SNDHWM ==
                  static_cast<std::uint32_t>(IBCS_SNDHWM),
              "IBCS_CONFIG_SNDHWM mismatch");
static_assert(ibcs::internal::IBCS_CONFIG_RCVHWM ==
                  static_cast<std::uint32_t>(IBCS_RCVHWM),
              "IBCS_CONFIG_RCVHWM mismatch");

}  // namespace

/* Verify that explicit zero overrides reach both languages and the M7 view. */
TEST(Config, ZeroOverride)
{
    static_assert(IBCS_RESULT_PREFER_LATEST == 0);
    static_assert(IBCS_DEFAULT_TIMEOUT_MS == 0);

    EXPECT_EQ(static_cast<std::uint32_t>(
                  ibcs::internal::IBCS_CONFIG_MAX_MESSAGE_BYTES),
              static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES));
    EXPECT_EQ(static_cast<std::uint32_t>(ibcs::internal::IBCS_CONFIG_SNDHWM),
              static_cast<std::uint32_t>(IBCS_SNDHWM));
    EXPECT_EQ(static_cast<std::uint32_t>(ibcs::internal::IBCS_CONFIG_RCVHWM),
              static_cast<std::uint32_t>(IBCS_RCVHWM));
}
