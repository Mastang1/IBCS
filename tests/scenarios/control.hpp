/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        control.hpp
 * Author:      IBCS Team
 * Description: Test-only S03/S06 control scenario fixture declarations.
 * History:     2026-12-23  T020  initial S03 and S06 control fixture.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_CONTROL_HPP
#define IBCS_TESTS_SCENARIOS_CONTROL_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "wire.hpp"

namespace ibcstest
{
/* Control business payload sizes and shared fixture constants. */
inline constexpr std::uint8_t IBCS_CONTROL_PAYLOAD_VERSION = 1U;
inline constexpr std::uint32_t IBCS_CONTROL_REQUEST_PAYLOAD_BYTES = 12U;
inline constexpr std::uint32_t IBCS_CONTROL_REPLY_FIXED_BYTES = 48U;
inline constexpr std::uint32_t IBCS_CONTROL_DECISION_FIXED_BYTES = 104U;
inline constexpr std::uint32_t IBCS_CONTROL_SERVICE_FIXED_BYTES = 56U;
inline constexpr std::uint64_t IBCS_CONTROL_INSTANCE = 0x494E5354ULL;
inline constexpr std::uint64_t IBCS_CONTROL_OP_START = 0x53544152ULL;
inline constexpr std::uint64_t IBCS_CONTROL_OP_QUERY = 0x51554552ULL;
inline constexpr std::uint64_t IBCS_CONTROL_OP_STOP = 0x53544F50ULL;
/* Request and reply frame size bounds used by the scenario CLIs. */
inline constexpr std::uint32_t IBCS_CONTROL_MAX_REQUEST_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_CONTROL_REQUEST_PAYLOAD_BYTES;
inline constexpr std::uint32_t IBCS_CONTROL_MAX_REPLY_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_CONTROL_REPLY_FIXED_BYTES;
/* Host call budgets: normal exchanges, S03 timeout step and S06 phases. */
inline constexpr std::uint32_t IBCS_CONTROL_IO_TIMEOUT_MS = 5000U;
inline constexpr std::uint32_t IBCS_CONTROL_SHORT_TIMEOUT_MS = 120U;
inline constexpr std::uint32_t IBCS_CONTROL_S06_TIMEOUT_MS = 500U;
/* Finite waits for fixture gates, markers and peer events. */
inline constexpr std::uint32_t IBCS_CONTROL_GATE_WAIT_MS = 10000U;
inline constexpr std::uint32_t IBCS_CONTROL_MARKER_WAIT_MS = 10000U;
inline constexpr std::uint32_t IBCS_CONTROL_PEER_WAIT_MS = 10000U;
/* S03 script step and wire request counts shared with run_pair.py. */
inline constexpr std::uint32_t IBCS_CONTROL_S03_STEP_COUNT = 29U;
inline constexpr std::uint32_t IBCS_CONTROL_S03_WIRE_COUNT = 26U;
inline constexpr std::uint64_t IBCS_CONTROL_S03_LAST_SEQ = 28U;
/* S06 host step count (one local conflict block) and wire count. */
inline constexpr std::uint32_t IBCS_CONTROL_S06_STEP_COUNT = 10U;
inline constexpr std::uint32_t IBCS_CONTROL_S06_WIRE_COUNT = 9U;
/* Fixed runs assigned by the S06 timing fixture phases. */
inline constexpr std::uint64_t IBCS_CONTROL_S06_RUN_REQUEST = 7U;
inline constexpr std::uint64_t IBCS_CONTROL_S06_RUN_REPLY = 8U;
/* Observation sequence bases for the two S06 phases. */
inline constexpr std::uint64_t IBCS_CONTROL_S06_OBS_BASE_REQUEST = 700U;
inline constexpr std::uint64_t IBCS_CONTROL_S06_OBS_BASE_REPLY = 800U;

/* Business command actions carried in Event.op and request payload. */
enum IBCS_CONTROL_ACTION_E : std::uint8_t
{
    IBCS_CONTROL_ACTION_START = 1U,
    IBCS_CONTROL_ACTION_QUERY = 2U,
    IBCS_CONTROL_ACTION_STOP = 3U
};

/* Card business modes carried in the request payload. */
enum IBCS_CONTROL_MODE_E : std::uint8_t
{
    IBCS_CONTROL_MODE_START_IMMEDIATE = 0U,
    IBCS_CONTROL_MODE_START_ASYNC = 1U,
    IBCS_CONTROL_MODE_START_REJECT = 2U,
    IBCS_CONTROL_MODE_START_EXEC_TIMEOUT = 3U,
    IBCS_CONTROL_MODE_START_DEFER_ACCEPTED = 4U,
    IBCS_CONTROL_MODE_QUERY_NORMAL = 0U,
    IBCS_CONTROL_MODE_QUERY_ACTIVATE = 1U,
    IBCS_CONTROL_MODE_QUERY_STOPPING = 2U,
    IBCS_CONTROL_MODE_QUERY_STOP_DONE = 3U,
    IBCS_CONTROL_MODE_QUERY_IDLE_SAMPLE = 4U,
    IBCS_CONTROL_MODE_QUERY_STALE_OBS = 5U,
    IBCS_CONTROL_MODE_STOP_IMMEDIATE = 0U,
    IBCS_CONTROL_MODE_STOP_NONPREEMPTIVE = 1U
};

/* Business result values placed in replies and event status bytes. */
enum IBCS_CONTROL_RESULT_E : std::uint8_t
{
    IBCS_CONTROL_RESULT_OK = 0U,
    IBCS_CONTROL_RESULT_ACCEPTED = 1U,
    IBCS_CONTROL_RESULT_REJECTED = 2U
};

/* Service state values shared by card observations and host state. */
enum IBCS_CONTROL_STATE_E : std::uint8_t
{
    IBCS_CONTROL_STATE_UNKNOWN = 0U,
    IBCS_CONTROL_STATE_IDLE = 1U,
    IBCS_CONTROL_STATE_STARTING = 2U,
    IBCS_CONTROL_STATE_RUNNING = 3U,
    IBCS_CONTROL_STATE_STOPPING = 4U
};

/* Host observation decision status values in decision payloads. */
enum IBCS_CONTROL_OBSERVATION_STATUS_E : std::uint8_t
{
    IBCS_CONTROL_OBSERVATION_NONE = 0U,
    IBCS_CONTROL_OBSERVATION_ACCEPTED = 1U,
    IBCS_CONTROL_OBSERVATION_REJECTED = 2U
};

/* Host observation rejection reasons in decision payloads. */
enum IBCS_CONTROL_OBSERVATION_REASON_E : std::uint8_t
{
    IBCS_CONTROL_OBSERVATION_REASON_NONE = 0U,
    IBCS_CONTROL_OBSERVATION_REASON_OLD_BATCH = 1U,
    IBCS_CONTROL_OBSERVATION_REASON_RUN_MISMATCH = 2U,
    IBCS_CONTROL_OBSERVATION_REASON_NO_ACTIVE_RUN = 3U,
    IBCS_CONTROL_OBSERVATION_REASON_REPLY_MISMATCH = 4U,
    IBCS_CONTROL_OBSERVATION_REASON_DECODE_FAIL = 5U
};

/* Host application decision result and reason values. */
enum IBCS_CONTROL_DECISION_REASON_E : std::uint8_t
{
    IBCS_CONTROL_DECISION_REASON_OK = 0U,
    IBCS_CONTROL_DECISION_REASON_ACCEPTED = 1U,
    IBCS_CONTROL_DECISION_REASON_REJECTED = 2U,
    IBCS_CONTROL_DECISION_REASON_TIMEOUT_UNKNOWN = 3U,
    IBCS_CONTROL_DECISION_REASON_BLOCKED_CONFLICT = 4U,
    IBCS_CONTROL_DECISION_REASON_REPLY_MISMATCH = 5U,
    IBCS_CONTROL_DECISION_REASON_CALL_FAILED = 6U,
    IBCS_CONTROL_DECISION_REASON_DECODE_FAIL = 7U,
    IBCS_CONTROL_DECISION_REASON_OBSERVATION_REJECTED = 8U,
    IBCS_CONTROL_DECISION_REASON_RESOLVED = 9U
};

/* One scripted S03 host request and card behavior step. */
struct IBCS_CONTROL_STEP_T
{
    std::uint64_t seq;       /* Command sequence number. */
    std::uint8_t action;     /* IBCS_CONTROL_ACTION_E value. */
    std::uint8_t mode;       /* Action-specific fixture mode. */
    bool wire;               /* True when the host sends this step. */
    std::uint64_t newRun;    /* Run batch assigned by START or zero. */
    std::uint8_t result;     /* Expected reply result byte. */
    std::uint8_t state;      /* Expected reply state byte. */
    std::uint64_t run;       /* Expected reply active run or zero. */
    std::uint64_t obsRun;    /* Observation run in reply or zero. */
    std::uint64_t obsSeq;    /* Observation sequence in reply or zero. */
    std::uint32_t timeoutMs; /* M1 call budget for this step. */
};

/* Card-side service snapshot logged for true state evidence. */
struct IBCS_CONTROL_SERVICE_T
{
    std::uint8_t state;         /* Current service state value. */
    std::uint8_t flags;         /* Pending start/stop flags. */
    std::uint64_t commandId;    /* Command triggering the snapshot. */
    std::uint64_t instance;     /* Service instance identifier. */
    std::uint64_t run;          /* Current active run batch. */
    std::uint64_t pendingRun;   /* Deferred start run when pending. */
    std::uint64_t requestCount; /* Requests handled in this phase. */
    std::uint64_t startCount;   /* START executions in this phase. */
};

/*
 * Function Name:    controlSteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S03 host/card script step table.
 * Description:      Return the shared S03 script covering immediate
 *                   start, accepted-then-effective, rejection, stopping,
 *                   deferred accepted pending, executed reply timeout and
 *                   stale batch observation filtering.
 */
const std::vector<IBCS_CONTROL_STEP_T> &controlSteps();

/*
 * Function Name:    findControlStep
 * Input:            seq - command sequence number.
 * Output:           none
 * Returns:          Matching step pointer or nullptr when absent.
 * Description:      Look up one S03 scripted step by sequence number.
 */
const IBCS_CONTROL_STEP_T *findControlStep(std::uint64_t seq);

/*
 * Function Name:    validateControlProfile
 * Input:            profile - parsed control profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits S03 or S06 limits.
 * Description:      Confirm the profile case, counts, payload sizes,
 *                   zero timing, request template and shared vectors.
 */
bool validateControlProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                            std::string &error);

/*
 * Function Name:    runControlHost
 * Input:            caseName - scenario case label S03 or S06;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated control profile.
 * Output:           event file, marker sync files and diagnostics.
 * Returns:          Zero when the scripted host run completed and closed.
 * Description:      Run the application-side control state machine over
 *                   the public IBCS C ABI, keeping service observations
 *                   and pending operations separate.
 */
int runControlHost(const std::string &caseName, const std::string &jobEndpoint,
                   const std::string &resultEndpoint,
                   const std::string &profilePath,
                   const IBCS_SCENARIO_PROFILE_T &profile);

/*
 * Function Name:    runControlCard
 * Input:            caseName - scenario case label S03 or S06;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated control profile.
 * Output:           event file, ready marker and diagnostics.
 * Returns:          Zero when every scripted request was answered.
 * Description:      Run the S03 card service fixture or the S06 dual
 *                   connection timing fixture built on T016 delay logic.
 */
int runControlCard(const std::string &caseName, const std::string &jobEndpoint,
                   const std::string &resultEndpoint,
                   const std::string &profilePath,
                   const IBCS_SCENARIO_PROFILE_T &profile);

}  // namespace ibcstest

#endif  // IBCS_TESTS_SCENARIOS_CONTROL_HPP
