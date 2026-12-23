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
 * Description: Strict M4 endpoint validation and fixed-buffer copying.
 * History:     2026-12-23  T003  initial endpoint parser.
 **********************************************************************/
#include "endpoint.hpp"

namespace
{
/* Longest valid endpoint text length in characters, excluding terminator. */
constexpr std::uint32_t IBCS_ENDPOINT_TEXT_MAX_LEN = 27U;
/* Number of bytes in the exact "tcp://" scheme prefix. */
constexpr std::uint32_t IBCS_ENDPOINT_PREFIX_LEN = 6U;
/* Exact lowercase scheme prefix required by the endpoint contract. */
constexpr char IBCS_ENDPOINT_PREFIX[] = "tcp://";
/* Decimal base used while accumulating IPv4 segments and port digits. */
constexpr std::uint32_t IBCS_ENDPOINT_DECIMAL_BASE = 10U;
/* Number of IPv4 segments in a canonical IPv4 address. */
constexpr std::uint32_t IBCS_ENDPOINT_SEGMENT_COUNT = 4U;
/* Maximum number of digits in one IPv4 segment. */
constexpr std::uint32_t IBCS_ENDPOINT_SEGMENT_DIGITS_MAX = 3U;
/* Maximum number of digits in the TCP port. */
constexpr std::uint32_t IBCS_ENDPOINT_PORT_DIGITS_MAX = 5U;
/* Largest allowed value of one IPv4 segment. */
constexpr std::uint32_t IBCS_ENDPOINT_SEGMENT_MAX = 255U;
/* Largest allowed first IPv4 segment; 224 and above are multicast/reserved. */
constexpr std::uint32_t IBCS_ENDPOINT_FIRST_SEGMENT_MAX = 223U;
/* Largest allowed TCP port value. */
constexpr std::uint32_t IBCS_ENDPOINT_PORT_MAX = 65535U;

static_assert(sizeof(IBCS_ENDPOINT_PREFIX) == (IBCS_ENDPOINT_PREFIX_LEN + 1U),
              "IBCS_ENDPOINT_PREFIX_LEN must match the scheme text");
static_assert((IBCS_ENDPOINT_PREFIX_LEN + 15U + 1U + 5U) ==
                  IBCS_ENDPOINT_TEXT_MAX_LEN,
              "longest endpoint text must match the buffer contract");

/* Return true when value is an ASCII decimal digit. */
bool isAsciiDigit(char value) noexcept
{
    return ('0' <= value) && (value <= '9');
}

/*
 * Function Name:    parseSegment
 * Input:            text - endpoint text with a known length;
 *                   length - text length excluding the terminator;
 *                   index - offset of the first segment character.
 * Output:           index - offset past the parsed segment digits;
 *                   segment - numeric IPv4 segment value.
 * Returns:          True when one canonical segment was parsed.
 * Description:      Parse a 1-3 digit segment without leading zeros.
 */
bool parseSegment(const char *text, std::uint32_t length, std::uint32_t &index,
                  std::uint32_t &segment) noexcept
{
    if ((index >= length) || !isAsciiDigit(text[index]))
    {
        return false;
    }

    /* A single zero is valid; a zero followed by a digit is a leading zero. */
    if ('0' == text[index])
    {
        if (((index + 1U) < length) && isAsciiDigit(text[index + 1U]))
        {
            return false;
        }
        segment = 0U;
        ++index;
        return true;
    }

    std::uint32_t value = 0U;
    std::uint32_t digits = 0U;
    while ((index < length) && (digits < IBCS_ENDPOINT_SEGMENT_DIGITS_MAX) &&
           isAsciiDigit(text[index]))
    {
        value = (value * IBCS_ENDPOINT_DECIMAL_BASE) +
                static_cast<std::uint32_t>(text[index] - '0');
        ++index;
        ++digits;
    }
    if ((index < length) && isAsciiDigit(text[index]))
    {
        return false;
    }
    if (value > IBCS_ENDPOINT_SEGMENT_MAX)
    {
        return false;
    }
    segment = value;
    return true;
}

/*
 * Function Name:    parsePort
 * Input:            text - endpoint text with a known length;
 *                   length - text length excluding the terminator;
 *                   index - offset of the first port character.
 * Output:           index - offset past the parsed port digits.
 * Returns:          True when one canonical TCP port was parsed.
 * Description:      Parse a 1-5 digit port in 1..65535 without leading
 *                   zeros or signs.
 */
bool parsePort(const char *text, std::uint32_t length,
               std::uint32_t &index) noexcept
{
    if ((index >= length) || !isAsciiDigit(text[index]) || ('0' == text[index]))
    {
        return false;
    }

    std::uint32_t value = 0U;
    std::uint32_t digits = 0U;
    while ((index < length) && (digits < IBCS_ENDPOINT_PORT_DIGITS_MAX) &&
           isAsciiDigit(text[index]))
    {
        value = (value * IBCS_ENDPOINT_DECIMAL_BASE) +
                static_cast<std::uint32_t>(text[index] - '0');
        ++index;
        ++digits;
    }
    if ((index < length) && isAsciiDigit(text[index]))
    {
        return false;
    }
    return value <= IBCS_ENDPOINT_PORT_MAX;
}

}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    parseEndpoint
 * Input:            text - NUL-terminated endpoint text to validate.
 * Output:           out - fixed buffer that receives the validated copy.
 * Returns:          True when text is a canonical IPv4 endpoint; false
 *                   otherwise.
 * Description:      Validate tcp://<IPv4>:<port> and copy it into out.
 */
bool parseEndpoint(const char *text, IBCS_ENDPOINT_T &out) noexcept
{
    if (nullptr == text)
    {
        return false;
    }

    /* Inspect at most 28 bytes: a 27-character text plus its terminator. */
    std::uint32_t length = 0U;
    while (length < IBCS_ENDPOINT_TEXT_MAX_LEN)
    {
        if ('\0' == text[length])
        {
            break;
        }
        ++length;
    }
    if ((0U == length) || ('\0' != text[length]))
    {
        return false;
    }

    if (length < IBCS_ENDPOINT_PREFIX_LEN)
    {
        return false;
    }
    for (std::uint32_t i = 0U; i < IBCS_ENDPOINT_PREFIX_LEN; ++i)
    {
        if (IBCS_ENDPOINT_PREFIX[i] != text[i])
        {
            return false;
        }
    }

    std::uint32_t index = IBCS_ENDPOINT_PREFIX_LEN;
    std::uint32_t firstSegment = 0U;
    for (std::uint32_t i = 0U; i < IBCS_ENDPOINT_SEGMENT_COUNT; ++i)
    {
        std::uint32_t segment = 0U;
        if (!parseSegment(text, length, index, segment))
        {
            return false;
        }
        if (0U == i)
        {
            firstSegment = segment;
        }
        if ((IBCS_ENDPOINT_SEGMENT_COUNT - 1U) > i)
        {
            if ((index >= length) || ('.' != text[index]))
            {
                return false;
            }
            ++index;
        }
    }

    if ((index >= length) || (':' != text[index]))
    {
        return false;
    }
    ++index;
    if (!parsePort(text, length, index))
    {
        return false;
    }
    if (index != length)
    {
        return false;
    }
    if ((0U == firstSegment) ||
        (firstSegment > IBCS_ENDPOINT_FIRST_SEGMENT_MAX))
    {
        return false;
    }

    /* Copy only after full validation so failures leave out unchanged. */
    for (std::uint32_t i = 0U; i <= length; ++i)
    {
        out.sText[i] = text[i];
    }
    for (std::uint32_t i = length + 1U; i < IBCS_ENDPOINT_MAX_LEN; ++i)
    {
        out.sText[i] = '\0';
    }
    return true;
}

}  // namespace ibcs::internal
