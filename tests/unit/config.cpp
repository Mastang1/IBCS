// T002：显式 0 覆盖的专用编译单元。
// 仅在以 -DIBCS_RESULT_PREFER_LATEST=0 -DIBCS_DEFAULT_TIMEOUT_MS=0 配置的覆盖构建中
// 编译，核对缓存覆盖经 CMake 传播到编译定义并在预处理与类型断言中生效。
#include "config.hpp"

#include <gtest/gtest.h>

#include "ibcs.h"

namespace {

static_assert(IBCS_RESULT_PREFER_LATEST == 0, "RESULT_PREFER_LATEST must be 0");
static_assert(IBCS_DEFAULT_TIMEOUT_MS == 0, "DEFAULT_TIMEOUT_MS must be 0");
static_assert(ibcs::internal::kMaxMessageBytes == static_cast<std::size_t>(IBCS_MAX_MESSAGE_BYTES),
              "kMaxMessageBytes mismatch");
static_assert(ibcs::internal::kSndHwm == static_cast<int>(IBCS_SNDHWM), "kSndHwm mismatch");
static_assert(ibcs::internal::kRcvHwm == static_cast<int>(IBCS_RCVHWM), "kRcvHwm mismatch");

}  // namespace

TEST(Config, ZeroOverride) {
    static_assert(IBCS_RESULT_PREFER_LATEST == 0);
    static_assert(IBCS_DEFAULT_TIMEOUT_MS == 0);

    EXPECT_EQ(ibcs::internal::kMaxMessageBytes, static_cast<std::size_t>(IBCS_MAX_MESSAGE_BYTES));
    EXPECT_EQ(ibcs::internal::kSndHwm, static_cast<int>(IBCS_SNDHWM));
    EXPECT_EQ(ibcs::internal::kRcvHwm, static_cast<int>(IBCS_RCVHWM));
}
