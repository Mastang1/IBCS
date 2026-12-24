/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        config.hpp
 * Author:      IBCS Team
 * Description: Internal typed view of compile-time IBCS configuration.
 * History:     2026-12-23  T002  initial M7 constants.
 *              2026-12-23  V0.3  align names, types and style.
 *              2026-12-24  B07   add queue depth limit and close LINGER.
 **********************************************************************/
#ifndef IBCS_SRC_CONFIG_HPP
#define IBCS_SRC_CONFIG_HPP

#include <cstdint>

#include "ibcs_config.h"

namespace ibcs::internal
{
/* Typed configuration constants for M2 and M3 consumers. */
enum IBCS_CONFIG_E : std::uint32_t
{
    IBCS_CONFIG_MAX_MESSAGE_BYTES =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES),
    IBCS_CONFIG_SNDHWM = static_cast<std::uint32_t>(IBCS_SNDHWM),
    IBCS_CONFIG_RCVHWM = static_cast<std::uint32_t>(IBCS_RCVHWM),
    /* Maximum runtime depth for drop-oldest stream queues. */
    IBCS_CONFIG_STREAM_QUEUE_MAX_DEPTH = 1024U
};

/* Finite LINGER used for normal close of any owned socket, in ms. */
inline constexpr std::int32_t IBCS_CLOSE_LINGER_MS = 1000;

}  // namespace ibcs::internal

#endif  // IBCS_SRC_CONFIG_HPP
