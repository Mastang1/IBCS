/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        wire.hpp
 * Author:      IBCS Team
 * Description: Test-only scenario event wire fixture and support.
 * History:     2026-12-23  T018  initial scenario event wire fixture.
 *              2026-12-23  T024  add optional profile instance key.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_WIRE_HPP
#define IBCS_TESTS_SCENARIOS_WIRE_HPP

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "ibcs_config.h"

namespace ibcstest
{
/* Byte vector carrying one scenario frame or payload. */
using IBCS_SCENARIO_BYTES_T = std::vector<std::uint8_t>;
using Bytes = IBCS_SCENARIO_BYTES_T;

/* Scenario event fields stored in network byte order on the wire. */
struct IBCS_SCENARIO_EVENT_T
{
    std::uint8_t kind;          /* Event kind byte. */
    std::uint8_t status;        /* Business status byte. */
    std::uint64_t op;           /* Operation identifier. */
    std::uint64_t instance;     /* Service instance identifier. */
    std::uint64_t run;          /* Run batch identifier. */
    std::uint64_t source;       /* Observation source identifier. */
    std::uint64_t seq;          /* Observation sequence number. */
    IBCS_SCENARIO_BYTES_T data; /* Payload bytes after the header. */
};
using Event = IBCS_SCENARIO_EVENT_T;

/* Fixed header fields including the declared payload byte length. */
struct IBCS_SCENARIO_HEADER_T
{
    std::uint8_t kind;      /* Event kind byte. */
    std::uint8_t status;    /* Business status byte. */
    std::uint64_t op;       /* Operation identifier. */
    std::uint64_t instance; /* Service instance identifier. */
    std::uint64_t run;      /* Run batch identifier. */
    std::uint64_t source;   /* Observation source identifier. */
    std::uint64_t seq;      /* Observation sequence number. */
    std::uint32_t dataLen;  /* Declared payload byte count. */
};

/* Fixed network-order header size of one encoded scenario event. */
inline constexpr std::uint32_t IBCS_SCENARIO_HEADER_BYTES = 46U;
/* Scenario frame limit follows the public IBCS message limit M. */
inline constexpr std::uint32_t IBCS_SCENARIO_MAX_FRAME_BYTES =
    static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES);
static_assert(IBCS_SCENARIO_MAX_FRAME_BYTES > IBCS_SCENARIO_HEADER_BYTES,
              "scenario message limit must fit the event header");
/* Largest payload that still fits one scenario frame under M. */
inline constexpr std::uint32_t IBCS_SCENARIO_MAX_PAYLOAD_BYTES =
    IBCS_SCENARIO_MAX_FRAME_BYTES - IBCS_SCENARIO_HEADER_BYTES;
/* Functional request and reply event kind bytes for the loop case. */
inline constexpr std::uint8_t IBCS_SCENARIO_KIND_REQUEST = 1U;
inline constexpr std::uint8_t IBCS_SCENARIO_KIND_REPLY = 2U;
/* Functional loop operation value in network-order event headers. */
inline constexpr std::uint64_t IBCS_SCENARIO_OP_LOOP = 0x4C4F4F50ULL;
/* Functional service instance value used by T018 fixtures. */
inline constexpr std::uint64_t IBCS_SCENARIO_INSTANCE = 0x494E5354ULL;
/* Functional run batch identifier used by T018 fixtures. */
inline constexpr std::uint64_t IBCS_SCENARIO_RUN = 1ULL;
/* Finite IBCS call, send and receive budget in milliseconds. */
inline constexpr std::uint32_t IBCS_SCENARIO_IO_TIMEOUT_MS = 10000U;

/* Payload and timing values loaded from the shared PROFILE file. */
struct IBCS_SCENARIO_PROFILE_T
{
    std::string caseName;       /* Scenario case name. */
    std::uint64_t source;       /* Observation source identifier. */
    std::uint64_t count;        /* Number of functional exchanges. */
    std::uint64_t inputBytes;   /* Input payload bytes per exchange. */
    std::uint64_t outputBytes;  /* Output payload bytes per exchange. */
    std::uint64_t intervalMs;   /* Interval between exchanges in ms. */
    std::uint64_t processingMs; /* Simulated processing time in ms. */
    std::int64_t pauseAt;       /* Pause point index or -1 for none. */
    std::uint64_t instance;     /* Optional service instance code or zero. */
    Bytes payload;              /* Functional input payload bytes. */
    std::vector<Bytes> vectors; /* Shared decode check vectors. */
};

/* Forward declaration for the test-only event recorder. */
class IBCS_SCENARIO_EVENT_LOG_T;

/*
 * Function Name:    encode
 * Input:            event - event fields and payload to serialize.
 * Output:           none
 * Returns:          Header plus payload bytes in network byte order.
 * Description:      Encode one scenario event into its fixed 46-byte
 *                   header followed by the declared payload bytes.
 */
Bytes encode(const Event &event);

/*
 * Function Name:    decodeHeader
 * Input:            bytes - one candidate scenario frame.
 * Output:           header - parsed fixed header fields on success.
 * Returns:          True when at least the fixed header is present.
 * Description:      Parse the fixed 46-byte header without validating the
 *                   payload length against the remaining bytes.
 */
bool decodeHeader(const Bytes &bytes, IBCS_SCENARIO_HEADER_T &header);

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
                        IBCS_SCENARIO_HEADER_T &header);

/*
 * Function Name:    decode
 * Input:            bytes - one candidate scenario frame.
 * Output:           event - decoded fields and payload on success.
 * Returns:          True when header and declared length match exactly.
 * Description:      Validate the fixed header, network byte order fields
 *                   and that data_len equals the remaining byte count.
 */
bool decode(const Bytes &bytes, Event &event);

/*
 * Function Name:    bytesToHex
 * Input:            bytes - byte vector to format.
 * Output:           none
 * Returns:          Lowercase hexadecimal text without separators.
 * Description:      Format payload bytes for scenario event records.
 */
std::string bytesToHex(const Bytes &bytes);

/*
 * Function Name:    parseHex
 * Input:            text - hexadecimal text, optionally with spaces.
 * Output:           out - decoded bytes on success.
 * Returns:          True when the text contains complete hex octets.
 * Description:      Decode profile payload and vector hex strings.
 */
bool parseHex(const std::string &text, Bytes &out);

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
                         IBCS_SCENARIO_PROFILE_T &profile, std::string &error);

/*
 * Function Name:    validateLoopProfile
 * Input:            profile - parsed loop profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits T018 loop limits and M.
 * Description:      Confirm loop functional profile values and that the
 *                   scenario buffers can hold the complete frame payload.
 */
bool validateLoopProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                         std::string &error);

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
                        std::uint8_t kind, std::uint64_t seq);

/*
 * Function Name:    sameScenarioEvent
 * Input:            left - expected event fields and payload;
 *                   right - observed event fields and payload.
 * Output:           none
 * Returns:          True when fixed fields and payload data match.
 * Description:      Compare request and reply events for loop checks.
 */
bool sameScenarioEvent(const Event &left, const Event &right);

/*
 * Function Name:    logDecodeVectors
 * Input:            profile - parsed profile with shared check vectors.
 * Output:           log - decode verdict records appended in order.
 * Returns:          none
 * Description:      Decode every profile vector and record one operation
 *                   with length, status, decoded fields and hex bytes.
 */
void logDecodeVectors(IBCS_SCENARIO_EVENT_LOG_T &log,
                      const IBCS_SCENARIO_PROFILE_T &profile);

/*
 * Test-only JSON Lines event recorder for one scenario endpoint process.
 * Each record notes operation, instance, run, sequence, length, status,
 * local monotonic time and optional frame and payload hex bytes.
 */
class IBCS_SCENARIO_EVENT_LOG_T
{
public:
    /*
     * Function Name:    IBCS_SCENARIO_EVENT_LOG_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Initialize a closed event recorder.
     */
    IBCS_SCENARIO_EVENT_LOG_T() noexcept;

    /*
     * Function Name:    ~IBCS_SCENARIO_EVENT_LOG_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close the event record stream.
     */
    ~IBCS_SCENARIO_EVENT_LOG_T() noexcept;

    IBCS_SCENARIO_EVENT_LOG_T(const IBCS_SCENARIO_EVENT_LOG_T &) = delete;
    IBCS_SCENARIO_EVENT_LOG_T &operator=(const IBCS_SCENARIO_EVENT_LOG_T &) =
        delete;

    /*
     * Function Name:    open
     * Input:            path - event file path to truncate and write;
     *                   roleName - endpoint role label;
     *                   caseLabel - scenario case label.
     * Output:           error - diagnostic text on failure.
     * Returns:          True when the event file was opened.
     * Description:      Open the independent event file for one endpoint.
     */
    bool open(const std::string &path, const std::string &roleName,
              const std::string &caseLabel, std::string &error);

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
    void write(const std::string &operation, std::uint64_t seq,
               const Event &event, std::uint64_t len, std::int64_t status,
               const Bytes &frame, const Bytes &data) noexcept;

    /*
     * Function Name:    close
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close the event file; safe to call repeatedly.
     */
    void close() noexcept;

    /*
     * Function Name:    isOpen
     * Input:            none
     * Output:           none
     * Returns:          True while the event file is open for writing.
     * Description:      Report whether the event recorder is usable.
     */
    bool isOpen() const noexcept;

private:
    std::ofstream stream; /* Independent event file stream. */
    bool opened;          /* True while stream accepts writes. */
    std::string role;     /* Endpoint role label. */
    std::string caseName; /* Scenario case label. */
};

}  // namespace ibcstest

#endif  // IBCS_TESTS_SCENARIOS_WIRE_HPP
