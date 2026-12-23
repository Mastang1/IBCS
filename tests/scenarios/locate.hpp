/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        locate.hpp
 * Author:      IBCS Team
 * Description: Test-only S01 single localization fixture declarations.
 * History:     2026-12-23  T019  initial S01 fixture.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_LOCATE_HPP
#define IBCS_TESTS_SCENARIOS_LOCATE_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "wire.hpp"

namespace ibcstest
{
/* Business status codes placed in scenario Event.status for S01. */
inline constexpr std::uint8_t IBCS_LOCATE_STATUS_OK = 0U;
inline constexpr std::uint8_t IBCS_LOCATE_STATUS_UNAVAILABLE = 1U;
inline constexpr std::uint8_t IBCS_LOCATE_STATUS_MODEL_NOT_READY = 2U;
inline constexpr std::uint8_t IBCS_LOCATE_STATUS_INFERENCE_FAILED = 3U;
/* Capture policies: new capture requirement or history candidate domain. */
inline constexpr std::uint8_t IBCS_LOCATE_POLICY_REQUIRE_NEW = 0U;
inline constexpr std::uint8_t IBCS_LOCATE_POLICY_ALLOW_HISTORY = 1U;
/* Card-side observation injection modes used by the S01 fixture. */
enum IBCS_LOCATE_INJECT_E : std::uint8_t
{
    IBCS_LOCATE_INJECT_CACHE_ONLY = 1U,
    IBCS_LOCATE_INJECT_STREAM_QUALIFIED = 2U,
    IBCS_LOCATE_INJECT_TRIGGER_NEW = 3U,
    IBCS_LOCATE_INJECT_NONE = 4U,
    IBCS_LOCATE_INJECT_MODEL_NOT_READY = 5U,
    IBCS_LOCATE_INJECT_INFERENCE_FAILED = 6U
};
/* Observation origin values recorded in card-side fixture events. */
enum IBCS_LOCATE_ORIGIN_E : std::uint8_t
{
    IBCS_LOCATE_ORIGIN_CACHE = 1U,
    IBCS_LOCATE_ORIGIN_STREAM = 2U,
    IBCS_LOCATE_ORIGIN_TRIGGER = 3U
};
/* Candidate rejection reasons recorded by the card selection fixture. */
enum IBCS_LOCATE_REJECT_E : std::uint8_t
{
    IBCS_LOCATE_REJECT_PRE_TRIGGER = 1U,
    IBCS_LOCATE_REJECT_ARTIFACT_MISMATCH = 2U,
    IBCS_LOCATE_REJECT_NOT_HISTORY_VALID = 3U,
    IBCS_LOCATE_REJECT_INFERENCE_FAILED = 4U,
    IBCS_LOCATE_REJECT_TRIGGER_MARKER = 5U
};
/* Host decision reasons recorded by the S01 host fixture. */
enum IBCS_LOCATE_DECISION_E : std::uint8_t
{
    IBCS_LOCATE_DECISION_OK = 0U,
    IBCS_LOCATE_DECISION_BUSINESS_REJECT = 1U,
    IBCS_LOCATE_DECISION_ARTIFACT_SWITCH = 2U,
    IBCS_LOCATE_DECISION_REPLY_MISMATCH = 3U,
    IBCS_LOCATE_DECISION_NOT_NEW = 4U,
    IBCS_LOCATE_DECISION_TRIGGER_MARKER = 5U,
    IBCS_LOCATE_DECISION_CALL_FAILED = 6U,
    IBCS_LOCATE_DECISION_DECODE_FAIL = 7U
};
/* Event kind bytes for scenario events and internal fixture records. */
inline constexpr std::uint8_t IBCS_LOCATE_KIND_TRIGGER = 0x21U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_CAPTURE = 0x22U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_INFERENCE = 0x23U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_REJECT = 0x24U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_SELECT = 0x25U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_MODEL = 0x26U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_DECISION = 0x27U;
inline constexpr std::uint8_t IBCS_LOCATE_KIND_ARTIFACT = 0x28U;
/* Observation flags: history validity marker and inference completion. */
inline constexpr std::uint8_t IBCS_LOCATE_FLAG_VALID_HISTORY = 1U;
inline constexpr std::uint8_t IBCS_LOCATE_FLAG_INFERENCE_OK = 2U;
/* Request operation identifiers for the S01 fixture steps. */
inline constexpr std::uint64_t IBCS_LOCATE_OP_A = 0x4C4F4341ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_B = 0x4C4F4342ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_SEED_STALE = 0x4C4F4343ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_STALE_ONLY = 0x4C4F4344ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_SEED_NONE = 0x4C4F4345ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_NONE = 0x4C4F4346ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_SEED_MODEL = 0x4C4F4347ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_MODEL_NOT_READY = 0x4C4F4348ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_SEED_INFER = 0x4C4F4349ULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_INFERENCE_FAILED = 0x4C4F434AULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_HISTORY_CANDIDATE = 0x4C4F434BULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_SEED_SWITCH = 0x4C4F434CULL;
inline constexpr std::uint64_t IBCS_LOCATE_OP_ARTIFACT_SWITCH = 0x4C4F434DULL;
/* Fixed pre-trigger cache observation values used by the S01 fixture. */
inline constexpr std::uint64_t IBCS_LOCATE_CACHE_FRAME_SEQ = 81U;
inline constexpr std::uint64_t IBCS_LOCATE_CACHE_CAPTURE_TICK = 10U;
inline constexpr std::uint64_t IBCS_LOCATE_CACHE_ARTIFACT = 1U;
inline constexpr std::uint64_t IBCS_LOCATE_CACHE_TARGET = 8101U;
/* Fixture payload sizes and step count shared with run_pair.py checks. */
inline constexpr std::uint32_t IBCS_LOCATE_REQUEST_PAYLOAD_BYTES = 12U;
inline constexpr std::uint32_t IBCS_LOCATE_REPLY_FIXED_BYTES = 48U;
inline constexpr std::uint32_t IBCS_LOCATE_OBSERVATION_FIXED_BYTES = 48U;
inline constexpr std::uint32_t IBCS_LOCATE_TRIGGER_PAYLOAD_BYTES = 28U;
inline constexpr std::uint32_t IBCS_LOCATE_DECISION_FIXED_BYTES = 80U;
inline constexpr std::uint32_t IBCS_LOCATE_ARTIFACT_PAYLOAD_BYTES = 16U;
inline constexpr std::uint32_t IBCS_LOCATE_MAX_TARGETS = 2U;
inline constexpr std::uint32_t IBCS_LOCATE_MAX_REPLY_PAYLOAD_BYTES =
    IBCS_LOCATE_REPLY_FIXED_BYTES + (8U * IBCS_LOCATE_MAX_TARGETS);
inline constexpr std::uint32_t IBCS_LOCATE_MAX_REPLY_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_LOCATE_MAX_REPLY_PAYLOAD_BYTES;
inline constexpr std::uint32_t IBCS_LOCATE_MAX_REQUEST_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_LOCATE_REQUEST_PAYLOAD_BYTES;
inline constexpr std::uint32_t IBCS_LOCATE_STEP_COUNT = 13U;

/* One scripted S01 host request and card injection step. */
struct IBCS_LOCATE_STEP_T
{
    std::uint64_t op;                      /* Operation identifier. */
    std::uint64_t seq;                     /* Request sequence number. */
    std::uint8_t policy;                   /* Capture policy byte. */
    std::uint8_t injection;                /* Card injection mode byte. */
    std::uint64_t requestArtifact;         /* Workpiece artifact at request. */
    std::uint64_t switchAfterCallArtifact; /* Switch target or zero. */
    std::vector<std::uint64_t> targets;    /* Expected selected targets. */
};

/*
 * Function Name:    locateSteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S01 fixture step table.
 * Description:      Return the shared host and card request script for
 *                   single localization, frame selection and rejections.
 */
const std::vector<IBCS_LOCATE_STEP_T> &locateSteps();

/*
 * Function Name:    findLocateStep
 * Input:            seq - request sequence number.
 * Output:           none
 * Returns:          Matching step pointer or nullptr when absent.
 * Description:      Look up one S01 scripted step by request sequence.
 */
const IBCS_LOCATE_STEP_T *findLocateStep(std::uint64_t seq);

/*
 * Function Name:    validateLocateProfile
 * Input:            profile - parsed S01 profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits the S01 fixture limits.
 * Description:      Confirm the S01 profile case, step count, payload
 *                   sizes, zero timing and shared vector battery.
 */
bool validateLocateProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error);

/*
 * Function Name:    runLocateHost
 * Input:            caseName - scenario case label;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated S01 profile.
 * Output:           event file and diagnostic text.
 * Returns:          Zero when every scripted call completed and closed.
 * Description:      Run the S01 host application side over the public
 *                   IBCS C ABI and record every request and decision.
 */
int runLocateHost(const std::string &caseName, const std::string &jobEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

/*
 * Function Name:    runLocateCard
 * Input:            caseName - scenario case label;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated S01 profile.
 * Output:           event file, ready marker and diagnostic text.
 * Returns:          Zero when every scripted request was answered.
 * Description:      Run the S01 card application side with capture time
 *                   base checks, trigger markers and rejection records.
 */
int runLocateCard(const std::string &caseName, const std::string &jobEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

}  // namespace ibcstest

#endif  // IBCS_TESTS_SCENARIOS_LOCATE_HPP
