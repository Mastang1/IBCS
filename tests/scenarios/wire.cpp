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
 * Description: Test-only scenario event wire fixture and support.
 * History:     2026-12-23  T018  initial scenario event wire fixture.
 *              2026-12-23  T022  add header decode and frame validation.
 *              2026-12-23  T024  accept optional profile instance key.
 **********************************************************************/
#include "wire.hpp"

#include <unistd.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

namespace
{
/* Byte length of an unsigned 32-bit network-order field. */
constexpr std::uint32_t IBCS_WIRE_U32_BYTES = 4U;
/* Byte length of an unsigned 64-bit network-order field. */
constexpr std::uint32_t IBCS_WIRE_U64_BYTES = 8U;
/* Bit width of one octet used by big-endian field helpers. */
constexpr std::uint32_t IBCS_WIRE_BYTE_BITS = 8U;
/* Byte mask extracting one octet. */
constexpr std::uint32_t IBCS_WIRE_BYTE_MASK = 0xFFU;
/* Mask extracting one hexadecimal nibble. */
constexpr std::uint32_t IBCS_WIRE_NIBBLE_MASK = 0x0FU;
/* Constant shift used when combining two hexadecimal nibbles. */
constexpr std::uint32_t IBCS_WIRE_NIBBLE_BITS = 4U;
/* Fixed header field offsets for the 46-byte scenario header. */
constexpr std::size_t IBCS_WIRE_OFFSET_KIND = 0U;
constexpr std::size_t IBCS_WIRE_OFFSET_STATUS = 1U;
constexpr std::size_t IBCS_WIRE_OFFSET_OP = 2U;
constexpr std::size_t IBCS_WIRE_OFFSET_INSTANCE = 10U;
constexpr std::size_t IBCS_WIRE_OFFSET_RUN = 18U;
constexpr std::size_t IBCS_WIRE_OFFSET_SOURCE = 26U;
constexpr std::size_t IBCS_WIRE_OFFSET_SEQ = 34U;
constexpr std::size_t IBCS_WIRE_OFFSET_DATA_LEN = 42U;
/* Decimal base used when parsing profile numbers. */
constexpr std::uint64_t IBCS_WIRE_DECIMAL_BASE = 10U;
/* Largest payload length representable by the u32 length field. */
constexpr std::uint64_t IBCS_WIRE_MAX_DATA_LEN =
    static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max());
/* Lowercase hexadecimal digits used for event record formatting. */
constexpr char IBCS_WIRE_HEX_DIGITS[] = "0123456789abcdef";
/* Value used for a positive signed profile maximum. */
constexpr std::uint64_t IBCS_WIRE_INT64_MAX_MAGNITUDE =
    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
/* Absolute value of the minimum signed 64-bit profile value. */
constexpr std::uint64_t IBCS_WIRE_INT64_MIN_MAGNITUDE =
    IBCS_WIRE_INT64_MAX_MAGNITUDE + 1U;

/*
 * Function Name:    appendU32
 * Input:            value - unsigned value to encode;
 *                   out - destination byte vector.
 * Output:           out - four network-order bytes appended.
 * Returns:          none
 * Description:      Append one 32-bit field in network byte order.
 */
void appendU32(std::uint32_t value, ibcstest::Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_WIRE_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_WIRE_U32_BYTES - 1U - i) * IBCS_WIRE_BYTE_BITS;
        out.push_back(
            static_cast<std::uint8_t>((value >> shift) & IBCS_WIRE_BYTE_MASK));
    }
}

/*
 * Function Name:    appendU64
 * Input:            value - unsigned value to encode;
 *                   out - destination byte vector.
 * Output:           out - eight network-order bytes appended.
 * Returns:          none
 * Description:      Append one 64-bit field in network byte order.
 */
void appendU64(std::uint64_t value, ibcstest::Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_WIRE_U64_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_WIRE_U64_BYTES - 1U - i) * IBCS_WIRE_BYTE_BITS;
        out.push_back(
            static_cast<std::uint8_t>((value >> shift) & IBCS_WIRE_BYTE_MASK));
    }
}

/*
 * Function Name:    readU32
 * Input:            bytes - frame bytes to read;
 *                   offset - field start offset inside bytes.
 * Output:           none
 * Returns:          Decoded network-order unsigned 32-bit value.
 * Description:      Read one 32-bit field after header length validation.
 */
std::uint32_t readU32(const ibcstest::Bytes &bytes, std::size_t offset)
{
    std::uint32_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_WIRE_U32_BYTES; ++i)
    {
        value = (value << IBCS_WIRE_BYTE_BITS) |
                static_cast<std::uint32_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    readU64
 * Input:            bytes - frame bytes to read;
 *                   offset - field start offset inside bytes.
 * Output:           none
 * Returns:          Decoded network-order unsigned 64-bit value.
 * Description:      Read one 64-bit field after header length validation.
 */
std::uint64_t readU64(const ibcstest::Bytes &bytes, std::size_t offset)
{
    std::uint64_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_WIRE_U64_BYTES; ++i)
    {
        value = (value << IBCS_WIRE_BYTE_BITS) |
                static_cast<std::uint64_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    trimCopy
 * Input:            input - text to trim;
 *                   out - destination receiving trimmed text.
 * Output:           out - trimmed copy.
 * Returns:          none
 * Description:      Remove surrounding spaces, tabs and carriage returns.
 */
void trimCopy(const std::string &input, std::string &out)
{
    std::size_t begin = 0U;
    while ((begin < input.size()) &&
           ((input[begin] == ' ') || (input[begin] == '\t') ||
            (input[begin] == '\r')))
    {
        ++begin;
    }
    std::size_t end = input.size();
    while ((end > begin) &&
           ((input[end - 1U] == ' ') || (input[end - 1U] == '\t') ||
            (input[end - 1U] == '\r')))
    {
        --end;
    }
    out = input.substr(begin, end - begin);
}

/*
 * Function Name:    parseUnsigned
 * Input:            text - decimal unsigned integer text.
 * Output:           value - parsed value on success.
 * Returns:          True when text is a complete decimal u64 value.
 * Description:      Parse a decimal unsigned profile value with overflow
 *                   rejection.
 */
bool parseUnsigned(const std::string &text, std::uint64_t &value) noexcept
{
    if (text.empty())
    {
        return false;
    }
    std::uint64_t result = 0U;
    for (std::size_t i = 0U; i < text.size(); ++i)
    {
        const char ch = text[i];
        if ((ch < '0') || (ch > '9'))
        {
            return false;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
        const std::uint64_t limit =
            (std::numeric_limits<std::uint64_t>::max() - digit) /
            IBCS_WIRE_DECIMAL_BASE;
        if (result > limit)
        {
            return false;
        }
        result = (result * IBCS_WIRE_DECIMAL_BASE) + digit;
    }
    value = result;
    return true;
}

/*
 * Function Name:    parseSigned
 * Input:            text - decimal signed integer text.
 * Output:           value - parsed value on success.
 * Returns:          True when text is a complete decimal i64 value.
 * Description:      Parse a decimal signed profile value with overflow
 *                   rejection.
 */
bool parseSigned(const std::string &text, std::int64_t &value) noexcept
{
    if (text.empty())
    {
        return false;
    }
    bool negative = false;
    std::size_t start = 0U;
    if (text[0] == '-')
    {
        negative = true;
        start = 1U;
    }
    if (start >= text.size())
    {
        return false;
    }
    const std::string digits = text.substr(start);
    std::uint64_t magnitude = 0U;
    if (!parseUnsigned(digits, magnitude))
    {
        return false;
    }
    const std::uint64_t limit = negative ? IBCS_WIRE_INT64_MIN_MAGNITUDE
                                         : IBCS_WIRE_INT64_MAX_MAGNITUDE;
    if (magnitude > limit)
    {
        return false;
    }
    if (negative)
    {
        if (magnitude == IBCS_WIRE_INT64_MIN_MAGNITUDE)
        {
            value = std::numeric_limits<std::int64_t>::min();
        }
        else
        {
            value = -static_cast<std::int64_t>(magnitude);
        }
    }
    else
    {
        value = static_cast<std::int64_t>(magnitude);
    }
    return true;
}

/*
 * Function Name:    hexNibble
 * Input:            ch - one hexadecimal character.
 * Output:           none
 * Returns:          Nibble value 0..15, or 0xFF for a non-hex character.
 * Description:      Convert one ASCII hexadecimal digit to a nibble.
 */
std::uint32_t hexNibble(char ch) noexcept
{
    if ((ch >= '0') && (ch <= '9'))
    {
        return static_cast<std::uint32_t>(ch - '0');
    }
    if ((ch >= 'a') && (ch <= 'f'))
    {
        return static_cast<std::uint32_t>(10 + (ch - 'a'));
    }
    if ((ch >= 'A') && (ch <= 'F'))
    {
        return static_cast<std::uint32_t>(10 + (ch - 'A'));
    }
    return IBCS_WIRE_BYTE_MASK;
}

/*
 * Function Name:    setUnsignedField
 * Input:            key - profile key name;
 *                   value - profile value text;
 *                   seen - duplicate key flag for this field;
 *                   destination - parsed destination field;
 *                   error - diagnostic text on failure.
 * Output:           seen and destination updated on success.
 * Returns:          True when the key matched and parsed.
 * Description:      Parse one unsigned profile key and reject duplicates.
 */
bool setUnsignedField(const std::string &key, const std::string &value,
                      bool &seen, std::uint64_t &destination,
                      std::string &error)
{
    if (seen)
    {
        error = "duplicate profile key " + key;
        return false;
    }
    std::uint64_t parsed = 0U;
    if (!parseUnsigned(value, parsed))
    {
        error = "invalid profile value for " + key;
        return false;
    }
    destination = parsed;
    seen = true;
    return true;
}
}  // namespace

namespace ibcstest
{
/*
 * Function Name:    encode
 * Input:            event - event fields and payload to serialize.
 * Output:           none
 * Returns:          Header plus payload bytes in network byte order.
 * Description:      Encode one scenario event into its fixed 46-byte
 *                   header followed by the declared payload bytes.
 */
Bytes encode(const Event &event)
{
    if (static_cast<std::uint64_t>(event.data.size()) > IBCS_WIRE_MAX_DATA_LEN)
    {
        return Bytes();
    }
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
                event.data.size());
    out.push_back(event.kind);
    out.push_back(event.status);
    appendU64(event.op, out);
    appendU64(event.instance, out);
    appendU64(event.run, out);
    appendU64(event.source, out);
    appendU64(event.seq, out);
    appendU32(static_cast<std::uint32_t>(event.data.size()), out);
    out.insert(out.end(), event.data.begin(), event.data.end());
    return out;
}

/*
 * Function Name:    decodeHeader
 * Input:            bytes - one candidate scenario frame.
 * Output:           header - parsed fixed header fields on success.
 * Returns:          True when at least the fixed header is present.
 * Description:      Parse the fixed 46-byte header without validating the
 *                   payload length against the remaining bytes.
 */
bool decodeHeader(const Bytes &bytes, IBCS_SCENARIO_HEADER_T &header)
{
    if (bytes.size() < IBCS_SCENARIO_HEADER_BYTES)
    {
        return false;
    }
    IBCS_SCENARIO_HEADER_T parsed{};
    parsed.kind = bytes[IBCS_WIRE_OFFSET_KIND];
    parsed.status = bytes[IBCS_WIRE_OFFSET_STATUS];
    parsed.op = readU64(bytes, IBCS_WIRE_OFFSET_OP);
    parsed.instance = readU64(bytes, IBCS_WIRE_OFFSET_INSTANCE);
    parsed.run = readU64(bytes, IBCS_WIRE_OFFSET_RUN);
    parsed.source = readU64(bytes, IBCS_WIRE_OFFSET_SOURCE);
    parsed.seq = readU64(bytes, IBCS_WIRE_OFFSET_SEQ);
    parsed.dataLen = readU32(bytes, IBCS_WIRE_OFFSET_DATA_LEN);
    header = parsed;
    return true;
}

/*
 * Function Name:    validateEventFrame
 * Input:            bytes - one candidate scenario frame;
 *                   maxFrameBytes - inclusive frame size limit;
 * Output:           header - parsed fixed header fields on success.
 * Returns:          True when header, declared length and frame limit fit.
 * Description:      Check the minimum header, that data_len equals the
 *                   remaining bytes, and that header plus data_len cannot
 *                   overflow or exceed maxFrameBytes.
 */
bool validateEventFrame(const Bytes &bytes, std::uint32_t maxFrameBytes,
                        IBCS_SCENARIO_HEADER_T &header)
{
    IBCS_SCENARIO_HEADER_T parsed{};
    if (!decodeHeader(bytes, parsed))
    {
        return false;
    }
    if (bytes.size() > static_cast<std::size_t>(maxFrameBytes))
    {
        return false;
    }
    const std::size_t remaining =
        bytes.size() - static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES);
    if (static_cast<std::uint64_t>(parsed.dataLen) !=
        static_cast<std::uint64_t>(remaining))
    {
        return false;
    }
    const std::uint64_t total =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        static_cast<std::uint64_t>(parsed.dataLen);
    if (total > static_cast<std::uint64_t>(maxFrameBytes))
    {
        return false;
    }
    header = parsed;
    return true;
}

/*
 * Function Name:    decode
 * Input:            bytes - one candidate scenario frame.
 * Output:           event - decoded fields and payload on success.
 * Returns:          True when header and declared length match exactly.
 * Description:      Validate the fixed header, network byte order fields
 *                   and that data_len equals the remaining byte count.
 */
bool decode(const Bytes &bytes, Event &event)
{
    IBCS_SCENARIO_HEADER_T header{};
    if (!decodeHeader(bytes, header))
    {
        return false;
    }
    const std::size_t remaining =
        bytes.size() - static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES);
    if (static_cast<std::uint64_t>(header.dataLen) !=
        static_cast<std::uint64_t>(remaining))
    {
        return false;
    }
    Event parsed{};
    parsed.kind = header.kind;
    parsed.status = header.status;
    parsed.op = header.op;
    parsed.instance = header.instance;
    parsed.run = header.run;
    parsed.source = header.source;
    parsed.seq = header.seq;
    const std::ptrdiff_t bodyOffset =
        static_cast<std::ptrdiff_t>(IBCS_SCENARIO_HEADER_BYTES);
    parsed.data.assign(bytes.begin() + bodyOffset, bytes.end());
    event = std::move(parsed);
    return true;
}

/*
 * Function Name:    bytesToHex
 * Input:            bytes - byte vector to format.
 * Output:           none
 * Returns:          Lowercase hexadecimal text without separators.
 * Description:      Format payload bytes for scenario event records.
 */
std::string bytesToHex(const Bytes &bytes)
{
    std::string text;
    text.resize(bytes.size() * 2U);
    for (std::size_t i = 0U; i < bytes.size(); ++i)
    {
        const std::uint32_t value = static_cast<std::uint32_t>(bytes[i]);
        text[i * 2U] = IBCS_WIRE_HEX_DIGITS[(value >> IBCS_WIRE_NIBBLE_BITS) &
                                            IBCS_WIRE_NIBBLE_MASK];
        text[(i * 2U) + 1U] =
            IBCS_WIRE_HEX_DIGITS[value & IBCS_WIRE_NIBBLE_MASK];
    }
    return text;
}

/*
 * Function Name:    parseHex
 * Input:            text - hexadecimal text, optionally with spaces.
 * Output:           out - decoded bytes on success.
 * Returns:          True when the text contains complete hex octets.
 * Description:      Decode profile payload and vector hex strings.
 */
bool parseHex(const std::string &text, Bytes &out)
{
    Bytes parsed;
    parsed.reserve(text.size() / 2U);
    bool haveHigh = false;
    std::uint32_t high = 0U;
    for (std::size_t i = 0U; i < text.size(); ++i)
    {
        const char ch = text[i];
        if ((ch == ' ') || (ch == '\t'))
        {
            continue;
        }
        const std::uint32_t nibble = hexNibble(ch);
        if (nibble > IBCS_WIRE_NIBBLE_MASK)
        {
            return false;
        }
        if (!haveHigh)
        {
            high = nibble;
            haveHigh = true;
        }
        else
        {
            parsed.push_back(static_cast<std::uint8_t>(
                (high << IBCS_WIRE_NIBBLE_BITS) | nibble));
            haveHigh = false;
        }
    }
    if (haveHigh)
    {
        return false;
    }
    out = std::move(parsed);
    return true;
}

/*
 * Function Name:    loadScenarioProfile
 * Input:            path - shared PROFILE file path.
 * Output:           profile - parsed values on success;
 *                   error - diagnostic text on failure.
 * Returns:          True when all required keys were read and parsed.
 * Description:      Load the per-run payload and timing profile shared by
 *                   both scenario endpoints.
 */
bool loadScenarioProfile(const std::string &path,
                         IBCS_SCENARIO_PROFILE_T &profile, std::string &error)
{
    std::ifstream input(path.c_str());
    if (!input.is_open())
    {
        error = "cannot open profile " + path;
        return false;
    }
    IBCS_SCENARIO_PROFILE_T loaded{};
    bool hasCase = false;
    bool hasSource = false;
    bool hasCount = false;
    bool hasInput = false;
    bool hasOutput = false;
    bool hasInterval = false;
    bool hasProcessing = false;
    bool hasPause = false;
    bool hasInstance = false;
    bool hasPayload = false;
    std::string line;
    std::size_t lineNumber = 0U;
    while (std::getline(input, line))
    {
        ++lineNumber;
        std::string trimmed;
        trimCopy(line, trimmed);
        if (trimmed.empty())
        {
            continue;
        }
        const std::size_t separator = trimmed.find('=');
        if (separator == std::string::npos)
        {
            error =
                "profile line " + std::to_string(lineNumber) + " has no '='";
            return false;
        }
        std::string key;
        std::string value;
        trimCopy(trimmed.substr(0U, separator), key);
        trimCopy(trimmed.substr(separator + 1U), value);
        if (key == "case")
        {
            if (hasCase || value.empty())
            {
                error = "invalid or duplicate profile case";
                return false;
            }
            loaded.caseName = value;
            hasCase = true;
        }
        else if (key == "source")
        {
            if (!setUnsignedField(key, value, hasSource, loaded.source, error))
            {
                return false;
            }
        }
        else if (key == "count")
        {
            if (!setUnsignedField(key, value, hasCount, loaded.count, error))
            {
                return false;
            }
        }
        else if (key == "input_bytes")
        {
            if (!setUnsignedField(key, value, hasInput, loaded.inputBytes,
                                  error))
            {
                return false;
            }
        }
        else if (key == "output_bytes")
        {
            if (!setUnsignedField(key, value, hasOutput, loaded.outputBytes,
                                  error))
            {
                return false;
            }
        }
        else if (key == "interval_ms")
        {
            if (!setUnsignedField(key, value, hasInterval, loaded.intervalMs,
                                  error))
            {
                return false;
            }
        }
        else if (key == "processing_ms")
        {
            if (!setUnsignedField(key, value, hasProcessing,
                                  loaded.processingMs, error))
            {
                return false;
            }
        }
        else if (key == "pause_at")
        {
            if (hasPause || !parseSigned(value, loaded.pauseAt))
            {
                error = "invalid or duplicate profile pause_at";
                return false;
            }
            hasPause = true;
        }
        else if (key == "instance")
        {
            if (!setUnsignedField("instance", value, hasInstance,
                                  loaded.instance, error))
            {
                return false;
            }
        }
        else if (key == "payload_hex")
        {
            if (hasPayload || !parseHex(value, loaded.payload))
            {
                error = "invalid or duplicate profile payload_hex";
                return false;
            }
            hasPayload = true;
        }
        else if (key == "vector_hex")
        {
            Bytes vector;
            if (value.empty() || !parseHex(value, vector))
            {
                error = "invalid profile vector_hex";
                return false;
            }
            loaded.vectors.push_back(std::move(vector));
        }
        else
        {
            error = "unknown profile key " + key;
            return false;
        }
    }
    if (input.bad())
    {
        error = "profile read failed";
        return false;
    }
    if ((!hasCase) || (!hasSource) || (!hasCount) || (!hasInput) ||
        (!hasOutput) || (!hasInterval) || (!hasProcessing) || (!hasPause) ||
        (!hasPayload) || loaded.vectors.empty())
    {
        error = "profile missing required values or vectors";
        return false;
    }
    profile = std::move(loaded);
    return true;
}

/*
 * Function Name:    validateLoopProfile
 * Input:            profile - parsed loop profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits T018 loop limits and M.
 * Description:      Confirm loop functional profile values and that the
 *                   scenario buffers can hold the complete frame payload.
 */
bool validateLoopProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                         std::string &error)
{
    if (profile.caseName != "loop")
    {
        error = "loop profile requires case=loop";
        return false;
    }
    if (profile.count != 1U)
    {
        error = "loop profile requires count=1";
        return false;
    }
    if (profile.inputBytes !=
        static_cast<std::uint64_t>(profile.payload.size()))
    {
        error = "input_bytes does not match payload_hex";
        return false;
    }
    if (profile.outputBytes != profile.inputBytes)
    {
        error = "loop profile requires equal input and output bytes";
        return false;
    }
    if ((profile.intervalMs != 0U) || (profile.processingMs != 0U) ||
        (profile.pauseAt != -1))
    {
        error = "loop profile requires zero timing and no pause";
        return false;
    }
    if (profile.payload.size() >
        static_cast<std::size_t>(IBCS_SCENARIO_MAX_PAYLOAD_BYTES))
    {
        error = "payload exceeds scenario message limit";
        return false;
    }
    const std::uint64_t inputFrame =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.inputBytes;
    const std::uint64_t outputFrame =
        static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
        profile.outputBytes;
    if ((inputFrame >
         static_cast<std::uint64_t>(IBCS_SCENARIO_MAX_FRAME_BYTES)) ||
        (outputFrame >
         static_cast<std::uint64_t>(IBCS_SCENARIO_MAX_FRAME_BYTES)))
    {
        error = "scenario buffer cannot hold full payload";
        return false;
    }
    if (profile.vectors.empty())
    {
        error = "profile requires at least one vector";
        return false;
    }
    for (std::size_t i = 0U; i < profile.vectors.size(); ++i)
    {
        if (profile.vectors[i].empty() ||
            (profile.vectors[i].size() >
             static_cast<std::size_t>(IBCS_SCENARIO_MAX_FRAME_BYTES)))
        {
            error = "profile vector exceeds scenario message limit";
            return false;
        }
    }
    return true;
}

/*
 * Function Name:    makeScenarioEvent
 * Input:            profile - loop profile with payload and source;
 *                   kind - event kind byte;
 *                   seq - observation sequence number.
 * Output:           none
 * Returns:          Functional event carrying the profile payload.
 * Description:      Build one loop fixture event with fixed op, instance
 *                   and run values and the profile payload bytes.
 */
Event makeScenarioEvent(const IBCS_SCENARIO_PROFILE_T &profile,
                        std::uint8_t kind, std::uint64_t seq)
{
    Event event{};
    event.kind = kind;
    event.status = 0U;
    event.op = IBCS_SCENARIO_OP_LOOP;
    event.instance = IBCS_SCENARIO_INSTANCE;
    event.run = IBCS_SCENARIO_RUN;
    event.source = profile.source;
    event.seq = seq;
    event.data = profile.payload;
    return event;
}

/*
 * Function Name:    sameScenarioEvent
 * Input:            left - expected event fields and payload;
 *                   right - observed event fields and payload.
 * Output:           none
 * Returns:          True when fixed fields and payload data match.
 * Description:      Compare request and reply events for loop checks.
 */
bool sameScenarioEvent(const Event &left, const Event &right)
{
    return (left.kind == right.kind) && (left.status == right.status) &&
           (left.op == right.op) && (left.instance == right.instance) &&
           (left.run == right.run) && (left.source == right.source) &&
           (left.seq == right.seq) && (left.data == right.data);
}

/*
 * Function Name:    logDecodeVectors
 * Input:            profile - parsed profile with shared check vectors.
 * Output:           log - decode verdict records appended in order.
 * Returns:          none
 * Description:      Decode every profile vector and record one operation
 *                   with length, status, decoded fields and hex bytes.
 */
void logDecodeVectors(IBCS_SCENARIO_EVENT_LOG_T &log,
                      const IBCS_SCENARIO_PROFILE_T &profile)
{
    for (std::size_t i = 0U; i < profile.vectors.size(); ++i)
    {
        Event decoded{};
        const bool accepted = decode(profile.vectors[i], decoded);
        const std::int64_t status = accepted ? 0 : -1;
        if (accepted)
        {
            log.write("decode", static_cast<std::uint64_t>(i), decoded,
                      static_cast<std::uint64_t>(profile.vectors[i].size()),
                      status, profile.vectors[i], decoded.data);
        }
        else
        {
            log.write("decode", static_cast<std::uint64_t>(i), Event{},
                      static_cast<std::uint64_t>(profile.vectors[i].size()),
                      status, profile.vectors[i], Bytes());
        }
    }
}

/*
 * Function Name:    IBCS_SCENARIO_EVENT_LOG_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Initialize a closed event recorder.
 */
IBCS_SCENARIO_EVENT_LOG_T::IBCS_SCENARIO_EVENT_LOG_T() noexcept
    : stream(), opened(false), role(), caseName()
{}

/*
 * Function Name:    ~IBCS_SCENARIO_EVENT_LOG_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close the event record stream.
 */
IBCS_SCENARIO_EVENT_LOG_T::~IBCS_SCENARIO_EVENT_LOG_T() noexcept
{
    close();
}

/*
 * Function Name:    open
 * Input:            path - event file path to truncate and write;
 *                   role - endpoint role label;
 *                   caseName - scenario case label.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the event file was opened.
 * Description:      Open the independent event file for one endpoint.
 */
bool IBCS_SCENARIO_EVENT_LOG_T::open(const std::string &path,
                                     const std::string &roleName,
                                     const std::string &caseLabel,
                                     std::string &error)
{
    close();
    stream.open(path.c_str(), std::ios::out | std::ios::trunc);
    if (!stream.is_open())
    {
        error = "cannot open event file " + path;
        return false;
    }
    role = roleName;
    caseName = caseLabel;
    opened = true;
    return true;
}

/*
 * Function Name:    write
 * Input:            operation - operation label;
 *                   seq - record or vector sequence number;
 *                   event - decoded event fields, zero when absent;
 *                   len - operation byte length;
 *                   status - operation status code;
 *                   frame - full frame or vector bytes;
 *                   data - payload bytes.
 * Output:           none
 * Returns:          none
 * Description:      Append one JSON Lines event record and flush it.
 */
void IBCS_SCENARIO_EVENT_LOG_T::write(const std::string &operation,
                                      std::uint64_t seq, const Event &event,
                                      std::uint64_t len, std::int64_t status,
                                      const Bytes &frame,
                                      const Bytes &data) noexcept
{
    if ((!opened) || (!stream.is_open()))
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const std::uint64_t timeNs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    const std::int64_t processId = static_cast<std::int64_t>(::getpid());
    const std::string frameHex = bytesToHex(frame);
    const std::string dataHex = bytesToHex(data);
    stream << "{\"pid\":" << processId << ",\"role\":\"" << role
           << "\",\"case\":\"" << caseName << "\",\"operation\":\"" << operation
           << "\",\"kind\":" << static_cast<std::uint32_t>(event.kind)
           << ",\"event_status\":" << static_cast<std::uint32_t>(event.status)
           << ",\"op\":" << event.op << ",\"instance\":" << event.instance
           << ",\"run\":" << event.run << ",\"source\":" << event.source
           << ",\"seq\":" << seq << ",\"event_seq\":" << event.seq
           << ",\"len\":" << len
           << ",\"data_len\":" << static_cast<std::uint64_t>(data.size())
           << ",\"status\":" << status << ",\"time_ns\":" << timeNs
           << ",\"data_hex\":\"" << dataHex << "\",\"frame_hex\":\"" << frameHex
           << "\"}\n";
    stream.flush();
}

/*
 * Function Name:    close
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close the event file; safe to call repeatedly.
 */
void IBCS_SCENARIO_EVENT_LOG_T::close() noexcept
{
    if (stream.is_open())
    {
        stream.close();
    }
    opened = false;
}

/*
 * Function Name:    isOpen
 * Input:            none
 * Output:           none
 * Returns:          True while the event file is open for writing.
 * Description:      Report whether the event recorder is usable.
 */
bool IBCS_SCENARIO_EVENT_LOG_T::isOpen() const noexcept
{
    return opened;
}

}  // namespace ibcstest
