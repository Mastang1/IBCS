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
 * Description: Test-only S03/S06/S08 control scenario fixture declarations.
 * History:     2026-12-23  T020  initial S03 and S06 control fixture.
 *              2026-12-23  T024  add S08 restart control helpers.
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
/* S08 restart isolation instance codes, reused identifiers and modes. */
inline constexpr std::uint64_t IBCS_CONTROL_S08_INSTANCE_X = 0x58303031ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_INSTANCE_Y = 0x59303032ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_RUN = 7ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_REUSED_SEQ = 7ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_COMMAND_ID = 70ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_OWNER = 70ULL;
inline constexpr std::uint64_t IBCS_CONTROL_S08_FIRST_QUERY_ID = 71ULL;
inline constexpr std::uint8_t IBCS_CONTROL_S08_MODE_EXEC_EXIT = 10U;
inline constexpr std::uint8_t IBCS_CONTROL_S08_MODE_SILENT = 11U;
/* S08 service state value for a restarted card whose model is not ready. */
inline constexpr std::uint8_t IBCS_CONTROL_S08_STATE_NOT_READY = 5U;
/* S08 control business payload byte sizes and script counts. */
inline constexpr std::uint32_t IBCS_CONTROL_S08_REQUEST_BYTES = 12U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_REPLY_BYTES = 48U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_EXEC_QUERIES = 5U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_SILENT_QUERIES = 2U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_EXEC_COUNT = 6U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_SILENT_COUNT = 3U;
/* S08 finite budgets for fixture waits; not product timing requirements. */
inline constexpr std::uint32_t IBCS_CONTROL_S08_START_TIMEOUT_MS = 500U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_QUERY_TIMEOUT_MS = 150U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_QUERY_ATTEMPTS = 60U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_RECV_TIMEOUT_MS = 1200U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_POLL_TIMEOUT_MS = 150U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_MARKER_WAIT_MS = 10000U;
inline constexpr std::uint32_t IBCS_CONTROL_S08_MAX_FRAME_BYTES =
    IBCS_SCENARIO_HEADER_BYTES + IBCS_CONTROL_S08_REPLY_BYTES;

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

/* S08 discovery causes recorded when a restart becomes visible. */
enum IBCS_CONTROL_S08_DISCOVER_E : std::uint8_t
{
    IBCS_CONTROL_S08_DISCOVER_NONE = 0U,
    IBCS_CONTROL_S08_DISCOVER_START_TIMEOUT = 1U,
    IBCS_CONTROL_S08_DISCOVER_NEW_INSTANCE = 2U
};

/* S08 host query outcomes used by decisions and verification. */
enum IBCS_CONTROL_S08_QUERY_OUTCOME_E : std::uint8_t
{
    IBCS_CONTROL_S08_QUERY_VERIFIED = 0U,
    IBCS_CONTROL_S08_QUERY_NOT_READY = 1U,
    IBCS_CONTROL_S08_QUERY_IDLE_UNKNOWN = 2U,
    IBCS_CONTROL_S08_QUERY_INSTANCE_MISMATCH = 3U,
    IBCS_CONTROL_S08_QUERY_BATCH_MISMATCH = 4U,
    IBCS_CONTROL_S08_QUERY_OWNER_MISMATCH = 5U,
    IBCS_CONTROL_S08_QUERY_RESULT_ERROR = 6U,
    IBCS_CONTROL_S08_QUERY_TIMEOUT = 7U,
    IBCS_CONTROL_S08_QUERY_REPLY_MISMATCH = 8U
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

/* S08 control reply payload carried in Event.data after discovery. */
struct IBCS_CONTROL_S08_REPLY_T
{
    std::uint8_t result;     /* Business result byte. */
    std::uint8_t action;     /* Echoed action byte. */
    std::uint8_t state;      /* Service state or not-ready marker. */
    std::uint8_t ready;      /* Model ready flag, zero or one. */
    std::uint64_t commandId; /* Echoed command identifier. */
    std::uint64_t instance;  /* Card service instance code. */
    std::uint64_t run;       /* Active run batch or zero. */
    std::uint64_t owner;     /* Owning command identifier or zero. */
};

/* S08 host application state tracking restart isolation and replay. */
struct IBCS_CONTROL_S08_HOST_T
{
    std::uint64_t initialInstance;   /* Old instance X from initial profile. */
    std::uint64_t serviceInstance;   /* Last observed instance code. */
    std::uint64_t newInstance;       /* New instance Y after discovery. */
    std::uint8_t serviceState;       /* Last observed service state. */
    std::uint8_t ready;              /* Last observed ready flag. */
    std::uint64_t serviceRun;        /* Last observed run batch. */
    std::uint64_t serviceOwner;      /* Last observed run owner. */
    bool discovered;                 /* Restart or instance change detected. */
    bool recovered;                  /* New instance verified by query. */
    bool pendingStart;               /* Old operation outcome unresolved. */
    bool resultUnknown;              /* Old operation result remains unknown. */
    std::uint64_t expectedRun;       /* Expected run batch for ownership. */
    std::uint64_t expectedOwner;     /* Expected owner command identifier. */
    std::uint8_t discoverReason;     /* IBCS_CONTROL_S08_DISCOVER_E value. */
    std::uint64_t discoveryInstance; /* Instance seen at discovery or zero. */
    std::uint64_t replayCount;       /* Replayed commands; must stay zero. */
    std::uint64_t autoStartCount;    /* Automatic starts; must stay zero. */
    std::uint64_t conflictingStartAttempts; /* Blocked conflict attempts. */
    std::uint64_t queryCount;        /* Successful query replies handled. */
    std::uint64_t queryTimeoutCount; /* Query attempts that timed out. */
};

/*
 * Function Name:    encodeS08Request
 * Input:            action - START or QUERY action byte;
 *                   mode - S08 mode or query mode;
 *                   commandId - unique command identifier.
 * Output:           none
 * Returns:          Twelve network-order request payload bytes.
 * Description:      Encode one test-only S08 control request payload.
 */
Bytes encodeS08Request(std::uint8_t action, std::uint8_t mode,
                       std::uint64_t commandId);

/*
 * Function Name:    decodeS08Request
 * Input:            data - candidate request payload bytes.
 * Output:           action - decoded action byte;
 *                   mode - decoded mode byte;
 *                   commandId - decoded command identifier.
 * Returns:          True when version, reserved and action are valid.
 * Description:      Validate and decode one S08 control request payload.
 */
bool decodeS08Request(const Bytes &data, std::uint8_t &action,
                      std::uint8_t &mode, std::uint64_t &commandId);

/*
 * Function Name:    encodeS08Reply
 * Input:            reply - S08 control reply fields.
 * Output:           none
 * Returns:          Forty-eight network-order reply payload bytes.
 * Description:      Encode one test-only S08 control reply payload.
 */
Bytes encodeS08Reply(const IBCS_CONTROL_S08_REPLY_T &reply);

/*
 * Function Name:    decodeS08Reply
 * Input:            data - candidate reply payload bytes.
 * Output:           reply - decoded reply fields on success.
 * Returns:          True when version, action, result and state are valid.
 * Description:      Validate and decode one S08 control reply payload.
 */
bool decodeS08Reply(const Bytes &data, IBCS_CONTROL_S08_REPLY_T &reply);

/*
 * Function Name:    s08InitHost
 * Input:            host - host state initialized in place;
 *                   initialInstance - old instance X;
 *                   expectedRun - expected run batch;
 *                   expectedOwner - expected run owner.
 * Output:           host - initialized host control state.
 * Returns:          none
 * Description:      Initialize S08 host tracking with no recovery yet.
 */
void s08InitHost(IBCS_CONTROL_S08_HOST_T &host, std::uint64_t initialInstance,
                 std::uint64_t expectedRun, std::uint64_t expectedOwner);

/*
 * Function Name:    s08ApplyStartReply
 * Input:            host - host state updated in place;
 *                   reply - decoded START reply from the old instance.
 * Output:           host - active batch and ownership updated on success.
 * Returns:          True when the START reply matches the scripted batch.
 * Description:      Record a confirmed old-instance START before restart.
 */
bool s08ApplyStartReply(IBCS_CONTROL_S08_HOST_T &host,
                        const IBCS_CONTROL_S08_REPLY_T &reply);

/*
 * Function Name:    s08ApplyStartTimeout
 * Input:            host - host state updated in place.
 * Output:           host - discovery, pending and unknown flags updated.
 * Returns:          none
 * Description:      Treat a committed START timeout as discovery and keep
 *                   the old operation outcome unknown.
 */
void s08ApplyStartTimeout(IBCS_CONTROL_S08_HOST_T &host);

/*
 * Function Name:    s08ApplyDiscovery
 * Input:            host - host state updated in place;
 *                   observedInstance - new instance seen or zero;
 *                   reason - IBCS_CONTROL_S08_DISCOVER_E value.
 * Output:           host - discovery state updated.
 * Returns:          none
 * Description:      Record a discovered restart while retaining pending
 *                   operation state and refusing recovery before query.
 */
void s08ApplyDiscovery(IBCS_CONTROL_S08_HOST_T &host,
                       std::uint64_t observedInstance, std::uint8_t reason);

/*
 * Function Name:    s08ApplyQueryReply
 * Input:            host - host state updated from the query reply;
 *                   reply - decoded S08 control reply.
 * Output:           host - observed service state and recovery updated.
 * Returns:          Query outcome classification.
 * Description:      Verify new instance, readiness, state, batch and
 *                   ownership before marking recovery while retaining any
 *                   old operation result unknown flag.
 */
IBCS_CONTROL_S08_QUERY_OUTCOME_E s08ApplyQueryReply(
    IBCS_CONTROL_S08_HOST_T &host, const IBCS_CONTROL_S08_REPLY_T &reply);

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
