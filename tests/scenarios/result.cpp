/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        result.cpp
 * Author:      IBCS Team
 * Description: Test-only S02/S05/S07/S08 result host and card fixtures.
 * History:     2026-12-23  T021  initial result fixture.
 *              2026-12-23  T023  add S07 slow-consumer and backpressure.
 *              2026-12-23  T024  add S08 restart isolation fixture.
 **********************************************************************/
/*
 * Business observations, control payloads, observers and markers are
 * test-fixture constructs only; they are carried inside scenario Event
 * payloads and never enter the IBCS interface or wire protocol (R-29).
 */
#include "result.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "control.hpp"
#include "ibcs.h"

namespace ibcstest
{
namespace
{
/* Process exit codes returned by the result fixture runners. */
constexpr int IBCS_RESULT_EXIT_OK = 0;
constexpr int IBCS_RESULT_EXIT_FAIL = 1;
/* Network-order helper widths. */
constexpr std::uint32_t IBCS_RESULT_U16_BYTES = 2U;
constexpr std::uint32_t IBCS_RESULT_U32_BYTES = 4U;
constexpr std::uint32_t IBCS_RESULT_U64_BYTES = 8U;
constexpr std::uint32_t IBCS_RESULT_BYTE_BITS = 8U;
constexpr std::uint32_t IBCS_RESULT_BYTE_MASK = 0xFFU;
/* Fixed payload offsets for control request and reply records. */
constexpr std::size_t IBCS_RESULT_OFF_VERSION = 0U;
constexpr std::size_t IBCS_RESULT_OFF_FLAGS = 1U;
constexpr std::size_t IBCS_RESULT_OFF_ACTION = 1U;
constexpr std::size_t IBCS_RESULT_OFF_MODE = 2U;
constexpr std::size_t IBCS_RESULT_OFF_RESERVED = 3U;
constexpr std::size_t IBCS_RESULT_OFF_COMMAND = 4U;
constexpr std::size_t IBCS_RESULT_OFF_RESULT = 1U;
constexpr std::size_t IBCS_RESULT_OFF_REPLY_ACTION = 2U;
constexpr std::size_t IBCS_RESULT_OFF_STATE = 3U;
constexpr std::size_t IBCS_RESULT_OFF_REPLY_COMMAND = 4U;
constexpr std::size_t IBCS_RESULT_OFF_INSTANCE = 12U;
constexpr std::size_t IBCS_RESULT_OFF_RUN = 20U;
constexpr std::size_t IBCS_RESULT_OFF_QUERY_COUNTER = 28U;
constexpr std::size_t IBCS_RESULT_OFF_REPLY_RESERVED = 36U;
constexpr std::size_t IBCS_RESULT_OFF_OBS_COUNT = 4U;
constexpr std::size_t IBCS_RESULT_OFF_OBS_TARGETS = 8U;
constexpr std::size_t IBCS_RESULT_OFF_QUERY_INDEX = 40U;
constexpr std::size_t IBCS_RESULT_OFF_QUERY_OWNER = 48U;
constexpr std::size_t IBCS_RESULT_OFF_QUERY_FLAGS = 56U;
/* Summary header length before the fixed unsigned 64-bit fields. */
constexpr std::size_t IBCS_RESULT_SUMMARY_HEADER_BYTES = 8U;
/* S02 batch target values and S05 batch-one target count pattern. */
constexpr std::uint64_t IBCS_RESULT_BATCH1_TARGET_A = 11ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH1_TARGET_B = 12ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH1_TARGET_C = 31ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH1_TARGET_D = 32ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH1_TARGET_E = 33ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH2_TARGET_A = 41ULL;
constexpr std::uint64_t IBCS_RESULT_BATCH2_TARGET_B = 42ULL;
constexpr std::uint64_t IBCS_RESULT_S05_TARGET_BASE = 1000ULL;
constexpr std::uint64_t IBCS_RESULT_S05_TARGET_STEP = 10ULL;
constexpr std::uint32_t IBCS_RESULT_S05_COUNTS[IBCS_RESULT_S05_BATCH1_FRAMES] =
    {2U, 0U, 1U, 0U, 3U, 0U, 2U, 0U, 1U, 0U};
/* Query record flag bit marking a query observed while RESULT closed. */
constexpr std::uint64_t IBCS_RESULT_QUERY_FLAG_CLOSED = 1ULL;

/* Host receive validation outcome for one decoded observation. */
enum IBCS_RESULT_DECISION_E : std::uint8_t
{
    IBCS_RESULT_DECISION_ADOPT = 0U,
    IBCS_RESULT_DECISION_REJECT_DECODE = 1U,
    IBCS_RESULT_DECISION_REJECT_PRE_START = 2U,
    IBCS_RESULT_DECISION_REJECT_RETIRED = 3U,
    IBCS_RESULT_DECISION_REJECT_INSTANCE = 4U,
    IBCS_RESULT_DECISION_REJECT_SOURCE = 5U,
    IBCS_RESULT_DECISION_REJECT_BATCH = 6U,
    IBCS_RESULT_DECISION_REJECT_SEQ = 7U,
    IBCS_RESULT_DECISION_REJECT_FAILURE = 8U
};

/* Observation payload decoded from Event.data. */
struct IBCS_RESULT_OBSERVATION_T
{
    std::vector<std::uint64_t> targets; /* Detected target identifiers. */
};

/* Control reply payload carried in Event.data for S02/S05 commands. */
struct IBCS_RESULT_CONTROL_REPLY_T
{
    std::uint8_t result;        /* Business result code. */
    std::uint8_t action;        /* Echoed action byte. */
    std::uint8_t state;         /* Service observation state byte. */
    std::uint64_t commandId;    /* Echoed command identifier. */
    std::uint64_t instance;     /* Service instance identifier. */
    std::uint64_t run;          /* Active run batch or zero. */
    std::uint64_t queryCounter; /* Card query counter or zero. */
};

/* Local observer state updated by qualified S02/S05 observations. */
struct IBCS_RESULT_OBSERVER_T
{
    std::uint64_t deliveries; /* Observations dispatched to observer. */
    std::uint64_t lastRun;    /* Last delivered run batch. */
    std::uint64_t lastSeq;    /* Last delivered observation sequence. */
};

/* Host summary fields recorded at the end of S02 and S05 runs. */
struct IBCS_RESULT_SUMMARY_T
{
    std::uint64_t adoptedTotal;        /* All adopted observations. */
    std::uint64_t batch1Adopted;       /* Adopted initial batch observations. */
    std::uint64_t batch1EmptyAdopted;  /* Adopted empty initial results. */
    std::uint64_t failureRejected;     /* Business failure observations. */
    std::uint64_t staleRejected;       /* Retired or mismatched batches. */
    std::uint64_t preStartRejected;    /* Observations without active batch. */
    std::uint64_t sourceRejected;      /* Source mismatches. */
    std::uint64_t seqRejected;         /* Non-advancing sequence numbers. */
    std::uint64_t staleDeliveries;     /* Stale results delivered locally. */
    std::uint64_t observerADeliveries; /* Deliveries to local observer A. */
    std::uint64_t observerBDeliveries; /* Deliveries to local observer B. */
    std::uint64_t timeoutEvents;       /* Receive timeout results. */
    std::uint64_t batch2Adopted;       /* Adopted second batch observations. */
    std::uint64_t batch2StaleRejected; /* Stale frames during batch two. */
    std::uint64_t revokes;             /* Local batch eligibility revokes. */
    std::uint64_t controlRequests;     /* CTRL requests sent by host. */
    std::uint64_t queriesTotal;        /* S05 CTRL queries sent. */
    std::uint64_t queriesDuringClose;  /* S05 queries during RESULT close. */
    std::uint64_t resultOpens;         /* RESULT channel opens. */
    std::uint64_t resultCloses;        /* RESULT channel closes. */
};

/* Host receive state and statistics updated per observation. */
struct IBCS_RESULT_HOST_RX_T
{
    bool activeValid;                 /* Active batch eligibility is valid. */
    std::uint64_t activeInstance;     /* Allowed instance identifier. */
    std::uint64_t activeRun;          /* Allowed run batch or zero. */
    bool hasRetired;                  /* A retired batch is recorded. */
    std::uint64_t retiredRun;         /* Retired batch identifier. */
    std::uint64_t expectedSource;     /* Expected observation source. */
    bool lastSeqValid;                /* Last accepted sequence is valid. */
    std::uint64_t lastSeq;            /* Last accepted observation sequence. */
    IBCS_RESULT_SUMMARY_T summary;    /* Summary counters. */
    IBCS_RESULT_OBSERVER_T observerA; /* Local display observer state. */
    IBCS_RESULT_OBSERVER_T observerB; /* Local recorder observer state. */
};

/* Thread-safe wrapper around the independent JSON Lines event recorder. */
struct IBCS_RESULT_LOG_T
{
    IBCS_SCENARIO_EVENT_LOG_T log; /* Underlying event file recorder. */
    std::mutex mutex;              /* Serializes concurrent writes. */

    /*
     * Function Name:    open
     * Input:            path - event file path; role - role label;
     *                   caseLabel - scenario case label.
     * Output:           error - diagnostic text on failure.
     * Returns:          True when the event file opened.
     * Description:      Open the fixture event recorder.
     */
    bool open(const std::string &path, const std::string &role,
              const std::string &caseLabel, std::string &error)
    {
        return log.open(path, role, caseLabel, error);
    }

    /*
     * Function Name:    write
     * Input:            operation - operation label; seq - record sequence;
     *                   event - event fields; len - operation length;
     *                   status - operation status; frame - frame bytes;
     *                   data - payload bytes.
     * Output:           none
     * Returns:          none
     * Description:      Append one serialized event record.
     */
    void write(const std::string &operation, std::uint64_t seq,
               const Event &event, std::uint64_t len, std::int64_t status,
               const Bytes &frame, const Bytes &data)
    {
        std::lock_guard<std::mutex> lock(mutex);
        log.write(operation, seq, event, len, status, frame, data);
    }

    /*
     * Function Name:    close
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close the fixture event recorder.
     */
    void close()
    {
        log.close();
    }
};

/* Shared state for the S05 card control and result producer threads. */
struct IBCS_RESULT_S05_CARD_T
{
    std::mutex mutex;             /* Protects shared service fields. */
    std::condition_variable cond; /* Signals opens and batch changes. */
    bool ctrlReady;               /* Control channel open completed. */
    bool resultReady;             /* Result channel open completed. */
    bool ctrlOk;                  /* Control thread completed cleanly. */
    bool resultOk;                /* Result producer completed cleanly. */
    bool shutdown;                /* Producer and control stop requested. */
    std::uint8_t state;           /* Current service state byte. */
    std::uint64_t activeRun;      /* Active run batch or zero. */
    std::uint64_t prevRun;        /* Previous run batch for stale frame. */
    std::uint64_t lastRun;        /* Last run assigned by START. */
    std::uint64_t generation;     /* START generation counter. */
    std::uint64_t startCount;     /* START commands handled. */
    std::uint64_t stopCount;      /* STOP commands handled. */
    std::uint64_t queryCount;     /* QUERY commands handled. */
    std::uint64_t requestCount;   /* All control requests handled. */
};

/* Shared state for the S05 host control and result threads. */
struct IBCS_RESULT_S05_HOST_T
{
    std::mutex mutex;             /* Protects shared host state. */
    std::condition_variable cond; /* Signals phase transitions. */
    IBCS_RESULT_HOST_RX_T rx;     /* Validation state and counters. */
    bool resultOpened;            /* RESULT channel opened at least once. */
    bool resultClosedFlag;        /* RESULT channel currently closed. */
    bool batch5ReopenDone;        /* Reopened RESULT adopted batch one. */
    bool batch6Done;              /* Second batch observations adopted. */
    bool resultShutdown;          /* Result thread should finish. */
    bool controlOk;               /* Control thread completed cleanly. */
    bool resultOk;                /* Result thread completed cleanly. */
    std::uint64_t controlOwner;   /* Control thread identifier. */
    std::uint64_t resultOwner;    /* Result thread identifier. */
};

/*
 * Function Name:    appendU16
 * Input:            value - 16-bit unsigned value; out - destination bytes.
 * Output:           out - two network-order bytes appended.
 * Returns:          none
 * Description:      Append one 16-bit field in network byte order.
 */
void appendU16(std::uint16_t value, Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U16_BYTES; ++i)
    {
        const std::uint32_t shift =
            IBCS_RESULT_BYTE_BITS * (IBCS_RESULT_U16_BYTES - 1U - i);
        out.push_back(static_cast<std::uint8_t>(
            (static_cast<std::uint32_t>(value) >> shift) &
            IBCS_RESULT_BYTE_MASK));
    }
}

/*
 * Function Name:    appendU32
 * Input:            value - 32-bit unsigned value; out - destination bytes.
 * Output:           out - four network-order bytes appended.
 * Returns:          none
 * Description:      Append one 32-bit field in network byte order.
 */
void appendU32(std::uint32_t value, Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            IBCS_RESULT_BYTE_BITS * (IBCS_RESULT_U32_BYTES - 1U - i);
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_RESULT_BYTE_MASK));
    }
}

/*
 * Function Name:    appendU64
 * Input:            value - 64-bit unsigned value; out - destination bytes.
 * Output:           out - eight network-order bytes appended.
 * Returns:          none
 * Description:      Append one 64-bit field in network byte order.
 */
void appendU64(std::uint64_t value, Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U64_BYTES; ++i)
    {
        const std::uint32_t shift =
            IBCS_RESULT_BYTE_BITS * (IBCS_RESULT_U64_BYTES - 1U - i);
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_RESULT_BYTE_MASK));
    }
}

/*
 * Function Name:    readU16
 * Input:            bytes - source bytes; offset - field start offset.
 * Output:           none
 * Returns:          Network-order 16-bit value or zero when truncated.
 * Description:      Read one 16-bit field from a byte vector.
 */
std::uint16_t readU16(const Bytes &bytes, std::size_t offset)
{
    if ((offset + IBCS_RESULT_U16_BYTES) > bytes.size())
    {
        return 0U;
    }
    std::uint32_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U16_BYTES; ++i)
    {
        value = (value << IBCS_RESULT_BYTE_BITS) |
                static_cast<std::uint32_t>(bytes[offset + i]);
    }
    return static_cast<std::uint16_t>(value);
}

/*
 * Function Name:    readU32
 * Input:            bytes - source bytes; offset - field start offset.
 * Output:           none
 * Returns:          Network-order 32-bit value or zero when truncated.
 * Description:      Read one 32-bit field from a byte vector.
 */
std::uint32_t readU32(const Bytes &bytes, std::size_t offset)
{
    if ((offset + IBCS_RESULT_U32_BYTES) > bytes.size())
    {
        return 0U;
    }
    std::uint32_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U32_BYTES; ++i)
    {
        value = (value << IBCS_RESULT_BYTE_BITS) |
                static_cast<std::uint32_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    readU64
 * Input:            bytes - source bytes; offset - field start offset.
 * Output:           none
 * Returns:          Network-order 64-bit value or zero when truncated.
 * Description:      Read one 64-bit field from a byte vector.
 */
std::uint64_t readU64(const Bytes &bytes, std::size_t offset)
{
    if ((offset + IBCS_RESULT_U64_BYTES) > bytes.size())
    {
        return 0U;
    }
    std::uint64_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_RESULT_U64_BYTES; ++i)
    {
        value = (value << IBCS_RESULT_BYTE_BITS) |
                static_cast<std::uint64_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    threadId
 * Input:            none
 * Output:           none
 * Returns:          Stable numeric identifier for the current thread.
 * Description:      Hash the current thread identifier for owner records.
 */
std::uint64_t threadId()
{
    return static_cast<std::uint64_t>(
        std::hash<std::thread::id>{}(std::this_thread::get_id()));
}

/*
 * Function Name:    opForAction
 * Input:            action - control action byte.
 * Output:           none
 * Returns:          Event operation identifier or zero when invalid.
 * Description:      Map control action bytes to scenario operation values.
 */
std::uint64_t opForAction(std::uint8_t action) noexcept
{
    if (IBCS_RESULT_ACTION_START == action)
    {
        return IBCS_RESULT_OP_START;
    }
    if (IBCS_RESULT_ACTION_QUERY == action)
    {
        return IBCS_RESULT_OP_QUERY;
    }
    if (IBCS_RESULT_ACTION_STOP == action)
    {
        return IBCS_RESULT_OP_STOP;
    }
    return 0U;
}

/*
 * Function Name:    makeResultEvent
 * Input:            kind - event kind byte; status - event status byte;
 *                   op - operation identifier; instance - instance value;
 *                   run - run batch; source - source identifier;
 *                   seq - sequence number; data - payload bytes.
 * Output:           none
 * Returns:          Constructed scenario event.
 * Description:      Build one result scenario event header and payload.
 */
Event makeResultEvent(std::uint8_t kind, std::uint8_t status, std::uint64_t op,
                      std::uint64_t instance, std::uint64_t run,
                      std::uint64_t source, std::uint64_t seq,
                      const Bytes &data)
{
    Event event{};
    event.kind = kind;
    event.status = status;
    event.op = op;
    event.instance = instance;
    event.run = run;
    event.source = source;
    event.seq = seq;
    event.data = data;
    return event;
}

/*
 * Function Name:    encodeObservationPayload
 * Input:            targets - detected target identifiers.
 * Output:           none
 * Returns:          Observation payload with count and target fields.
 * Description:      Encode the test-only observation business payload.
 */
Bytes encodeObservationPayload(const std::vector<std::uint64_t> &targets)
{
    Bytes out;
    out.reserve(
        static_cast<std::size_t>(IBCS_RESULT_OBS_HEADER_BYTES) +
        (static_cast<std::size_t>(IBCS_RESULT_U64_BYTES) * targets.size()));
    out.push_back(1U);
    out.push_back(0U);
    appendU16(0U, out);
    appendU32(static_cast<std::uint32_t>(targets.size()), out);
    for (std::size_t i = 0U; i < targets.size(); ++i)
    {
        appendU64(targets[i], out);
    }
    return out;
}

/*
 * Function Name:    decodeObservationPayload
 * Input:            data - observation payload bytes.
 * Output:           targets - decoded target identifiers on success.
 * Returns:          True when version, flags, count and length match.
 * Description:      Validate and decode one observation business payload.
 */
bool decodeObservationPayload(const Bytes &data,
                              std::vector<std::uint64_t> &targets)
{
    targets.clear();
    if (data.size() < IBCS_RESULT_OBS_HEADER_BYTES)
    {
        return false;
    }
    const std::uint8_t version = data[IBCS_RESULT_OFF_VERSION];
    const std::uint8_t flags = data[IBCS_RESULT_OFF_FLAGS];
    const std::uint16_t reserved = readU16(data, 2U);
    const std::uint32_t count = readU32(data, IBCS_RESULT_OFF_OBS_COUNT);
    if ((version != 1U) || (flags != 0U) || (reserved != 0U) ||
        (count > IBCS_RESULT_MAX_TARGETS))
    {
        return false;
    }
    const std::size_t expected =
        static_cast<std::size_t>(IBCS_RESULT_OBS_HEADER_BYTES) +
        (static_cast<std::size_t>(IBCS_RESULT_U64_BYTES) * count);
    if (data.size() != expected)
    {
        return false;
    }
    for (std::uint32_t i = 0U; i < count; ++i)
    {
        targets.push_back(readU64(
            data, IBCS_RESULT_OFF_OBS_TARGETS +
                      (static_cast<std::size_t>(i) * IBCS_RESULT_U64_BYTES)));
    }
    return true;
}

/*
 * Function Name:    encodeControlRequest
 * Input:            action - action byte; mode - card mode byte;
 *                   commandId - command identifier.
 * Output:           none
 * Returns:          Twelve-byte control request payload.
 * Description:      Encode the test-only S02/S05 control request payload.
 */
Bytes encodeControlRequest(std::uint8_t action, std::uint8_t mode,
                           std::uint64_t commandId)
{
    Bytes out;
    out.reserve(IBCS_RESULT_CONTROL_REQUEST_BYTES);
    out.push_back(1U);
    out.push_back(action);
    out.push_back(mode);
    out.push_back(0U);
    appendU64(commandId, out);
    return out;
}

/*
 * Function Name:    decodeControlRequest
 * Input:            data - control request payload bytes.
 * Output:           action - decoded action byte;
 *                   commandId - decoded command identifier.
 * Returns:          True when the request payload is well formed.
 * Description:      Validate and decode one control request payload.
 */
bool decodeControlRequest(const Bytes &data, std::uint8_t &action,
                          std::uint64_t &commandId)
{
    if (data.size() != IBCS_RESULT_CONTROL_REQUEST_BYTES)
    {
        return false;
    }
    const std::uint8_t version = data[IBCS_RESULT_OFF_VERSION];
    const std::uint8_t decodedAction = data[IBCS_RESULT_OFF_ACTION];
    const std::uint8_t mode = data[IBCS_RESULT_OFF_MODE];
    const std::uint8_t reserved = data[IBCS_RESULT_OFF_RESERVED];
    if ((version != 1U) || (mode != 0U) || (reserved != 0U) ||
        (0U == opForAction(decodedAction)))
    {
        return false;
    }
    action = decodedAction;
    commandId = readU64(data, IBCS_RESULT_OFF_COMMAND);
    return true;
}

/*
 * Function Name:    encodeControlReply
 * Input:            reply - control reply fields.
 * Output:           none
 * Returns:          Forty-byte control reply payload.
 * Description:      Encode the test-only control reply business payload.
 */
Bytes encodeControlReply(const IBCS_RESULT_CONTROL_REPLY_T &reply)
{
    Bytes out;
    out.reserve(IBCS_RESULT_CONTROL_REPLY_BYTES);
    out.push_back(1U);
    out.push_back(reply.result);
    out.push_back(reply.action);
    out.push_back(reply.state);
    appendU64(reply.commandId, out);
    appendU64(reply.instance, out);
    appendU64(reply.run, out);
    appendU64(reply.queryCounter, out);
    appendU32(0U, out);
    return out;
}

/*
 * Function Name:    decodeControlReply
 * Input:            data - control reply payload bytes.
 * Output:           reply - decoded control reply fields.
 * Returns:          True when the reply payload is well formed.
 * Description:      Validate and decode one control reply payload.
 */
bool decodeControlReply(const Bytes &data, IBCS_RESULT_CONTROL_REPLY_T &reply)
{
    if (data.size() != IBCS_RESULT_CONTROL_REPLY_BYTES)
    {
        return false;
    }
    const std::uint8_t version = data[IBCS_RESULT_OFF_VERSION];
    const std::uint8_t result = data[IBCS_RESULT_OFF_RESULT];
    const std::uint8_t action = data[IBCS_RESULT_OFF_REPLY_ACTION];
    const std::uint8_t state = data[IBCS_RESULT_OFF_STATE];
    const std::uint32_t reserved =
        readU32(data, IBCS_RESULT_OFF_REPLY_RESERVED);
    if ((version != 1U) || (reserved != 0U) ||
        ((result != IBCS_RESULT_REPLY_OK) &&
         (result != IBCS_RESULT_REPLY_REJECTED)) ||
        (0U == opForAction(action)) ||
        ((state != IBCS_RESULT_STATE_IDLE) &&
         (state != IBCS_RESULT_STATE_RUNNING)))
    {
        return false;
    }
    reply.result = result;
    reply.action = action;
    reply.state = state;
    reply.commandId = readU64(data, IBCS_RESULT_OFF_REPLY_COMMAND);
    reply.instance = readU64(data, IBCS_RESULT_OFF_INSTANCE);
    reply.run = readU64(data, IBCS_RESULT_OFF_RUN);
    reply.queryCounter = readU64(data, IBCS_RESULT_OFF_QUERY_COUNTER);
    return true;
}

/*
 * Function Name:    encodeQueryRecord
 * Input:            replyPayload - encoded control reply payload;
 *                   queryIndex - local host query index;
 *                   ownerThread - control thread identifier;
 *                   closedWindow - true when RESULT was closed.
 * Output:           none
 * Returns:          Sixty-four-byte query decision record.
 * Description:      Encode one S05 host query decision record.
 */
Bytes encodeQueryRecord(const Bytes &replyPayload, std::uint64_t queryIndex,
                        std::uint64_t ownerThread, bool closedWindow)
{
    Bytes out;
    out.reserve(IBCS_RESULT_QUERY_RECORD_BYTES);
    out.insert(out.end(), replyPayload.begin(), replyPayload.end());
    appendU64(queryIndex, out);
    appendU64(ownerThread, out);
    appendU64(closedWindow ? IBCS_RESULT_QUERY_FLAG_CLOSED : 0ULL, out);
    return out;
}

/*
 * Function Name:    encodeSummary
 * Input:            summary - host summary counters.
 * Output:           none
 * Returns:          Fixed-size summary payload.
 * Description:      Encode one host summary payload with network order.
 */
Bytes encodeSummary(const IBCS_RESULT_SUMMARY_T &summary)
{
    Bytes out;
    out.reserve(IBCS_RESULT_SUMMARY_BYTES);
    out.push_back(1U);
    out.push_back(0U);
    appendU16(0U, out);
    appendU32(0U, out);
    appendU64(summary.adoptedTotal, out);
    appendU64(summary.batch1Adopted, out);
    appendU64(summary.batch1EmptyAdopted, out);
    appendU64(summary.failureRejected, out);
    appendU64(summary.staleRejected, out);
    appendU64(summary.preStartRejected, out);
    appendU64(summary.sourceRejected, out);
    appendU64(summary.seqRejected, out);
    appendU64(summary.staleDeliveries, out);
    appendU64(summary.observerADeliveries, out);
    appendU64(summary.observerBDeliveries, out);
    appendU64(summary.timeoutEvents, out);
    appendU64(summary.batch2Adopted, out);
    appendU64(summary.batch2StaleRejected, out);
    appendU64(summary.revokes, out);
    appendU64(summary.controlRequests, out);
    appendU64(summary.queriesTotal, out);
    appendU64(summary.queriesDuringClose, out);
    appendU64(summary.resultOpens, out);
    appendU64(summary.resultCloses, out);
    return out;
}

/*
 * Function Name:    initHostRx
 * Input:            source - expected observation source identifier.
 * Output:           none
 * Returns:          Initialized host receive state.
 * Description:      Start with no active batch, empty stats and observers.
 */
IBCS_RESULT_HOST_RX_T initHostRx(std::uint64_t source)
{
    IBCS_RESULT_HOST_RX_T rx{};
    rx.activeValid = false;
    rx.activeInstance = IBCS_RESULT_INSTANCE;
    rx.activeRun = 0U;
    rx.hasRetired = false;
    rx.retiredRun = 0U;
    rx.expectedSource = source;
    rx.lastSeqValid = false;
    rx.lastSeq = 0U;
    rx.summary = IBCS_RESULT_SUMMARY_T{};
    rx.observerA = IBCS_RESULT_OBSERVER_T{};
    rx.observerB = IBCS_RESULT_OBSERVER_T{};
    return rx;
}

/*
 * Function Name:    activateRx
 * Input:            rx - receive state to update; run - allowed batch.
 * Output:           rx - active eligibility and sequence state updated.
 * Returns:          none
 * Description:      Record an effective START batch for qualification.
 */
void activateRx(IBCS_RESULT_HOST_RX_T &rx, std::uint64_t run)
{
    rx.activeValid = true;
    rx.activeInstance = IBCS_RESULT_INSTANCE;
    rx.activeRun = run;
    rx.lastSeqValid = false;
    rx.lastSeq = 0U;
}

/*
 * Function Name:    revokeRx
 * Input:            rx - receive state to update.
 * Output:           rx - eligibility revoked and batch retired.
 * Returns:          none
 * Description:      Revoke local eligibility before a STOP or switch.
 */
void revokeRx(IBCS_RESULT_HOST_RX_T &rx)
{
    if (rx.activeValid)
    {
        rx.hasRetired = true;
        rx.retiredRun = rx.activeRun;
    }
    rx.activeValid = false;
    rx.lastSeqValid = false;
    rx.lastSeq = 0U;
    rx.summary.revokes += 1U;
}

/*
 * Function Name:    decideObservation
 * Input:            rx - receive validation state; event - decoded event;
 *                   targets - decoded targets; decoded - payload valid flag.
 * Output:           rx - counters, sequence and observer state updated.
 * Returns:          Decision describing adoption or rejection reason.
 * Description:      Qualify one observation by instance, source, batch,
 *                   sequence, status and payload before local dispatch.
 */
IBCS_RESULT_DECISION_E decideObservation(
    IBCS_RESULT_HOST_RX_T &rx, const Event &event,
    const std::vector<std::uint64_t> &targets, bool decoded)
{
    if (!decoded || (event.kind != IBCS_RESULT_KIND_OBSERVATION))
    {
        return IBCS_RESULT_DECISION_REJECT_DECODE;
    }
    if (rx.hasRetired && (event.run == rx.retiredRun) &&
        ((!rx.activeValid) || (event.run != rx.activeRun)))
    {
        rx.summary.staleRejected += 1U;
        if (rx.activeValid && (IBCS_RESULT_RUN_TWO == rx.activeRun))
        {
            rx.summary.batch2StaleRejected += 1U;
        }
        return IBCS_RESULT_DECISION_REJECT_RETIRED;
    }
    if (!rx.activeValid)
    {
        rx.summary.preStartRejected += 1U;
        return IBCS_RESULT_DECISION_REJECT_PRE_START;
    }
    if (event.instance != rx.activeInstance)
    {
        return IBCS_RESULT_DECISION_REJECT_INSTANCE;
    }
    if (event.source != rx.expectedSource)
    {
        rx.summary.sourceRejected += 1U;
        return IBCS_RESULT_DECISION_REJECT_SOURCE;
    }
    if (event.run != rx.activeRun)
    {
        rx.summary.staleRejected += 1U;
        if (IBCS_RESULT_RUN_TWO == rx.activeRun)
        {
            rx.summary.batch2StaleRejected += 1U;
        }
        return IBCS_RESULT_DECISION_REJECT_BATCH;
    }
    if (rx.lastSeqValid && (event.seq <= rx.lastSeq))
    {
        rx.summary.seqRejected += 1U;
        return IBCS_RESULT_DECISION_REJECT_SEQ;
    }
    rx.lastSeq = event.seq;
    rx.lastSeqValid = true;
    if (event.status != IBCS_RESULT_STATUS_OK)
    {
        if (IBCS_RESULT_STATUS_FAILED == event.status)
        {
            rx.summary.failureRejected += 1U;
        }
        return IBCS_RESULT_DECISION_REJECT_FAILURE;
    }
    if (IBCS_RESULT_RUN_ONE == event.run)
    {
        rx.summary.batch1Adopted += 1U;
        if (targets.empty())
        {
            rx.summary.batch1EmptyAdopted += 1U;
        }
    }
    if (IBCS_RESULT_RUN_TWO == event.run)
    {
        rx.summary.batch2Adopted += 1U;
    }
    rx.summary.adoptedTotal += 1U;
    rx.summary.observerADeliveries += 1U;
    rx.summary.observerBDeliveries += 1U;
    rx.observerA.deliveries += 1U;
    rx.observerA.lastRun = event.run;
    rx.observerA.lastSeq = event.seq;
    rx.observerB.deliveries += 1U;
    rx.observerB.lastRun = event.run;
    rx.observerB.lastSeq = event.seq;
    if (rx.hasRetired && (event.run == rx.retiredRun))
    {
        rx.summary.staleDeliveries += 1U;
    }
    return IBCS_RESULT_DECISION_ADOPT;
}

/*
 * Function Name:    decisionOperation
 * Input:            decision - observation decision value.
 * Output:           none
 * Returns:          Event operation label for the decision.
 * Description:      Map a decision value to its stable event label.
 */
const char *decisionOperation(IBCS_RESULT_DECISION_E decision) noexcept
{
    if (IBCS_RESULT_DECISION_ADOPT == decision)
    {
        return "adopt";
    }
    if (IBCS_RESULT_DECISION_REJECT_DECODE == decision)
    {
        return "reject_decode";
    }
    if (IBCS_RESULT_DECISION_REJECT_PRE_START == decision)
    {
        return "reject_pre_start";
    }
    if (IBCS_RESULT_DECISION_REJECT_RETIRED == decision)
    {
        return "reject_stale";
    }
    if (IBCS_RESULT_DECISION_REJECT_INSTANCE == decision)
    {
        return "reject_instance";
    }
    if (IBCS_RESULT_DECISION_REJECT_SOURCE == decision)
    {
        return "reject_source";
    }
    if (IBCS_RESULT_DECISION_REJECT_BATCH == decision)
    {
        return "reject_stale";
    }
    if (IBCS_RESULT_DECISION_REJECT_SEQ == decision)
    {
        return "reject_seq";
    }
    if (IBCS_RESULT_DECISION_REJECT_FAILURE == decision)
    {
        return "reject_failure";
    }
    return "reject_unknown";
}

/*
 * Function Name:    logDecision
 * Input:            log - event recorder; decision - validation decision;
 *                   event - decoded observation fields; frame - frame bytes;
 *                   payload - decoded observation payload bytes.
 * Output:           log - decision and observer records appended.
 * Returns:          none
 * Description:      Record one adoption or rejection and dispatch adopted
 *                   observations to both local observers.
 */
void logDecision(IBCS_RESULT_LOG_T &log, IBCS_RESULT_DECISION_E decision,
                 const Event &event, const Bytes &frame, const Bytes &payload)
{
    const char *operation = decisionOperation(decision);
    log.write(operation, event.seq, event, frame.size(), 0, frame, payload);
    if (IBCS_RESULT_DECISION_ADOPT == decision)
    {
        log.write("observe_a", event.seq, event, frame.size(), 0, frame,
                  payload);
        log.write("observe_b", event.seq, event, frame.size(), 0, frame,
                  payload);
    }
}

/*
 * Function Name:    writeMarkerFile
 * Input:            path - marker path to write.
 * Output:           none
 * Returns:          True when the marker file was written.
 * Description:      Publish one cross-process phase marker.
 */
bool writeMarkerFile(const std::string &path)
{
    std::ofstream marker(path.c_str(), std::ios::out | std::ios::trunc);
    if (!marker.is_open())
    {
        return false;
    }
    marker << "1\n";
    marker.flush();
    const bool ok = marker.good();
    marker.close();
    return ok;
}

/*
 * Function Name:    waitMarkerFile
 * Input:            path - marker path to wait for;
 *                   timeoutMs - bounded wait budget in milliseconds.
 * Output:           none
 * Returns:          True when the marker file appeared in time.
 * Description:      Poll for a phase marker with a finite budget.
 */
bool waitMarkerFile(const std::string &path, std::uint32_t timeoutMs)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        std::ifstream marker(path.c_str());
        if (marker.good())
        {
            return true;
        }
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_RESULT_POLL_SLICE_MS));
    }
    std::ifstream marker(path.c_str());
    return marker.good();
}

/*
 * Function Name:    ownerPayload
 * Input:            owner - thread identifier to encode.
 * Output:           none
 * Returns:          Eight-byte owner payload.
 * Description:      Encode an owner thread identifier for open records.
 */
Bytes ownerPayload(std::uint64_t owner)
{
    Bytes out;
    appendU64(owner, out);
    return out;
}

/*
 * Function Name:    sendObservation
 * Input:            channel - card RESULT stream channel;
 *                   log - event recorder; source - source identifier;
 *                   run - run batch; seq - observation sequence;
 *                   status - business status byte; targets - targets;
 *                   timeoutMs - send budget in milliseconds.
 * Output:           log - generate and send records appended.
 * Returns:          Send status code.
 * Description:      Generate and send one test observation frame and
 *                   record generation separately from sending.
 */
IBCS_STATUS_E sendObservation(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                              std::uint64_t source, std::uint64_t run,
                              std::uint64_t seq, std::uint8_t status,
                              const std::vector<std::uint64_t> &targets,
                              std::uint32_t timeoutMs)
{
    const Bytes payload = encodeObservationPayload(targets);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_OBSERVATION, status, IBCS_RESULT_OP_RESULT,
        IBCS_RESULT_INSTANCE, run, source, seq, payload);
    const Bytes frame = encode(event);
    log.write("generate", seq, event, payload.size(), 0, Bytes(), payload);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus = ibcsSend(channel, &inputView, timeoutMs);
    log.write("send", seq, event, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    sendControlReply
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder; requestEvent - request event;
 *                   reply - reply business fields.
 * Output:           log - reply record appended.
 * Returns:          Send status code.
 * Description:      Build, encode, send and record one control reply.
 */
IBCS_STATUS_E sendControlReply(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                               const Event &requestEvent,
                               const IBCS_RESULT_CONTROL_REPLY_T &reply)
{
    const Bytes payload = encodeControlReply(reply);
    const Event replyEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REPLY, reply.result, requestEvent.op, reply.instance,
        reply.run, requestEvent.source, requestEvent.seq, payload);
    const Bytes frame = encode(replyEvent);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus =
        ibcsSend(channel, &inputView, IBCS_RESULT_IO_TIMEOUT_MS);
    log.write("reply", replyEvent.seq, replyEvent, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    receiveControlRequest
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder;
 *                   timeoutMs - receive wait budget in milliseconds.
 * Output:           requestEvent - decoded request event;
 *                   action - decoded action byte; commandId - command id.
 * Returns:          True when a valid control request was received.
 * Description:      Receive, decode, validate and record one control
 *                   request from the host fixture.
 */
bool receiveControlRequest(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                           std::uint32_t timeoutMs, Event &requestEvent,
                           std::uint8_t &action, std::uint64_t &commandId)
{
    Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_MAX_REQUEST_FRAME_BYTES),
                 0U);
    IBCS_OUTPUT_T outputView = {buffer.data(),
                                IBCS_RESULT_MAX_REQUEST_FRAME_BYTES, 0U};
    const IBCS_STATUS_E recvStatus = ibcsRecv(channel, &outputView, timeoutMs);
    Bytes frame;
    Event decoded{};
    bool eventDecoded = false;
    if ((IBCS_OK == recvStatus) &&
        (outputView.len <= IBCS_RESULT_MAX_REQUEST_FRAME_BYTES))
    {
        frame.assign(buffer.begin(), buffer.begin() + outputView.len);
        eventDecoded = decode(frame, decoded);
    }
    if (eventDecoded)
    {
        log.write("recv", decoded.seq, decoded, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, decoded.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, Bytes());
    }
    if ((IBCS_OK != recvStatus) || !eventDecoded)
    {
        return false;
    }
    std::uint8_t decodedAction = 0U;
    std::uint64_t decodedCommand = 0U;
    if (!decodeControlRequest(decoded.data, decodedAction, decodedCommand))
    {
        return false;
    }
    const bool valid = (decoded.kind == IBCS_SCENARIO_KIND_REQUEST) &&
                       (decoded.op == opForAction(decodedAction)) &&
                       (decoded.instance == IBCS_RESULT_INSTANCE) &&
                       (decodedCommand == decoded.seq);
    if (!valid)
    {
        return false;
    }
    requestEvent = decoded;
    action = decodedAction;
    commandId = decodedCommand;
    return true;
}

/*
 * Function Name:    callResultControl
 * Input:            channel - host CTRL client channel;
 *                   log - event recorder;
 *                   profile - shared profile with source identifier;
 *                   action - control action byte; op - operation value;
 *                   commandId - command identifier; timeoutMs - budget.
 * Output:           reply - decoded control reply fields;
 *                   callStatus - M1 call status.
 * Returns:          True when the call and reply association succeeded.
 * Description:      Send one control command, record send/receive and
 *                   verify reply header and business association.
 */
bool callResultControl(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                       const IBCS_SCENARIO_PROFILE_T &profile,
                       std::uint8_t action, std::uint64_t op,
                       std::uint64_t commandId, std::uint32_t timeoutMs,
                       IBCS_RESULT_CONTROL_REPLY_T &reply,
                       IBCS_STATUS_E &callStatus)
{
    const Bytes requestPayload = encodeControlRequest(action, 0U, commandId);
    const Event requestEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REQUEST, 0U, op, IBCS_RESULT_INSTANCE, 0U,
        profile.source, commandId, requestPayload);
    const Bytes requestFrame = encode(requestEvent);
    Bytes replyBuffer(
        static_cast<std::size_t>(IBCS_RESULT_MAX_REPLY_FRAME_BYTES), 0U);
    IBCS_OUTPUT_T replyView = {replyBuffer.data(),
                               IBCS_RESULT_MAX_REPLY_FRAME_BYTES, 0U};
    const IBCS_INPUT_T requestView = {
        requestFrame.data(), static_cast<std::uint32_t>(requestFrame.size())};
    callStatus = ibcsCall(channel, &requestView, &replyView, timeoutMs);
    log.write("send", commandId, requestEvent, requestFrame.size(),
              static_cast<std::int64_t>(callStatus), requestFrame,
              requestPayload);
    Bytes replyFrame;
    Event replyEvent{};
    bool replyDecoded = false;
    if ((IBCS_OK == callStatus) &&
        (replyView.len <= IBCS_RESULT_MAX_REPLY_FRAME_BYTES))
    {
        replyFrame.assign(replyBuffer.begin(),
                          replyBuffer.begin() + replyView.len);
        replyDecoded = decode(replyFrame, replyEvent);
    }
    if (replyDecoded)
    {
        log.write("recv", replyEvent.seq, replyEvent, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame,
                  replyEvent.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame, Bytes());
    }
    if ((IBCS_OK != callStatus) || !replyDecoded)
    {
        return false;
    }
    IBCS_RESULT_CONTROL_REPLY_T decodedReply{};
    if (!decodeControlReply(replyEvent.data, decodedReply))
    {
        return false;
    }
    const bool headerOk = (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
                          (replyEvent.op == op) &&
                          (replyEvent.seq == commandId) &&
                          (replyEvent.instance == IBCS_RESULT_INSTANCE) &&
                          (replyEvent.source == profile.source) &&
                          (decodedReply.action == action) &&
                          (decodedReply.commandId == commandId) &&
                          (decodedReply.instance == IBCS_RESULT_INSTANCE);
    if (!headerOk)
    {
        return false;
    }
    reply = decodedReply;
    return true;
}

/*
 * Function Name:    logActivate
 * Input:            log - event recorder; profile - shared profile;
 *                   commandId - START command identifier; run - batch;
 *                   reply - decoded control reply.
 * Output:           log - activate record appended.
 * Returns:          none
 * Description:      Record effective START batch eligibility.
 */
void logActivate(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
                 std::uint64_t commandId, std::uint64_t run,
                 const IBCS_RESULT_CONTROL_REPLY_T &reply)
{
    const Bytes payload = encodeControlReply(reply);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_START,
        IBCS_RESULT_INSTANCE, run, profile.source, commandId, payload);
    log.write("activate", commandId, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logRevoke
 * Input:            log - event recorder; profile - shared profile;
 *                   commandId - upcoming STOP command identifier;
 *                   run - retired batch identifier.
 * Output:           log - revoke record appended.
 * Returns:          none
 * Description:      Record local batch eligibility revocation before STOP.
 */
void logRevoke(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
               std::uint64_t commandId, std::uint64_t run)
{
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_STOP,
        IBCS_RESULT_INSTANCE, run, profile.source, commandId, Bytes());
    log.write("revoke", commandId, event, 0U, 0, Bytes(), Bytes());
}

/*
 * Function Name:    logDeactivate
 * Input:            log - event recorder; profile - shared profile;
 *                   commandId - STOP command identifier;
 *                   reply - decoded control reply.
 * Output:           log - deactivate record appended.
 * Returns:          none
 * Description:      Record confirmed STOP with zero active batch.
 */
void logDeactivate(IBCS_RESULT_LOG_T &log,
                   const IBCS_SCENARIO_PROFILE_T &profile,
                   std::uint64_t commandId,
                   const IBCS_RESULT_CONTROL_REPLY_T &reply)
{
    const Bytes payload = encodeControlReply(reply);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_STOP,
        IBCS_RESULT_INSTANCE, 0U, profile.source, commandId, payload);
    log.write("deactivate", commandId, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logSummary
 * Input:            log - event recorder; profile - shared profile;
 *                   summary - summary counters.
 * Output:           log - summary record appended.
 * Returns:          none
 * Description:      Record final host summary payload for verification.
 */
void logSummary(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
                const IBCS_RESULT_SUMMARY_T &summary)
{
    const Bytes payload = encodeSummary(summary);
    const Event event =
        makeResultEvent(IBCS_RESULT_KIND_SUMMARY, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, payload);
    log.write("summary", 0U, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    makeS05Batch1Targets
 * Input:            index - frame index within the S05 initial batch.
 * Output:           none
 * Returns:          Deterministic target identifiers for one frame.
 * Description:      Compute S05 batch-one targets from the count pattern.
 */
std::vector<std::uint64_t> makeS05Batch1Targets(std::uint32_t index)
{
    std::vector<std::uint64_t> targets;
    const std::uint32_t count =
        IBCS_RESULT_S05_COUNTS[index % IBCS_RESULT_S05_BATCH1_FRAMES];
    for (std::uint32_t i = 0U; i < count; ++i)
    {
        const std::uint64_t base =
            IBCS_RESULT_S05_TARGET_BASE +
            (static_cast<std::uint64_t>(index) * IBCS_RESULT_S05_TARGET_STEP);
        targets.push_back(base + static_cast<std::uint64_t>(i));
    }
    return targets;
}

/*
 * Function Name:    runResultS02Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S02 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when all S02 card operations completed.
 * Description:      Open CTRL and RESULT, send the pre-start frame, then
 *                   answer START/STOP/START/STOP with scripted
 *                   observations, failure, wrong source and stale frames.
 */
int runResultS02Card(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".card.events", "card", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *ctrlChannel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, ctrlEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E openStatus = ibcsOpen(&ctrlChannel, &options);
    log.write("open_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    if ((IBCS_OK != openStatus) || (nullptr == ctrlChannel))
    {
        std::cerr << "[scenario_card] open CTRL failed status=" << openStatus
                  << "\n";
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    IBCS_CHANNEL_T *resultChannel = nullptr;
    const IBCS_CONFIG_T options2 = {IBCS_STREAM_TX, resultEndpoint.c_str(),
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    openStatus = ibcsOpen(&resultChannel, &options2);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    if ((IBCS_OK != openStatus) || (nullptr == resultChannel))
    {
        std::cerr << "[scenario_card] open RESULT failed status=" << openStatus
                  << "\n";
        const IBCS_STATUS_E closeStatus = ibcsClose(&ctrlChannel);
        log.write("close_ctrl", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        std::cerr << "[scenario_card] cannot write ready marker\n";
        const IBCS_STATUS_E closeResult = ibcsClose(&resultChannel);
        log.write("close_result", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeResult), Bytes(), ownerBytes);
        const IBCS_STATUS_E closeCtrl = ibcsClose(&ctrlChannel);
        log.write("close_ctrl", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeCtrl), Bytes(), ownerBytes);
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " ctrl=" << ctrlEndpoint << " result=" << resultEndpoint
              << std::endl;

    bool ok = true;
    const std::uint64_t earlyTargets[1] = {IBCS_RESULT_EARLY_TARGET};
    const std::vector<std::uint64_t> earlyList(earlyTargets, earlyTargets + 1);
    if (IBCS_OK != sendObservation(resultChannel, log, profile.source,
                                   IBCS_RESULT_RUN_EARLY, IBCS_RESULT_EARLY_SEQ,
                                   IBCS_RESULT_STATUS_OK, earlyList,
                                   IBCS_RESULT_IO_TIMEOUT_MS))
    {
        ok = false;
    }

    for (std::uint32_t requestIndex = 0U;
         ok && (requestIndex < IBCS_RESULT_S02_CONTROL_REQUESTS);
         ++requestIndex)
    {
        Event requestEvent{};
        std::uint8_t action = 0U;
        std::uint64_t commandId = 0U;
        if (!receiveControlRequest(ctrlChannel, log, IBCS_RESULT_IO_TIMEOUT_MS,
                                   requestEvent, action, commandId) ||
            (commandId != static_cast<std::uint64_t>(requestIndex)))
        {
            ok = false;
            break;
        }
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        reply.result = IBCS_RESULT_REPLY_OK;
        reply.action = action;
        reply.instance = IBCS_RESULT_INSTANCE;
        reply.commandId = commandId;
        reply.queryCounter = 0U;
        std::uint64_t run = 0U;
        if (IBCS_RESULT_ACTION_START == action)
        {
            run = (0U == requestIndex) ? IBCS_RESULT_RUN_ONE
                                       : IBCS_RESULT_RUN_TWO;
            reply.state = IBCS_RESULT_STATE_RUNNING;
            reply.run = run;
        }
        else if (IBCS_RESULT_ACTION_STOP == action)
        {
            reply.state = IBCS_RESULT_STATE_IDLE;
            reply.run = 0U;
        }
        else
        {
            ok = false;
            break;
        }
        if (IBCS_OK != sendControlReply(ctrlChannel, log, requestEvent, reply))
        {
            ok = false;
            break;
        }
        if (0U == requestIndex)
        {
            const std::uint64_t targetsA[2] = {IBCS_RESULT_BATCH1_TARGET_A,
                                               IBCS_RESULT_BATCH1_TARGET_B};
            const std::uint64_t targetsB[3] = {IBCS_RESULT_BATCH1_TARGET_C,
                                               IBCS_RESULT_BATCH1_TARGET_D,
                                               IBCS_RESULT_BATCH1_TARGET_E};
            const std::vector<std::uint64_t> listA(targetsA, targetsA + 2);
            const std::vector<std::uint64_t> listB(targetsB, targetsB + 3);
            const std::vector<std::uint64_t> emptyList;
            const std::uint64_t wrongListData[1] = {
                IBCS_RESULT_WRONG_SOURCE_TARGET};
            const std::vector<std::uint64_t> wrongList(wrongListData,
                                                       wrongListData + 1);
            const bool sendsOk =
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_ONE,
                                            IBCS_RESULT_BATCH1_SEQ0,
                                            IBCS_RESULT_STATUS_OK, listA,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_ONE,
                                            IBCS_RESULT_BATCH1_SEQ0 + 1U,
                                            IBCS_RESULT_STATUS_OK, emptyList,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_ONE,
                                            IBCS_RESULT_BATCH1_SEQ0 + 2U,
                                            IBCS_RESULT_STATUS_OK, emptyList,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_ONE,
                                            IBCS_RESULT_BATCH1_SEQ0 + 3U,
                                            IBCS_RESULT_STATUS_OK, listB,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK ==
                 sendObservation(resultChannel, log, profile.source,
                                 IBCS_RESULT_RUN_ONE, IBCS_RESULT_FAILURE_SEQ,
                                 IBCS_RESULT_STATUS_FAILED, emptyList,
                                 IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK ==
                 sendObservation(resultChannel, log, IBCS_RESULT_WRONG_SOURCE,
                                 IBCS_RESULT_RUN_ONE, IBCS_RESULT_SOURCE_SEQ,
                                 IBCS_RESULT_STATUS_OK, wrongList,
                                 IBCS_RESULT_IO_TIMEOUT_MS));
            if (!sendsOk)
            {
                ok = false;
            }
        }
        else if (1U == requestIndex)
        {
            const std::uint64_t staleTargets[1] = {
                IBCS_RESULT_STALE_ONE_TARGET};
            const std::vector<std::uint64_t> staleList(staleTargets,
                                                       staleTargets + 1);
            if (IBCS_OK != sendObservation(resultChannel, log, profile.source,
                                           IBCS_RESULT_RUN_ONE,
                                           IBCS_RESULT_STALE_ONE_SEQ,
                                           IBCS_RESULT_STATUS_OK, staleList,
                                           IBCS_RESULT_IO_TIMEOUT_MS))
            {
                ok = false;
            }
        }
        else if (2U == requestIndex)
        {
            const std::uint64_t staleTargets[1] = {
                IBCS_RESULT_STALE_TWO_TARGET};
            const std::vector<std::uint64_t> staleList(staleTargets,
                                                       staleTargets + 1);
            const std::uint64_t batchTargets[2] = {IBCS_RESULT_BATCH2_TARGET_A,
                                                   IBCS_RESULT_BATCH2_TARGET_B};
            const std::vector<std::uint64_t> batchList(batchTargets,
                                                       batchTargets + 2);
            const std::vector<std::uint64_t> emptyList;
            const bool sendsOk =
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_ONE,
                                            IBCS_RESULT_STALE_TWO_SEQ,
                                            IBCS_RESULT_STATUS_OK, staleList,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_TWO,
                                            IBCS_RESULT_BATCH2_SEQ0,
                                            IBCS_RESULT_STATUS_OK, batchList,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(resultChannel, log, profile.source,
                                            IBCS_RESULT_RUN_TWO,
                                            IBCS_RESULT_BATCH2_SEQ0 + 1U,
                                            IBCS_RESULT_STATUS_OK, emptyList,
                                            IBCS_RESULT_IO_TIMEOUT_MS));
            if (!sendsOk)
            {
                ok = false;
            }
        }
        else
        {
            /* Final STOP has no additional result frames. */
        }
    }
    const IBCS_STATUS_E closeResult = ibcsClose(&resultChannel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeResult), Bytes(), ownerBytes);
    const IBCS_STATUS_E closeCtrl = ibcsClose(&ctrlChannel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeCtrl), Bytes(), ownerBytes);
    if ((IBCS_OK != closeResult) || (IBCS_OK != closeCtrl))
    {
        ok = false;
    }
    if (ok)
    {
        std::cout << "[scenario_card] S02 ok requests="
                  << IBCS_RESULT_S02_CONTROL_REQUESTS << "\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

/*
 * Function Name:    receiveObservationS02
 * Input:            channel - host RESULT receive channel;
 *                   log - event recorder; rx - validation state;
 *                   budgetMs - receive wait budget.
 * Output:           rx - counters and observers updated;
 *                   recvStatusOut - receive status.
 * Returns:          True when a frame was received and processed.
 * Description:      Receive one observation frame, record it, validate it
 *                   and dispatch qualified results to both observers.
 */
bool receiveObservationS02(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                           IBCS_RESULT_HOST_RX_T &rx, std::uint32_t budgetMs,
                           IBCS_STATUS_E &recvStatusOut)
{
    Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_MAX_OBS_FRAME_BYTES), 0U);
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_RESULT_MAX_OBS_FRAME_BYTES,
                                0U};
    const IBCS_STATUS_E recvStatus = ibcsRecv(channel, &outputView, budgetMs);
    recvStatusOut = recvStatus;
    Bytes frame;
    Event event{};
    bool eventDecoded = false;
    std::vector<std::uint64_t> targets;
    bool payloadDecoded = false;
    if ((IBCS_OK == recvStatus) &&
        (outputView.len <= IBCS_RESULT_MAX_OBS_FRAME_BYTES))
    {
        frame.assign(buffer.begin(), buffer.begin() + outputView.len);
        eventDecoded = decode(frame, event);
        if (eventDecoded && (event.kind == IBCS_RESULT_KIND_OBSERVATION))
        {
            payloadDecoded = decodeObservationPayload(event.data, targets);
        }
    }
    const bool decoded = eventDecoded &&
                         (event.kind == IBCS_RESULT_KIND_OBSERVATION) &&
                         payloadDecoded;
    const Bytes payload = decoded ? event.data : Bytes();
    if (eventDecoded)
    {
        log.write("recv", event.seq, event, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, payload);
    }
    else
    {
        log.write("recv", 0U, Event{}, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, Bytes());
    }
    if ((IBCS_OK != recvStatus) || !eventDecoded)
    {
        return false;
    }
    const IBCS_RESULT_DECISION_E decision =
        decideObservation(rx, event, targets, decoded);
    logDecision(log, decision, event, frame, payload);
    return true;
}

/*
 * Function Name:    runResultS02Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S02 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when S02 host qualification completed.
 * Description:      Open RESULT before CTRL, reject the pre-start frame,
 *                   run START, receive normal, failure, wrong-source and
 *                   timeout cases, revoke before STOP, and verify stale
 *                   batch isolation across a second run.
 */
int runResultS02Host(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_RESULT_HOST_RX_T rx = initHostRx(profile.source);
    bool ok = true;
    IBCS_CHANNEL_T *resultChannel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E openStatus = ibcsOpen(&resultChannel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    if ((IBCS_OK == openStatus) && (nullptr != resultChannel))
    {
        rx.summary.resultOpens += 1U;
    }
    else
    {
        ok = false;
    }
    IBCS_CHANNEL_T *ctrlChannel = nullptr;
    if (ok)
    {
        const IBCS_CONFIG_T options2 = {IBCS_RPC_CLIENT, ctrlEndpoint.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        openStatus = ibcsOpen(&ctrlChannel, &options2);
        log.write("open_ctrl", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
        if ((IBCS_OK != openStatus) || (nullptr == ctrlChannel))
        {
            ok = false;
        }
    }
    if (!ok)
    {
        std::cerr << "[scenario_host] open failed\n";
        if (nullptr != resultChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&resultChannel);
            log.write("close_result", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        if (nullptr != ctrlChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&ctrlChannel);
            log.write("close_ctrl", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }

    std::uint64_t commandId = 0U;
    IBCS_STATUS_E recvStatus = IBCS_INVALID;

    /* Prepare RESULT receive and reject the pre-start observation. */
    if (!receiveObservationS02(resultChannel, log, rx,
                               IBCS_RESULT_IO_TIMEOUT_MS, recvStatus))
    {
        ok = false;
    }
    if (ok)
    {
        /* Batch one START. */
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        IBCS_STATUS_E callStatus = IBCS_INVALID;
        commandId = 0U;
        const bool called = callResultControl(
            ctrlChannel, log, profile, IBCS_RESULT_ACTION_START,
            IBCS_RESULT_OP_START, commandId, IBCS_RESULT_IO_TIMEOUT_MS, reply,
            callStatus);
        rx.summary.controlRequests += 1U;
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_RUNNING != reply.state) ||
            (IBCS_RESULT_RUN_ONE != reply.run))
        {
            ok = false;
        }
        else
        {
            activateRx(rx, reply.run);
            logActivate(log, profile, commandId, reply.run, reply);
        }
        for (std::uint32_t i = 0U; ok && (i < 6U); ++i)
        {
            if (!receiveObservationS02(resultChannel, log, rx,
                                       IBCS_RESULT_IO_TIMEOUT_MS, recvStatus))
            {
                ok = false;
            }
        }
    }
    if (ok)
    {
        /* No new inference: a short receive must time out, not fabricate. */
        Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_MAX_OBS_FRAME_BYTES),
                     0U);
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    IBCS_RESULT_MAX_OBS_FRAME_BYTES, 0U};
        const IBCS_STATUS_E timeoutStatus =
            ibcsRecv(resultChannel, &outputView, IBCS_RESULT_SHORT_TIMEOUT_MS);
        const Event timeoutEvent = makeResultEvent(
            IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
            rx.activeRun, profile.source, 0U, Bytes());
        log.write("timeout", 0U, timeoutEvent, 0U,
                  static_cast<std::int64_t>(timeoutStatus), Bytes(), Bytes());
        if (IBCS_TIMEOUT == timeoutStatus)
        {
            rx.summary.timeoutEvents += 1U;
        }
        else
        {
            ok = false;
        }
    }
    if (ok)
    {
        /* Revoke local eligibility before sending STOP. */
        commandId = 1U;
        revokeRx(rx);
        logRevoke(log, profile, commandId, IBCS_RESULT_RUN_ONE);
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        IBCS_STATUS_E callStatus = IBCS_INVALID;
        const bool called = callResultControl(
            ctrlChannel, log, profile, IBCS_RESULT_ACTION_STOP,
            IBCS_RESULT_OP_STOP, commandId, IBCS_RESULT_IO_TIMEOUT_MS, reply,
            callStatus);
        rx.summary.controlRequests += 1U;
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_IDLE != reply.state))
        {
            ok = false;
        }
        else
        {
            logDeactivate(log, profile, commandId, reply);
        }
        if (ok && !receiveObservationS02(resultChannel, log, rx,
                                         IBCS_RESULT_IO_TIMEOUT_MS, recvStatus))
        {
            ok = false;
        }
    }
    if (ok)
    {
        /* Batch two START, stale old-batch frame and qualified results. */
        commandId = 2U;
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        IBCS_STATUS_E callStatus = IBCS_INVALID;
        const bool called = callResultControl(
            ctrlChannel, log, profile, IBCS_RESULT_ACTION_START,
            IBCS_RESULT_OP_START, commandId, IBCS_RESULT_IO_TIMEOUT_MS, reply,
            callStatus);
        rx.summary.controlRequests += 1U;
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_RUNNING != reply.state) ||
            (IBCS_RESULT_RUN_TWO != reply.run))
        {
            ok = false;
        }
        else
        {
            activateRx(rx, reply.run);
            logActivate(log, profile, commandId, reply.run, reply);
        }
        for (std::uint32_t i = 0U; ok && (i < 3U); ++i)
        {
            if (!receiveObservationS02(resultChannel, log, rx,
                                       IBCS_RESULT_IO_TIMEOUT_MS, recvStatus))
            {
                ok = false;
            }
        }
    }
    if (ok)
    {
        /* Revoke batch two before the final STOP. */
        commandId = 3U;
        revokeRx(rx);
        logRevoke(log, profile, commandId, IBCS_RESULT_RUN_TWO);
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        IBCS_STATUS_E callStatus = IBCS_INVALID;
        const bool called = callResultControl(
            ctrlChannel, log, profile, IBCS_RESULT_ACTION_STOP,
            IBCS_RESULT_OP_STOP, commandId, IBCS_RESULT_IO_TIMEOUT_MS, reply,
            callStatus);
        rx.summary.controlRequests += 1U;
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_IDLE != reply.state))
        {
            ok = false;
        }
        else
        {
            logDeactivate(log, profile, commandId, reply);
        }
    }
    const IBCS_STATUS_E closeCtrl = ibcsClose(&ctrlChannel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeCtrl), Bytes(), ownerBytes);
    const IBCS_STATUS_E closeResult = ibcsClose(&resultChannel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeResult), Bytes(), ownerBytes);
    rx.summary.resultCloses += 1U;
    if ((IBCS_OK != closeCtrl) || (IBCS_OK != closeResult))
    {
        ok = false;
    }
    logSummary(log, profile, rx.summary);
    if (ok)
    {
        std::cout << "[scenario_host] S02 ok adopted="
                  << rx.summary.adoptedTotal
                  << " empty=" << rx.summary.batch1EmptyAdopted
                  << " stale=" << rx.summary.staleDeliveries << "\n";
    }
    else
    {
        std::cerr << "[scenario_host] S02 failed\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

/*
 * Function Name:    logS05Query
 * Input:            log - event recorder; profile - shared profile;
 *                   reply - decoded control reply; queryIndex - query index;
 *                   owner - control thread identifier;
 *                   closedWindow - true when RESULT was closed.
 * Output:           log - query record appended.
 * Returns:          none
 * Description:      Record one S05 query reply decision and window flag.
 */
void logS05Query(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
                 const IBCS_RESULT_CONTROL_REPLY_T &reply,
                 std::uint64_t queryIndex, std::uint64_t owner,
                 bool closedWindow)
{
    const Bytes replyPayload = encodeControlReply(reply);
    const Bytes record =
        encodeQueryRecord(replyPayload, queryIndex, owner, closedWindow);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_DECISION, reply.result, IBCS_RESULT_OP_QUERY,
        reply.instance, reply.run, profile.source, reply.commandId, record);
    log.write("query", reply.commandId, event, record.size(), 0, Bytes(),
              record);
}

/*
 * Function Name:    s05CardControl
 * Input:            shared - shared card state;
 *                   log - event recorder; profile - shared profile;
 *                   ctrlEndpoint - card CTRL endpoint.
 * Output:           shared - service state and command counters updated;
 *                   log - control events appended.
 * Returns:          True when all control requests completed.
 * Description:      Own the CTRL REP handle, serve START/QUERY/STOP and
 *                   signal the RESULT producer on batch changes.
 */
bool s05CardControl(IBCS_RESULT_S05_CARD_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &ctrlEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, ctrlEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.ctrlReady = true;
        shared.ctrlOk = (IBCS_OK == openStatus) && (nullptr != channel);
        shared.cond.notify_all();
    }
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        return false;
    }
    bool ok = true;
    while (ok)
    {
        Event requestEvent{};
        std::uint8_t action = 0U;
        std::uint64_t commandId = 0U;
        if (!receiveControlRequest(channel, log, IBCS_RESULT_IO_TIMEOUT_MS,
                                   requestEvent, action, commandId))
        {
            ok = false;
            break;
        }
        IBCS_RESULT_CONTROL_REPLY_T reply{};
        reply.result = IBCS_RESULT_REPLY_OK;
        reply.action = action;
        reply.instance = IBCS_RESULT_INSTANCE;
        reply.commandId = commandId;
        bool stopComplete = false;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.requestCount += 1U;
            if (IBCS_RESULT_ACTION_START == action)
            {
                const std::uint64_t run = (0U == shared.startCount)
                                              ? IBCS_RESULT_RUN_ONE
                                              : IBCS_RESULT_RUN_TWO;
                shared.prevRun = shared.lastRun;
                shared.lastRun = run;
                shared.activeRun = run;
                shared.state = IBCS_RESULT_STATE_RUNNING;
                shared.startCount += 1U;
                shared.generation += 1U;
                reply.state = IBCS_RESULT_STATE_RUNNING;
                reply.run = run;
                shared.cond.notify_all();
            }
            else if (IBCS_RESULT_ACTION_QUERY == action)
            {
                shared.queryCount += 1U;
                reply.state = shared.state;
                reply.run = (IBCS_RESULT_STATE_RUNNING == shared.state)
                                ? shared.activeRun
                                : 0U;
                reply.queryCounter = shared.queryCount;
            }
            else if (IBCS_RESULT_ACTION_STOP == action)
            {
                shared.stopCount += 1U;
                shared.state = IBCS_RESULT_STATE_IDLE;
                shared.activeRun = 0U;
                reply.state = IBCS_RESULT_STATE_IDLE;
                reply.run = 0U;
                if (shared.stopCount >= 2U)
                {
                    shared.shutdown = true;
                    stopComplete = true;
                    shared.cond.notify_all();
                }
            }
            else
            {
                reply.result = IBCS_RESULT_REPLY_REJECTED;
                reply.state = shared.state;
                reply.run = shared.activeRun;
            }
        }
        if (IBCS_OK != sendControlReply(channel, log, requestEvent, reply))
        {
            ok = false;
            break;
        }
        if (stopComplete)
        {
            break;
        }
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        if (!ok)
        {
            shared.ctrlOk = false;
            shared.shutdown = true;
            shared.cond.notify_all();
        }
    }
    return ok;
}

/*
 * Function Name:    s05CardProduce
 * Input:            shared - shared card state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           shared - result readiness and completion updated;
 *                   log - generate and send records appended.
 * Returns:          True when the producer finished cleanly.
 * Description:      Own the RESULT PUSH handle, wait for effective START
 *                   markers and emit scripted observations with pacing.
 */
bool s05CardProduce(IBCS_RESULT_S05_CARD_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &resultEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultReady = true;
        shared.resultOk = (IBCS_OK == openStatus) && (nullptr != channel);
        shared.cond.notify_all();
    }
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        return false;
    }
    bool ok = true;
    std::uint64_t seenGeneration = 0U;
    while (ok)
    {
        std::uint64_t run = 0U;
        std::uint64_t prevRun = 0U;
        std::uint64_t generation = 0U;
        bool shutdown = false;
        {
            std::unique_lock<std::mutex> lock(shared.mutex);
            shared.cond.wait(lock, [&shared, seenGeneration]() {
                return shared.shutdown || (shared.generation != seenGeneration);
            });
            shutdown = shared.shutdown;
            generation = shared.generation;
            run = shared.activeRun;
            prevRun = shared.prevRun;
        }
        if (shutdown && (generation == seenGeneration))
        {
            break;
        }
        seenGeneration = generation;
        if (0U == run)
        {
            continue;
        }
        const std::string markerPath =
            profilePath + ((IBCS_RESULT_RUN_ONE == run)
                               ? ".s05.started"
                               : ".s05.batch6.started");
        if (!waitMarkerFile(markerPath, IBCS_RESULT_MARKER_WAIT_MS))
        {
            ok = false;
            break;
        }
        if ((IBCS_RESULT_RUN_TWO == run) && (IBCS_RESULT_RUN_ONE == prevRun))
        {
            const std::vector<std::uint64_t> staleList(
                1U, IBCS_RESULT_S05_STALE_TARGET);
            if (IBCS_OK != sendObservation(channel, log, profile.source,
                                           prevRun, IBCS_RESULT_S05_STALE_SEQ,
                                           IBCS_RESULT_STATUS_OK, staleList,
                                           IBCS_RESULT_IO_TIMEOUT_MS))
            {
                ok = false;
                break;
            }
        }
        if (IBCS_RESULT_RUN_ONE == run)
        {
            for (std::uint32_t i = 0U;
                 ok && (i < IBCS_RESULT_S05_BATCH1_FRAMES); ++i)
            {
                const std::vector<std::uint64_t> targets =
                    makeS05Batch1Targets(i);
                if (IBCS_OK !=
                    sendObservation(channel, log, profile.source, run,
                                    IBCS_RESULT_S05_BATCH1_SEQ0 +
                                        static_cast<std::uint64_t>(i),
                                    IBCS_RESULT_STATUS_OK, targets,
                                    IBCS_RESULT_IO_TIMEOUT_MS))
                {
                    ok = false;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(
                    IBCS_RESULT_S05_FRAME_INTERVAL_MS));
            }
        }
        else
        {
            const std::uint64_t targetsA[2] = {IBCS_RESULT_BATCH2_TARGET_A,
                                               IBCS_RESULT_BATCH2_TARGET_B};
            const std::vector<std::uint64_t> listA(targetsA, targetsA + 2);
            const std::vector<std::uint64_t> emptyList;
            const bool sendsOk =
                (IBCS_OK == sendObservation(channel, log, profile.source, run,
                                            IBCS_RESULT_S05_BATCH2_SEQ0,
                                            IBCS_RESULT_STATUS_OK, listA,
                                            IBCS_RESULT_IO_TIMEOUT_MS)) &&
                (IBCS_OK == sendObservation(channel, log, profile.source, run,
                                            IBCS_RESULT_S05_BATCH2_SEQ0 + 1U,
                                            IBCS_RESULT_STATUS_OK, emptyList,
                                            IBCS_RESULT_IO_TIMEOUT_MS));
            if (!sendsOk)
            {
                ok = false;
                break;
            }
        }
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultOk = shared.resultOk && ok;
        if (!ok)
        {
            shared.shutdown = true;
            shared.cond.notify_all();
        }
    }
    return ok;
}

/*
 * Function Name:    runResultS05Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S05 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when both card owner threads completed.
 * Description:      Open CTRL and RESULT on separate owner threads, wait
 *                   for both, publish readiness and join cleanly.
 */
int runResultS05Card(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".card.events", "card", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    IBCS_RESULT_S05_CARD_T shared{};
    shared.ctrlReady = false;
    shared.resultReady = false;
    shared.ctrlOk = false;
    shared.resultOk = false;
    shared.shutdown = false;
    shared.state = IBCS_RESULT_STATE_IDLE;
    shared.activeRun = 0U;
    shared.prevRun = 0U;
    shared.lastRun = 0U;
    shared.generation = 0U;
    shared.startCount = 0U;
    shared.stopCount = 0U;
    shared.queryCount = 0U;
    shared.requestCount = 0U;
    bool controlResult = false;
    bool producerResult = false;
    std::thread controlThread;
    std::thread producerThread;
    bool readyOk = false;
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        controlThread = std::thread([&shared, &log, &profile, &ctrlEndpoint]() {
            const bool ok = s05CardControl(shared, log, profile, ctrlEndpoint);
            std::lock_guard<std::mutex> guard(shared.mutex);
            shared.ctrlOk = shared.ctrlOk && ok;
        });
        producerThread = std::thread(
            [&shared, &log, &profile, &profilePath, &resultEndpoint]() {
                const bool ok = s05CardProduce(shared, log, profile,
                                               profilePath, resultEndpoint);
                std::lock_guard<std::mutex> guard(shared.mutex);
                shared.resultOk = shared.resultOk && ok;
            });
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S05_DEADLINE_MS);
        while ((!shared.ctrlReady || !shared.resultReady) &&
               (std::chrono::steady_clock::now() < deadline))
        {
            shared.cond.wait_until(lock, deadline);
        }
        readyOk = shared.ctrlReady && shared.resultReady && shared.ctrlOk &&
                  shared.resultOk;
        if (!readyOk)
        {
            shared.shutdown = true;
            shared.cond.notify_all();
        }
    }
    if (!readyOk)
    {
        controlThread.join();
        producerThread.join();
        std::cerr << "[scenario_card] S05 open failed\n";
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    const std::uint64_t owner = threadId();
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, Bytes());
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        std::cerr << "[scenario_card] cannot write ready marker\n";
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.shutdown = true;
        shared.cond.notify_all();
        controlThread.join();
        producerThread.join();
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " ctrl=" << ctrlEndpoint << " result=" << resultEndpoint
              << std::endl;
    controlThread.join();
    producerThread.join();
    /* Main thread only observes completion; handles were owned elsewhere. */
    static_cast<void>(owner);
    controlResult = shared.ctrlOk;
    producerResult = shared.resultOk;
    log.close();
    if (!controlResult || !producerResult)
    {
        std::cerr << "[scenario_card] S05 failed control=" << controlResult
                  << " producer=" << producerResult << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] S05 ok requests=" << shared.requestCount
              << " queries=" << shared.queryCount
              << " starts=" << shared.startCount
              << " stops=" << shared.stopCount << "\n";
    return IBCS_RESULT_EXIT_OK;
}

/*
 * Function Name:    s05HostControl
 * Input:            shared - shared host state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   ctrlEndpoint - card CTRL endpoint.
 * Output:           shared - phase flags and counters updated;
 *                   log - control events appended.
 * Returns:          True when control commands all succeeded.
 * Description:      Own the CTRL REQ handle, issue START and continuous
 *                   QUERY requests during RESULT close and reopen, switch
 *                   batches and stop cleanly.
 */
bool s05HostControl(IBCS_RESULT_S05_HOST_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &ctrlEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, ctrlEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlOk = false;
        shared.resultShutdown = true;
        shared.cond.notify_all();
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlOwner = owner;
    }
    bool ok = true;
    std::uint64_t commandId = 0U;
    std::uint64_t queryIndex = 0U;
    IBCS_STATUS_E callStatus = IBCS_INVALID;
    IBCS_RESULT_CONTROL_REPLY_T reply{};
    /* Initial QUERY before START must observe IDLE with no run. */
    bool called = callResultControl(
        channel, log, profile, IBCS_RESULT_ACTION_QUERY, IBCS_RESULT_OP_QUERY,
        commandId, IBCS_RESULT_IO_TIMEOUT_MS, reply, callStatus);
    if (called)
    {
        logS05Query(log, profile, reply, queryIndex, owner, false);
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.rx.summary.controlRequests += 1U;
        if (called)
        {
            shared.rx.summary.queriesTotal += 1U;
        }
    }
    queryIndex += 1U;
    if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
        (IBCS_RESULT_STATE_IDLE != reply.state) || (0U != reply.run) ||
        (0U != reply.commandId))
    {
        ok = false;
    }
    if (ok)
    {
        commandId = 1U;
        called =
            callResultControl(channel, log, profile, IBCS_RESULT_ACTION_START,
                              IBCS_RESULT_OP_START, commandId,
                              IBCS_RESULT_IO_TIMEOUT_MS, reply, callStatus);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rx.summary.controlRequests += 1U;
        }
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_RUNNING != reply.state) ||
            (IBCS_RESULT_RUN_ONE != reply.run))
        {
            ok = false;
        }
        else
        {
            logActivate(log, profile, commandId, reply.run, reply);
            std::lock_guard<std::mutex> lock(shared.mutex);
            activateRx(shared.rx, reply.run);
        }
        if (ok)
        {
            /* Wait until the RESULT owner opened its handle before frames. */
            std::unique_lock<std::mutex> lock(shared.mutex);
            const auto deadline =
                std::chrono::steady_clock::now() +
                std::chrono::milliseconds(IBCS_RESULT_S05_DEADLINE_MS);
            while (!shared.resultOpened &&
                   (std::chrono::steady_clock::now() < deadline))
            {
                shared.cond.wait_until(lock, deadline);
            }
            if (!shared.resultOpened)
            {
                ok = false;
            }
        }
        if (ok && !writeMarkerFile(profilePath + ".s05.started"))
        {
            ok = false;
        }
    }
    bool switchDone = false;
    bool finalQueryDone = false;
    bool finalStopDone = false;
    const auto loopDeadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S05_DEADLINE_MS);
    while (ok && !finalStopDone &&
           (std::chrono::steady_clock::now() < loopDeadline))
    {
        bool reopenDone = false;
        bool batch6Done = false;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            reopenDone = shared.batch5ReopenDone;
            batch6Done = shared.batch6Done;
        }
        if (reopenDone && !switchDone)
        {
            /* Revoke batch one, STOP, START batch two. */
            commandId += 1U;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                revokeRx(shared.rx);
            }
            logRevoke(log, profile, commandId, IBCS_RESULT_RUN_ONE);
            called = callResultControl(
                channel, log, profile, IBCS_RESULT_ACTION_STOP,
                IBCS_RESULT_OP_STOP, commandId, IBCS_RESULT_IO_TIMEOUT_MS,
                reply, callStatus);
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.rx.summary.controlRequests += 1U;
            }
            if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
                (IBCS_RESULT_STATE_IDLE != reply.state))
            {
                ok = false;
                break;
            }
            logDeactivate(log, profile, commandId, reply);
            commandId += 1U;
            called = callResultControl(
                channel, log, profile, IBCS_RESULT_ACTION_START,
                IBCS_RESULT_OP_START, commandId, IBCS_RESULT_IO_TIMEOUT_MS,
                reply, callStatus);
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.rx.summary.controlRequests += 1U;
            }
            if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
                (IBCS_RESULT_STATE_RUNNING != reply.state) ||
                (IBCS_RESULT_RUN_TWO != reply.run))
            {
                ok = false;
                break;
            }
            logActivate(log, profile, commandId, reply.run, reply);
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                activateRx(shared.rx, reply.run);
            }
            if (!writeMarkerFile(profilePath + ".s05.batch6.started"))
            {
                ok = false;
                break;
            }
            switchDone = true;
            continue;
        }
        if (switchDone && batch6Done)
        {
            if (!finalQueryDone)
            {
                commandId += 1U;
                bool closedWindow = false;
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    closedWindow = shared.resultClosedFlag;
                }
                called = callResultControl(
                    channel, log, profile, IBCS_RESULT_ACTION_QUERY,
                    IBCS_RESULT_OP_QUERY, commandId, IBCS_RESULT_IO_TIMEOUT_MS,
                    reply, callStatus);
                if (called)
                {
                    logS05Query(log, profile, reply, queryIndex, owner,
                                closedWindow);
                }
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    shared.rx.summary.controlRequests += 1U;
                    if (called)
                    {
                        shared.rx.summary.queriesTotal += 1U;
                        if (closedWindow)
                        {
                            shared.rx.summary.queriesDuringClose += 1U;
                            shared.cond.notify_all();
                        }
                    }
                }
                queryIndex += 1U;
                if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
                    (IBCS_RESULT_STATE_RUNNING != reply.state) ||
                    (IBCS_RESULT_RUN_TWO != reply.run))
                {
                    ok = false;
                    break;
                }
                finalQueryDone = true;
            }
            commandId += 1U;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                revokeRx(shared.rx);
            }
            logRevoke(log, profile, commandId, IBCS_RESULT_RUN_TWO);
            called = callResultControl(
                channel, log, profile, IBCS_RESULT_ACTION_STOP,
                IBCS_RESULT_OP_STOP, commandId, IBCS_RESULT_IO_TIMEOUT_MS,
                reply, callStatus);
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.rx.summary.controlRequests += 1U;
            }
            if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
                (IBCS_RESULT_STATE_IDLE != reply.state))
            {
                ok = false;
                break;
            }
            logDeactivate(log, profile, commandId, reply);
            finalStopDone = true;
            break;
        }
        bool closedWindow = false;
        const std::uint64_t expectedRun =
            switchDone ? IBCS_RESULT_RUN_TWO : IBCS_RESULT_RUN_ONE;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            closedWindow = shared.resultClosedFlag;
        }
        commandId += 1U;
        called =
            callResultControl(channel, log, profile, IBCS_RESULT_ACTION_QUERY,
                              IBCS_RESULT_OP_QUERY, commandId,
                              IBCS_RESULT_IO_TIMEOUT_MS, reply, callStatus);
        if (called)
        {
            logS05Query(log, profile, reply, queryIndex, owner, closedWindow);
        }
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rx.summary.controlRequests += 1U;
            if (called)
            {
                shared.rx.summary.queriesTotal += 1U;
                if (closedWindow)
                {
                    shared.rx.summary.queriesDuringClose += 1U;
                    shared.cond.notify_all();
                }
            }
        }
        queryIndex += 1U;
        if (!called || (IBCS_RESULT_REPLY_OK != reply.result) ||
            (IBCS_RESULT_STATE_RUNNING != reply.state) ||
            (expectedRun != reply.run))
        {
            ok = false;
            break;
        }
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_RESULT_S05_QUERY_INTERVAL_MS));
    }
    if (!finalStopDone)
    {
        ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultShutdown = true;
        shared.cond.notify_all();
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlOk = ok;
    }
    return ok;
}

/*
 * Function Name:    s05HostReceive
 * Input:            shared - shared host state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           shared - receive stats, phase flags updated;
 *                   log - receive and decision events appended.
 * Returns:          True when RESULT lifecycle completed cleanly.
 * Description:      Own the RESULT PULL handle in one thread, receive
 *                   and dispatch qualified observations, close and reopen
 *                   independently while CTRL queries continue.
 */
bool s05HostReceive(IBCS_RESULT_S05_HOST_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &resultEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        0U, profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    bool ok = (IBCS_OK == openStatus) && (nullptr != channel);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultOwner = owner;
        if (ok)
        {
            shared.rx.summary.resultOpens += 1U;
        }
        shared.resultOpened = ok;
        shared.resultOk = ok;
        shared.cond.notify_all();
    }
    if (!ok)
    {
        return false;
    }
    bool closeDone = false;
    bool batch5ReopenSignalled = false;
    bool batch6Signalled = false;
    std::uint64_t adoptedAtReopen = 0U;
    while (ok)
    {
        bool shutdown = false;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shutdown = shared.resultShutdown;
        }
        if (shutdown)
        {
            break;
        }
        Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_MAX_OBS_FRAME_BYTES),
                     0U);
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    IBCS_RESULT_MAX_OBS_FRAME_BYTES, 0U};
        const IBCS_STATUS_E recvStatus =
            ibcsRecv(channel, &outputView, IBCS_RESULT_S05_RECV_TIMEOUT_MS);
        Bytes frame;
        Event event{};
        bool eventDecoded = false;
        std::vector<std::uint64_t> targets;
        bool payloadDecoded = false;
        if ((IBCS_OK == recvStatus) &&
            (outputView.len <= IBCS_RESULT_MAX_OBS_FRAME_BYTES))
        {
            frame.assign(buffer.begin(), buffer.begin() + outputView.len);
            eventDecoded = decode(frame, event);
            if (eventDecoded && (event.kind == IBCS_RESULT_KIND_OBSERVATION))
            {
                payloadDecoded = decodeObservationPayload(event.data, targets);
            }
        }
        const bool decoded = eventDecoded &&
                             (event.kind == IBCS_RESULT_KIND_OBSERVATION) &&
                             payloadDecoded;
        const Bytes payload = decoded ? event.data : Bytes();
        if (eventDecoded)
        {
            log.write("recv", event.seq, event, frame.size(),
                      static_cast<std::int64_t>(recvStatus), frame, payload);
        }
        else
        {
            log.write("recv", 0U, Event{}, frame.size(),
                      static_cast<std::int64_t>(recvStatus), frame, Bytes());
        }
        if (IBCS_OK == recvStatus)
        {
            if (!eventDecoded)
            {
                ok = false;
                break;
            }
            IBCS_RESULT_DECISION_E decision =
                IBCS_RESULT_DECISION_REJECT_DECODE;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                decision =
                    decideObservation(shared.rx, event, targets, decoded);
            }
            logDecision(log, decision, event, frame, payload);
            bool closeNow = false;
            std::uint64_t adoptedBatch1 = 0U;
            std::uint64_t adoptedBatch2 = 0U;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                adoptedBatch1 = shared.rx.summary.batch1Adopted;
                adoptedBatch2 = shared.rx.summary.batch2Adopted;
                closeNow = (!closeDone) && (adoptedBatch1 >= 2U);
            }
            if (closeNow)
            {
                const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
                log.write("close_result", 0U, contextEvent, 0U,
                          static_cast<std::int64_t>(closeStatus), Bytes(),
                          ownerBytes);
                if (IBCS_OK != closeStatus)
                {
                    ok = false;
                    break;
                }
                closeDone = true;
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    shared.rx.summary.resultCloses += 1U;
                    shared.resultClosedFlag = true;
                    shared.cond.notify_all();
                }
                bool queriesReached = false;
                {
                    std::unique_lock<std::mutex> lock(shared.mutex);
                    const auto deadline =
                        std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(IBCS_RESULT_S05_DEADLINE_MS);
                    while (shared.rx.summary.queriesDuringClose <
                           IBCS_RESULT_S05_CLOSE_QUERIES)
                    {
                        if (std::cv_status::timeout ==
                            shared.cond.wait_until(lock, deadline))
                        {
                            break;
                        }
                    }
                    queriesReached = shared.rx.summary.queriesDuringClose >=
                                     IBCS_RESULT_S05_CLOSE_QUERIES;
                }
                if (!queriesReached)
                {
                    ok = false;
                    break;
                }
                const IBCS_CONFIG_T options2 = {IBCS_STREAM_RX,
                                                resultEndpoint.c_str(),
                                                IBCS_QUEUE_POLICY_DEFAULT, 0U};
                openStatus = ibcsOpen(&channel, &options2);
                log.write("open_result", 0U, contextEvent, 0U,
                          static_cast<std::int64_t>(openStatus), Bytes(),
                          ownerBytes);
                if ((IBCS_OK != openStatus) || (nullptr == channel))
                {
                    ok = false;
                    break;
                }
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    shared.rx.summary.resultOpens += 1U;
                    shared.resultClosedFlag = false;
                    adoptedAtReopen = shared.rx.summary.batch1Adopted;
                    shared.cond.notify_all();
                }
            }
            if (closeDone && !batch5ReopenSignalled &&
                ((adoptedBatch1 - adoptedAtReopen) >= 2U))
            {
                batch5ReopenSignalled = true;
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.batch5ReopenDone = true;
                shared.cond.notify_all();
            }
            if (!batch6Signalled && (adoptedBatch2 >= 2U))
            {
                batch6Signalled = true;
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.batch6Done = true;
                shared.cond.notify_all();
            }
        }
        else if (IBCS_TIMEOUT == recvStatus)
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rx.summary.timeoutEvents += 1U;
        }
        else
        {
            ok = false;
            break;
        }
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            if (shared.resultShutdown)
            {
                break;
            }
        }
    }
    if (nullptr != channel)
    {
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close_result", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rx.summary.resultCloses += 1U;
        }
        if (IBCS_OK != closeStatus)
        {
            ok = false;
        }
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultOk = ok;
        shared.cond.notify_all();
    }
    return ok;
}

/*
 * Function Name:    runResultS05Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S05 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when both host owner threads completed.
 * Description:      Run the CTRL query thread and RESULT receive thread
 *                   concurrently, close and reopen RESULT with CTRL
 *                   queries during the window, and isolate batches.
 */
int runResultS05Host(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    IBCS_RESULT_S05_HOST_T shared{};
    shared.rx = initHostRx(profile.source);
    shared.resultOpened = false;
    shared.resultClosedFlag = false;
    shared.batch5ReopenDone = false;
    shared.batch6Done = false;
    shared.resultShutdown = false;
    shared.controlOk = false;
    shared.resultOk = false;
    shared.controlOwner = 0U;
    shared.resultOwner = 0U;
    bool controlResult = false;
    bool receiveResult = false;
    std::thread controlThread(
        [&shared, &log, &profile, &profilePath, &ctrlEndpoint]() {
            const bool ok =
                s05HostControl(shared, log, profile, profilePath, ctrlEndpoint);
            std::lock_guard<std::mutex> guard(shared.mutex);
            shared.controlOk = shared.controlOk && ok;
        });
    std::thread receiveThread([&shared, &log, &profile, &resultEndpoint]() {
        const bool ok = s05HostReceive(shared, log, profile, resultEndpoint);
        std::lock_guard<std::mutex> guard(shared.mutex);
        shared.resultOk = shared.resultOk && ok;
    });
    controlThread.join();
    receiveThread.join();
    bool ok = true;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        controlResult = shared.controlOk;
        receiveResult = shared.resultOk;
        ok = controlResult && receiveResult;
        logSummary(log, profile, shared.rx.summary);
    }
    if (ok)
    {
        std::cout << "[scenario_host] S05 ok queries="
                  << shared.rx.summary.queriesTotal
                  << " close_queries=" << shared.rx.summary.queriesDuringClose
                  << " adopted=" << shared.rx.summary.adoptedTotal << "\n";
    }
    else
    {
        std::cerr << "[scenario_host] S05 failed control=" << controlResult
                  << " receive=" << receiveResult << "\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

/*
 * S07 slow-consumer fixtures: the compile-time consumption policy selects
 * between bounded newest-first draining and sequential delivery with
 * explicit overload feedback. All state below belongs to the test fixture.
 */
constexpr bool IBCS_RESULT_S07_LATEST_POLICY = (IBCS_RESULT_PREFER_LATEST != 0);

/* S07 control reply fields shared between card and host fixtures. */
struct IBCS_RESULT_S07_REPLY_T
{
    std::uint8_t result;               /* Business result byte. */
    std::uint8_t action;               /* Echoed action byte. */
    std::uint8_t state;                /* Service state byte. */
    std::uint64_t commandId;           /* Echoed command identifier. */
    std::uint64_t instance;            /* Service instance identifier. */
    std::uint64_t run;                 /* Active run batch or zero. */
    std::uint64_t queryCounter;        /* Card query counter. */
    std::uint64_t backpressureHits;    /* Send timeout count. */
    std::uint64_t overloadCount;       /* Explicit overload feedback count. */
    std::uint64_t upstreamPausedCount; /* Upstream pause transitions. */
    std::uint64_t overwriteCount;      /* Pending overwrite count. */
    std::uint64_t retryCount;          /* Retry attempt count. */
    std::uint64_t generatedCount;      /* Observations generated. */
    std::uint64_t sentCount;           /* Observations accepted by send. */
    std::uint64_t lastSentSeq;         /* Last successfully sent sequence. */
    std::uint64_t peakRssKiB;          /* Card peak resident memory in KiB. */
};

/* Shared state for the S07 card control and result producer threads. */
struct IBCS_RESULT_S07_CARD_T
{
    std::mutex mutex;                  /* Protects shared service fields. */
    std::condition_variable cond;      /* Signals opens and state changes. */
    bool ctrlReady;                    /* Control channel open completed. */
    bool resultReady;                  /* Result channel open completed. */
    bool ctrlOk;                       /* Control thread completed cleanup. */
    bool producerOk;                   /* Producer thread completed cleanup. */
    bool shutdown;                     /* Producer should abort. */
    bool stopRequested;                /* STOP received from host. */
    bool producerDone;                 /* Producer finished sending. */
    std::uint8_t state;                /* Current service state byte. */
    std::uint64_t activeRun;           /* Active run batch or zero. */
    std::uint64_t generation;          /* START generation counter. */
    std::uint64_t startCount;          /* START commands handled. */
    std::uint64_t stopCount;           /* STOP commands handled. */
    std::uint64_t queryCount;          /* QUERY commands handled. */
    std::uint64_t requestCount;        /* All control requests handled. */
    std::uint64_t generatedCount;      /* Generated observation count. */
    std::uint64_t sentCount;           /* Successfully submitted sends. */
    std::uint64_t backpressureHits;    /* Timed out sends. */
    std::uint64_t overloadCount;       /* Explicit overload feedbacks. */
    std::uint64_t upstreamPausedCount; /* Upstream pause transitions. */
    std::uint64_t overwriteCount;      /* Latest pending overwrites. */
    std::uint64_t retryCount;          /* Retry attempts. */
    std::uint64_t lastSentSeq;         /* Last sent sequence number. */
    std::uint64_t maxSendElapsedMs;    /* Largest observed send duration. */
    std::uint64_t peakRssKiB;          /* Peak resident memory in KiB. */
};

/* Shared state for the S07 host control and result receiver threads. */
struct IBCS_RESULT_S07_HOST_T
{
    std::mutex mutex;             /* Protects shared host state. */
    std::condition_variable cond; /* Signals phase and feedback changes. */
    bool controlOk;               /* Control thread completed cleanup. */
    bool resultOk;                /* Result thread completed cleanup. */
    bool controlFailed;           /* Control thread observed failure. */
    bool resultDone;              /* Result thread finished. */
    bool resultOpened;            /* RESULT channel opened. */
    bool started;                 /* START accepted and marker written. */
    bool pauseActive;             /* Host consumption pause window. */
    bool backpressureObserved;    /* Backpressure reported via CTRL. */
    bool overloadObserved;        /* Overload feedback observed. */
    bool upstreamPausedObserved;  /* Upstream pause observed. */
    bool overwriteObserved;       /* Pending overwrite observed. */
    bool retryObserved;           /* Retry observed. */
    std::uint64_t controlOwner;   /* Control thread identifier. */
    std::uint64_t resultOwner;    /* Result thread identifier. */
    std::uint64_t cardBackpressureHits; /* Latest card backpressure count. */
    std::uint64_t cardOverloadCount;    /* Latest card overload count. */
    std::uint64_t cardUpstreamPaused;   /* Latest upstream pause count. */
    std::uint64_t cardOverwriteCount;   /* Latest overwrite count. */
    std::uint64_t cardRetryCount;       /* Latest retry count. */
    std::uint64_t cardGeneratedCount;   /* Latest generated count. */
    std::uint64_t cardSentCount;        /* Latest sent count. */
    std::uint64_t cardLastSentSeq;      /* Latest last sent sequence. */
    std::uint64_t cardPeakRssKiB;       /* Latest card peak RSS in KiB. */
    std::uint64_t acceptedTotal;        /* Adopted observation count. */
    std::uint64_t firstAcceptedSeq;     /* First adopted sequence number. */
    std::uint64_t lastAcceptedSeq;      /* Last adopted sequence number. */
    std::uint64_t latestCurrentSeq;     /* Current visible state sequence. */
    std::uint64_t gapTotal;             /* Sum of reported sequence gaps. */
    std::uint64_t pauseWaitMs;          /* Observed pause wait in ms. */
    std::uint64_t peakRssKiB;           /* Host peak resident memory KiB. */
    std::uint64_t rpcRequests;          /* Control requests sent. */
    std::uint64_t rpcReplies;           /* Matched control replies. */
    std::uint64_t rpcMissing;           /* Missing or mismatched replies. */
    std::uint64_t ctrlLatencyMaxUs;     /* Maximum observed CTRL query us. */
    std::uint64_t ctrlLatencyTotalUs;   /* Sum of CTRL query latency us. */
    std::uint64_t queriesDuringPause;   /* CTRL queries sent during pause. */
};

/* One received S07 observation frame and its decode outcome. */
struct IBCS_RESULT_S07_RECEIVED_T
{
    IBCS_STATUS_E status;   /* Receive status code. */
    Event event;            /* Decoded event fields. */
    Bytes meta;             /* Small observation meta bytes. */
    std::uint64_t frameLen; /* Full frame length in bytes. */
    bool eventDecoded;      /* Scenario event header decoded. */
    bool payloadValid;      /* S07 observation payload validated. */
};

/* Classification result for one incoming S07 observation. */
enum IBCS_RESULT_S07_CHECK_E : std::uint8_t
{
    IBCS_RESULT_S07_CHECK_OK = 0U,
    IBCS_RESULT_S07_CHECK_DECODE = 1U,
    IBCS_RESULT_S07_CHECK_PAYLOAD = 2U,
    IBCS_RESULT_S07_CHECK_SOURCE = 3U,
    IBCS_RESULT_S07_CHECK_BATCH = 4U,
    IBCS_RESULT_S07_CHECK_STATUS = 5U
};

/*
 * Function Name:    s07PayloadBytes
 * Input:            seq - observation sequence number.
 * Output:           none
 * Returns:          Payload size in bytes for that sequence class.
 * Description:      Escalate observation payload size from five small
 *                   initial observations to finite pressure frames.
 */
std::uint32_t s07PayloadBytes(std::uint64_t seq) noexcept
{
    if (seq <= static_cast<std::uint64_t>(IBCS_RESULT_S07_INITIAL_OBSERVATIONS))
    {
        return IBCS_RESULT_S07_SMALL_PAYLOAD_BYTES;
    }
    if (seq <= 8U)
    {
        return 256U * 1024U;
    }
    if (seq <= 12U)
    {
        return 512U * 1024U;
    }
    if (seq <= 16U)
    {
        return 1024U * 1024U;
    }
    if (seq <= 20U)
    {
        return 2U * 1024U * 1024U;
    }
    return 3U * 1024U * 1024U;
}

/*
 * Function Name:    encodeS07U64List
 * Input:            values - unsigned 64-bit fields to encode.
 * Output:           none
 * Returns:          Network-order concatenation of the fields.
 * Description:      Encode a short list of fixture metadata fields.
 */
Bytes encodeS07U64List(const std::vector<std::uint64_t> &values)
{
    Bytes out;
    out.reserve(values.size() *
                static_cast<std::size_t>(IBCS_RESULT_U64_BYTES));
    for (std::size_t i = 0U; i < values.size(); ++i)
    {
        appendU64(values[i], out);
    }
    return out;
}

/*
 * Function Name:    encodeS07Meta
 * Input:            seq - observation sequence number.
 * Output:           none
 * Returns:          Sixteen-byte observation meta blob.
 * Description:      Encode the small header and one target for logging.
 */
Bytes encodeS07Meta(std::uint64_t seq)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_RESULT_S07_META_BYTES));
    out.push_back(2U);
    out.push_back(0U);
    appendU16(0U, out);
    appendU32(IBCS_RESULT_S07_TARGET_COUNT, out);
    appendU64(IBCS_RESULT_S07_TARGET_BASE + seq, out);
    return out;
}

/*
 * Function Name:    encodeS07ObservationPayload
 * Input:            seq - observation sequence number.
 * Output:           none
 * Returns:          Version-2 S07 observation payload with padding.
 * Description:      Build the test-only slow-consumer observation payload;
 *                   padding bytes follow a deterministic sequence pattern.
 */
Bytes encodeS07ObservationPayload(std::uint64_t seq)
{
    const std::uint32_t totalBytes = s07PayloadBytes(seq);
    Bytes out;
    out.reserve(static_cast<std::size_t>(totalBytes));
    out.push_back(2U);
    out.push_back(0U);
    appendU16(0U, out);
    appendU32(IBCS_RESULT_S07_TARGET_COUNT, out);
    appendU64(IBCS_RESULT_S07_TARGET_BASE + seq, out);
    std::uint32_t paddingIndex = 0U;
    while (out.size() < static_cast<std::size_t>(totalBytes))
    {
        const std::uint8_t fill = static_cast<std::uint8_t>(
            (seq + static_cast<std::uint64_t>(paddingIndex)) & 0xFFU);
        out.push_back(fill);
        paddingIndex += 1U;
    }
    return out;
}

/*
 * Function Name:    decodeS07ObservationPayload
 * Input:            data - observation payload bytes;
 *                   seq - observation sequence number;
 * Output:           meta - small meta bytes on success.
 * Returns:          True when size, header, target and padding match.
 * Description:      Validate one S07 observation payload completely
 *                   without writing large payload hex into event logs.
 */
bool decodeS07ObservationPayload(const Bytes &data, std::uint64_t seq,
                                 Bytes &meta)
{
    meta.clear();
    if (seq < 1U ||
        seq > static_cast<std::uint64_t>(IBCS_RESULT_S07_TOTAL_OBSERVATIONS))
    {
        return false;
    }
    if (data.size() != static_cast<std::size_t>(s07PayloadBytes(seq)))
    {
        return false;
    }
    if (data.size() < static_cast<std::size_t>(IBCS_RESULT_S07_META_BYTES))
    {
        return false;
    }
    if ((2U != data[0]) || (0U != data[1]) || (0U != readU16(data, 2U)) ||
        (IBCS_RESULT_S07_TARGET_COUNT != readU32(data, 4U)) ||
        ((IBCS_RESULT_S07_TARGET_BASE + seq) != readU64(data, 8U)))
    {
        return false;
    }
    const std::size_t prefix =
        static_cast<std::size_t>(IBCS_RESULT_S07_META_BYTES);
    for (std::size_t offset = 0U; (prefix + offset) < data.size(); ++offset)
    {
        const std::uint8_t expected = static_cast<std::uint8_t>(
            (seq + static_cast<std::uint64_t>(offset)) & 0xFFU);
        if (data[prefix + offset] != expected)
        {
            return false;
        }
    }
    meta.assign(data.begin(), data.begin() + IBCS_RESULT_S07_META_BYTES);
    return true;
}

/*
 * Function Name:    encodeS07ControlReply
 * Input:            reply - S07 control reply fields.
 * Output:           none
 * Returns:          Fixed 112-byte control reply payload.
 * Description:      Encode the test-only S07 control reply snapshot.
 */
Bytes encodeS07ControlReply(const IBCS_RESULT_S07_REPLY_T &reply)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_RESULT_S07_CONTROL_REPLY_BYTES));
    out.push_back(1U);
    out.push_back(reply.result);
    out.push_back(reply.action);
    out.push_back(reply.state);
    appendU32(0U, out);
    appendU64(reply.commandId, out);
    appendU64(reply.instance, out);
    appendU64(reply.run, out);
    appendU64(reply.queryCounter, out);
    appendU64(reply.backpressureHits, out);
    appendU64(reply.overloadCount, out);
    appendU64(reply.upstreamPausedCount, out);
    appendU64(reply.overwriteCount, out);
    appendU64(reply.retryCount, out);
    appendU64(reply.generatedCount, out);
    appendU64(reply.sentCount, out);
    appendU64(reply.lastSentSeq, out);
    appendU64(reply.peakRssKiB, out);
    return out;
}

/*
 * Function Name:    decodeS07ControlReply
 * Input:            data - reply payload bytes.
 * Output:           reply - decoded S07 reply fields.
 * Returns:          True when header fields and length are valid.
 * Description:      Validate and decode one S07 control reply payload.
 */
bool decodeS07ControlReply(const Bytes &data, IBCS_RESULT_S07_REPLY_T &reply)
{
    if (data.size() !=
        static_cast<std::size_t>(IBCS_RESULT_S07_CONTROL_REPLY_BYTES))
    {
        return false;
    }
    const std::uint8_t version = data[0];
    const std::uint8_t result = data[1];
    const std::uint8_t action = data[2];
    const std::uint8_t state = data[3];
    const std::uint32_t reserved = readU32(data, 4U);
    if ((version != 1U) || (reserved != 0U) ||
        ((result != IBCS_RESULT_REPLY_OK) &&
         (result != IBCS_RESULT_REPLY_REJECTED)) ||
        (0U == opForAction(action)) ||
        ((state != IBCS_RESULT_STATE_IDLE) &&
         (state != IBCS_RESULT_STATE_RUNNING)))
    {
        return false;
    }
    IBCS_RESULT_S07_REPLY_T parsed{};
    parsed.result = result;
    parsed.action = action;
    parsed.state = state;
    parsed.commandId = readU64(data, 8U);
    parsed.instance = readU64(data, 16U);
    parsed.run = readU64(data, 24U);
    parsed.queryCounter = readU64(data, 32U);
    parsed.backpressureHits = readU64(data, 40U);
    parsed.overloadCount = readU64(data, 48U);
    parsed.upstreamPausedCount = readU64(data, 56U);
    parsed.overwriteCount = readU64(data, 64U);
    parsed.retryCount = readU64(data, 72U);
    parsed.generatedCount = readU64(data, 80U);
    parsed.sentCount = readU64(data, 88U);
    parsed.lastSentSeq = readU64(data, 96U);
    parsed.peakRssKiB = readU64(data, 104U);
    reply = parsed;
    return true;
}

/*
 * Function Name:    s07ReadPeakRssKiB
 * Input:            none
 * Output:           none
 * Returns:          Process VmHWM in KiB or zero when unavailable.
 * Description:      Read the Linux peak resident set size for memory
 *                   records without inventing any target limit.
 */
std::uint64_t s07ReadPeakRssKiB()
{
    std::ifstream input("/proc/self/status");
    std::string line;
    while (std::getline(input, line))
    {
        if (0U != line.compare(0U, 6U, "VmHWM:"))
        {
            continue;
        }
        std::uint64_t value = 0U;
        bool haveDigit = false;
        for (std::size_t i = 6U; i < line.size(); ++i)
        {
            const char ch = line[i];
            if ((ch >= '0') && (ch <= '9'))
            {
                value = (value * 10U) + static_cast<std::uint64_t>(ch - '0');
                haveDigit = true;
            }
            else if (haveDigit)
            {
                break;
            }
            else
            {
                /* Skip whitespace and label padding before the digits. */
            }
        }
        return haveDigit ? value : 0U;
    }
    return 0U;
}

/*
 * Function Name:    s07FileExists
 * Input:            path - marker file path to inspect.
 * Output:           none
 * Returns:          True when the marker file can be opened.
 * Description:      Non-blocking marker presence check for phase polling.
 */
bool s07FileExists(const std::string &path)
{
    std::ifstream input(path.c_str());
    return input.good();
}

/*
 * Function Name:    s07ElapsedMs
 * Input:            start - monotonic start time.
 * Output:           none
 * Returns:          Elapsed whole milliseconds since start.
 * Description:      Measure a same-process interval in milliseconds.
 */
std::uint64_t s07ElapsedMs(const std::chrono::steady_clock::time_point &start)
{
    const auto now = std::chrono::steady_clock::now();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - start)
            .count());
}

/*
 * Function Name:    s07ElapsedUs
 * Input:            start - monotonic start time.
 * Output:           none
 * Returns:          Elapsed microseconds since start.
 * Description:      Measure one same-process control call latency.
 */
std::uint64_t s07ElapsedUs(const std::chrono::steady_clock::time_point &start)
{
    const auto now = std::chrono::steady_clock::now();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now - start)
            .count());
}

/*
 * Function Name:    logS07Policy
 * Input:            log - event recorder;
 *                   profile - shared profile with source identifier.
 * Output:           log - policy record appended.
 * Returns:          none
 * Description:      Record the compile-time RESULT consumption policy.
 */
void logS07Policy(IBCS_RESULT_LOG_T &log,
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    const Event event =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    const std::vector<std::uint64_t> values = {
        static_cast<std::uint64_t>(IBCS_RESULT_PREFER_LATEST)};
    log.write("policy", 0U, event, 0U, 0, Bytes(), encodeS07U64List(values));
}

/*
 * Function Name:    logS07Memory
 * Input:            log - event recorder; profile - shared profile;
 *                   peakKib - peak resident memory in KiB.
 * Output:           log - memory record appended.
 * Returns:          none
 * Description:      Record one process peak memory observation.
 */
void logS07Memory(IBCS_RESULT_LOG_T &log,
                  const IBCS_SCENARIO_PROFILE_T &profile, std::uint64_t peakKib)
{
    const Event event =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    const std::vector<std::uint64_t> values = {peakKib};
    log.write("memory", 0U, event, 0U, 0, Bytes(), encodeS07U64List(values));
}

/*
 * Function Name:    fillS07ReplyCounters
 * Input:            shared - card shared state; reply - reply to fill.
 * Output:           reply - counters snapshotted from shared state.
 * Returns:          none
 * Description:      Copy card producer and service counters into reply.
 */
void fillS07ReplyCounters(const IBCS_RESULT_S07_CARD_T &shared,
                          IBCS_RESULT_S07_REPLY_T &reply)
{
    reply.backpressureHits = shared.backpressureHits;
    reply.overloadCount = shared.overloadCount;
    reply.upstreamPausedCount = shared.upstreamPausedCount;
    reply.overwriteCount = shared.overwriteCount;
    reply.retryCount = shared.retryCount;
    reply.generatedCount = shared.generatedCount;
    reply.sentCount = shared.sentCount;
    reply.lastSentSeq = shared.lastSentSeq;
    reply.peakRssKiB = shared.peakRssKiB;
}

/*
 * Function Name:    sendS07ControlReply
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder; requestEvent - request event;
 *                   reply - reply business fields.
 * Output:           log - reply record appended.
 * Returns:          Send status code.
 * Description:      Build, encode, send and record one S07 reply.
 */
IBCS_STATUS_E sendS07ControlReply(IBCS_CHANNEL_T *channel,
                                  IBCS_RESULT_LOG_T &log,
                                  const Event &requestEvent,
                                  const IBCS_RESULT_S07_REPLY_T &reply)
{
    const Bytes payload = encodeS07ControlReply(reply);
    const Event replyEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REPLY, reply.result, requestEvent.op, reply.instance,
        reply.run, requestEvent.source, requestEvent.seq, payload);
    const Bytes frame = encode(replyEvent);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus =
        ibcsSend(channel, &inputView, IBCS_RESULT_IO_TIMEOUT_MS);
    log.write("reply", replyEvent.seq, replyEvent, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    callS07Control
 * Input:            channel - host CTRL client channel;
 *                   log - event recorder; profile - shared profile;
 *                   action - control action byte; commandId - command id;
 *                   timeoutMs - call budget in milliseconds.
 * Output:           reply - decoded S07 reply fields;
 *                   callStatus - M1 call status;
 *                   latencyUs - measured call latency in microseconds.
 * Returns:          True when call and reply association succeeded.
 * Description:      Send one S07 control command, record send/recv and
 *                   verify reply header and business association.
 */
bool callS07Control(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile, std::uint8_t action,
                    std::uint64_t commandId, std::uint32_t timeoutMs,
                    IBCS_RESULT_S07_REPLY_T &reply, IBCS_STATUS_E &callStatus,
                    std::uint64_t &latencyUs)
{
    const Bytes requestPayload = encodeControlRequest(action, 0U, commandId);
    const Event requestEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REQUEST, 0U, opForAction(action),
        IBCS_RESULT_INSTANCE, 0U, profile.source, commandId, requestPayload);
    const Bytes requestFrame = encode(requestEvent);
    Bytes replyBuffer(
        static_cast<std::size_t>(IBCS_RESULT_S07_MAX_REPLY_FRAME_BYTES), 0U);
    IBCS_OUTPUT_T replyView = {replyBuffer.data(),
                               IBCS_RESULT_S07_MAX_REPLY_FRAME_BYTES, 0U};
    const auto callStart = std::chrono::steady_clock::now();
    const IBCS_INPUT_T requestView = {
        requestFrame.data(), static_cast<std::uint32_t>(requestFrame.size())};
    callStatus = ibcsCall(channel, &requestView, &replyView, timeoutMs);
    latencyUs = s07ElapsedUs(callStart);
    log.write("send", commandId, requestEvent, requestFrame.size(),
              static_cast<std::int64_t>(callStatus), requestFrame,
              requestPayload);
    Bytes replyFrame;
    Event replyEvent{};
    bool replyDecoded = false;
    if ((IBCS_OK == callStatus) &&
        (replyView.len <= IBCS_RESULT_S07_MAX_REPLY_FRAME_BYTES))
    {
        replyFrame.assign(replyBuffer.begin(),
                          replyBuffer.begin() + replyView.len);
        replyDecoded = decode(replyFrame, replyEvent);
    }
    if (replyDecoded)
    {
        log.write("recv", replyEvent.seq, replyEvent, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame,
                  replyEvent.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame, Bytes());
    }
    if ((IBCS_OK != callStatus) || !replyDecoded)
    {
        return false;
    }
    IBCS_RESULT_S07_REPLY_T decodedReply{};
    if (!decodeS07ControlReply(replyEvent.data, decodedReply))
    {
        return false;
    }
    const bool headerOk = (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
                          (replyEvent.op == opForAction(action)) &&
                          (replyEvent.seq == commandId) &&
                          (replyEvent.instance == IBCS_RESULT_INSTANCE) &&
                          (replyEvent.source == profile.source) &&
                          (decodedReply.action == action) &&
                          (decodedReply.commandId == commandId) &&
                          (decodedReply.instance == IBCS_RESULT_INSTANCE);
    if (!headerOk)
    {
        return false;
    }
    reply = decodedReply;
    return true;
}

/*
 * Function Name:    updateS07Observed
 * Input:            shared - host shared state; reply - card reply snapshot.
 * Output:           shared - observed feedback flags updated; caller holds
 *                   the host mutex.
 * Returns:          none
 * Description:      Track card backpressure, overload and overwrite state
 *                   reported through control replies.
 */
void updateS07Observed(IBCS_RESULT_S07_HOST_T &shared,
                       const IBCS_RESULT_S07_REPLY_T &reply)
{
    shared.cardBackpressureHits = reply.backpressureHits;
    shared.cardOverloadCount = reply.overloadCount;
    shared.cardUpstreamPaused = reply.upstreamPausedCount;
    shared.cardOverwriteCount = reply.overwriteCount;
    shared.cardRetryCount = reply.retryCount;
    shared.cardGeneratedCount = reply.generatedCount;
    shared.cardSentCount = reply.sentCount;
    shared.cardLastSentSeq = reply.lastSentSeq;
    shared.cardPeakRssKiB = reply.peakRssKiB;
    if (reply.backpressureHits > 0U)
    {
        shared.backpressureObserved = true;
    }
    if (reply.overloadCount > 0U)
    {
        shared.overloadObserved = true;
    }
    if (reply.upstreamPausedCount > 0U)
    {
        shared.upstreamPausedObserved = true;
    }
    if (reply.overwriteCount > 0U)
    {
        shared.overwriteObserved = true;
    }
    if (reply.retryCount > 0U)
    {
        shared.retryObserved = true;
    }
}

/*
 * Function Name:    s07CardControl
 * Input:            shared - shared card state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   ctrlEndpoint - card CTRL endpoint.
 * Output:           shared - service state and counters updated;
 *                   log - control events appended.
 * Returns:          True when control cleanup completed.
 * Description:      Own the CTRL REP handle, serve START/QUERY/STOP and
 *                   report producer counters and overload feedback.
 */
bool s07CardControl(IBCS_RESULT_S07_CARD_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &ctrlEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, ctrlEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.ctrlReady = true;
        shared.ctrlOk = (IBCS_OK == openStatus) && (nullptr != channel);
        shared.cond.notify_all();
    }
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        return false;
    }
    bool ok = true;
    bool stopDone = false;
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S07_DEADLINE_MS);
    while (ok && !stopDone && (std::chrono::steady_clock::now() < deadline))
    {
        Event requestEvent{};
        std::uint8_t action = 0U;
        std::uint64_t commandId = 0U;
        if (!receiveControlRequest(channel, log, 200U, requestEvent, action,
                                   commandId))
        {
            bool shutdown = false;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shutdown = shared.shutdown;
                if (shared.producerDone && shared.stopRequested)
                {
                    stopDone = true;
                }
            }
            if (shutdown)
            {
                ok = false;
                break;
            }
            if (stopDone)
            {
                break;
            }
            continue;
        }
        IBCS_RESULT_S07_REPLY_T reply{};
        reply.result = IBCS_RESULT_REPLY_OK;
        reply.action = action;
        reply.instance = IBCS_RESULT_INSTANCE;
        reply.commandId = commandId;
        bool stopComplete = false;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.requestCount += 1U;
            if (IBCS_RESULT_ACTION_START == action)
            {
                shared.activeRun = IBCS_RESULT_S07_RUN;
                shared.state = IBCS_RESULT_STATE_RUNNING;
                shared.generation += 1U;
                shared.startCount += 1U;
                reply.state = IBCS_RESULT_STATE_RUNNING;
                reply.run = IBCS_RESULT_S07_RUN;
                shared.cond.notify_all();
            }
            else if (IBCS_RESULT_ACTION_QUERY == action)
            {
                shared.queryCount += 1U;
                reply.state = shared.state;
                reply.run = (IBCS_RESULT_STATE_RUNNING == shared.state)
                                ? shared.activeRun
                                : 0U;
                reply.queryCounter = shared.queryCount;
            }
            else if (IBCS_RESULT_ACTION_STOP == action)
            {
                shared.stopCount += 1U;
                shared.state = IBCS_RESULT_STATE_IDLE;
                shared.activeRun = 0U;
                shared.stopRequested = true;
                if (!shared.producerDone)
                {
                    shared.shutdown = true;
                }
                reply.state = IBCS_RESULT_STATE_IDLE;
                reply.run = 0U;
                stopComplete = true;
                shared.cond.notify_all();
            }
            else
            {
                reply.result = IBCS_RESULT_REPLY_REJECTED;
                reply.state = shared.state;
                reply.run = shared.activeRun;
            }
            fillS07ReplyCounters(shared, reply);
        }
        if (IBCS_OK != sendS07ControlReply(channel, log, requestEvent, reply))
        {
            ok = false;
            break;
        }
        if (stopComplete)
        {
            stopDone = true;
            break;
        }
    }
    if (stopDone)
    {
        /*
         * Wait for the host to confirm it received the final STOP reply before
         * closing CTRL, so fixture shutdown cannot race the last reply.
         */
        static_cast<void>(waitMarkerFile(profilePath + ".s07.control_done",
                                         IBCS_RESULT_S07_CONTROL_DONE_WAIT_MS));
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.ctrlOk = ok;
        if (!ok)
        {
            shared.shutdown = true;
            shared.cond.notify_all();
        }
    }
    return ok;
}

/*
 * Function Name:    s07CardProduce
 * Input:            shared - shared card state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           shared - producer counters updated;
 *                   log - generate, send, policy and resource records.
 * Returns:          True when producer cleanup completed.
 * Description:      Own the RESULT PUSH handle, apply the configured
 *                   latest or sequential policy under backpressure, and
 *                   record explicit overload or overwrite events.
 */
bool s07CardProduce(IBCS_RESULT_S07_CARD_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &resultEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultReady = true;
        shared.producerOk = (IBCS_OK == openStatus) && (nullptr != channel);
        shared.cond.notify_all();
    }
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        return false;
    }
    bool ok = true;
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        const auto startDeadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S07_MARKER_WAIT_MS);
        while (!shared.shutdown && (0U == shared.generation) &&
               (std::chrono::steady_clock::now() < startDeadline))
        {
            shared.cond.wait_until(lock, startDeadline);
        }
        ok = !shared.shutdown && (shared.generation > 0U);
    }
    if (ok && !waitMarkerFile(profilePath + ".s07.started",
                              IBCS_RESULT_S07_MARKER_WAIT_MS))
    {
        ok = false;
    }
    bool pressureMarkerWritten = false;
    bool doneMarkerWritten = false;
    bool stalled = false;
    std::uint64_t seq = 1U;
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S07_DEADLINE_MS);
    while (ok && (seq <= IBCS_RESULT_S07_TOTAL_OBSERVATIONS) &&
           (std::chrono::steady_clock::now() < deadline))
    {
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            if (shared.shutdown)
            {
                ok = false;
                break;
            }
        }
        const Bytes payload = encodeS07ObservationPayload(seq);
        const Event event =
            makeResultEvent(IBCS_RESULT_KIND_OBSERVATION, IBCS_RESULT_STATUS_OK,
                            IBCS_RESULT_OP_RESULT, IBCS_RESULT_INSTANCE,
                            IBCS_RESULT_S07_RUN, profile.source, seq, payload);
        const Bytes frame = encode(event);
        const Bytes meta = encodeS07Meta(seq);
        log.write("generate", seq, event, payload.size(), 0, Bytes(), meta);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.generatedCount += 1U;
            shared.cond.notify_all();
        }
        bool sent = false;
        bool overwrote = false;
        while (ok && !sent)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                ok = false;
                break;
            }
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                if (shared.shutdown)
                {
                    ok = false;
                    break;
                }
            }
            const auto sendStart = std::chrono::steady_clock::now();
            const IBCS_INPUT_T inputView = {
                frame.data(), static_cast<std::uint32_t>(frame.size())};
            const IBCS_STATUS_E sendStatus =
                ibcsSend(channel, &inputView, IBCS_RESULT_S07_SEND_TIMEOUT_MS);
            const std::uint64_t elapsedMs = s07ElapsedMs(sendStart);
            log.write("send", seq, event, frame.size(),
                      static_cast<std::int64_t>(sendStatus), Bytes(), meta);
            if (IBCS_OK == sendStatus)
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.sentCount += 1U;
                shared.lastSentSeq = seq;
                if (elapsedMs > shared.maxSendElapsedMs)
                {
                    shared.maxSendElapsedMs = elapsedMs;
                }
                shared.cond.notify_all();
                sent = true;
                stalled = false;
                break;
            }
            if (IBCS_TIMEOUT != sendStatus)
            {
                ok = false;
                break;
            }
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.backpressureHits += 1U;
                if (elapsedMs > shared.maxSendElapsedMs)
                {
                    shared.maxSendElapsedMs = elapsedMs;
                }
                shared.cond.notify_all();
            }
            if (IBCS_RESULT_S07_LATEST_POLICY)
            {
                if (seq < static_cast<std::uint64_t>(
                              IBCS_RESULT_S07_TOTAL_OBSERVATIONS))
                {
                    const std::uint64_t newSeq = seq + 1U;
                    {
                        std::lock_guard<std::mutex> lock(shared.mutex);
                        shared.overwriteCount += 1U;
                        shared.cond.notify_all();
                    }
                    const std::vector<std::uint64_t> values = {seq, newSeq};
                    log.write("overwrite", seq, event, 0U, 0, Bytes(),
                              encodeS07U64List(values));
                    if (!pressureMarkerWritten)
                    {
                        if (!writeMarkerFile(profilePath + ".s07.pressure"))
                        {
                            ok = false;
                            break;
                        }
                        pressureMarkerWritten = true;
                    }
                    seq = newSeq;
                    overwrote = true;
                    break;
                }
                if (!pressureMarkerWritten)
                {
                    if (!writeMarkerFile(profilePath + ".s07.pressure"))
                    {
                        ok = false;
                        break;
                    }
                    pressureMarkerWritten = true;
                }
                {
                    std::lock_guard<std::mutex> lock(shared.mutex);
                    shared.retryCount += 1U;
                    shared.cond.notify_all();
                }
                const std::vector<std::uint64_t> values = {seq};
                log.write("retry", seq, event, 0U, 0, Bytes(),
                          encodeS07U64List(values));
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.overloadCount += 1U;
                if (!stalled)
                {
                    shared.upstreamPausedCount += 1U;
                }
                shared.retryCount += 1U;
                shared.cond.notify_all();
            }
            const std::vector<std::uint64_t> values = {seq};
            const Bytes valueBytes = encodeS07U64List(values);
            log.write("overload", seq, event, 0U, 0, Bytes(), valueBytes);
            if (!stalled)
            {
                log.write("pause_upstream", seq, event, 0U, 0, Bytes(),
                          valueBytes);
                stalled = true;
            }
            if (!pressureMarkerWritten)
            {
                if (!writeMarkerFile(profilePath + ".s07.pressure"))
                {
                    ok = false;
                    break;
                }
                pressureMarkerWritten = true;
            }
            log.write("retry", seq, event, 0U, 0, Bytes(), valueBytes);
        }
        if (!ok)
        {
            break;
        }
        if (overwrote)
        {
            stalled = false;
            continue;
        }
        if (sent)
        {
            ++seq;
            stalled = false;
        }
    }
    if (ok && !pressureMarkerWritten)
    {
        ok = false;
        const Event failEvent = makeResultEvent(
            IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
            IBCS_RESULT_S07_RUN, profile.source, seq, Bytes());
        const std::vector<std::uint64_t> values = {seq};
        log.write("no_pressure", seq, failEvent, 0U, 0, Bytes(),
                  encodeS07U64List(values));
    }
    std::uint64_t sentTotal = 0U;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        sentTotal = shared.sentCount;
    }
    const std::uint64_t peakKib = s07ReadPeakRssKiB();
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.peakRssKiB = peakKib;
    }
    logS07Memory(log, profile, peakKib);
    if (ok)
    {
        if (!writeMarkerFile(profilePath + ".s07.done"))
        {
            ok = false;
        }
        else
        {
            doneMarkerWritten = true;
        }
    }
    if (ok)
    {
        const Event doneEvent = makeResultEvent(
            IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
            IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
        const std::vector<std::uint64_t> values = {sentTotal};
        log.write("done", 0U, doneEvent, 0U, 0, Bytes(),
                  encodeS07U64List(values));
    }
    else if (!doneMarkerWritten)
    {
        static_cast<void>(
            writeMarkerFile(profilePath + ".s07.pressure_failed"));
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.producerDone = true;
        if (!ok)
        {
            shared.shutdown = true;
        }
        shared.cond.notify_all();
    }
    if (ok)
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        const auto stopDeadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S07_MARKER_WAIT_MS);
        while (!shared.stopRequested && !shared.shutdown &&
               (std::chrono::steady_clock::now() < stopDeadline))
        {
            shared.cond.wait_until(lock, stopDeadline);
        }
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    const bool cleanupOk = (IBCS_OK == closeStatus);
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.producerOk = shared.producerOk && cleanupOk;
    }
    return cleanupOk;
}

/*
 * Function Name:    runResultS07Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S07 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when both card owner threads completed cleanup.
 * Description:      Open CTRL and RESULT on separate owner threads, wait
 *                   for both, publish readiness and join cleanly.
 */
int runResultS07Card(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".card.events", "card", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    logS07Policy(log, profile);
    IBCS_RESULT_S07_CARD_T shared{};
    shared.ctrlReady = false;
    shared.resultReady = false;
    shared.ctrlOk = false;
    shared.producerOk = false;
    shared.shutdown = false;
    shared.stopRequested = false;
    shared.producerDone = false;
    shared.state = IBCS_RESULT_STATE_IDLE;
    shared.activeRun = 0U;
    shared.generation = 0U;
    shared.startCount = 0U;
    shared.stopCount = 0U;
    shared.queryCount = 0U;
    shared.requestCount = 0U;
    shared.generatedCount = 0U;
    shared.sentCount = 0U;
    shared.backpressureHits = 0U;
    shared.overloadCount = 0U;
    shared.upstreamPausedCount = 0U;
    shared.overwriteCount = 0U;
    shared.retryCount = 0U;
    shared.lastSentSeq = 0U;
    shared.maxSendElapsedMs = 0U;
    shared.peakRssKiB = 0U;
    std::thread controlThread;
    std::thread producerThread;
    bool readyOk = false;
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        controlThread = std::thread([&shared, &log, &profile, &profilePath,
                                     &ctrlEndpoint]() {
            const bool ok =
                s07CardControl(shared, log, profile, profilePath, ctrlEndpoint);
            std::lock_guard<std::mutex> guard(shared.mutex);
            shared.ctrlOk = shared.ctrlOk && ok;
        });
        producerThread = std::thread(
            [&shared, &log, &profile, &profilePath, &resultEndpoint]() {
                const bool ok = s07CardProduce(shared, log, profile,
                                               profilePath, resultEndpoint);
                std::lock_guard<std::mutex> guard(shared.mutex);
                shared.producerOk = shared.producerOk && ok;
            });
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S05_DEADLINE_MS);
        while ((!shared.ctrlReady || !shared.resultReady) &&
               (std::chrono::steady_clock::now() < deadline))
        {
            shared.cond.wait_until(lock, deadline);
        }
        readyOk = shared.ctrlReady && shared.resultReady && shared.ctrlOk &&
                  shared.producerOk;
        if (!readyOk)
        {
            shared.shutdown = true;
            shared.cond.notify_all();
        }
    }
    if (!readyOk)
    {
        controlThread.join();
        producerThread.join();
        std::cerr << "[scenario_card] S07 open failed\n";
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        std::cerr << "[scenario_card] cannot write ready marker\n";
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.shutdown = true;
        shared.cond.notify_all();
        controlThread.join();
        producerThread.join();
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " ctrl=" << ctrlEndpoint << " result=" << resultEndpoint
              << std::endl;
    controlThread.join();
    producerThread.join();
    bool controlResult = false;
    bool producerResult = false;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        controlResult = shared.ctrlOk;
        producerResult = shared.producerOk;
    }
    log.close();
    if (!controlResult || !producerResult)
    {
        std::cerr << "[scenario_card] S07 failed control=" << controlResult
                  << " producer=" << producerResult << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] S07 ok generated=" << shared.generatedCount
              << " sent=" << shared.sentCount
              << " backpressure=" << shared.backpressureHits
              << " overload=" << shared.overloadCount
              << " overwritten=" << shared.overwriteCount
              << " retries=" << shared.retryCount << "\n";
    return IBCS_RESULT_EXIT_OK;
}

/*
 * Function Name:    logS07QueryRecord
 * Input:            log - event recorder; profile - shared profile;
 *                   reply - decoded control reply; queryIndex - query index;
 *                   owner - control thread identifier;
 *                   latencyUs - measured call latency in microseconds.
 * Output:           log - query decision record appended.
 * Returns:          none
 * Description:      Record one S07 CTRL query reply and latency.
 */
void logS07QueryRecord(IBCS_RESULT_LOG_T &log,
                       const IBCS_SCENARIO_PROFILE_T &profile,
                       const IBCS_RESULT_S07_REPLY_T &reply,
                       std::uint64_t queryIndex, std::uint64_t owner,
                       std::uint64_t latencyUs)
{
    Bytes record = encodeS07ControlReply(reply);
    appendU64(queryIndex, record);
    appendU64(owner, record);
    appendU64(latencyUs, record);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_DECISION, reply.result, IBCS_RESULT_OP_QUERY,
        reply.instance, reply.run, profile.source, reply.commandId, Bytes());
    log.write("query", reply.commandId, event, record.size(), 0, Bytes(),
              record);
}

/*
 * Function Name:    s07HostQuery
 * Input:            shared - shared host state;
 *                   log - event recorder; profile - shared profile;
 *                   channel - host CTRL client channel;
 *                   commandId - query command identifier;
 *                   queryIndex - host query index; owner - control thread.
 * Output:           shared - RPC and observed feedback counters updated;
 *                   log - query record appended on success.
 * Returns:          True when the QUERY received a matched reply.
 * Description:      Execute one CTRL QUERY, record reply and latency,
 *                   update observed feedback flags and count failures.
 */
bool s07HostQuery(IBCS_RESULT_S07_HOST_T &shared, IBCS_RESULT_LOG_T &log,
                  const IBCS_SCENARIO_PROFILE_T &profile,
                  IBCS_CHANNEL_T *channel, std::uint64_t commandId,
                  std::uint64_t queryIndex, std::uint64_t owner)
{
    IBCS_RESULT_S07_REPLY_T reply{};
    IBCS_STATUS_E callStatus = IBCS_INVALID;
    std::uint64_t latencyUs = 0U;
    const bool called = callS07Control(
        channel, log, profile, IBCS_RESULT_ACTION_QUERY, commandId,
        IBCS_RESULT_S07_CONTROL_TIMEOUT_MS, reply, callStatus, latencyUs);
    const bool valid = called && (IBCS_RESULT_REPLY_OK == reply.result) &&
                       (IBCS_RESULT_ACTION_QUERY == reply.action) &&
                       (IBCS_RESULT_STATE_RUNNING == reply.state) &&
                       (IBCS_RESULT_S07_RUN == reply.run);
    if (valid)
    {
        logS07QueryRecord(log, profile, reply, queryIndex, owner, latencyUs);
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.rpcRequests += 1U;
        if (valid)
        {
            shared.rpcReplies += 1U;
            updateS07Observed(shared, reply);
            if (shared.pauseActive)
            {
                shared.queriesDuringPause += 1U;
            }
            if (latencyUs > shared.ctrlLatencyMaxUs)
            {
                shared.ctrlLatencyMaxUs = latencyUs;
            }
            shared.ctrlLatencyTotalUs += latencyUs;
        }
        else
        {
            shared.rpcMissing += 1U;
            shared.controlFailed = true;
        }
        shared.cond.notify_all();
    }
    if (!valid)
    {
        const Event failEvent = makeResultEvent(
            IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_QUERY,
            IBCS_RESULT_INSTANCE, 0U, profile.source, commandId, Bytes());
        const std::vector<std::uint64_t> values = {commandId};
        log.write("rpc_missing", commandId, failEvent, 0U,
                  static_cast<std::int64_t>(callStatus), Bytes(),
                  encodeS07U64List(values));
    }
    return valid;
}

/*
 * Function Name:    classifyS07Received
 * Input:            received - received frame decode outcome;
 *                   profile - shared profile with source identifier.
 * Output:           none
 * Returns:          Classification code describing validity.
 * Description:      Check S07 observation header, source, batch and status
 *                   before sequence eligibility is applied.
 */
IBCS_RESULT_S07_CHECK_E classifyS07Received(
    const IBCS_RESULT_S07_RECEIVED_T &received,
    const IBCS_SCENARIO_PROFILE_T &profile)
{
    if (!received.eventDecoded)
    {
        return IBCS_RESULT_S07_CHECK_DECODE;
    }
    if (!received.payloadValid)
    {
        return IBCS_RESULT_S07_CHECK_PAYLOAD;
    }
    if ((received.event.kind != IBCS_RESULT_KIND_OBSERVATION) ||
        (received.event.op != IBCS_RESULT_OP_RESULT) ||
        (received.event.instance != IBCS_RESULT_INSTANCE))
    {
        return IBCS_RESULT_S07_CHECK_DECODE;
    }
    if (received.event.source != profile.source)
    {
        return IBCS_RESULT_S07_CHECK_SOURCE;
    }
    if (received.event.run != IBCS_RESULT_S07_RUN)
    {
        return IBCS_RESULT_S07_CHECK_BATCH;
    }
    if (received.event.status != IBCS_RESULT_STATUS_OK)
    {
        return IBCS_RESULT_S07_CHECK_STATUS;
    }
    return IBCS_RESULT_S07_CHECK_OK;
}

/*
 * Function Name:    logS07Reject
 * Input:            log - event recorder; check - classification code;
 *                   received - received frame outcome.
 * Output:           log - rejection record appended.
 * Returns:          none
 * Description:      Record a classification rejection with stable label.
 */
void logS07Reject(IBCS_RESULT_LOG_T &log, IBCS_RESULT_S07_CHECK_E check,
                  const IBCS_RESULT_S07_RECEIVED_T &received)
{
    const char *operation = "reject_decode";
    if (IBCS_RESULT_S07_CHECK_PAYLOAD == check)
    {
        operation = "reject_payload";
    }
    else if (IBCS_RESULT_S07_CHECK_SOURCE == check)
    {
        operation = "reject_source";
    }
    else if (IBCS_RESULT_S07_CHECK_BATCH == check)
    {
        operation = "reject_stale";
    }
    else if (IBCS_RESULT_S07_CHECK_STATUS == check)
    {
        operation = "reject_failure";
    }
    else
    {
        /* Decode and unknown mismatch labels both use reject_decode. */
    }
    const std::uint64_t seq = received.eventDecoded ? received.event.seq : 0U;
    const Event event = received.eventDecoded ? received.event : Event{};
    log.write(operation, seq, event, received.frameLen, 0, Bytes(), Bytes());
}

/*
 * Function Name:    logS07RuleReject
 * Input:            log - event recorder; operation - stable label;
 *                   received - received frame outcome.
 * Output:           log - rejection record appended.
 * Returns:          none
 * Description:      Record an old, duplicate or reordered observation.
 */
void logS07RuleReject(IBCS_RESULT_LOG_T &log, const char *operation,
                      const IBCS_RESULT_S07_RECEIVED_T &received)
{
    const std::uint64_t seq = received.eventDecoded ? received.event.seq : 0U;
    const Event event = received.eventDecoded ? received.event : Event{};
    log.write(operation, seq, event, received.frameLen, 0, Bytes(), Bytes());
}

/*
 * Function Name:    receiveS07Observation
 * Input:            channel - host RESULT receive channel;
 *                   log - event recorder; buffer - reusable frame buffer;
 *                   timeoutMs - receive wait budget; roundId - drain round.
 * Output:           received - receive status and decoded fields.
 * Returns:          True when status is OK and event header decoded.
 * Description:      Receive one frame, validate the S07 payload and log
 *                   only the small meta blob plus round identifier.
 */
bool receiveS07Observation(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                           Bytes &buffer, std::uint32_t timeoutMs,
                           std::uint64_t roundId,
                           IBCS_RESULT_S07_RECEIVED_T &received)
{
    IBCS_RESULT_S07_RECEIVED_T out{};
    out.status = IBCS_INVALID;
    IBCS_OUTPUT_T outputView = {buffer.data(),
                                static_cast<std::uint32_t>(buffer.size()), 0U};
    const IBCS_STATUS_E recvStatus = ibcsRecv(channel, &outputView, timeoutMs);
    out.status = recvStatus;
    Bytes frame;
    Event event{};
    bool eventDecoded = false;
    Bytes meta;
    bool payloadValid = false;
    if ((IBCS_OK == recvStatus) && (outputView.len <= buffer.size()))
    {
        frame.assign(buffer.begin(), buffer.begin() + outputView.len);
        eventDecoded = decode(frame, event);
        if (eventDecoded)
        {
            out.event = event;
            out.frameLen = outputView.len;
            out.eventDecoded = true;
            if (IBCS_RESULT_KIND_OBSERVATION == event.kind)
            {
                payloadValid =
                    decodeS07ObservationPayload(event.data, event.seq, meta);
            }
            out.payloadValid = payloadValid;
            out.meta = meta;
        }
    }
    if (eventDecoded)
    {
        Bytes logData;
        if (payloadValid)
        {
            logData = meta;
            appendU64(roundId, logData);
        }
        log.write("recv", out.event.seq, out.event, out.frameLen,
                  static_cast<std::int64_t>(recvStatus), Bytes(), logData);
    }
    else
    {
        log.write("recv", 0U, Event{}, frame.size(),
                  static_cast<std::int64_t>(recvStatus), Bytes(), Bytes());
    }
    received = out;
    return (IBCS_OK == recvStatus) && eventDecoded;
}

/*
 * Function Name:    s07HostReceiveLatest
 * Input:            shared - shared host state; log - event recorder;
 *                   profile - shared profile; channel - RESULT channel;
 *                   profilePath - shared profile path for done markers;
 *                   buffer - reusable receive buffer.
 * Output:           shared - adoption state updated;
 *                   log - recv, supersede and adopt records appended.
 * Returns:          True when the drain finished cleanly.
 * Description:      Drain received observations in bounded rounds, adopt
 *                   only the newest valid observation per round, record
 *                   superseded old values and never rewrite old state.
 */
bool s07HostReceiveLatest(IBCS_RESULT_S07_HOST_T &shared,
                          IBCS_RESULT_LOG_T &log,
                          const IBCS_SCENARIO_PROFILE_T &profile,
                          IBCS_CHANNEL_T *channel,
                          const std::string &profilePath, Bytes &buffer)
{
    bool ok = true;
    bool doneSeen = false;
    bool finished = false;
    std::uint64_t roundId = 0U;
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S07_DEADLINE_MS);
    while (ok && (std::chrono::steady_clock::now() < deadline))
    {
        if (!doneSeen && s07FileExists(profilePath + ".s07.done"))
        {
            doneSeen = true;
        }
        if (!doneSeen && s07FileExists(profilePath + ".s07.pressure_failed"))
        {
            ok = false;
            break;
        }
        roundId += 1U;
        struct IBCS_RESULT_S07_ENTRY_T
        {
            IBCS_RESULT_S07_RECEIVED_T received; /* Received frame data. */
            std::uint64_t seq;                   /* Observation sequence. */
        };
        std::vector<IBCS_RESULT_S07_ENTRY_T> valid;
        bool firstTimedOut = false;
        for (std::uint32_t slot = 0U;
             slot < static_cast<std::uint32_t>(IBCS_RESULT_S07_DRAIN_BATCH);
             ++slot)
        {
            const std::uint32_t timeoutMs =
                (0U == slot) ? IBCS_RESULT_S07_RECV_TIMEOUT_MS
                             : IBCS_RESULT_S07_ROUND_GAP_MS;
            IBCS_RESULT_S07_RECEIVED_T received{};
            const bool got = receiveS07Observation(
                channel, log, buffer, timeoutMs, roundId, received);
            if (IBCS_TIMEOUT == received.status)
            {
                if (0U == slot)
                {
                    firstTimedOut = true;
                }
                break;
            }
            if (IBCS_OK != received.status)
            {
                ok = false;
                break;
            }
            if (!got)
            {
                logS07Reject(log, IBCS_RESULT_S07_CHECK_DECODE, received);
                continue;
            }
            const IBCS_RESULT_S07_CHECK_E check =
                classifyS07Received(received, profile);
            if (IBCS_RESULT_S07_CHECK_OK != check)
            {
                logS07Reject(log, check, received);
                continue;
            }
            std::uint64_t currentSeq = 0U;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                currentSeq = shared.latestCurrentSeq;
            }
            if (received.event.seq <= currentSeq)
            {
                logS07RuleReject(log, "reject_old", received);
                continue;
            }
            bool duplicate = false;
            for (std::size_t i = 0U; i < valid.size(); ++i)
            {
                if (valid[i].seq == received.event.seq)
                {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate)
            {
                logS07RuleReject(log, "reject_seq", received);
                continue;
            }
            IBCS_RESULT_S07_ENTRY_T entry{};
            entry.received = received;
            entry.seq = received.event.seq;
            valid.push_back(entry);
        }
        if (!ok)
        {
            break;
        }
        if (valid.empty())
        {
            if (doneSeen && firstTimedOut)
            {
                finished = true;
                break;
            }
            continue;
        }
        std::size_t best = 0U;
        for (std::size_t i = 1U; i < valid.size(); ++i)
        {
            if (valid[i].seq > valid[best].seq)
            {
                best = i;
            }
        }
        const std::uint64_t maxSeq = valid[best].seq;
        for (std::size_t i = 0U; i < valid.size(); ++i)
        {
            if (i == best)
            {
                continue;
            }
            const std::vector<std::uint64_t> values = {
                roundId,
                static_cast<std::uint64_t>(s07PayloadBytes(valid[i].seq))};
            log.write("supersede", valid[i].seq, valid[i].received.event,
                      valid[i].received.frameLen, 0, Bytes(),
                      encodeS07U64List(values));
        }
        std::uint64_t previousSeq = 0U;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            previousSeq = shared.latestCurrentSeq;
        }
        std::uint64_t gapDelta = 0U;
        if (maxSeq > (previousSeq + 1U))
        {
            gapDelta = maxSeq - previousSeq - 1U;
        }
        const std::vector<std::uint64_t> adoptValues = {
            roundId, static_cast<std::uint64_t>(valid.size()), maxSeq, gapDelta,
            static_cast<std::uint64_t>(s07PayloadBytes(maxSeq))};
        log.write("adopt", maxSeq, valid[best].received.event,
                  valid[best].received.frameLen, 0, Bytes(),
                  encodeS07U64List(adoptValues));
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            if (0U == shared.acceptedTotal)
            {
                shared.firstAcceptedSeq = maxSeq;
            }
            shared.acceptedTotal += 1U;
            shared.lastAcceptedSeq = maxSeq;
            shared.latestCurrentSeq = maxSeq;
            shared.gapTotal += gapDelta;
            shared.cond.notify_all();
        }
    }
    return ok && finished;
}

/*
 * Function Name:    s07HostReceiveOrdered
 * Input:            shared - shared host state; log - event recorder;
 *                   profile - shared profile; channel - RESULT channel;
 *                   profilePath - shared profile path for done markers;
 *                   buffer - reusable receive buffer.
 * Output:           shared - adoption state updated;
 *                   log - recv, gap_report and adopt records appended.
 * Returns:          True when the ordered drain finished cleanly.
 * Description:      Receive every observation sequentially without
 *                   skipping or reordering; report numbering gaps and
 *                   keep ownership of every received task.
 */
bool s07HostReceiveOrdered(IBCS_RESULT_S07_HOST_T &shared,
                           IBCS_RESULT_LOG_T &log,
                           const IBCS_SCENARIO_PROFILE_T &profile,
                           IBCS_CHANNEL_T *channel,
                           const std::string &profilePath, Bytes &buffer)
{
    bool ok = true;
    bool doneSeen = false;
    bool finished = false;
    std::uint64_t expected = 1U;
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S07_DEADLINE_MS);
    while (ok && (std::chrono::steady_clock::now() < deadline))
    {
        if (!doneSeen && s07FileExists(profilePath + ".s07.done"))
        {
            doneSeen = true;
        }
        if (!doneSeen && s07FileExists(profilePath + ".s07.pressure_failed"))
        {
            ok = false;
            break;
        }
        std::uint64_t acceptedNow = 0U;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            acceptedNow = shared.acceptedTotal;
        }
        const bool drainingTail =
            doneSeen && (acceptedNow >= IBCS_RESULT_S07_TOTAL_OBSERVATIONS);
        const std::uint32_t timeoutMs =
            drainingTail ? 50U : IBCS_RESULT_S07_RECV_TIMEOUT_MS;
        IBCS_RESULT_S07_RECEIVED_T received{};
        const bool got = receiveS07Observation(channel, log, buffer, timeoutMs,
                                               0U, received);
        if (IBCS_TIMEOUT == received.status)
        {
            if (doneSeen)
            {
                finished = true;
                break;
            }
            continue;
        }
        if (IBCS_OK != received.status)
        {
            ok = false;
            break;
        }
        if (!got)
        {
            logS07Reject(log, IBCS_RESULT_S07_CHECK_DECODE, received);
            continue;
        }
        const IBCS_RESULT_S07_CHECK_E check =
            classifyS07Received(received, profile);
        if (IBCS_RESULT_S07_CHECK_OK != check)
        {
            logS07Reject(log, check, received);
            continue;
        }
        const std::uint64_t seq = received.event.seq;
        if (seq < expected)
        {
            logS07RuleReject(log, "reject_seq", received);
            continue;
        }
        const std::uint64_t gap = (seq > expected) ? (seq - expected) : 0U;
        if (gap > 0U)
        {
            const Event gapEvent = makeResultEvent(
                IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                IBCS_RESULT_S07_RUN, profile.source, seq, Bytes());
            const std::vector<std::uint64_t> gapValues = {expected, seq, gap};
            log.write("gap_report", seq, gapEvent, 0U, 0, Bytes(),
                      encodeS07U64List(gapValues));
        }
        const std::vector<std::uint64_t> adoptValues = {
            0ULL, 1ULL, seq, gap,
            static_cast<std::uint64_t>(s07PayloadBytes(seq))};
        log.write("adopt", seq, received.event, received.frameLen, 0, Bytes(),
                  encodeS07U64List(adoptValues));
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            if (0U == shared.acceptedTotal)
            {
                shared.firstAcceptedSeq = seq;
            }
            shared.acceptedTotal += 1U;
            shared.lastAcceptedSeq = seq;
            shared.latestCurrentSeq = seq;
            shared.gapTotal += gap;
            shared.cond.notify_all();
        }
        expected = seq + 1U;
    }
    return ok && finished;
}

/*
 * Function Name:    s07HostReceive
 * Input:            shared - shared host state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           shared - receive flags and stats updated;
 *                   log - pause, resume, recv, adopt and resource records.
 * Returns:          True when RESULT cleanup completed.
 * Description:      Own the RESULT PULL handle in one thread, pause
 *                   consumption until backpressure feedback is observed,
 *                   resume under the compiled policy and close cleanly.
 */
bool s07HostReceive(IBCS_RESULT_S07_HOST_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &resultEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    bool cleanupOk = (IBCS_OK == openStatus) && (nullptr != channel);
    bool ok = cleanupOk;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultOwner = owner;
        shared.resultOpened = cleanupOk;
        if (!cleanupOk)
        {
            shared.controlFailed = true;
        }
        shared.cond.notify_all();
    }
    bool startedOk = false;
    if (cleanupOk)
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        const auto startDeadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S07_MARKER_WAIT_MS);
        while (!shared.started && !shared.controlFailed &&
               (std::chrono::steady_clock::now() < startDeadline))
        {
            shared.cond.wait_until(lock, startDeadline);
        }
        startedOk = shared.started && !shared.controlFailed;
    }
    if (!startedOk)
    {
        ok = false;
    }
    if (ok)
    {
        const auto pauseStart = std::chrono::steady_clock::now();
        const Event decisionEvent = makeResultEvent(
            IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
            IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
        const std::vector<std::uint64_t> zero = {0ULL};
        log.write("pause", 0U, decisionEvent, 0U, 0, Bytes(),
                  encodeS07U64List(zero));
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.pauseActive = true;
        }
        bool ready = false;
        const auto waitDeadline =
            pauseStart +
            std::chrono::milliseconds(IBCS_RESULT_S07_MARKER_WAIT_MS);
        while (ok && (std::chrono::steady_clock::now() < waitDeadline))
        {
            if (s07FileExists(profilePath + ".s07.pressure_failed"))
            {
                ok = false;
                break;
            }
            const bool marker = s07FileExists(profilePath + ".s07.pressure");
            {
                std::unique_lock<std::mutex> lock(shared.mutex);
                if (shared.controlFailed)
                {
                    ok = false;
                    break;
                }
                const bool feedback = IBCS_RESULT_S07_LATEST_POLICY
                                          ? (shared.backpressureObserved &&
                                             shared.overwriteObserved)
                                          : (shared.backpressureObserved &&
                                             shared.overloadObserved &&
                                             shared.upstreamPausedObserved);
                if (marker && feedback)
                {
                    ready = true;
                    break;
                }
                shared.cond.wait_for(
                    lock, std::chrono::milliseconds(
                              static_cast<int>(IBCS_RESULT_POLL_SLICE_MS)));
            }
        }
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.pauseActive = false;
        }
        if (!ready)
        {
            ok = false;
        }
        else
        {
            const std::uint64_t waitMs = s07ElapsedMs(pauseStart);
            std::uint64_t bp = 0U;
            std::uint64_t ov = 0U;
            std::uint64_t up = 0U;
            std::uint64_t ow = 0U;
            std::uint64_t rt = 0U;
            std::uint64_t gen = 0U;
            std::uint64_t sent = 0U;
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                bp = shared.cardBackpressureHits;
                ov = shared.cardOverloadCount;
                up = shared.cardUpstreamPaused;
                ow = shared.cardOverwriteCount;
                rt = shared.cardRetryCount;
                gen = shared.cardGeneratedCount;
                sent = shared.cardSentCount;
                shared.pauseWaitMs = waitMs;
            }
            const std::vector<std::uint64_t> resumeValues = {
                waitMs, bp, ov, up, ow, rt, gen, sent};
            log.write("resume", 0U, decisionEvent, 0U, 0, Bytes(),
                      encodeS07U64List(resumeValues));
            Bytes buffer(
                static_cast<std::size_t>(IBCS_SCENARIO_MAX_FRAME_BYTES), 0U);
            if (IBCS_RESULT_S07_LATEST_POLICY)
            {
                ok = s07HostReceiveLatest(shared, log, profile, channel,
                                          profilePath, buffer);
            }
            else
            {
                ok = s07HostReceiveOrdered(shared, log, profile, channel,
                                           profilePath, buffer);
            }
        }
    }
    const std::uint64_t peakKib = s07ReadPeakRssKiB();
    logS07Memory(log, profile, peakKib);
    std::uint64_t acceptedTotal = 0U;
    std::uint64_t acceptedLast = 0U;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.peakRssKiB = peakKib;
        acceptedTotal = shared.acceptedTotal;
        acceptedLast = shared.lastAcceptedSeq;
    }
    const std::vector<std::uint64_t> doneValues = {acceptedTotal, acceptedLast};
    const Event doneEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    log.write("done", 0U, doneEvent, 0U, 0, Bytes(),
              encodeS07U64List(doneValues));
    if (nullptr != channel)
    {
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close_result", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
        if (IBCS_OK != closeStatus)
        {
            cleanupOk = false;
        }
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.resultOk = cleanupOk;
        shared.resultDone = true;
        if (!ok)
        {
            shared.controlFailed = true;
        }
        shared.cond.notify_all();
    }
    return cleanupOk;
}

/*
 * Function Name:    s07HostControl
 * Input:            shared - shared host state;
 *                   log - event recorder; profile - shared profile;
 *                   profilePath - shared profile path for markers;
 *                   ctrlEndpoint - card CTRL endpoint.
 * Output:           shared - phase and RPC counters updated;
 *                   log - control send/recv, query and state records.
 * Returns:          True when CTRL cleanup completed.
 * Description:      Own the CTRL REQ handle, send START after RESULT is
 *                   ready, issue periodic QUERYs during pause and drain,
 *                   then send a final QUERY and STOP.
 */
bool s07HostControl(IBCS_RESULT_S07_HOST_T &shared, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    const std::string &profilePath,
                    const std::string &ctrlEndpoint)
{
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, IBCS_RESULT_INSTANCE,
                        IBCS_RESULT_S07_RUN, profile.source, 0U, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, ctrlEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    bool cleanupOk = (IBCS_OK == openStatus) && (nullptr != channel);
    if (!cleanupOk)
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlFailed = true;
        shared.cond.notify_all();
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlOwner = owner;
    }
    bool ready = false;
    {
        std::unique_lock<std::mutex> lock(shared.mutex);
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_RESULT_S07_MARKER_WAIT_MS);
        while (!shared.resultOpened && !shared.controlFailed &&
               (std::chrono::steady_clock::now() < deadline))
        {
            shared.cond.wait_until(lock, deadline);
        }
        ready = shared.resultOpened && !shared.controlFailed;
    }
    bool startOk = false;
    IBCS_RESULT_S07_REPLY_T reply{};
    IBCS_STATUS_E callStatus = IBCS_INVALID;
    std::uint64_t latencyUs = 0U;
    bool called = false;
    if (ready)
    {
        called = callS07Control(channel, log, profile, IBCS_RESULT_ACTION_START,
                                0U, IBCS_RESULT_IO_TIMEOUT_MS, reply,
                                callStatus, latencyUs);
        startOk = called && (IBCS_RESULT_REPLY_OK == reply.result) &&
                  (IBCS_RESULT_ACTION_START == reply.action) &&
                  (IBCS_RESULT_STATE_RUNNING == reply.state) &&
                  (IBCS_RESULT_S07_RUN == reply.run);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rpcRequests += 1U;
            if (startOk)
            {
                shared.rpcReplies += 1U;
                updateS07Observed(shared, reply);
            }
            else
            {
                shared.rpcMissing += 1U;
                shared.controlFailed = true;
            }
            shared.cond.notify_all();
        }
        if (startOk)
        {
            const Event activateEvent = makeResultEvent(
                IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_START,
                IBCS_RESULT_INSTANCE, IBCS_RESULT_S07_RUN, profile.source, 0U,
                Bytes());
            const Bytes replyPayload = encodeS07ControlReply(reply);
            log.write("activate", 0U, activateEvent, replyPayload.size(), 0,
                      Bytes(), replyPayload);
            if (!writeMarkerFile(profilePath + ".s07.started"))
            {
                startOk = false;
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.controlFailed = true;
            }
            else
            {
                std::lock_guard<std::mutex> lock(shared.mutex);
                shared.started = true;
                shared.cond.notify_all();
            }
        }
    }
    else
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlFailed = true;
        shared.cond.notify_all();
    }
    bool loopOk = startOk;
    std::uint64_t commandId = 1U;
    std::uint64_t queryIndex = 0U;
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::milliseconds(IBCS_RESULT_S07_DEADLINE_MS);
    while (loopOk)
    {
        bool resultDone = false;
        bool failed = false;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            resultDone = shared.resultDone;
            failed = shared.controlFailed;
        }
        if (resultDone)
        {
            break;
        }
        if (failed)
        {
            loopOk = false;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            loopOk = false;
            break;
        }
        if (!s07HostQuery(shared, log, profile, channel, commandId, queryIndex,
                          owner))
        {
            loopOk = false;
            break;
        }
        commandId += 1U;
        queryIndex += 1U;
        {
            std::unique_lock<std::mutex> lock(shared.mutex);
            const auto next =
                std::chrono::steady_clock::now() +
                std::chrono::milliseconds(IBCS_RESULT_S07_QUERY_INTERVAL_MS);
            while (!shared.resultDone && !shared.controlFailed &&
                   (std::chrono::steady_clock::now() < next))
            {
                shared.cond.wait_until(lock, next);
            }
            if (shared.controlFailed)
            {
                loopOk = false;
            }
        }
    }
    if (loopOk)
    {
        if (s07HostQuery(shared, log, profile, channel, commandId, queryIndex,
                         owner))
        {
            commandId += 1U;
            queryIndex += 1U;
        }
        else
        {
            loopOk = false;
        }
    }
    bool stopOk = false;
    if (ready)
    {
        IBCS_RESULT_S07_REPLY_T stopReply{};
        IBCS_STATUS_E stopStatus = IBCS_INVALID;
        std::uint64_t stopLatencyUs = 0U;
        const bool stopCalled =
            callS07Control(channel, log, profile, IBCS_RESULT_ACTION_STOP,
                           commandId, IBCS_RESULT_S07_CONTROL_TIMEOUT_MS,
                           stopReply, stopStatus, stopLatencyUs);
        stopOk = stopCalled && (IBCS_RESULT_REPLY_OK == stopReply.result) &&
                 (IBCS_RESULT_ACTION_STOP == stopReply.action) &&
                 (IBCS_RESULT_STATE_IDLE == stopReply.state) &&
                 (0U == stopReply.run);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.rpcRequests += 1U;
            if (stopOk)
            {
                shared.rpcReplies += 1U;
                updateS07Observed(shared, stopReply);
            }
            else
            {
                shared.rpcMissing += 1U;
            }
            shared.cond.notify_all();
        }
        if (stopOk)
        {
            const Event deactivateEvent = makeResultEvent(
                IBCS_RESULT_KIND_DECISION, 0U, IBCS_RESULT_OP_STOP,
                IBCS_RESULT_INSTANCE, 0U, profile.source, commandId, Bytes());
            const Bytes stopPayload = encodeS07ControlReply(stopReply);
            log.write("deactivate", commandId, deactivateEvent,
                      stopPayload.size(), 0, Bytes(), stopPayload);
        }
        static_cast<void>(writeMarkerFile(profilePath + ".s07.control_done"));
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        cleanupOk = false;
    }
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.controlOk = cleanupOk;
        if (!loopOk || !stopOk)
        {
            shared.controlFailed = true;
        }
        shared.cond.notify_all();
    }
    return cleanupOk;
}

/*
 * Function Name:    runResultS07Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S07 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when both host owner threads completed cleanup.
 * Description:      Run the CTRL query thread and RESULT slow-consumer
 *                   receive thread concurrently, then report metrics.
 */
int runResultS07Host(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    logS07Policy(log, profile);
    IBCS_RESULT_S07_HOST_T shared{};
    shared.controlOk = false;
    shared.resultOk = false;
    shared.controlFailed = false;
    shared.resultDone = false;
    shared.resultOpened = false;
    shared.started = false;
    shared.pauseActive = false;
    shared.backpressureObserved = false;
    shared.overloadObserved = false;
    shared.upstreamPausedObserved = false;
    shared.overwriteObserved = false;
    shared.retryObserved = false;
    shared.controlOwner = 0U;
    shared.resultOwner = 0U;
    shared.cardBackpressureHits = 0U;
    shared.cardOverloadCount = 0U;
    shared.cardUpstreamPaused = 0U;
    shared.cardOverwriteCount = 0U;
    shared.cardRetryCount = 0U;
    shared.cardGeneratedCount = 0U;
    shared.cardSentCount = 0U;
    shared.cardLastSentSeq = 0U;
    shared.cardPeakRssKiB = 0U;
    shared.acceptedTotal = 0U;
    shared.firstAcceptedSeq = 0U;
    shared.lastAcceptedSeq = 0U;
    shared.latestCurrentSeq = 0U;
    shared.gapTotal = 0U;
    shared.pauseWaitMs = 0U;
    shared.peakRssKiB = 0U;
    shared.rpcRequests = 0U;
    shared.rpcReplies = 0U;
    shared.rpcMissing = 0U;
    shared.ctrlLatencyMaxUs = 0U;
    shared.ctrlLatencyTotalUs = 0U;
    shared.queriesDuringPause = 0U;
    std::thread controlThread(
        [&shared, &log, &profile, &profilePath, &ctrlEndpoint]() {
            const bool ok =
                s07HostControl(shared, log, profile, profilePath, ctrlEndpoint);
            std::lock_guard<std::mutex> guard(shared.mutex);
            shared.controlOk = shared.controlOk && ok;
        });
    std::thread receiveThread([&shared, &log, &profile, &profilePath,
                               &resultEndpoint]() {
        const bool ok =
            s07HostReceive(shared, log, profile, profilePath, resultEndpoint);
        std::lock_guard<std::mutex> guard(shared.mutex);
        shared.resultOk = shared.resultOk && ok;
    });
    controlThread.join();
    receiveThread.join();
    bool controlResult = false;
    bool receiveResult = false;
    std::uint64_t acceptedTotal = 0U;
    std::uint64_t acceptedLast = 0U;
    std::uint64_t rpcMissing = 0U;
    std::uint64_t queriesDuringPause = 0U;
    std::uint64_t pauseWaitMs = 0U;
    std::uint64_t hostPeak = 0U;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        controlResult = shared.controlOk;
        receiveResult = shared.resultOk;
        acceptedTotal = shared.acceptedTotal;
        acceptedLast = shared.lastAcceptedSeq;
        rpcMissing = shared.rpcMissing;
        queriesDuringPause = shared.queriesDuringPause;
        pauseWaitMs = shared.pauseWaitMs;
        hostPeak = shared.peakRssKiB;
    }
    const bool ok = controlResult && receiveResult;
    if (ok)
    {
        std::cout << "[scenario_host] S07 ok policy="
                  << IBCS_RESULT_PREFER_LATEST << " accepted=" << acceptedTotal
                  << " last_seq=" << acceptedLast
                  << " rpc_missing=" << rpcMissing
                  << " queries_during_pause=" << queriesDuringPause
                  << " wait_ms=" << pauseWaitMs << " peak_rss_kib=" << hostPeak
                  << "\n";
    }
    else
    {
        std::cerr << "[scenario_host] S07 failed control=" << controlResult
                  << " receive=" << receiveResult << "\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

/* S08 host or card 72-byte decision and state record. */
struct IBCS_RESULT_S08_RECORD_T
{
    std::uint8_t outcome;    /* Outcome or reason code byte. */
    std::uint8_t window;     /* Acceptance window code byte. */
    std::uint8_t state;      /* Service state byte. */
    std::uint8_t ready;      /* Ready flag byte. */
    std::uint8_t flags;      /* Record flag bits. */
    std::uint64_t commandId; /* Command identifier or zero. */
    std::uint64_t instance;  /* Instance identifier or zero. */
    std::uint64_t run;       /* Run batch identifier or zero. */
    std::uint64_t owner;     /* Owning command identifier or zero. */
    std::uint64_t source;    /* Observation source or zero. */
    std::uint64_t seq;       /* Sequence number or zero. */
    std::uint64_t target;    /* Target identifier or zero. */
    std::uint64_t extra;     /* Operation-specific value. */
};

/* S08 host observation eligibility and counters. */
struct IBCS_RESULT_S08_RX_T
{
    std::uint64_t activeInstance;        /* Old active instance code. */
    std::uint64_t activeRun;             /* Old active run batch. */
    std::uint64_t expectedSource;        /* Expected observation source. */
    bool activeValid;                    /* Old batch eligibility is valid. */
    bool discovered;                     /* Discovery has been recorded. */
    bool recovered;                      /* New instance has been verified. */
    std::uint64_t recoveredInstance;     /* Verified new instance code. */
    std::uint64_t recoveredRun;          /* Verified new run batch. */
    bool hasAcceptedSeq;                 /* Last accepted sequence is valid. */
    std::uint64_t lastAcceptedSeq;       /* Last accepted sequence number. */
    std::uint64_t acceptedPreDiscovery;  /* Pre-discovery window accepts. */
    std::uint64_t acceptedPostDiscovery; /* Forbidden pre-recovery accepts. */
    std::uint64_t acceptedPostRecovery;  /* Post-recovery accepted samples. */
    std::uint64_t rejectedTotal;         /* Total rejected observations. */
    std::uint64_t rejectedOldInstance;   /* Old instance rejections. */
    std::uint64_t rejectedPreRecovery;   /* Rejections before recovery. */
    std::uint64_t rejectedPostRecovery;  /* Rejections after recovery. */
    std::uint64_t discoveryCount;        /* Discovery events recorded. */
    std::uint64_t queryAttempts;         /* QUERY call attempts sent. */
};

/* S08 host observation handler result. */
enum IBCS_RESULT_S08_RX_EVENT_E : std::uint8_t
{
    IBCS_RESULT_S08_RX_NONE = 0U,
    IBCS_RESULT_S08_RX_ACCEPTED = 1U,
    IBCS_RESULT_S08_RX_REJECTED = 2U,
    IBCS_RESULT_S08_RX_DISCOVERY = 3U
};

/* S08 control call outcome and decoded frames. */
struct IBCS_RESULT_S08_CALL_T
{
    IBCS_STATUS_E status;             /* M1 call status code. */
    IBCS_SCENARIO_EVENT_T replyEvent; /* Decoded reply event. */
    IBCS_SCENARIO_BYTES_T replyFrame; /* Raw reply frame bytes. */
    IBCS_CONTROL_S08_REPLY_T reply;   /* Decoded reply payload. */
    bool replyDecoded;                /* Reply frame decoded. */
    bool payloadDecoded;              /* Reply payload decoded. */
};

/* S08 observation receive results. */
struct IBCS_RESULT_S08_RECV_T
{
    IBCS_STATUS_E status;               /* M1 receive status code. */
    IBCS_SCENARIO_EVENT_T event;        /* Decoded observation event. */
    IBCS_SCENARIO_BYTES_T frame;        /* Raw observation frame bytes. */
    std::vector<std::uint64_t> targets; /* Decoded target identifiers. */
    bool eventDecoded;                  /* Event frame decoded. */
    bool payloadDecoded;                /* Observation payload decoded. */
};

/* S08 card request receive results. */
struct IBCS_RESULT_S08_REQUEST_T
{
    IBCS_STATUS_E status;        /* M1 receive status code. */
    IBCS_SCENARIO_EVENT_T event; /* Decoded request event. */
    std::uint8_t action;         /* Decoded action byte. */
    std::uint8_t mode;           /* Decoded mode byte. */
    std::uint64_t commandId;     /* Decoded command identifier. */
    bool decoded;                /* Event and payload valid. */
};

/*
 * Function Name:    encodeS08Record
 * Input:            record - S08 record fields to serialize.
 * Output:           none
 * Returns:          Seventy-two network-order record bytes.
 * Description:      Encode one S08 host or card decision record.
 */
Bytes encodeS08Record(const IBCS_RESULT_S08_RECORD_T &record)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_RESULT_S08_RECORD_BYTES));
    out.push_back(1U);
    out.push_back(record.outcome);
    out.push_back(record.window);
    out.push_back(record.state);
    out.push_back(record.ready);
    out.push_back(record.flags);
    appendU16(0U, out);
    appendU64(record.commandId, out);
    appendU64(record.instance, out);
    appendU64(record.run, out);
    appendU64(record.owner, out);
    appendU64(record.source, out);
    appendU64(record.seq, out);
    appendU64(record.target, out);
    appendU64(record.extra, out);
    return out;
}

/*
 * Function Name:    encodeS08Summary
 * Input:            values - fixed S08 summary field histogram.
 * Output:           none
 * Returns:          Summary payload with eight-byte header and fields.
 * Description:      Serialize S08 host summary counts for verification.
 */
Bytes encodeS08Summary(const std::uint64_t *values)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_RESULT_S08_SUMMARY_BYTES));
    out.push_back(1U);
    for (std::uint32_t i = 0U; i < 7U; ++i)
    {
        out.push_back(0U);
    }
    for (std::uint32_t i = 0U; i < IBCS_RESULT_S08_SUM_FIELD_COUNT; ++i)
    {
        appendU64(values[i], out);
    }
    return out;
}

/*
 * Function Name:    s08RecordFlags
 * Input:            accepted - accepted outcome bit;
 *                   oldUnknown - retained old operation unknown bit;
 *                   newInstance - new instance bit;
 *                   reusedSeq - reused sequence bit.
 * Output:           none
 * Returns:          One-byte record flag value.
 * Description:      Compose S08 record flags shared with the verifier.
 */
std::uint8_t s08RecordFlags(bool accepted, bool oldUnknown, bool newInstance,
                            bool reusedSeq)
{
    std::uint8_t flags = 0U;
    if (accepted)
    {
        flags =
            static_cast<std::uint8_t>(flags | IBCS_RESULT_S08_FLAG_ACCEPTED);
    }
    if (oldUnknown)
    {
        flags =
            static_cast<std::uint8_t>(flags | IBCS_RESULT_S08_FLAG_OLD_UNKNOWN);
    }
    if (newInstance)
    {
        flags = static_cast<std::uint8_t>(flags |
                                          IBCS_RESULT_S08_FLAG_NEW_INSTANCE);
    }
    if (reusedSeq)
    {
        flags =
            static_cast<std::uint8_t>(flags | IBCS_RESULT_S08_FLAG_REUSED_SEQ);
    }
    return flags;
}

/*
 * Function Name:    logS08Record
 * Input:            log - event recorder;
 *                   operation - operation label;
 *                   kind - event kind byte; status - event status byte;
 *                   op - operation identifier; eventInstance - header instance;
 *                   run - header run; source - header source; seq - sequence;
 *                   record - decoded record fields.
 * Output:           log - record appended.
 * Returns:          none
 * Description:      Append one S08 record with encoded 72-byte payload.
 */
void logS08Record(IBCS_RESULT_LOG_T &log, const std::string &operation,
                  std::uint8_t kind, std::uint8_t status, std::uint64_t op,
                  std::uint64_t eventInstance, std::uint64_t run,
                  std::uint64_t source, std::uint64_t seq,
                  const IBCS_RESULT_S08_RECORD_T &record)
{
    const Bytes payload = encodeS08Record(record);
    const Event event = makeResultEvent(kind, status, op, eventInstance, run,
                                        source, seq, payload);
    log.write(operation, seq, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    initS08Rx
 * Input:            rx - receive state initialized in place;
 *                   initialInstance - old instance X;
 *                   run - active run batch;
 *                   source - expected observation source.
 * Output:           rx - initialized receive state.
 * Returns:          none
 * Description:      Initialize S08 host observation eligibility counters.
 */
void initS08Rx(IBCS_RESULT_S08_RX_T &rx, std::uint64_t initialInstance,
               std::uint64_t run, std::uint64_t source)
{
    rx = {};
    rx.activeInstance = initialInstance;
    rx.activeRun = run;
    rx.expectedSource = source;
    rx.activeValid = false;
    rx.discovered = false;
    rx.recovered = false;
    rx.recoveredInstance = 0U;
    rx.recoveredRun = 0U;
    rx.hasAcceptedSeq = false;
    rx.lastAcceptedSeq = 0U;
    rx.acceptedPreDiscovery = 0U;
    rx.acceptedPostDiscovery = 0U;
    rx.acceptedPostRecovery = 0U;
    rx.rejectedTotal = 0U;
    rx.rejectedOldInstance = 0U;
    rx.rejectedPreRecovery = 0U;
    rx.rejectedPostRecovery = 0U;
    rx.discoveryCount = 0U;
    rx.queryAttempts = 0U;
}

/*
 * Function Name:    recordS08Discovery
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state updated in place;
 *                   rx - receive eligibility updated in place;
 *                   observedInstance - new instance or zero;
 *                   reason - discovery cause byte.
 * Output:           host, rx and log updated.
 * Returns:          none
 * Description:      Record discovery, revoke the old batch eligibility and
 *                   keep old operation unknown state intact.
 */
void recordS08Discovery(IBCS_RESULT_LOG_T &log,
                        const IBCS_SCENARIO_PROFILE_T &profile,
                        IBCS_CONTROL_S08_HOST_T &host, IBCS_RESULT_S08_RX_T &rx,
                        std::uint64_t observedInstance, std::uint8_t reason)
{
    const std::uint64_t oldInstance = rx.activeInstance;
    const std::uint64_t oldRun = rx.activeRun;
    s08ApplyDiscovery(host, observedInstance, reason);
    rx.discovered = true;
    rx.recovered = false;
    rx.activeValid = false;
    rx.discoveryCount += 1U;
    IBCS_RESULT_S08_RECORD_T discover = {};
    discover.outcome = reason;
    discover.window = IBCS_RESULT_S08_WINDOW_NONE;
    discover.state = host.serviceState;
    discover.ready = host.ready;
    discover.flags = s08RecordFlags(false, host.resultUnknown,
                                    observedInstance != 0U, false);
    discover.instance = observedInstance;
    discover.run = (observedInstance != 0U) ? IBCS_CONTROL_S08_RUN : 0U;
    discover.source = profile.source;
    logS08Record(log, "discover", IBCS_RESULT_KIND_DECISION, 0U, 0U,
                 discover.instance, discover.run, profile.source, 0U, discover);
    IBCS_RESULT_S08_RECORD_T revoke = {};
    revoke.outcome = 0U;
    revoke.window = IBCS_RESULT_S08_WINDOW_NONE;
    revoke.state = host.serviceState;
    revoke.ready = host.ready;
    revoke.flags = s08RecordFlags(false, host.resultUnknown, false, false);
    revoke.instance = oldInstance;
    revoke.run = oldRun;
    revoke.source = profile.source;
    logS08Record(log, "revoke", IBCS_RESULT_KIND_DECISION, 0U, 0U,
                 revoke.instance, revoke.run, profile.source, 0U, revoke);
}

/*
 * Function Name:    logS08ObservationDecision
 * Input:            log - event recorder; profile - shared profile;
 *                   event - received observation event;
 *                   target - first target or zero;
 *                   operation - accept or reject label;
 *                   record - decision record populated by caller.
 * Output:           log - decision record appended.
 * Returns:          none
 * Description:      Append one host observation accept or reject record.
 */
void logS08ObservationDecision(IBCS_RESULT_LOG_T &log,
                               const IBCS_SCENARIO_PROFILE_T &profile,
                               const Event &event, std::uint64_t target,
                               const std::string &operation,
                               const IBCS_RESULT_S08_RECORD_T &record)
{
    static_cast<void>(profile);
    static_cast<void>(event);
    static_cast<void>(target);
    const Bytes payload = encodeS08Record(record);
    const Event logged = makeResultEvent(
        IBCS_RESULT_KIND_OBSERVATION, 0U, IBCS_RESULT_OP_RESULT,
        record.instance, record.run, record.source, record.seq, Bytes());
    log.write(operation, record.seq, logged, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logS08FrameRecord
 * Input:            log - event recorder; operation - record label;
 *                   profile - shared profile; instance - header instance;
 *                   run - header run; seq - header sequence; op - event op;
 *                   record - payload fields.
 * Output:           log - record appended.
 * Returns:          none
 * Description:      Append one S08 record carrying host or card payload.
 */
void logS08FrameRecord(IBCS_RESULT_LOG_T &log, const std::string &operation,
                       const IBCS_SCENARIO_PROFILE_T &profile,
                       std::uint64_t instance, std::uint64_t run,
                       std::uint64_t seq, std::uint64_t op,
                       const IBCS_RESULT_S08_RECORD_T &record)
{
    logS08Record(log, operation, IBCS_RESULT_KIND_DECISION, 0U, op, instance,
                 run, profile.source, seq, record);
}

/*
 * Function Name:    sendS08Observation
 * Input:            channel - card RESULT stream channel;
 *                   log - event recorder; profile - shared profile;
 *                   instance - frame instance code; run - frame run;
 *                   seq - observation sequence; target - target identifier;
 *                   inject - true to record an old instance injection;
 *                   timeoutMs - send budget in milliseconds.
 * Output:           log - optional inject and send records appended.
 * Returns:          Send status code.
 * Description:      Send one S08 observation frame and optionally record an
 *                   injected old-instance business observation before it.
 */
IBCS_STATUS_E sendS08Observation(IBCS_CHANNEL_T *channel,
                                 IBCS_RESULT_LOG_T &log,
                                 const IBCS_SCENARIO_PROFILE_T &profile,
                                 std::uint64_t instance, std::uint64_t run,
                                 std::uint64_t seq, std::uint64_t target,
                                 bool inject, std::uint32_t timeoutMs)
{
    if (inject)
    {
        IBCS_RESULT_S08_RECORD_T record = {};
        record.outcome = IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE;
        record.window = IBCS_RESULT_S08_WINDOW_NONE;
        record.instance = instance;
        record.run = run;
        record.source = profile.source;
        record.seq = seq;
        record.target = target;
        logS08FrameRecord(log, "inject", profile, instance, run, seq,
                          IBCS_RESULT_OP_RESULT, record);
    }
    const std::vector<std::uint64_t> targets(1U, target);
    const Bytes payload = encodeObservationPayload(targets);
    const Event event = makeResultEvent(
        IBCS_RESULT_KIND_OBSERVATION, IBCS_RESULT_STATUS_OK,
        IBCS_RESULT_OP_RESULT, instance, run, profile.source, seq, payload);
    const Bytes frame = encode(event);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus = ibcsSend(channel, &inputView, timeoutMs);
    log.write("send", seq, event, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    sendS08CardReply
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder; profile - shared profile;
 *                   requestEvent - received request event;
 *                   reply - S08 control reply fields.
 * Output:           log - reply record appended.
 * Returns:          Send status code.
 * Description:      Encode and send one S08 control reply frame.
 */
IBCS_STATUS_E sendS08CardReply(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                               const IBCS_SCENARIO_PROFILE_T &profile,
                               const Event &requestEvent,
                               const IBCS_CONTROL_S08_REPLY_T &reply)
{
    const Bytes payload = encodeS08Reply(reply);
    const Event replyEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REPLY, reply.result, requestEvent.op, reply.instance,
        reply.run, profile.source, reply.commandId, payload);
    const Bytes frame = encode(replyEvent);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus =
        ibcsSend(channel, &inputView, IBCS_CONTROL_S08_RECV_TIMEOUT_MS);
    log.write("reply", requestEvent.seq, replyEvent, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    receiveS08ControlRequest
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder; profile - shared profile;
 *                   timeoutMs - receive wait budget in milliseconds;
 *                   out - received request fields.
 * Output:           out - status, event and decoded request fields;
 *                   log - recv record appended.
 * Returns:          True when a valid S08 control request was received.
 * Description:      Receive, decode, validate and log one S08 control
 *                   request from the host fixture.
 */
bool receiveS08ControlRequest(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                              const IBCS_SCENARIO_PROFILE_T &profile,
                              std::uint32_t timeoutMs,
                              IBCS_RESULT_S08_REQUEST_T &out)
{
    out = {};
    Bytes buffer(static_cast<std::size_t>(IBCS_CONTROL_S08_MAX_FRAME_BYTES),
                 0U);
    IBCS_OUTPUT_T outputView = {buffer.data(), IBCS_CONTROL_S08_MAX_FRAME_BYTES,
                                0U};
    out.status = ibcsRecv(channel, &outputView, timeoutMs);
    Bytes frame;
    Event decoded{};
    bool eventDecoded = false;
    if ((IBCS_OK == out.status) &&
        (outputView.len <= IBCS_CONTROL_S08_MAX_FRAME_BYTES))
    {
        frame.assign(buffer.begin(), buffer.begin() + outputView.len);
        eventDecoded = decode(frame, decoded);
    }
    if (eventDecoded)
    {
        log.write("recv", decoded.seq, decoded, frame.size(),
                  static_cast<std::int64_t>(out.status), frame, decoded.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, frame.size(),
                  static_cast<std::int64_t>(out.status), frame, Bytes());
    }
    if ((IBCS_OK != out.status) || !eventDecoded)
    {
        return false;
    }
    std::uint8_t action = 0U;
    std::uint8_t mode = 0U;
    std::uint64_t commandId = 0U;
    if (!decodeS08Request(decoded.data, action, mode, commandId))
    {
        return false;
    }
    const bool valid = (decoded.kind == IBCS_SCENARIO_KIND_REQUEST) &&
                       (decoded.op == opForAction(action)) &&
                       (decoded.source == profile.source) &&
                       (decoded.seq == commandId);
    if (!valid)
    {
        return false;
    }
    out.event = decoded;
    out.action = action;
    out.mode = mode;
    out.commandId = commandId;
    out.decoded = true;
    return true;
}

/*
 * Function Name:    receiveS08Frame
 * Input:            channel - host RESULT receive channel;
 *                   log - event recorder;
 *                   timeoutMs - receive wait budget in milliseconds;
 *                   out - received frame and decoded fields.
 * Output:           out - status, frame, event and targets;
 *                   log - recv record appended.
 * Returns:          none
 * Description:      Receive and log one S08 observation frame with finite
 *                   budget and strict payload decode.
 */
void receiveS08Frame(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                     std::uint32_t timeoutMs, IBCS_RESULT_S08_RECV_T &out)
{
    out = {};
    Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_S08_MAX_OBS_FRAME_BYTES),
                 0U);
    IBCS_OUTPUT_T outputView = {buffer.data(),
                                IBCS_RESULT_S08_MAX_OBS_FRAME_BYTES, 0U};
    out.status = ibcsRecv(channel, &outputView, timeoutMs);
    if ((IBCS_OK == out.status) &&
        (outputView.len <= IBCS_RESULT_S08_MAX_OBS_FRAME_BYTES))
    {
        out.frame.assign(buffer.begin(), buffer.begin() + outputView.len);
        out.eventDecoded = decode(out.frame, out.event);
        if (out.eventDecoded &&
            (out.event.kind == IBCS_RESULT_KIND_OBSERVATION))
        {
            out.payloadDecoded =
                decodeObservationPayload(out.event.data, out.targets);
        }
    }
    if (out.eventDecoded)
    {
        const Bytes payload = out.event.data;
        log.write("recv", out.event.seq, out.event, out.frame.size(),
                  static_cast<std::int64_t>(out.status), out.frame, payload);
    }
    else
    {
        log.write("recv", 0U, Event{}, out.frame.size(),
                  static_cast<std::int64_t>(out.status), out.frame, Bytes());
    }
}

/*
 * Function Name:    handleS08Observation
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state updated on discovery;
 *                   rx - receive eligibility and counters updated in place;
 *                   event - decoded observation event;
 *                   targets - decoded target list;
 *                   decoded - true when event and payload decoded.
 * Output:           host, rx and log updated.
 * Returns:          Observation handling outcome including discovery.
 * Description:      Apply instance, batch, source, readiness and sequence
 *                   qualification across pre-discovery, pre-recovery and
 *                   post-recovery windows without mixing X/7 and Y/7.
 */
IBCS_RESULT_S08_RX_EVENT_E handleS08Observation(
    IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
    IBCS_CONTROL_S08_HOST_T &host, IBCS_RESULT_S08_RX_T &rx, const Event &event,
    const std::vector<std::uint64_t> &targets, bool decoded)
{
    const std::uint64_t target = (!targets.empty()) ? targets.front() : 0U;
    const bool headerValid =
        decoded && (event.kind == IBCS_RESULT_KIND_OBSERVATION) &&
        (event.status == IBCS_RESULT_STATUS_OK) &&
        (event.source == profile.source) &&
        (event.run == IBCS_CONTROL_S08_RUN) && (targets.size() == 1U);
    IBCS_RESULT_S08_RECORD_T record = {};
    record.source = event.source;
    record.seq = event.seq;
    record.target = target;
    if (!rx.discovered)
    {
        if (headerValid && rx.activeValid &&
            (event.instance == rx.activeInstance) &&
            (event.run == rx.activeRun))
        {
            if ((!rx.hasAcceptedSeq) || (event.seq > rx.lastAcceptedSeq))
            {
                record.outcome = IBCS_RESULT_S08_OBS_ACCEPTED;
                record.window = IBCS_RESULT_S08_WINDOW_PRE_DISCOVERY;
                record.state = host.serviceState;
                record.ready = host.ready;
                record.flags =
                    s08RecordFlags(true, host.resultUnknown, false,
                                   event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
                record.instance = event.instance;
                record.run = event.run;
                record.extra = rx.hasAcceptedSeq ? rx.lastAcceptedSeq : 0U;
                rx.hasAcceptedSeq = true;
                rx.lastAcceptedSeq = event.seq;
                rx.acceptedPreDiscovery += 1U;
                logS08ObservationDecision(log, profile, event, target, "accept",
                                          record);
                return IBCS_RESULT_S08_RX_ACCEPTED;
            }
            record.outcome = IBCS_RESULT_S08_OBS_REJECT_SEQ;
            record.window = IBCS_RESULT_S08_WINDOW_PRE_DISCOVERY;
            record.flags =
                s08RecordFlags(false, host.resultUnknown, false,
                               event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
            record.instance = event.instance;
            record.run = event.run;
            rx.rejectedTotal += 1U;
            logS08ObservationDecision(log, profile, event, target, "reject",
                                      record);
            return IBCS_RESULT_S08_RX_REJECTED;
        }
        if (headerValid && rx.activeValid &&
            (event.instance != rx.activeInstance))
        {
            recordS08Discovery(log, profile, host, rx, event.instance,
                               IBCS_CONTROL_S08_DISCOVER_NEW_INSTANCE);
            record.outcome = IBCS_RESULT_S08_OBS_REJECT_UNVERIFIED_INSTANCE;
            record.window = IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
            record.state = host.serviceState;
            record.ready = host.ready;
            record.flags =
                s08RecordFlags(false, host.resultUnknown, true,
                               event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
            record.instance = event.instance;
            record.run = event.run;
            rx.rejectedTotal += 1U;
            rx.rejectedPreRecovery += 1U;
            logS08ObservationDecision(log, profile, event, target, "reject",
                                      record);
            return IBCS_RESULT_S08_RX_DISCOVERY;
        }
        record.outcome = !decoded ? IBCS_RESULT_S08_OBS_REJECT_DECODE
                                  : IBCS_RESULT_S08_OBS_REJECT_NO_ACTIVE;
        record.window = IBCS_RESULT_S08_WINDOW_PRE_DISCOVERY;
        record.state = host.serviceState;
        record.ready = host.ready;
        record.flags = s08RecordFlags(false, host.resultUnknown, false,
                                      event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
        record.instance = event.instance;
        record.run = event.run;
        rx.rejectedTotal += 1U;
        logS08ObservationDecision(log, profile, event, target, "reject",
                                  record);
        return IBCS_RESULT_S08_RX_REJECTED;
    }
    if (!rx.recovered)
    {
        std::uint8_t outcome = IBCS_RESULT_S08_OBS_REJECT_INSTANCE;
        if (!decoded)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_DECODE;
        }
        else if (event.instance == rx.activeInstance)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE;
        }
        else if (event.instance == host.newInstance)
        {
            if ((host.ready == 0U) ||
                (host.serviceState == IBCS_CONTROL_S08_STATE_NOT_READY))
            {
                outcome = IBCS_RESULT_S08_OBS_REJECT_NOT_READY;
            }
            else
            {
                outcome = IBCS_RESULT_S08_OBS_REJECT_NOT_RECOVERED;
            }
        }
        else if (!headerValid)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_FAILURE;
        }
        record.outcome = outcome;
        record.window = IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
        record.state = host.serviceState;
        record.ready = host.ready;
        const bool newInstance = (event.instance == host.newInstance);
        record.flags = s08RecordFlags(false, host.resultUnknown, newInstance,
                                      event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
        record.instance = event.instance;
        record.run = event.run;
        rx.rejectedTotal += 1U;
        rx.rejectedPreRecovery += 1U;
        if (outcome == IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE)
        {
            rx.rejectedOldInstance += 1U;
        }
        logS08ObservationDecision(log, profile, event, target, "reject",
                                  record);
        return IBCS_RESULT_S08_RX_REJECTED;
    }
    std::uint8_t outcome = IBCS_RESULT_S08_OBS_ACCEPTED;
    if (!decoded)
    {
        outcome = IBCS_RESULT_S08_OBS_REJECT_DECODE;
    }
    else if (!headerValid)
    {
        if (event.status != IBCS_RESULT_STATUS_OK)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_FAILURE;
        }
        else if (event.source != profile.source)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_SOURCE_MISMATCH;
        }
        else if (event.run != rx.recoveredRun)
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_RUN_MISMATCH;
        }
        else
        {
            outcome = IBCS_RESULT_S08_OBS_REJECT_FAILURE;
        }
    }
    else if (event.instance != rx.recoveredInstance)
    {
        outcome = (event.instance == host.initialInstance)
                      ? IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE
                      : IBCS_RESULT_S08_OBS_REJECT_INSTANCE;
    }
    else if (event.run != rx.recoveredRun)
    {
        outcome = IBCS_RESULT_S08_OBS_REJECT_RUN_MISMATCH;
    }
    else if (event.source != profile.source)
    {
        outcome = IBCS_RESULT_S08_OBS_REJECT_SOURCE_MISMATCH;
    }
    else if ((rx.hasAcceptedSeq) && (event.seq <= rx.lastAcceptedSeq))
    {
        outcome = IBCS_RESULT_S08_OBS_REJECT_SEQ;
    }
    else
    {
        outcome = IBCS_RESULT_S08_OBS_ACCEPTED;
    }
    if (outcome == IBCS_RESULT_S08_OBS_ACCEPTED)
    {
        record.outcome = outcome;
        record.window = IBCS_RESULT_S08_WINDOW_POST_RECOVERY;
        record.state = host.serviceState;
        record.ready = host.ready;
        record.flags = s08RecordFlags(true, host.resultUnknown, true,
                                      event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
        record.instance = event.instance;
        record.run = event.run;
        record.extra = rx.hasAcceptedSeq ? rx.lastAcceptedSeq : 0U;
        rx.hasAcceptedSeq = true;
        rx.lastAcceptedSeq = event.seq;
        rx.acceptedPostRecovery += 1U;
        logS08ObservationDecision(log, profile, event, target, "accept",
                                  record);
        return IBCS_RESULT_S08_RX_ACCEPTED;
    }
    record.outcome = outcome;
    record.window = IBCS_RESULT_S08_WINDOW_POST_RECOVERY;
    record.state = host.serviceState;
    record.ready = host.ready;
    record.flags = s08RecordFlags(false, host.resultUnknown,
                                  event.instance == rx.recoveredInstance,
                                  event.seq == IBCS_CONTROL_S08_REUSED_SEQ);
    record.instance = event.instance;
    record.run = event.run;
    rx.rejectedTotal += 1U;
    rx.rejectedPostRecovery += 1U;
    if (outcome == IBCS_RESULT_S08_OBS_REJECT_OLD_INSTANCE)
    {
        rx.rejectedOldInstance += 1U;
    }
    logS08ObservationDecision(log, profile, event, target, "reject", record);
    return IBCS_RESULT_S08_RX_REJECTED;
}

/*
 * Function Name:    callS08Control
 * Input:            channel - host CTRL client channel;
 *                   log - event recorder; profile - shared profile;
 *                   requestInstance - header instance field;
 *                   action - action byte; mode - mode byte;
 *                   commandId - command identifier; timeoutMs - call budget.
 * Output:           log - send and recv records appended;
 *                   out - call status and decoded reply fields.
 * Returns:          none
 * Description:      Build one S08 control request, invoke the public call
 *                   entry and log both request and reply or timeout.
 */
void callS08Control(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                    const IBCS_SCENARIO_PROFILE_T &profile,
                    std::uint64_t requestInstance, std::uint8_t action,
                    std::uint8_t mode, std::uint64_t commandId,
                    std::uint32_t timeoutMs, IBCS_RESULT_S08_CALL_T &out)
{
    out = {};
    const Bytes payload = encodeS08Request(action, mode, commandId);
    const Event requestEvent = makeResultEvent(
        IBCS_SCENARIO_KIND_REQUEST, 0U, opForAction(action), requestInstance,
        0U, profile.source, commandId, payload);
    const Bytes requestFrame = encode(requestEvent);
    Bytes replyBuffer(
        static_cast<std::size_t>(IBCS_RESULT_S08_MAX_REPLY_FRAME_BYTES), 0U);
    IBCS_OUTPUT_T replyView = {replyBuffer.data(),
                               IBCS_RESULT_S08_MAX_REPLY_FRAME_BYTES, 0U};
    const IBCS_INPUT_T requestView = {
        requestFrame.data(), static_cast<std::uint32_t>(requestFrame.size())};
    out.status = ibcsCall(channel, &requestView, &replyView, timeoutMs);
    log.write("send", commandId, requestEvent, requestFrame.size(),
              static_cast<std::int64_t>(out.status), requestFrame, payload);
    if ((IBCS_OK == out.status) &&
        (replyView.len <= IBCS_RESULT_S08_MAX_REPLY_FRAME_BYTES))
    {
        out.replyFrame.assign(replyBuffer.begin(),
                              replyBuffer.begin() + replyView.len);
        out.replyDecoded = decode(out.replyFrame, out.replyEvent);
        if (out.replyDecoded)
        {
            out.payloadDecoded = decodeS08Reply(out.replyEvent.data, out.reply);
        }
    }
    if (out.replyDecoded)
    {
        log.write("recv", out.replyEvent.seq, out.replyEvent,
                  out.replyFrame.size(), static_cast<std::int64_t>(out.status),
                  out.replyFrame, out.replyEvent.data);
    }
    else
    {
        log.write("recv", 0U, Event{}, out.replyFrame.size(),
                  static_cast<std::int64_t>(out.status), out.replyFrame,
                  Bytes());
    }
}

/*
 * Function Name:    s08RequestInstance
 * Input:            host - host control state.
 * Output:           none
 * Returns:          Instance field used for the next control request.
 * Description:      Prefer the observed new instance after discovery and
 *                   otherwise use the known old instance.
 */
std::uint64_t s08RequestInstance(const IBCS_CONTROL_S08_HOST_T &host)
{
    if (host.newInstance != 0U)
    {
        return host.newInstance;
    }
    return host.serviceInstance;
}

/*
 * Function Name:    logS08QueryDecision
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state; commandId - query command;
 *                   outcome - query outcome byte; reply - decoded reply;
 *                   extra - query index.
 * Output:           log - decision record appended.
 * Returns:          none
 * Description:      Append one host query decision record with window and
 *                   retained old operation flags.
 */
void logS08QueryDecision(IBCS_RESULT_LOG_T &log,
                         const IBCS_SCENARIO_PROFILE_T &profile,
                         const IBCS_CONTROL_S08_HOST_T &host,
                         std::uint64_t commandId, std::uint8_t outcome,
                         const IBCS_CONTROL_S08_REPLY_T &reply,
                         std::uint64_t extra)
{
    IBCS_RESULT_S08_RECORD_T record = {};
    record.outcome = outcome;
    record.window = (outcome == IBCS_CONTROL_S08_QUERY_VERIFIED)
                        ? IBCS_RESULT_S08_WINDOW_POST_RECOVERY
                        : IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
    record.state = reply.state;
    record.ready = reply.ready;
    record.flags =
        s08RecordFlags(false, host.resultUnknown,
                       reply.instance != host.initialInstance, false);
    record.commandId = commandId;
    record.instance = reply.instance;
    record.run = reply.run;
    record.owner = reply.owner;
    record.source = profile.source;
    record.seq = commandId;
    record.extra = extra;
    logS08FrameRecord(log, "decision", profile, reply.instance, reply.run,
                      commandId, opForAction(IBCS_CONTROL_ACTION_QUERY),
                      record);
}

/*
 * Function Name:    logS08Guard
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state; commandId - query command;
 *                   extra - query index.
 * Output:           log - guard record appended.
 * Returns:          none
 * Description:      Record that no conflicting automatic START command was
 *                   emitted while the service was unavailable or idle.
 */
void logS08Guard(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
                 const IBCS_CONTROL_S08_HOST_T &host, std::uint64_t commandId,
                 std::uint8_t state, std::uint8_t ready, std::uint64_t extra)
{
    IBCS_RESULT_S08_RECORD_T record = {};
    record.outcome = IBCS_RESULT_S08_GUARD_AUTO_START_BLOCKED;
    record.window = IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
    record.state = state;
    record.ready = ready;
    record.flags = s08RecordFlags(false, host.resultUnknown,
                                  host.newInstance != 0U, false);
    record.commandId = commandId;
    record.instance =
        (host.newInstance != 0U) ? host.newInstance : host.serviceInstance;
    record.source = profile.source;
    record.seq = commandId;
    record.extra = extra;
    logS08FrameRecord(log, "guard", profile, record.instance, 0U, commandId,
                      opForAction(IBCS_CONTROL_ACTION_QUERY), record);
}

/*
 * Function Name:    logS08Recover
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state; commandId - verifying query.
 * Output:           log - recover record appended.
 * Returns:          none
 * Description:      Record verified new instance, batch and ownership while
 *                   preserving any old operation unknown flag.
 */
void logS08Recover(IBCS_RESULT_LOG_T &log,
                   const IBCS_SCENARIO_PROFILE_T &profile,
                   const IBCS_CONTROL_S08_HOST_T &host, std::uint64_t commandId)
{
    IBCS_RESULT_S08_RECORD_T record = {};
    record.outcome = 0U;
    record.window = IBCS_RESULT_S08_WINDOW_NONE;
    record.state = host.serviceState;
    record.ready = host.ready;
    record.flags = s08RecordFlags(false, host.resultUnknown, true, false);
    record.commandId = commandId;
    record.instance = host.serviceInstance;
    record.run = host.serviceRun;
    record.owner = host.serviceOwner;
    record.source = profile.source;
    record.seq = commandId;
    logS08FrameRecord(log, "recover", profile, host.serviceInstance,
                      host.serviceRun, commandId,
                      opForAction(IBCS_CONTROL_ACTION_QUERY), record);
}

/*
 * Function Name:    logS08Done
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state; rx - receive counters.
 * Output:           log - done summary record appended.
 * Returns:          none
 * Description:      Serialize and append the S08 host summary histogram.
 */
void logS08Done(IBCS_RESULT_LOG_T &log, const IBCS_SCENARIO_PROFILE_T &profile,
                const IBCS_CONTROL_S08_HOST_T &host,
                const IBCS_RESULT_S08_RX_T &rx)
{
    std::uint64_t values[IBCS_RESULT_S08_SUM_FIELD_COUNT] = {};
    values[IBCS_RESULT_S08_SUM_PRE_ACCEPTED] = rx.acceptedPreDiscovery;
    values[IBCS_RESULT_S08_SUM_PRE_RECOVERY_ACCEPTED] =
        rx.acceptedPostDiscovery;
    values[IBCS_RESULT_S08_SUM_POST_RECOVERY_ACCEPTED] =
        rx.acceptedPostRecovery;
    values[IBCS_RESULT_S08_SUM_REJECTED_TOTAL] = rx.rejectedTotal;
    values[IBCS_RESULT_S08_SUM_REJECTED_OLD_INSTANCE] = rx.rejectedOldInstance;
    values[IBCS_RESULT_S08_SUM_REJECTED_PRE_RECOVERY] = rx.rejectedPreRecovery;
    values[IBCS_RESULT_S08_SUM_QUERY_ATTEMPTS] = rx.queryAttempts;
    values[IBCS_RESULT_S08_SUM_QUERY_TIMEOUTS] = host.queryTimeoutCount;
    values[IBCS_RESULT_S08_SUM_REPLAY_COUNT] = host.replayCount;
    values[IBCS_RESULT_S08_SUM_AUTO_START_COUNT] = host.autoStartCount;
    values[IBCS_RESULT_S08_SUM_CONFLICT_ATTEMPTS] =
        host.conflictingStartAttempts;
    values[IBCS_RESULT_S08_SUM_OLD_UNKNOWN] = host.resultUnknown ? 1U : 0U;
    values[IBCS_RESULT_S08_SUM_RECOVERED] = host.recovered ? 1U : 0U;
    values[IBCS_RESULT_S08_SUM_DISCOVERY_COUNT] = rx.discoveryCount;
    values[IBCS_RESULT_S08_SUM_RECOVERED_INSTANCE] =
        host.recovered ? host.serviceInstance : 0U;
    values[IBCS_RESULT_S08_SUM_RECOVERED_RUN] =
        host.recovered ? host.serviceRun : 0U;
    values[IBCS_RESULT_S08_SUM_RECOVERED_OWNER] =
        host.recovered ? host.serviceOwner : 0U;
    values[IBCS_RESULT_S08_SUM_REJECTED_POST_RECOVERY] =
        rx.rejectedPostRecovery;
    const Bytes payload = encodeS08Summary(values);
    const Event event =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, host.serviceInstance,
                        0U, profile.source, 0U, payload);
    log.write("done", 0U, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    recordS08StartTimeout
 * Input:            log - event recorder; profile - shared profile;
 *                   host - host control state updated in place;
 *                   rx - receive state updated in place.
 * Output:           host, rx and log updated.
 * Returns:          none
 * Description:      Treat a START timeout as discovery, revoke old batch
 *                   eligibility and keep the old operation outcome unknown.
 */
void recordS08StartTimeout(IBCS_RESULT_LOG_T &log,
                           const IBCS_SCENARIO_PROFILE_T &profile,
                           IBCS_CONTROL_S08_HOST_T &host,
                           IBCS_RESULT_S08_RX_T &rx)
{
    const std::uint64_t oldInstance = rx.activeInstance;
    const std::uint64_t oldRun = rx.activeRun;
    s08ApplyStartTimeout(host);
    rx.discovered = true;
    rx.recovered = false;
    rx.activeValid = false;
    rx.discoveryCount += 1U;
    IBCS_RESULT_S08_RECORD_T discover = {};
    discover.outcome = IBCS_CONTROL_S08_DISCOVER_START_TIMEOUT;
    discover.window = IBCS_RESULT_S08_WINDOW_NONE;
    discover.state = host.serviceState;
    discover.ready = host.ready;
    discover.flags = s08RecordFlags(false, host.resultUnknown, false, false);
    discover.source = profile.source;
    logS08Record(log, "discover", IBCS_RESULT_KIND_DECISION, 0U, 0U, 0U, 0U,
                 profile.source, 0U, discover);
    IBCS_RESULT_S08_RECORD_T revoke = {};
    revoke.window = IBCS_RESULT_S08_WINDOW_NONE;
    revoke.state = host.serviceState;
    revoke.ready = host.ready;
    revoke.flags = s08RecordFlags(false, host.resultUnknown, false, false);
    revoke.instance = oldInstance;
    revoke.run = oldRun;
    revoke.source = profile.source;
    logS08Record(log, "revoke", IBCS_RESULT_KIND_DECISION, 0U, 0U, oldInstance,
                 oldRun, profile.source, 0U, revoke);
}

/*
 * Function Name:    receiveS08ObservationDecision
 * Input:            channel - host RESULT receive channel;
 *                   log - event recorder; profile - shared profile;
 *                   host - host control state updated on discovery;
 *                   rx - receive eligibility updated in place;
 *                   timeoutMs - receive budget in milliseconds.
 * Output:           rx, host and log updated;
 *                   eventOut - handling outcome.
 * Returns:          True when one frame was received and handled.
 * Description:      Receive one frame with finite budget and dispatch it
 *                   through S08 observation qualification.
 */
bool receiveS08ObservationDecision(IBCS_CHANNEL_T *channel,
                                   IBCS_RESULT_LOG_T &log,
                                   const IBCS_SCENARIO_PROFILE_T &profile,
                                   IBCS_CONTROL_S08_HOST_T &host,
                                   IBCS_RESULT_S08_RX_T &rx,
                                   std::uint32_t timeoutMs,
                                   IBCS_RESULT_S08_RX_EVENT_E &eventOut)
{
    IBCS_RESULT_S08_RECV_T received;
    receiveS08Frame(channel, log, timeoutMs, received);
    if (IBCS_OK != received.status)
    {
        eventOut = IBCS_RESULT_S08_RX_NONE;
        return false;
    }
    const bool decoded = received.eventDecoded && received.payloadDecoded;
    eventOut = handleS08Observation(log, profile, host, rx, received.event,
                                    received.targets, decoded);
    return true;
}

/*
 * Function Name:    runS08HostQuery
 * Input:            ctrl - host CTRL client channel;
 *                   log - event recorder; profile - shared profile;
 *                   host - host control state updated from replies;
 *                   rx - receive state updated on recovery;
 *                   queryIndex - one-based query script index;
 *                   outcomeOut - verified query outcome.
 * Output:           host, rx and log updated.
 * Returns:          True when one query reply was processed.
 * Description:      Issue a bounded-retry QUERY, verify association and
 *                   classify readiness, instance, batch and ownership while
 *                   retaining old operation unknown state.
 */
bool runS08HostQuery(IBCS_CHANNEL_T *ctrl, IBCS_RESULT_LOG_T &log,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     IBCS_CONTROL_S08_HOST_T &host, IBCS_RESULT_S08_RX_T &rx,
                     std::uint64_t queryIndex,
                     IBCS_CONTROL_S08_QUERY_OUTCOME_E &outcomeOut)
{
    const std::uint64_t commandId =
        IBCS_CONTROL_S08_FIRST_QUERY_ID + (queryIndex - 1U);
    for (std::uint32_t attempt = 0U; attempt < IBCS_CONTROL_S08_QUERY_ATTEMPTS;
         ++attempt)
    {
        IBCS_RESULT_S08_CALL_T call;
        rx.queryAttempts += 1U;
        callS08Control(ctrl, log, profile, s08RequestInstance(host),
                       IBCS_CONTROL_ACTION_QUERY, 0U, commandId,
                       IBCS_CONTROL_S08_QUERY_TIMEOUT_MS, call);
        if (IBCS_TIMEOUT == call.status)
        {
            host.queryTimeoutCount += 1U;
            IBCS_RESULT_S08_RECORD_T record = {};
            record.outcome = IBCS_CONTROL_S08_QUERY_TIMEOUT;
            record.window = IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
            record.flags = s08RecordFlags(false, host.resultUnknown,
                                          host.newInstance != 0U, false);
            record.commandId = commandId;
            record.instance = (host.newInstance != 0U) ? host.newInstance
                                                       : host.serviceInstance;
            record.source = profile.source;
            record.seq = commandId;
            record.extra = queryIndex;
            logS08FrameRecord(log, "decision", profile, record.instance, 0U,
                              commandId, opForAction(IBCS_CONTROL_ACTION_QUERY),
                              record);
            continue;
        }
        if (IBCS_OK != call.status)
        {
            return false;
        }
        const bool associated =
            call.replyDecoded && call.payloadDecoded &&
            (call.replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
            (call.replyEvent.op == opForAction(IBCS_CONTROL_ACTION_QUERY)) &&
            (call.replyEvent.seq == commandId) &&
            (call.replyEvent.source == profile.source) &&
            (call.replyEvent.instance == call.reply.instance) &&
            (call.replyEvent.run == call.reply.run) &&
            (call.replyEvent.status == call.reply.result);
        if (!associated)
        {
            IBCS_RESULT_S08_RECORD_T record = {};
            record.outcome = IBCS_CONTROL_S08_QUERY_REPLY_MISMATCH;
            record.window = IBCS_RESULT_S08_WINDOW_POST_DISCOVERY;
            record.flags =
                s08RecordFlags(false, host.resultUnknown, false, false);
            record.commandId = commandId;
            record.source = profile.source;
            record.seq = commandId;
            record.extra = queryIndex;
            logS08FrameRecord(log, "decision", profile, 0U, 0U, commandId,
                              opForAction(IBCS_CONTROL_ACTION_QUERY), record);
            return false;
        }
        host.queryCount += 1U;
        const IBCS_CONTROL_S08_QUERY_OUTCOME_E outcome =
            s08ApplyQueryReply(host, call.reply);
        logS08QueryDecision(log, profile, host, commandId,
                            static_cast<std::uint8_t>(outcome), call.reply,
                            queryIndex);
        if (IBCS_CONTROL_S08_QUERY_VERIFIED == outcome)
        {
            rx.recovered = true;
            rx.recoveredInstance = host.serviceInstance;
            rx.recoveredRun = host.serviceRun;
            rx.hasAcceptedSeq = false;
            rx.lastAcceptedSeq = 0U;
            logS08Recover(log, profile, host, commandId);
        }
        else if ((IBCS_CONTROL_S08_QUERY_NOT_READY == outcome) ||
                 (IBCS_CONTROL_S08_QUERY_IDLE_UNKNOWN == outcome))
        {
            logS08Guard(log, profile, host, commandId, call.reply.state,
                        call.reply.ready, queryIndex);
        }
        outcomeOut = outcome;
        return true;
    }
    return false;
}

/*
 * Function Name:    runS08HostExecute
 * Input:            resultChannel - host RESULT receive channel;
 *                   ctrlChannel - host CTRL client channel;
 *                   log - event recorder; profile - shared profile;
 *                   host - host control state; rx - receive state.
 * Output:           host, rx and log updated.
 * Returns:          True when the execute-before-reply restart script ran.
 * Description:      Drive START timeout discovery, old batch rejection,
 *                   retry QUERY verification across not-ready, idle and
 *                   mismatch branches, recovery and post-recovery samples.
 */
bool runS08HostExecute(IBCS_CHANNEL_T *resultChannel,
                       IBCS_CHANNEL_T *ctrlChannel, IBCS_RESULT_LOG_T &log,
                       const IBCS_SCENARIO_PROFILE_T &profile,
                       IBCS_CONTROL_S08_HOST_T &host, IBCS_RESULT_S08_RX_T &rx)
{
    IBCS_RESULT_S08_CALL_T startCall;
    callS08Control(ctrlChannel, log, profile, profile.instance,
                   IBCS_CONTROL_ACTION_START, IBCS_CONTROL_S08_MODE_EXEC_EXIT,
                   IBCS_CONTROL_S08_COMMAND_ID,
                   IBCS_CONTROL_S08_START_TIMEOUT_MS, startCall);
    if (IBCS_TIMEOUT != startCall.status)
    {
        return false;
    }
    recordS08StartTimeout(log, profile, host, rx);
    bool ok = true;
    IBCS_RESULT_S08_RX_EVENT_E eventOut = IBCS_RESULT_S08_RX_NONE;
    if (!receiveS08ObservationDecision(resultChannel, log, profile, host, rx,
                                       IBCS_CONTROL_S08_RECV_TIMEOUT_MS,
                                       eventOut))
    {
        ok = false;
    }
    for (std::uint32_t query = 1U;
         ok && (query <= IBCS_CONTROL_S08_EXEC_QUERIES); ++query)
    {
        IBCS_CONTROL_S08_QUERY_OUTCOME_E outcome =
            IBCS_CONTROL_S08_QUERY_RESULT_ERROR;
        if (!runS08HostQuery(ctrlChannel, log, profile, host, rx, query,
                             outcome))
        {
            ok = false;
            break;
        }
        std::uint32_t observations = 0U;
        if ((1U == query) || (2U == query))
        {
            observations = 1U;
        }
        else if (5U == query)
        {
            observations = 4U;
        }
        for (std::uint32_t i = 0U; ok && (i < observations); ++i)
        {
            if (!receiveS08ObservationDecision(
                    resultChannel, log, profile, host, rx,
                    IBCS_CONTROL_S08_RECV_TIMEOUT_MS, eventOut))
            {
                ok = false;
            }
        }
    }
    return ok;
}

/*
 * Function Name:    runS08HostSilent
 * Input:            profilePath - shared profile path for markers;
 *                   resultChannel - host RESULT receive channel;
 *                   ctrlChannel - host CTRL client channel;
 *                   log - event recorder; profile - shared profile;
 *                   host - host control state; rx - receive state.
 * Output:           host, rx and log updated.
 * Returns:          True when the silent restart script ran.
 * Description:      Confirm old batch, accept pre-discovery window
 *                   separately, detect new instance from observation,
 *                   verify Y by QUERY and accept only verified Y samples.
 */
bool runS08HostSilent(const std::string &profilePath,
                      IBCS_CHANNEL_T *resultChannel,
                      IBCS_CHANNEL_T *ctrlChannel, IBCS_RESULT_LOG_T &log,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      IBCS_CONTROL_S08_HOST_T &host, IBCS_RESULT_S08_RX_T &rx)
{
    IBCS_RESULT_S08_CALL_T startCall;
    callS08Control(ctrlChannel, log, profile, profile.instance,
                   IBCS_CONTROL_ACTION_START, IBCS_CONTROL_S08_MODE_SILENT,
                   IBCS_CONTROL_S08_COMMAND_ID,
                   IBCS_CONTROL_S08_START_TIMEOUT_MS, startCall);
    const bool startAssociated =
        (IBCS_OK == startCall.status) && startCall.replyDecoded &&
        startCall.payloadDecoded &&
        (startCall.replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
        (startCall.replyEvent.op == opForAction(IBCS_CONTROL_ACTION_START)) &&
        (startCall.replyEvent.seq == IBCS_CONTROL_S08_COMMAND_ID) &&
        (startCall.replyEvent.source == profile.source) &&
        (startCall.replyEvent.instance == startCall.reply.instance) &&
        (startCall.replyEvent.run == startCall.reply.run) &&
        (startCall.replyEvent.status == startCall.reply.result) &&
        s08ApplyStartReply(host, startCall.reply);
    if (!startAssociated)
    {
        return false;
    }
    rx.activeValid = true;
    rx.activeInstance = startCall.reply.instance;
    rx.activeRun = startCall.reply.run;
    rx.hasAcceptedSeq = false;
    rx.lastAcceptedSeq = 0U;
    IBCS_RESULT_S08_RECORD_T activate = {};
    activate.outcome = 0U;
    activate.window = IBCS_RESULT_S08_WINDOW_NONE;
    activate.state = host.serviceState;
    activate.ready = host.ready;
    activate.flags = 0U;
    activate.commandId = IBCS_CONTROL_S08_COMMAND_ID;
    activate.instance = host.serviceInstance;
    activate.run = host.serviceRun;
    activate.owner = host.serviceOwner;
    activate.source = profile.source;
    activate.seq = IBCS_CONTROL_S08_COMMAND_ID;
    logS08FrameRecord(log, "activate", profile, host.serviceInstance,
                      host.serviceRun, IBCS_CONTROL_S08_COMMAND_ID,
                      opForAction(IBCS_CONTROL_ACTION_START), activate);
    bool ok = true;
    IBCS_RESULT_S08_RX_EVENT_E eventOut = IBCS_RESULT_S08_RX_NONE;
    for (std::uint32_t i = 0U; ok && (i < 2U); ++i)
    {
        if (!receiveS08ObservationDecision(resultChannel, log, profile, host,
                                           rx, IBCS_CONTROL_S08_RECV_TIMEOUT_MS,
                                           eventOut))
        {
            ok = false;
        }
    }
    if (ok && !writeMarkerFile(profilePath + ".s08.x.exit_ok"))
    {
        ok = false;
    }
    bool discovered = false;
    if (ok)
    {
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_CONTROL_S08_MARKER_WAIT_MS);
        while (std::chrono::steady_clock::now() < deadline)
        {
            IBCS_RESULT_S08_RECV_T received;
            receiveS08Frame(resultChannel, log,
                            IBCS_CONTROL_S08_POLL_TIMEOUT_MS, received);
            if (IBCS_TIMEOUT == received.status)
            {
                continue;
            }
            if (IBCS_OK != received.status)
            {
                ok = false;
                break;
            }
            const bool decoded =
                received.eventDecoded && received.payloadDecoded;
            eventOut =
                handleS08Observation(log, profile, host, rx, received.event,
                                     received.targets, decoded);
            if (IBCS_RESULT_S08_RX_DISCOVERY == eventOut)
            {
                discovered = true;
                break;
            }
        }
        if (!discovered)
        {
            ok = false;
        }
    }
    for (std::uint32_t query = 1U;
         ok && (query <= IBCS_CONTROL_S08_SILENT_QUERIES); ++query)
    {
        IBCS_CONTROL_S08_QUERY_OUTCOME_E outcome =
            IBCS_CONTROL_S08_QUERY_RESULT_ERROR;
        if (!runS08HostQuery(ctrlChannel, log, profile, host, rx, query,
                             outcome))
        {
            ok = false;
            break;
        }
        const std::uint32_t observations = (1U == query) ? 1U : 3U;
        for (std::uint32_t i = 0U; ok && (i < observations); ++i)
        {
            if (!receiveS08ObservationDecision(
                    resultChannel, log, profile, host, rx,
                    IBCS_CONTROL_S08_RECV_TIMEOUT_MS, eventOut))
            {
                ok = false;
            }
        }
    }
    return ok;
}

/*
 * Function Name:    s08CardQueryReply
 * Input:            mode - EXEC_EXIT or SILENT card script mode;
 *                   queryIndex - one-based query script index;
 *                   commandId - received query command identifier.
 * Output:           none
 * Returns:          Scripted S08 control reply fields for new instance Y.
 * Description:      Produce not-ready, idle, batch mismatch, ownership
 *                   mismatch or verified running Y replies by script index.
 */
IBCS_CONTROL_S08_REPLY_T s08CardQueryReply(std::uint8_t mode,
                                           std::uint32_t queryIndex,
                                           std::uint64_t commandId)
{
    IBCS_CONTROL_S08_REPLY_T reply{};
    reply.result = IBCS_CONTROL_RESULT_OK;
    reply.action = IBCS_CONTROL_ACTION_QUERY;
    reply.state = IBCS_CONTROL_S08_STATE_NOT_READY;
    reply.ready = 0U;
    reply.commandId = commandId;
    reply.instance = IBCS_CONTROL_S08_INSTANCE_Y;
    reply.run = 0U;
    reply.owner = 0U;
    if (1U == queryIndex)
    {
        return reply;
    }
    if ((IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode) && (2U == queryIndex))
    {
        reply.state = IBCS_CONTROL_STATE_IDLE;
        reply.ready = 1U;
        return reply;
    }
    if ((IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode) && (3U == queryIndex))
    {
        reply.state = IBCS_CONTROL_STATE_RUNNING;
        reply.ready = 1U;
        reply.run = 8U;
        reply.owner = IBCS_CONTROL_S08_OWNER;
        return reply;
    }
    if ((IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode) && (4U == queryIndex))
    {
        reply.state = IBCS_CONTROL_STATE_RUNNING;
        reply.ready = 1U;
        reply.run = IBCS_CONTROL_S08_RUN;
        reply.owner = 99U;
        return reply;
    }
    reply.state = IBCS_CONTROL_STATE_RUNNING;
    reply.ready = 1U;
    reply.run = IBCS_CONTROL_S08_RUN;
    reply.owner = IBCS_CONTROL_S08_OWNER;
    return reply;
}

/*
 * Function Name:    sendS08CardYBatch
 * Input:            mode - EXEC_EXIT or SILENT card script mode;
 *                   queryIndex - one-based query script index;
 *                   resultChannel - card RESULT stream channel;
 *                   log - event recorder; profile - shared profile.
 * Output:           log - send and inject records appended.
 * Returns:          True when every scripted observation was sent.
 * Description:      Send new Y samples and injected old X/7 samples after
 *                   each scripted query and around silent discovery.
 */
bool sendS08CardYBatch(std::uint8_t mode, std::uint32_t queryIndex,
                       IBCS_CHANNEL_T *resultChannel, IBCS_RESULT_LOG_T &log,
                       const IBCS_SCENARIO_PROFILE_T &profile)
{
    bool ok = true;
    const std::uint64_t y = IBCS_CONTROL_S08_INSTANCE_Y;
    const std::uint64_t x = IBCS_CONTROL_S08_INSTANCE_X;
    const std::uint64_t run = IBCS_CONTROL_S08_RUN;
    const std::uint32_t timeout = IBCS_RESULT_IO_TIMEOUT_MS;
    if (IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode)
    {
        if (1U == queryIndex)
        {
            ok =
                (IBCS_OK == sendS08Observation(resultChannel, log, profile, y,
                                               run, IBCS_CONTROL_S08_REUSED_SEQ,
                                               8007U, false, timeout));
        }
        else if (2U == queryIndex)
        {
            ok =
                (IBCS_OK == sendS08Observation(resultChannel, log, profile, x,
                                               run, IBCS_CONTROL_S08_REUSED_SEQ,
                                               7007U, true, timeout));
        }
        else if (5U == queryIndex)
        {
            ok =
                (IBCS_OK == sendS08Observation(resultChannel, log, profile, y,
                                               run, IBCS_CONTROL_S08_REUSED_SEQ,
                                               8007U, false, timeout));
            if (ok)
            {
                ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile,
                                                    x, run,
                                                    IBCS_CONTROL_S08_REUSED_SEQ,
                                                    7007U, true, timeout));
            }
            if (ok)
            {
                ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile,
                                                    y, run,
                                                    IBCS_RESULT_S08_NEXT_SEQ,
                                                    8008U, false, timeout));
            }
            if (ok)
            {
                ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile,
                                                    x, run,
                                                    IBCS_CONTROL_S08_REUSED_SEQ,
                                                    7007U, true, timeout));
            }
        }
        else
        {
            /* Queries three and four send no observations. */
        }
    }
    else if (1U == queryIndex)
    {
        ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile, y, run,
                                            IBCS_CONTROL_S08_REUSED_SEQ, 8007U,
                                            false, timeout));
    }
    else if (2U == queryIndex)
    {
        ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile, y, run,
                                            IBCS_CONTROL_S08_REUSED_SEQ, 8007U,
                                            false, timeout));
        if (ok)
        {
            ok =
                (IBCS_OK == sendS08Observation(resultChannel, log, profile, x,
                                               run, IBCS_CONTROL_S08_REUSED_SEQ,
                                               7007U, true, timeout));
        }
        if (ok)
        {
            ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile, y,
                                                run, IBCS_RESULT_S08_NEXT_SEQ,
                                                8008U, false, timeout));
        }
    }
    else
    {
        /* Silent queries beyond the script send no observations. */
    }
    return ok;
}

/*
 * Function Name:    logS08CardState
 * Input:            log - event recorder; profile - shared profile;
 *                   instance - card instance code; commandId - request id;
 *                   reply - scripted reply providing state and ownership;
 *                   queryIndex - script index.
 * Output:           log - state record appended.
 * Returns:          none
 * Description:      Append one card true service state snapshot record.
 */
void logS08CardState(IBCS_RESULT_LOG_T &log,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     std::uint64_t instance, std::uint64_t commandId,
                     const IBCS_CONTROL_S08_REPLY_T &reply,
                     std::uint64_t queryIndex)
{
    IBCS_RESULT_S08_RECORD_T record = {};
    record.outcome = 0U;
    record.window = IBCS_RESULT_S08_WINDOW_NONE;
    record.state = reply.state;
    record.ready = reply.ready;
    record.commandId = commandId;
    record.instance = instance;
    record.run = reply.run;
    record.owner = reply.owner;
    record.source = profile.source;
    record.seq = commandId;
    record.extra = queryIndex;
    logS08FrameRecord(log, "state", profile, instance, reply.run, commandId,
                      opForAction(IBCS_CONTROL_ACTION_QUERY), record);
}

/*
 * Function Name:    logS08CardUnexpected
 * Input:            log - event recorder; profile - shared profile;
 *                   request - received control request fields;
 *                   queryIndex - current script index.
 * Output:           log - unexpected record appended.
 * Returns:          none
 * Description:      Record an unexpected control command such as an
 *                   automatic START replay after restart.
 */
void logS08CardUnexpected(IBCS_RESULT_LOG_T &log,
                          const IBCS_SCENARIO_PROFILE_T &profile,
                          const IBCS_RESULT_S08_REQUEST_T &request,
                          std::uint64_t queryIndex)
{
    IBCS_RESULT_S08_RECORD_T record = {};
    record.window = IBCS_RESULT_S08_WINDOW_NONE;
    record.commandId = request.commandId;
    record.instance = profile.instance;
    record.source = profile.source;
    record.seq = request.commandId;
    record.extra = queryIndex;
    logS08FrameRecord(log, "unexpected", profile, profile.instance, 0U,
                      request.commandId, request.event.op, record);
}

/*
 * Function Name:    runS08CardX
 * Input:            profilePath - shared profile path for markers;
 *                   profile - validated S08 profile;
 *                   mode - decoded S08 script mode;
 *                   resultChannel - card RESULT stream channel;
 *                   ctrlChannel - card CTRL server channel;
 *                   log - event recorder.
 * Output:           log - state, send, wait and exit records appended.
 * Returns:          True when the old instance behavior completed.
 * Description:      Execute the old instance X behavior: execute START
 *                   then exit before reply, or silent exit after two
 *                   observations without control requests.
 */
bool runS08CardX(const std::string &profilePath,
                 const IBCS_SCENARIO_PROFILE_T &profile, std::uint8_t mode,
                 IBCS_CHANNEL_T *resultChannel, IBCS_CHANNEL_T *ctrlChannel,
                 IBCS_RESULT_LOG_T &log)
{
    IBCS_RESULT_S08_REQUEST_T request;
    if (!receiveS08ControlRequest(ctrlChannel, log, profile,
                                  IBCS_CONTROL_S08_MARKER_WAIT_MS, request) ||
        !request.decoded || (request.action != IBCS_CONTROL_ACTION_START) ||
        (request.mode != mode) ||
        (request.commandId != IBCS_CONTROL_S08_COMMAND_ID))
    {
        return false;
    }
    if (IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode)
    {
        IBCS_CONTROL_S08_REPLY_T state{};
        state.result = IBCS_CONTROL_RESULT_OK;
        state.action = IBCS_CONTROL_ACTION_START;
        state.state = IBCS_CONTROL_STATE_RUNNING;
        state.ready = 1U;
        state.commandId = request.commandId;
        state.instance = IBCS_CONTROL_S08_INSTANCE_X;
        state.run = IBCS_CONTROL_S08_RUN;
        state.owner = IBCS_CONTROL_S08_OWNER;
        logS08CardState(log, profile, IBCS_CONTROL_S08_INSTANCE_X,
                        request.commandId, state, 0U);
        IBCS_RESULT_S08_RECORD_T execute = {};
        execute.state = IBCS_CONTROL_STATE_RUNNING;
        execute.ready = 1U;
        execute.commandId = request.commandId;
        execute.instance = IBCS_CONTROL_S08_INSTANCE_X;
        execute.run = IBCS_CONTROL_S08_RUN;
        execute.owner = IBCS_CONTROL_S08_OWNER;
        execute.source = profile.source;
        execute.seq = request.commandId;
        logS08FrameRecord(log, "execute", profile, IBCS_CONTROL_S08_INSTANCE_X,
                          IBCS_CONTROL_S08_RUN, request.commandId,
                          request.event.op, execute);
        const IBCS_STATUS_E sendStatus = sendS08Observation(
            resultChannel, log, profile, IBCS_CONTROL_S08_INSTANCE_X,
            IBCS_CONTROL_S08_RUN, IBCS_CONTROL_S08_REUSED_SEQ, 7007U, false,
            IBCS_RESULT_IO_TIMEOUT_MS);
        return IBCS_OK == sendStatus;
    }
    IBCS_CONTROL_S08_REPLY_T reply{};
    reply.result = IBCS_CONTROL_RESULT_OK;
    reply.action = IBCS_CONTROL_ACTION_START;
    reply.state = IBCS_CONTROL_STATE_RUNNING;
    reply.ready = 1U;
    reply.commandId = request.commandId;
    reply.instance = IBCS_CONTROL_S08_INSTANCE_X;
    reply.run = IBCS_CONTROL_S08_RUN;
    reply.owner = IBCS_CONTROL_S08_OWNER;
    if (IBCS_OK !=
        sendS08CardReply(ctrlChannel, log, profile, request.event, reply))
    {
        return false;
    }
    logS08CardState(log, profile, IBCS_CONTROL_S08_INSTANCE_X,
                    request.commandId, reply, 0U);
    const IBCS_STATUS_E sendA = sendS08Observation(
        resultChannel, log, profile, IBCS_CONTROL_S08_INSTANCE_X,
        IBCS_CONTROL_S08_RUN, IBCS_RESULT_S08_PRIOR_SEQ_A, 7005U, false,
        IBCS_RESULT_IO_TIMEOUT_MS);
    const IBCS_STATUS_E sendB = sendS08Observation(
        resultChannel, log, profile, IBCS_CONTROL_S08_INSTANCE_X,
        IBCS_CONTROL_S08_RUN, IBCS_RESULT_S08_PRIOR_SEQ_B, 7006U, false,
        IBCS_RESULT_IO_TIMEOUT_MS);
    if ((IBCS_OK != sendA) || (IBCS_OK != sendB))
    {
        return false;
    }
    const bool exitOk = waitMarkerFile(profilePath + ".s08.x.exit_ok",
                                       IBCS_CONTROL_S08_MARKER_WAIT_MS);
    IBCS_RESULT_S08_RECORD_T waitRecord = {};
    waitRecord.outcome = exitOk ? 1U : 0U;
    waitRecord.instance = IBCS_CONTROL_S08_INSTANCE_X;
    waitRecord.run = IBCS_CONTROL_S08_RUN;
    waitRecord.seq = IBCS_RESULT_S08_PRIOR_SEQ_B;
    waitRecord.source = profile.source;
    logS08FrameRecord(log, "wait", profile, IBCS_CONTROL_S08_INSTANCE_X,
                      IBCS_CONTROL_S08_RUN, IBCS_RESULT_S08_PRIOR_SEQ_B, 0U,
                      waitRecord);
    if (!exitOk)
    {
        return false;
    }
    IBCS_RESULT_S08_RECORD_T silentExit = {};
    silentExit.instance = IBCS_CONTROL_S08_INSTANCE_X;
    silentExit.run = IBCS_CONTROL_S08_RUN;
    silentExit.commandId = request.commandId;
    silentExit.source = profile.source;
    silentExit.seq = IBCS_RESULT_S08_PRIOR_SEQ_B;
    logS08FrameRecord(log, "silent_exit", profile, IBCS_CONTROL_S08_INSTANCE_X,
                      IBCS_CONTROL_S08_RUN, IBCS_RESULT_S08_PRIOR_SEQ_B, 0U,
                      silentExit);
    return true;
}

/*
 * Function Name:    runS08CardY
 * Input:            profilePath - shared profile path for markers;
 *                   profile - validated S08 profile;
 *                   mode - decoded S08 script mode;
 *                   resultChannel - card RESULT stream channel;
 *                   ctrlChannel - card CTRL server channel;
 *                   log - event recorder.
 * Output:           log - state, reply, send, inject and wait records.
 * Returns:          True when the new instance script completed.
 * Description:      Run new instance Y query service script with reuse of
 *                   run 7 and seq 7, injected old X/7 frames and explicit
 *                   rejection of unexpected automatic START commands.
 */
bool runS08CardY(const std::string &profilePath,
                 const IBCS_SCENARIO_PROFILE_T &profile, std::uint8_t mode,
                 IBCS_CHANNEL_T *resultChannel, IBCS_CHANNEL_T *ctrlChannel,
                 IBCS_RESULT_LOG_T &log)
{
    bool ok = true;
    const std::uint32_t expectedQueries =
        (IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode)
            ? IBCS_CONTROL_S08_EXEC_QUERIES
            : IBCS_CONTROL_S08_SILENT_QUERIES;
    if (IBCS_CONTROL_S08_MODE_SILENT == mode)
    {
        ok = (IBCS_OK == sendS08Observation(resultChannel, log, profile,
                                            IBCS_CONTROL_S08_INSTANCE_X,
                                            IBCS_CONTROL_S08_RUN,
                                            IBCS_CONTROL_S08_REUSED_SEQ, 7007U,
                                            true, IBCS_RESULT_IO_TIMEOUT_MS));
        if (ok)
        {
            ok = (IBCS_OK ==
                  sendS08Observation(
                      resultChannel, log, profile, IBCS_CONTROL_S08_INSTANCE_Y,
                      IBCS_CONTROL_S08_RUN, IBCS_CONTROL_S08_REUSED_SEQ, 8007U,
                      false, IBCS_RESULT_IO_TIMEOUT_MS));
        }
    }
    std::uint32_t queryIndex = 0U;
    while (ok && (queryIndex < expectedQueries))
    {
        IBCS_RESULT_S08_REQUEST_T request;
        if (!receiveS08ControlRequest(ctrlChannel, log, profile,
                                      IBCS_CONTROL_S08_MARKER_WAIT_MS,
                                      request) ||
            !request.decoded)
        {
            ok = false;
            break;
        }
        const std::uint64_t expectedCommand =
            IBCS_CONTROL_S08_FIRST_QUERY_ID + queryIndex;
        if ((IBCS_CONTROL_ACTION_QUERY == request.action) &&
            (0U == request.mode) && (request.commandId == expectedCommand))
        {
            queryIndex += 1U;
            const IBCS_CONTROL_S08_REPLY_T reply =
                s08CardQueryReply(mode, queryIndex, request.commandId);
            logS08CardState(log, profile, IBCS_CONTROL_S08_INSTANCE_Y,
                            request.commandId, reply, queryIndex);
            if (IBCS_OK != sendS08CardReply(ctrlChannel, log, profile,
                                            request.event, reply))
            {
                ok = false;
                break;
            }
            if (!sendS08CardYBatch(mode, queryIndex, resultChannel, log,
                                   profile))
            {
                ok = false;
                break;
            }
        }
        else
        {
            logS08CardUnexpected(log, profile, request, queryIndex);
            IBCS_CONTROL_S08_REPLY_T rejected{};
            rejected.result = IBCS_CONTROL_RESULT_REJECTED;
            rejected.action = request.action;
            rejected.state = IBCS_CONTROL_STATE_IDLE;
            rejected.ready = 1U;
            rejected.commandId = request.commandId;
            rejected.instance = IBCS_CONTROL_S08_INSTANCE_Y;
            rejected.run = 0U;
            rejected.owner = 0U;
            if (IBCS_OK != sendS08CardReply(ctrlChannel, log, profile,
                                            request.event, rejected))
            {
                ok = false;
                break;
            }
        }
    }
    if (ok)
    {
        const bool done = waitMarkerFile(profilePath + ".s08.host.done",
                                         IBCS_CONTROL_S08_MARKER_WAIT_MS);
        IBCS_RESULT_S08_RECORD_T waitRecord = {};
        waitRecord.instance = IBCS_CONTROL_S08_INSTANCE_Y;
        waitRecord.run = IBCS_CONTROL_S08_RUN;
        waitRecord.source = profile.source;
        waitRecord.seq = queryIndex;
        logS08FrameRecord(log, "wait", profile, IBCS_CONTROL_S08_INSTANCE_Y,
                          IBCS_CONTROL_S08_RUN, queryIndex, 0U, waitRecord);
        if (!done)
        {
            ok = false;
        }
    }
    return ok;
}

/*
 * Function Name:    runResultS08Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S08 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           host event file, marker and diagnostics.
 * Returns:          Zero when the S08 host script completed cleanly.
 * Description:      Run the S08 host restart isolation state machine over
 *                   public IBCS channels and record discovery, recovery,
 *                   accepted windows and replay counters.
 */
int runResultS08Host(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    std::uint8_t action = 0U;
    std::uint8_t mode = 0U;
    std::uint64_t commandId = 0U;
    if (!decodeS08Request(profile.payload, action, mode, commandId) ||
        (action != IBCS_CONTROL_ACTION_START) ||
        (commandId != IBCS_CONTROL_S08_COMMAND_ID) ||
        ((mode != IBCS_CONTROL_S08_MODE_EXEC_EXIT) &&
         (mode != IBCS_CONTROL_S08_MODE_SILENT)))
    {
        std::cerr << "[scenario_host] S08 profile template invalid\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    IBCS_RESULT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, profile.instance, 0U,
                        profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *resultChannel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E openStatus = ibcsOpen(&resultChannel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    bool ok = (IBCS_OK == openStatus) && (nullptr != resultChannel);
    IBCS_CHANNEL_T *ctrlChannel = nullptr;
    if (ok)
    {
        const IBCS_CONFIG_T options2 = {IBCS_RPC_CLIENT, ctrlEndpoint.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        openStatus = ibcsOpen(&ctrlChannel, &options2);
        log.write("open_ctrl", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
        ok = (IBCS_OK == openStatus) && (nullptr != ctrlChannel);
    }
    if (!ok)
    {
        std::cerr << "[scenario_host] S08 open failed status=" << openStatus
                  << "\n";
        if (nullptr != ctrlChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&ctrlChannel);
            log.write("close_ctrl", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        if (nullptr != resultChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&resultChannel);
            log.write("close_result", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    IBCS_CONTROL_S08_HOST_T host{};
    s08InitHost(host, profile.instance, IBCS_CONTROL_S08_RUN,
                IBCS_CONTROL_S08_OWNER);
    IBCS_RESULT_S08_RX_T rx{};
    initS08Rx(rx, profile.instance, IBCS_CONTROL_S08_RUN, profile.source);
    bool scriptOk = false;
    if (IBCS_CONTROL_S08_MODE_EXEC_EXIT == mode)
    {
        scriptOk = runS08HostExecute(resultChannel, ctrlChannel, log, profile,
                                     host, rx);
    }
    else
    {
        scriptOk = runS08HostSilent(profilePath, resultChannel, ctrlChannel,
                                    log, profile, host, rx);
    }
    logS08Done(log, profile, host, rx);
    IBCS_STATUS_E closeStatus = ibcsClose(&ctrlChannel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    ok = scriptOk && (IBCS_OK == closeStatus);
    closeStatus = ibcsClose(&resultChannel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    const bool markerOk = writeMarkerFile(profilePath + ".s08.host.done");
    IBCS_RESULT_S08_RECORD_T markerRecord = {};
    markerRecord.flags =
        s08RecordFlags(false, host.resultUnknown, host.recovered, false);
    markerRecord.instance = host.serviceInstance;
    markerRecord.run = host.serviceRun;
    markerRecord.source = profile.source;
    logS08FrameRecord(log, "marker", profile, host.serviceInstance,
                      host.serviceRun, 0U, 0U, markerRecord);
    if (!markerOk)
    {
        ok = false;
        std::cerr << "[scenario_host] S08 marker write failed\n";
    }
    if (ok)
    {
        std::cout << "[scenario_host] S08 ok mode="
                  << static_cast<uint32_t>(mode)
                  << " recovered=" << (host.recovered ? 1 : 0)
                  << " accepted_post=" << rx.acceptedPostRecovery
                  << " replay=" << host.replayCount << "\n";
    }
    else
    {
        std::cerr << "[scenario_host] S08 failed mode="
                  << static_cast<uint32_t>(mode) << "\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

/*
 * Function Name:    runResultS08Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S08 profile;
 *                   ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when the selected S08 instance script completed.
 * Description:      Run old instance X or new instance Y S08 card behavior
 *                   and record every control, state, send and inject step.
 */
int runResultS08Card(const std::string &profilePath,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const std::string &ctrlEndpoint,
                     const std::string &resultEndpoint)
{
    std::uint8_t action = 0U;
    std::uint8_t mode = 0U;
    std::uint64_t commandId = 0U;
    if (!decodeS08Request(profile.payload, action, mode, commandId) ||
        (action != IBCS_CONTROL_ACTION_START) ||
        (commandId != IBCS_CONTROL_S08_COMMAND_ID) ||
        ((mode != IBCS_CONTROL_S08_MODE_EXEC_EXIT) &&
         (mode != IBCS_CONTROL_S08_MODE_SILENT)))
    {
        std::cerr << "[scenario_card] S08 profile template invalid\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    const bool isX = (profile.instance == IBCS_CONTROL_S08_INSTANCE_X);
    const bool isY = (profile.instance == IBCS_CONTROL_S08_INSTANCE_Y);
    if ((!isX && !isY))
    {
        std::cerr << "[scenario_card] S08 instance must be X or Y\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    IBCS_RESULT_LOG_T log;
    std::string error;
    const std::string suffix = isX ? ".card.x.events" : ".card.y.events";
    if (!log.open(profilePath + suffix, "card", profile.caseName, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_RESULT_EXIT_FAIL;
    }
    logDecodeVectors(log.log, profile);
    const std::uint64_t owner = threadId();
    const Bytes ownerBytes = ownerPayload(owner);
    const Event contextEvent =
        makeResultEvent(IBCS_RESULT_KIND_DECISION, 0U, 0U, profile.instance, 0U,
                        profile.source, 0U, ownerBytes);
    IBCS_CHANNEL_T *resultChannel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, resultEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E openStatus = ibcsOpen(&resultChannel, &options);
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    bool ok = (IBCS_OK == openStatus) && (nullptr != resultChannel);
    IBCS_CHANNEL_T *ctrlChannel = nullptr;
    if (ok)
    {
        const IBCS_CONFIG_T options2 = {IBCS_RPC_SERVER, ctrlEndpoint.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        openStatus = ibcsOpen(&ctrlChannel, &options2);
        log.write("open_ctrl", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
        ok = (IBCS_OK == openStatus) && (nullptr != ctrlChannel);
    }
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = ok && writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!ok || !readyWritten)
    {
        std::cerr << "[scenario_card] S08 open or ready failed\n";
        if (nullptr != ctrlChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&ctrlChannel);
            log.write("close_ctrl", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        if (nullptr != resultChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsClose(&resultChannel);
            log.write("close_result", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        log.close();
        return IBCS_RESULT_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " instance=" << profile.instance << " ctrl=" << ctrlEndpoint
              << " result=" << resultEndpoint << std::endl;
    bool scriptOk = false;
    if (isX)
    {
        scriptOk = runS08CardX(profilePath, profile, mode, resultChannel,
                               ctrlChannel, log);
    }
    else
    {
        scriptOk = runS08CardY(profilePath, profile, mode, resultChannel,
                               ctrlChannel, log);
    }
    IBCS_STATUS_E closeStatus = ibcsClose(&resultChannel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    bool closesOk = (IBCS_OK == closeStatus);
    closeStatus = ibcsClose(&ctrlChannel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), ownerBytes);
    if (IBCS_OK != closeStatus)
    {
        closesOk = false;
    }
    ok = scriptOk && closesOk;
    if (ok)
    {
        std::cout << "[scenario_card] S08 ok instance=" << profile.instance
                  << " mode=" << static_cast<uint32_t>(mode) << "\n";
    }
    else
    {
        std::cerr << "[scenario_card] S08 failed instance=" << profile.instance
                  << " mode=" << static_cast<uint32_t>(mode) << "\n";
    }
    log.close();
    return ok ? IBCS_RESULT_EXIT_OK : IBCS_RESULT_EXIT_FAIL;
}

}  // namespace

/*
 * Function Name:    validateResultProfile
 * Input:            profile - parsed result profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits S02 or S05 limits.
 * Description:      Confirm the result profile case, request count,
 *                   payload sizes, zero timing, template and vectors.
 */
bool validateResultProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error)
{
    std::uint64_t expectedCount = 0U;
    std::uint64_t expectedOutputBytes =
        static_cast<std::uint64_t>(IBCS_RESULT_CONTROL_REPLY_BYTES);
    if (profile.caseName == "S02")
    {
        expectedCount =
            static_cast<std::uint64_t>(IBCS_RESULT_S02_CONTROL_REQUESTS);
    }
    else if (profile.caseName == "S05")
    {
        expectedCount = 0U;
    }
    else if (profile.caseName == "S07")
    {
        expectedCount =
            static_cast<std::uint64_t>(IBCS_RESULT_S07_TOTAL_OBSERVATIONS);
    }
    else if (profile.caseName == "S08")
    {
        std::uint8_t s08Action = 0U;
        std::uint8_t s08Mode = 0U;
        std::uint64_t s08Command = 0U;
        if (!decodeS08Request(profile.payload, s08Action, s08Mode,
                              s08Command) ||
            (s08Action !=
             static_cast<std::uint8_t>(IBCS_CONTROL_ACTION_START)) ||
            (s08Command != IBCS_CONTROL_S08_COMMAND_ID))
        {
            error = "S08 profile payload must be the START template";
            return false;
        }
        if (s08Mode == IBCS_CONTROL_S08_MODE_EXEC_EXIT)
        {
            expectedCount =
                static_cast<std::uint64_t>(IBCS_CONTROL_S08_EXEC_COUNT);
        }
        else if (s08Mode == IBCS_CONTROL_S08_MODE_SILENT)
        {
            expectedCount =
                static_cast<std::uint64_t>(IBCS_CONTROL_S08_SILENT_COUNT);
        }
        else
        {
            error = "S08 profile mode is not a restart script";
            return false;
        }
        if ((profile.instance != IBCS_CONTROL_S08_INSTANCE_X) &&
            (profile.instance != IBCS_CONTROL_S08_INSTANCE_Y))
        {
            error = "S08 profile requires instance X or Y";
            return false;
        }
        expectedOutputBytes =
            static_cast<std::uint64_t>(IBCS_CONTROL_S08_REPLY_BYTES);
    }
    else
    {
        error = "result profile requires case=S02, S05, S07 or S08";
        return false;
    }
    if (profile.count != expectedCount)
    {
        error = "result profile count does not match fixture";
        return false;
    }
    if ((profile.inputBytes !=
         static_cast<std::uint64_t>(IBCS_RESULT_CONTROL_REQUEST_BYTES)) ||
        (profile.outputBytes != expectedOutputBytes))
    {
        error = "result profile byte counts do not match fixture";
        return false;
    }
    if ((profile.intervalMs != 0U) || (profile.processingMs != 0U) ||
        (profile.pauseAt != -1))
    {
        error = "result profile requires zero timing and no pause";
        return false;
    }
    if (profile.payload.size() !=
        static_cast<std::size_t>(IBCS_RESULT_CONTROL_REQUEST_BYTES))
    {
        error = "result profile payload must be twelve bytes";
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
 * Function Name:    runResultHost
 * Input:            caseName - scenario case label S02 or S05;
 *                   ctrlEndpoint - card-side CTRL endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated result profile.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when the selected host fixture completed.
 * Description:      Dispatch S02 or S05 host application fixture runs.
 */
int runResultHost(const std::string &caseName, const std::string &ctrlEndpoint,
                  const std::string &resultEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    if ((caseName == "S02") && (profile.caseName == "S02"))
    {
        return runResultS02Host(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S07") && (profile.caseName == "S07"))
    {
        return runResultS07Host(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S08") && (profile.caseName == "S08"))
    {
        return runResultS08Host(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S05") && (profile.caseName == "S05"))
    {
        return runResultS05Host(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    std::cerr << "[scenario_host] result case mismatch\n";
    return IBCS_RESULT_EXIT_FAIL;
}

/*
 * Function Name:    runResultCard
 * Input:            caseName - scenario case label S02 or S05;
 *                   ctrlEndpoint - card-side CTRL endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated result profile.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when the selected card fixture completed.
 * Description:      Dispatch S02 or S05 card application fixture runs.
 */
int runResultCard(const std::string &caseName, const std::string &ctrlEndpoint,
                  const std::string &resultEndpoint,
                  const std::string &profilePath,
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    if ((caseName == "S02") && (profile.caseName == "S02"))
    {
        return runResultS02Card(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S07") && (profile.caseName == "S07"))
    {
        return runResultS07Card(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S08") && (profile.caseName == "S08"))
    {
        return runResultS08Card(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    if ((caseName == "S05") && (profile.caseName == "S05"))
    {
        return runResultS05Card(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    std::cerr << "[scenario_card] result case mismatch\n";
    return IBCS_RESULT_EXIT_FAIL;
}

}  // namespace ibcstest
