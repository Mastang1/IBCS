/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        endpoint.hpp
 * Author:      IBCS Team
 * Description: Internal M4 fixed-buffer endpoint representation.
 * History:     2026-12-23  T003  initial endpoint interface.
 **********************************************************************/
#ifndef IBCS_SRC_ENDPOINT_HPP
#define IBCS_SRC_ENDPOINT_HPP

#include <cstdint>

namespace ibcs::internal
{
/* Maximum endpoint text buffer length in bytes, including terminator. */
inline constexpr std::uint32_t IBCS_ENDPOINT_MAX_LEN = 32U;

/* Internal fixed-buffer endpoint representation. */
struct IBCS_ENDPOINT_T
{
    char sText[IBCS_ENDPOINT_MAX_LEN]; /* NUL-terminated endpoint text. */
};

/*
 * Function Name:    parseEndpoint
 * Input:            text - NUL-terminated endpoint text to validate.
 * Output:           out - fixed buffer that receives the validated copy.
 * Returns:          True when text is a canonical IPv4 endpoint; false
 *                   otherwise.
 * Description:      Validate tcp://<IPv4>:<port> and copy it into out.
 */
bool parseEndpoint(const char *text, IBCS_ENDPOINT_T &out) noexcept;

}  // namespace ibcs::internal

#endif  // IBCS_SRC_ENDPOINT_HPP
