#ifndef IBCS_SRC_CONFIG_HPP
#define IBCS_SRC_CONFIG_HPP

#include <cstddef>

#include "ibcs_config.h"

namespace ibcs::internal {

inline constexpr std::size_t kMaxMessageBytes = static_cast<std::size_t>(IBCS_MAX_MESSAGE_BYTES);
inline constexpr int kSndHwm = static_cast<int>(IBCS_SNDHWM);
inline constexpr int kRcvHwm = static_cast<int>(IBCS_RCVHWM);

}  // namespace ibcs::internal

#endif  // IBCS_SRC_CONFIG_HPP
