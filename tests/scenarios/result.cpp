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
 * Description: Test-only S02/S05 result host and card fixtures.
 * History:     2026-12-23  T021  initial result fixture.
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
    const IBCS_STATUS_E sendStatus =
        ibcsSendMessage(channel, frame.data(),
                        static_cast<std::uint32_t>(frame.size()), timeoutMs);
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
    const IBCS_STATUS_E sendStatus = ibcsSendMessage(
        channel, frame.data(), static_cast<std::uint32_t>(frame.size()),
        IBCS_RESULT_IO_TIMEOUT_MS);
    log.write("reply", replyEvent.seq, replyEvent, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}

/*
 * Function Name:    receiveControlRequest
 * Input:            channel - card CTRL server channel;
 *                   log - event recorder.
 * Output:           requestEvent - decoded request event;
 *                   action - decoded action byte; commandId - command id.
 * Returns:          True when a valid control request was received.
 * Description:      Receive, decode, validate and record one control
 *                   request from the host fixture.
 */
bool receiveControlRequest(IBCS_CHANNEL_T *channel, IBCS_RESULT_LOG_T &log,
                           Event &requestEvent, std::uint8_t &action,
                           std::uint64_t &commandId)
{
    Bytes buffer(static_cast<std::size_t>(IBCS_RESULT_MAX_REQUEST_FRAME_BYTES),
                 0U);
    std::uint32_t actualLen = 0U;
    const IBCS_STATUS_E recvStatus = ibcsRecvMessage(
        channel, buffer.data(), IBCS_RESULT_MAX_REQUEST_FRAME_BYTES, &actualLen,
        IBCS_RESULT_IO_TIMEOUT_MS);
    Bytes frame;
    Event decoded{};
    bool eventDecoded = false;
    if ((IBCS_OK == recvStatus) &&
        (actualLen <= IBCS_RESULT_MAX_REQUEST_FRAME_BYTES))
    {
        frame.assign(buffer.begin(), buffer.begin() + actualLen);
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
    std::uint32_t replyLen = 0U;
    callStatus = ibcsCallChannel(
        channel, requestFrame.data(),
        static_cast<std::uint32_t>(requestFrame.size()), replyBuffer.data(),
        IBCS_RESULT_MAX_REPLY_FRAME_BYTES, &replyLen, timeoutMs);
    log.write("send", commandId, requestEvent, requestFrame.size(),
              static_cast<std::int64_t>(callStatus), requestFrame,
              requestPayload);
    Bytes replyFrame;
    Event replyEvent{};
    bool replyDecoded = false;
    if ((IBCS_OK == callStatus) &&
        (replyLen <= IBCS_RESULT_MAX_REPLY_FRAME_BYTES))
    {
        replyFrame.assign(replyBuffer.begin(), replyBuffer.begin() + replyLen);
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
    IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&ctrlChannel, IBCS_RPC_SERVER, ctrlEndpoint.c_str());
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
    openStatus =
        ibcsOpenChannel(&resultChannel, IBCS_STREAM_TX, resultEndpoint.c_str());
    log.write("open_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), ownerBytes);
    if ((IBCS_OK != openStatus) || (nullptr == resultChannel))
    {
        std::cerr << "[scenario_card] open RESULT failed status=" << openStatus
                  << "\n";
        const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&ctrlChannel);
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
        const IBCS_STATUS_E closeResult = ibcsCloseChannel(&resultChannel);
        log.write("close_result", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeResult), Bytes(), ownerBytes);
        const IBCS_STATUS_E closeCtrl = ibcsCloseChannel(&ctrlChannel);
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
        if (!receiveControlRequest(ctrlChannel, log, requestEvent, action,
                                   commandId) ||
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
    const IBCS_STATUS_E closeResult = ibcsCloseChannel(&resultChannel);
    log.write("close_result", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeResult), Bytes(), ownerBytes);
    const IBCS_STATUS_E closeCtrl = ibcsCloseChannel(&ctrlChannel);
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
    std::uint32_t actualLen = 0U;
    const IBCS_STATUS_E recvStatus =
        ibcsRecvMessage(channel, buffer.data(), IBCS_RESULT_MAX_OBS_FRAME_BYTES,
                        &actualLen, budgetMs);
    recvStatusOut = recvStatus;
    Bytes frame;
    Event event{};
    bool eventDecoded = false;
    std::vector<std::uint64_t> targets;
    bool payloadDecoded = false;
    if ((IBCS_OK == recvStatus) &&
        (actualLen <= IBCS_RESULT_MAX_OBS_FRAME_BYTES))
    {
        frame.assign(buffer.begin(), buffer.begin() + actualLen);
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
    IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&resultChannel, IBCS_STREAM_RX, resultEndpoint.c_str());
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
        openStatus = ibcsOpenChannel(&ctrlChannel, IBCS_RPC_CLIENT,
                                     ctrlEndpoint.c_str());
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
            const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&resultChannel);
            log.write("close_result", 0U, contextEvent, 0U,
                      static_cast<std::int64_t>(closeStatus), Bytes(),
                      ownerBytes);
        }
        if (nullptr != ctrlChannel)
        {
            const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&ctrlChannel);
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
        std::uint32_t actualLen = 0U;
        const IBCS_STATUS_E timeoutStatus = ibcsRecvMessage(
            resultChannel, buffer.data(), IBCS_RESULT_MAX_OBS_FRAME_BYTES,
            &actualLen, IBCS_RESULT_SHORT_TIMEOUT_MS);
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
    const IBCS_STATUS_E closeCtrl = ibcsCloseChannel(&ctrlChannel);
    log.write("close_ctrl", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeCtrl), Bytes(), ownerBytes);
    const IBCS_STATUS_E closeResult = ibcsCloseChannel(&resultChannel);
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
    const IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&channel, IBCS_RPC_SERVER, ctrlEndpoint.c_str());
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
        if (!receiveControlRequest(channel, log, requestEvent, action,
                                   commandId))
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
    const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&channel);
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
    const IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&channel, IBCS_STREAM_TX, resultEndpoint.c_str());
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
    const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&channel);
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
    const IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&channel, IBCS_RPC_CLIENT, ctrlEndpoint.c_str());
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
    const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&channel);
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
    IBCS_STATUS_E openStatus =
        ibcsOpenChannel(&channel, IBCS_STREAM_RX, resultEndpoint.c_str());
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
        std::uint32_t actualLen = 0U;
        const IBCS_STATUS_E recvStatus = ibcsRecvMessage(
            channel, buffer.data(), IBCS_RESULT_MAX_OBS_FRAME_BYTES, &actualLen,
            IBCS_RESULT_S05_RECV_TIMEOUT_MS);
        Bytes frame;
        Event event{};
        bool eventDecoded = false;
        std::vector<std::uint64_t> targets;
        bool payloadDecoded = false;
        if ((IBCS_OK == recvStatus) &&
            (actualLen <= IBCS_RESULT_MAX_OBS_FRAME_BYTES))
        {
            frame.assign(buffer.begin(), buffer.begin() + actualLen);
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
                const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&channel);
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
                openStatus = ibcsOpenChannel(&channel, IBCS_STREAM_RX,
                                             resultEndpoint.c_str());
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
        const IBCS_STATUS_E closeStatus = ibcsCloseChannel(&channel);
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
    if (profile.caseName == "S02")
    {
        expectedCount =
            static_cast<std::uint64_t>(IBCS_RESULT_S02_CONTROL_REQUESTS);
    }
    else if (profile.caseName == "S05")
    {
        expectedCount = 0U;
    }
    else
    {
        error = "result profile requires case=S02 or case=S05";
        return false;
    }
    if (profile.count != expectedCount)
    {
        error = "result profile count does not match fixture";
        return false;
    }
    if ((profile.inputBytes !=
         static_cast<std::uint64_t>(IBCS_RESULT_CONTROL_REQUEST_BYTES)) ||
        (profile.outputBytes !=
         static_cast<std::uint64_t>(IBCS_RESULT_CONTROL_REPLY_BYTES)))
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
    if ((caseName == "S05") && (profile.caseName == "S05"))
    {
        return runResultS05Card(profilePath, profile, ctrlEndpoint,
                                resultEndpoint);
    }
    std::cerr << "[scenario_card] result case mismatch\n";
    return IBCS_RESULT_EXIT_FAIL;
}

}  // namespace ibcstest
