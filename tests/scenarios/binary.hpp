/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        binary.hpp
 * Author:      IBCS Team
 * Description: Test-only S04 binary input scenario fixture declarations.
 * History:     2026-12-23  T022  initial S04 binary fixture.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_BINARY_HPP
#define IBCS_TESTS_SCENARIOS_BINARY_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "wire.hpp"

namespace ibcstest
{
/* Business status values placed in Event.status for S04 replies. */
inline constexpr std::uint8_t IBCS_BINARY_STATUS_OK = 0U;
inline constexpr std::uint8_t IBCS_BINARY_STATUS_REJECTED = 1U;
inline constexpr std::uint8_t IBCS_BINARY_STATUS_GENERIC_REJECT = 2U;
/* Operation categories placed in Event.op for S04 requests. */
inline constexpr std::uint64_t IBCS_BINARY_OP_REVERSE = 0x42524556ULL;
inline constexpr std::uint64_t IBCS_BINARY_OP_CYCLIC = 0x42435943ULL;
inline constexpr std::uint64_t IBCS_BINARY_OP_UNKNOWN = 0x42444144ULL;
/* Fixed association metadata echoed by the card for S04 replies. */
inline constexpr std::uint64_t IBCS_BINARY_RUN = 1ULL;
/* Cyclic application metadata size and field offsets inside Event.data. */
inline constexpr std::uint32_t IBCS_BINARY_META_BYTES = 16U;
inline constexpr std::uint32_t IBCS_BINARY_META_OFF_VERSION = 0U;
inline constexpr std::uint32_t IBCS_BINARY_META_OFF_ROWS = 4U;
inline constexpr std::uint32_t IBCS_BINARY_META_OFF_COLS = 8U;
inline constexpr std::uint32_t IBCS_BINARY_META_OFF_ELEM = 12U;
inline constexpr std::uint8_t IBCS_BINARY_META_VERSION = 1U;
/* Canonical vector and profile sizes shared with run_pair.py checks. */
inline constexpr std::uint32_t IBCS_BINARY_CANONICAL_INPUT_BYTES = 4U;
inline constexpr std::uint32_t IBCS_BINARY_MAX_SCRIPT_OUTPUT_BYTES = 10U;
inline constexpr std::uint32_t IBCS_BINARY_STEP_COUNT = 20U;
inline constexpr std::uint32_t IBCS_BINARY_WIRE_COUNT = 19U;
/* Fixture event kinds for card and host internal records. */
inline constexpr std::uint8_t IBCS_BINARY_KIND_REJECT = 0x51U;
inline constexpr std::uint8_t IBCS_BINARY_KIND_EXECUTE = 0x52U;
inline constexpr std::uint8_t IBCS_BINARY_KIND_DECISION = 0x53U;
/* Rejection reasons recorded in card reject event status. */
inline constexpr std::uint8_t IBCS_BINARY_REJECT_HEADER_TOO_SHORT = 1U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_LENGTH_INVALID = 2U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_HEADER_FIELDS = 3U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_EMPTY_INPUT = 4U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_META_INVALID = 5U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_ZERO_DIM = 6U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_DIM_OVERFLOW = 7U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_DIM_TOO_LARGE = 8U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_UNKNOWN_OP = 9U;
inline constexpr std::uint8_t IBCS_BINARY_REJECT_RECV_TOO_SMALL = 10U;
/* Host decisions recorded in decision event status. */
inline constexpr std::uint8_t IBCS_BINARY_DECISION_OK = 0U;
inline constexpr std::uint8_t IBCS_BINARY_DECISION_REJECTED = 1U;
inline constexpr std::uint8_t IBCS_BINARY_DECISION_GENERIC_REJECT = 2U;
inline constexpr std::uint8_t IBCS_BINARY_DECISION_REPLY_TOO_SMALL = 3U;
inline constexpr std::uint8_t IBCS_BINARY_DECISION_LOCAL_LIMIT = 4U;
inline constexpr std::uint8_t IBCS_BINARY_DECISION_MISMATCH = 5U;
/* Step execution modes used by both scenario endpoints. */
enum IBCS_BINARY_STEP_MODE_E : std::uint8_t
{
    IBCS_BINARY_STEP_REVERSE = 1U,
    IBCS_BINARY_STEP_CYCLIC = 2U,
    IBCS_BINARY_STEP_MALFORMED = 3U,
    IBCS_BINARY_STEP_LOCAL_LIMIT = 4U
};
/* Request construction variants injected by the host script. */
enum IBCS_BINARY_MALFORMED_E : std::uint8_t
{
    IBCS_BINARY_MALFORMED_NONE = 0U,
    IBCS_BINARY_MALFORMED_SHORT_HEADER = 1U,
    IBCS_BINARY_MALFORMED_LENGTH_MISMATCH = 2U,
    IBCS_BINARY_MALFORMED_LENGTH_OVERFLOW = 3U,
    IBCS_BINARY_MALFORMED_LENGTH_WRAP = 4U,
    IBCS_BINARY_MALFORMED_UNKNOWN_OP = 5U
};
/* Expected host outcomes for one scripted S04 step. */
enum IBCS_BINARY_EXPECT_E : std::uint8_t
{
    IBCS_BINARY_EXPECT_OK = 1U,
    IBCS_BINARY_EXPECT_REJECTED = 2U,
    IBCS_BINARY_EXPECT_GENERIC_REJECT = 3U,
    IBCS_BINARY_EXPECT_REPLY_TOO_SMALL = 4U,
    IBCS_BINARY_EXPECT_LOCAL_LIMIT = 5U
};
/* One scripted S04 host request and card handling expectation. */
struct IBCS_BINARY_STEP_T
{
    std::uint64_t seq;          /* Request task sequence identifier. */
    std::uint64_t op;           /* Header operation category. */
    std::uint8_t mode;          /* Reverse, cyclic, malformed or local. */
    std::uint8_t malformed;     /* Malformed construction variant. */
    std::uint8_t expect;        /* Expected host outcome class. */
    std::uint8_t compute;       /* One when the card computes an output. */
    std::uint8_t rejectReason;  /* Expected card reject reason or zero. */
    std::uint8_t recvShort;     /* One to make card recv capacity short. */
    std::uint8_t replyExtra;    /* Spare host reply capacity in bytes. */
    std::uint64_t rows;         /* Cyclic rows dimension. */
    std::uint64_t cols;         /* Cyclic cols dimension. */
    std::uint64_t elementBytes; /* Cyclic element byte width. */
    Bytes input;                /* Tensor input bytes for this step. */
};

/*
 * Function Name:    binarySteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S04 host and card fixture script.
 * Description:      Return the shared S04 step table covering reverse,
 *                   cyclic, capacity, malformed, limit and empty cases.
 */
const std::vector<IBCS_BINARY_STEP_T> &binarySteps();

/*
 * Function Name:    validateBinaryProfile
 * Input:            profile - parsed S04 profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits the S04 fixture limits.
 * Description:      Confirm the S04 profile case, counts, byte sizes,
 *                   canonical payload, zero timing and shared vectors.
 */
bool validateBinaryProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error);

/*
 * Function Name:    runBinaryHost
 * Input:            caseName - scenario case label S04;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated S04 profile.
 * Output:           host event file and diagnostic text.
 * Returns:          Zero when every scripted exchange completed.
 * Description:      Run the S04 host supply fixture over the public IBCS
 *                   C ABI and record every request, reply and decision.
 */
int runBinaryHost(const std::string &caseName, const std::string &jobEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

/*
 * Function Name:    runBinaryCard
 * Input:            caseName - scenario case label S04;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated S04 profile.
 * Output:           card event file, ready marker and diagnostic text.
 * Returns:          Zero when every scripted request was answered.
 * Description:      Run the S04 card fixture with header, length and
 *                   dimension validation, reverse/cyclic algorithms and
 *                   business or generic rejection records.
 */
int runBinaryCard(const std::string &caseName, const std::string &jobEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

}  // namespace ibcstest

#endif  // IBCS_TESTS_SCENARIOS_BINARY_HPP
