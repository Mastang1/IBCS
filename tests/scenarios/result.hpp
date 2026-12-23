/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        result.hpp
 * Author:      IBCS Team
 * Description: Test-only S02/S05/S07/S08 result scenario fixture declarations.
 * History:     2026-12-23  T021  initial S02 and S05 result fixture.
 *              2026-12-23  T023  add S07 slow-consumer policy constants.
 *              2026-12-23  T024  add S08 restart isolation constants.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_RESULT_HPP
#define IBCS_TESTS_SCENARIOS_RESULT_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "wire.hpp"

namespace ibcstest
{
/* Internal event kind bytes used by S02 and S05 fixture records. */
inline constexpr std::uint8_t IBCS_RESULT_KIND_OBSERVATION = 0x41U;
inline constexpr std::uint8_t IBCS_RESULT_KIND_DECISION = 0x42U;
inline constexpr std::uint8_t IBCS_RESULT_KIND_SUMMARY = 0x43U;
/* Fixed service instance, source and operation identifiers. */
inline constexpr std::uint64_t IBCS_RESULT_INSTANCE = 0x494E5354ULL;
inline constexpr std::uint64_t IBCS_RESULT_SOURCE = 1ULL;
inline constexpr std::uint64_t IBCS_RESULT_WRONG_SOURCE = 2ULL;
inline constexpr std::uint64_t IBCS_RESULT_OP_RESULT = 0x5245534CULL;
inline constexpr std::uint64_t IBCS_RESULT_OP_START = 0x53544152ULL;
inline constexpr std::uint64_t IBCS_RESULT_OP_QUERY = 0x51554552ULL;
inline constexpr std::uint64_t IBCS_RESULT_OP_STOP = 0x53544F50ULL;
/* Control action bytes and reply result/state values. */
inline constexpr std::uint8_t IBCS_RESULT_ACTION_START = 1U;
inline constexpr std::uint8_t IBCS_RESULT_ACTION_QUERY = 2U;
inline constexpr std::uint8_t IBCS_RESULT_ACTION_STOP = 3U;
inline constexpr std::uint8_t IBCS_RESULT_REPLY_OK = 0U;
inline constexpr std::uint8_t IBCS_RESULT_REPLY_REJECTED = 1U;
inline constexpr std::uint8_t IBCS_RESULT_STATE_IDLE = 1U;
inline constexpr std::uint8_t IBCS_RESULT_STATE_RUNNING = 2U;
/* Observation business status values in Event.status. */
inline constexpr std::uint8_t IBCS_RESULT_STATUS_OK = 0U;
inline constexpr std::uint8_t IBCS_RESULT_STATUS_FAILED = 1U;
/* Payload sizes shared with run_pair.py decoding. */
inline constexpr std::uint32_t IBCS_RESULT_OBS_HEADER_BYTES = 8U;
inline constexpr std::uint32_t IBCS_RESULT_MAX_TARGETS = 4U;
inline constexpr std::uint32_t IBCS_RESULT_CONTROL_REQUEST_BYTES = 12U;
inline constexpr std::uint32_t IBCS_RESULT_CONTROL_REPLY_BYTES = 40U;
inline constexpr std::uint32_t IBCS_RESULT_QUERY_RECORD_BYTES = 64U;
inline constexpr std::uint32_t IBCS_RESULT_SUMMARY_U64_FIELDS = 20U;
inline constexpr std::uint32_t IBCS_RESULT_SUMMARY_BYTES =
    8U + (8U * IBCS_RESULT_SUMMARY_U64_FIELDS);
inline constexpr std::uint32_t IBCS_RESULT_MAX_REQUEST_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_RESULT_CONTROL_REQUEST_BYTES;
inline constexpr std::uint32_t IBCS_RESULT_MAX_REPLY_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_RESULT_CONTROL_REPLY_BYTES;
inline constexpr std::uint32_t IBCS_RESULT_MAX_OBS_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_RESULT_OBS_HEADER_BYTES +
    (8U * IBCS_RESULT_MAX_TARGETS);
inline constexpr std::uint32_t IBCS_RESULT_MAX_FRAME_BYTES =
    IBCS_RESULT_MAX_OBS_FRAME_BYTES;
/* Fixed S02 fixture run, sequence and injection values. */
inline constexpr std::uint64_t IBCS_RESULT_RUN_EARLY = 4ULL;
inline constexpr std::uint64_t IBCS_RESULT_RUN_ONE = 5ULL;
inline constexpr std::uint64_t IBCS_RESULT_RUN_TWO = 6ULL;
inline constexpr std::uint64_t IBCS_RESULT_EARLY_SEQ = 99ULL;
inline constexpr std::uint64_t IBCS_RESULT_BATCH1_SEQ0 = 100ULL;
inline constexpr std::uint64_t IBCS_RESULT_FAILURE_SEQ = 104ULL;
inline constexpr std::uint64_t IBCS_RESULT_SOURCE_SEQ = 105ULL;
inline constexpr std::uint64_t IBCS_RESULT_STALE_ONE_SEQ = 106ULL;
inline constexpr std::uint64_t IBCS_RESULT_STALE_TWO_SEQ = 107ULL;
inline constexpr std::uint64_t IBCS_RESULT_BATCH2_SEQ0 = 200ULL;
inline constexpr std::uint64_t IBCS_RESULT_EARLY_TARGET = 71ULL;
inline constexpr std::uint64_t IBCS_RESULT_WRONG_SOURCE_TARGET = 9ULL;
inline constexpr std::uint64_t IBCS_RESULT_STALE_ONE_TARGET = 8ULL;
inline constexpr std::uint64_t IBCS_RESULT_STALE_TWO_TARGET = 7ULL;
/* S02 control request count and S05 query loop fixture limits. */
inline constexpr std::uint32_t IBCS_RESULT_S02_CONTROL_REQUESTS = 4U;
inline constexpr std::uint32_t IBCS_RESULT_S05_BATCH1_FRAMES = 10U;
inline constexpr std::uint32_t IBCS_RESULT_S05_BATCH2_FRAMES = 2U;
inline constexpr std::uint64_t IBCS_RESULT_S05_BATCH1_SEQ0 = 100ULL;
inline constexpr std::uint64_t IBCS_RESULT_S05_STALE_SEQ = 900ULL;
inline constexpr std::uint64_t IBCS_RESULT_S05_STALE_TARGET = 99ULL;
inline constexpr std::uint64_t IBCS_RESULT_S05_BATCH2_SEQ0 = 200ULL;
inline constexpr std::uint32_t IBCS_RESULT_S05_CLOSE_QUERIES = 3U;
/* Timing budgets for fixture operations and marker waits. */
inline constexpr std::uint32_t IBCS_RESULT_IO_TIMEOUT_MS = 5000U;
inline constexpr std::uint32_t IBCS_RESULT_SHORT_TIMEOUT_MS = 120U;
inline constexpr std::uint32_t IBCS_RESULT_S05_RECV_TIMEOUT_MS = 150U;
inline constexpr std::uint32_t IBCS_RESULT_POLL_SLICE_MS = 5U;
inline constexpr std::uint32_t IBCS_RESULT_MARKER_WAIT_MS = 10000U;
inline constexpr std::uint32_t IBCS_RESULT_S05_DEADLINE_MS = 6000U;
inline constexpr std::uint32_t IBCS_RESULT_S05_FRAME_INTERVAL_MS = 8U;
inline constexpr std::uint32_t IBCS_RESULT_S05_QUERY_INTERVAL_MS = 2U;
/* S07 slow-consumer policy values and fixture dimensions. */
inline constexpr std::uint32_t IBCS_RESULT_S07_POLICY_LATEST = 1U;
inline constexpr std::uint32_t IBCS_RESULT_S07_POLICY_SEQUENTIAL = 0U;
inline constexpr std::uint64_t IBCS_RESULT_S07_RUN = 1ULL;
inline constexpr std::uint32_t IBCS_RESULT_S07_INITIAL_OBSERVATIONS = 5U;
inline constexpr std::uint32_t IBCS_RESULT_S07_TOTAL_OBSERVATIONS = 25U;
inline constexpr std::uint32_t IBCS_RESULT_S07_DRAIN_BATCH = 4U;
inline constexpr std::uint64_t IBCS_RESULT_S07_TARGET_BASE = 1000ULL;
/* S07 observation payload: 8-byte header plus one target then padding. */
inline constexpr std::uint32_t IBCS_RESULT_S07_PAYLOAD_HEADER_BYTES = 8U;
inline constexpr std::uint32_t IBCS_RESULT_S07_TARGET_COUNT = 1U;
inline constexpr std::uint32_t IBCS_RESULT_S07_META_BYTES =
    IBCS_RESULT_S07_PAYLOAD_HEADER_BYTES + (8U * IBCS_RESULT_S07_TARGET_COUNT);
inline constexpr std::uint32_t IBCS_RESULT_S07_SMALL_PAYLOAD_BYTES = 32U;
/* S07 control reply carries thirteen fixed 64-bit fields after its header. */
inline constexpr std::uint32_t IBCS_RESULT_S07_REPLY_U64_FIELDS = 13U;
inline constexpr std::uint32_t IBCS_RESULT_S07_CONTROL_REPLY_BYTES =
    8U + (8U * IBCS_RESULT_S07_REPLY_U64_FIELDS);
inline constexpr std::uint32_t IBCS_RESULT_S07_MAX_REQUEST_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_RESULT_CONTROL_REQUEST_BYTES;
inline constexpr std::uint32_t IBCS_RESULT_S07_MAX_REPLY_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_RESULT_S07_CONTROL_REPLY_BYTES;
inline constexpr std::uint32_t IBCS_RESULT_S07_QUERY_RECORD_BYTES =
    IBCS_RESULT_S07_CONTROL_REPLY_BYTES + 24U;
/* S07 timing budgets only bound fixture waits; they are not product targets. */
inline constexpr std::uint32_t IBCS_RESULT_S07_SEND_TIMEOUT_MS = 40U;
inline constexpr std::uint32_t IBCS_RESULT_S07_RECV_TIMEOUT_MS = 200U;
inline constexpr std::uint32_t IBCS_RESULT_S07_ROUND_GAP_MS = 3U;
inline constexpr std::uint32_t IBCS_RESULT_S07_QUERY_INTERVAL_MS = 2U;
inline constexpr std::uint32_t IBCS_RESULT_S07_CONTROL_TIMEOUT_MS = 500U;
inline constexpr std::uint32_t IBCS_RESULT_S07_DEADLINE_MS = 8000U;
inline constexpr std::uint32_t IBCS_RESULT_S07_MARKER_WAIT_MS = 8000U;
/* Fixture wait for the host control-done marker before closing CTRL. */
inline constexpr std::uint32_t IBCS_RESULT_S07_CONTROL_DONE_WAIT_MS = 2000U;
/* S08 restart isolation record, summary and frame dimensions. */
inline constexpr std::uint32_t IBCS_RESULT_S08_RECORD_BYTES = 72U;
inline constexpr std::uint32_t IBCS_RESULT_S08_SUMMARY_U64_FIELDS = 18U;
inline constexpr std::uint32_t IBCS_RESULT_S08_SUMMARY_BYTES =
    8U + (8U * IBCS_RESULT_S08_SUMMARY_U64_FIELDS);
inline constexpr std::uint32_t IBCS_RESULT_S08_MAX_REPLY_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + 48U;
inline constexpr std::uint32_t IBCS_RESULT_S08_MAX_OBS_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + 16U;
/* S08 target bases: old instance X and new instance Y never mix. */
inline constexpr std::uint64_t IBCS_RESULT_S08_X_TARGET_BASE = 7000ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_Y_TARGET_BASE = 8000ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_PRIOR_SEQ_A = 5ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_PRIOR_SEQ_B = 6ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_NEXT_SEQ = 8ULL;
/* S08 observation acceptance windows for separate evidence lists. */
enum IBCS_RESULT_S08_WINDOW_E : std::uint8_t
{
    IBCS_RESULT_S08_WINDOW_NONE = 0U,
    IBCS_RESULT_S08_WINDOW_PRE_DISCOVERY = 1U,
    IBCS_RESULT_S08_WINDOW_POST_DISCOVERY = 2U,
    IBCS_RESULT_S08_WINDOW_POST_RECOVERY = 3U
};
/* S08 host observation decisions stored in the record outcome byte. */
enum IBCS_RESULT_S08_OUTCOME_E : std::uint8_t
{
    IBCS_RESULT_S08_OBS_ACCEPTED = 0U,
    IBCS_RESULT_S08_OBS_REJECT_DECODE = 1U,
    IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE = 2U,
    IBCS_RESULT_S08_OBS_REJECT_UNVERIFIED_INSTANCE = 3U,
    IBCS_RESULT_S08_OBS_REJECT_NOT_READY = 4U,
    IBCS_RESULT_S08_OBS_REJECT_NOT_RECOVERED = 5U,
    IBCS_RESULT_S08_OBS_REJECT_RUN_MISMATCH = 6U,
    IBCS_RESULT_S08_OBS_REJECT_SOURCE_MISMATCH = 7U,
    IBCS_RESULT_S08_OBS_REJECT_SEQ = 8U,
    IBCS_RESULT_S08_OBS_REJECT_NO_ACTIVE = 9U,
    IBCS_RESULT_S08_OBS_REJECT_FAILURE = 10U,
    IBCS_RESULT_S08_OBS_REJECT_INSTANCE = 11U
};
/* S08 host guard marker recorded when no automatic start is emitted. */
inline constexpr std::uint8_t IBCS_RESULT_S08_GUARD_AUTO_START_BLOCKED = 1U;
/* S08 record flag bits shared with the Python verifier. */
inline constexpr std::uint64_t IBCS_RESULT_S08_FLAG_ACCEPTED = 1ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_FLAG_OLD_UNKNOWN = 2ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_FLAG_NEW_INSTANCE = 4ULL;
inline constexpr std::uint64_t IBCS_RESULT_S08_FLAG_REUSED_SEQ = 8ULL;
/* S08 host summary field indices in network-order payload order. */
enum IBCS_RESULT_S08_SUMMARY_FIELD_E : std::uint32_t
{
    IBCS_RESULT_S08_SUM_PRE_ACCEPTED = 0U,
    IBCS_RESULT_S08_SUM_PRE_RECOVERY_ACCEPTED = 1U,
    IBCS_RESULT_S08_SUM_POST_RECOVERY_ACCEPTED = 2U,
    IBCS_RESULT_S08_SUM_REJECTED_TOTAL = 3U,
    IBCS_RESULT_S08_SUM_REJECTED_OLD_INSTANCE = 4U,
    IBCS_RESULT_S08_SUM_REJECTED_PRE_RECOVERY = 5U,
    IBCS_RESULT_S08_SUM_QUERY_ATTEMPTS = 6U,
    IBCS_RESULT_S08_SUM_QUERY_TIMEOUTS = 7U,
    IBCS_RESULT_S08_SUM_REPLAY_COUNT = 8U,
    IBCS_RESULT_S08_SUM_AUTO_START_COUNT = 9U,
    IBCS_RESULT_S08_SUM_CONFLICT_ATTEMPTS = 10U,
    IBCS_RESULT_S08_SUM_OLD_UNKNOWN = 11U,
    IBCS_RESULT_S08_SUM_RECOVERED = 12U,
    IBCS_RESULT_S08_SUM_DISCOVERY_COUNT = 13U,
    IBCS_RESULT_S08_SUM_RECOVERED_INSTANCE = 14U,
    IBCS_RESULT_S08_SUM_RECOVERED_RUN = 15U,
    IBCS_RESULT_S08_SUM_RECOVERED_OWNER = 16U,
    IBCS_RESULT_S08_SUM_REJECTED_POST_RECOVERY = 17U,
    IBCS_RESULT_S08_SUM_FIELD_COUNT = 18U
};

/*
 * Function Name:    validateResultProfile
 * Input:            profile - parsed result profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits S02 or S05 limits.
 * Description:      Confirm the result profile case, request count,
 *                   payload sizes, zero timing, template and vectors.
 */
bool validateResultProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error);

/*
 * Function Name:    runResultHost
 * Input:            caseName - scenario case label S02 or S05;
 *                   ctrlEndpoint - card-side CTRL endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated result profile.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when S02 or S05 host checks completed cleanly.
 * Description:      Run S02 continuous result reception with two local
 *                   observers or S05 concurrent CTRL queries and RESULT
 *                   close/reopen over the public IBCS C ABI.
 */
int runResultHost(const std::string &caseName, const std::string &ctrlEndpoint,
                  const std::string &resultEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

/*
 * Function Name:    runResultCard
 * Input:            caseName - scenario case label S02 or S05;
 *                   ctrlEndpoint - card-side CTRL endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated result profile.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when the card result producer completed cleanly.
 * Description:      Run S02 scripted observations or S05 concurrent
 *                   control service and RESULT push producer fixtures.
 */
int runResultCard(const std::string &caseName, const std::string &ctrlEndpoint,
                  const std::string &resultEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile);

}  // namespace ibcstest

#endif  // IBCS_TESTS_SCENARIOS_RESULT_HPP
