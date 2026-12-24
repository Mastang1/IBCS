/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        control.cpp
 * Author:      IBCS Team
 * Description: Test-only S03/S06 control fixtures and S08 control helpers.
 * History:     2026-12-23  T020  initial control fixture.
 *              2026-12-23  T024  add S08 restart control helpers.
 **********************************************************************/
/*
 * Business messages, observations, pending operations and timing gates are
 * test-fixture constructs only; they are carried inside scenario Event
 * payloads and never enter the IBCS interface or wire protocol (R-29).
 */
#include "control.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "ibcs.h"
#include "support/delay_peer.hpp"

namespace ibcstest
{
namespace
{
/* Process exit codes returned by the control fixture runners. */
constexpr int IBCS_CONTROL_EXIT_OK = 0;
constexpr int IBCS_CONTROL_EXIT_FAIL = 1;
/* Internal event kind bytes for card state and host decisions. */
constexpr std::uint8_t IBCS_CONTROL_KIND_SERVICE = 0x33U;
constexpr std::uint8_t IBCS_CONTROL_KIND_DECISION = 0x34U;
/* Unexecuted reply result marker in host decision payloads. */
constexpr std::uint8_t IBCS_CONTROL_RESULT_NONE = 0xFFU;
/* Byte lengths and bit widths used by network-order helpers. */
constexpr std::uint32_t IBCS_CONTROL_U32_BYTES = 4U;
constexpr std::uint32_t IBCS_CONTROL_U64_BYTES = 8U;
constexpr std::uint32_t IBCS_CONTROL_BYTE_BITS = 8U;
constexpr std::uint32_t IBCS_CONTROL_BYTE_MASK = 0xFFU;
/* Fixed payload field offsets for control business messages. */
constexpr std::size_t IBCS_CONTROL_OFF_VERSION = 0U;
constexpr std::size_t IBCS_CONTROL_OFF_ACTION = 1U;
constexpr std::size_t IBCS_CONTROL_OFF_MODE = 2U;
constexpr std::size_t IBCS_CONTROL_OFF_RESERVED = 3U;
constexpr std::size_t IBCS_CONTROL_OFF_COMMAND_ID = 4U;
constexpr std::size_t IBCS_CONTROL_OFF_RESULT = 1U;
constexpr std::size_t IBCS_CONTROL_OFF_REPLY_ACTION = 2U;
constexpr std::size_t IBCS_CONTROL_OFF_STATE = 3U;
constexpr std::size_t IBCS_CONTROL_OFF_REPLY_COMMAND = 4U;
constexpr std::size_t IBCS_CONTROL_OFF_INSTANCE = 12U;
constexpr std::size_t IBCS_CONTROL_OFF_RUN = 20U;
constexpr std::size_t IBCS_CONTROL_OFF_OBS_RUN = 28U;
constexpr std::size_t IBCS_CONTROL_OFF_OBS_SEQ = 36U;
constexpr std::size_t IBCS_CONTROL_OFF_REPLY_RESERVED = 44U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_FLAGS = 2U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_COMMAND = 4U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_INSTANCE = 12U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_RUN = 20U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_PENDING_RUN = 28U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_REQUESTS = 36U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_STARTS = 44U;
constexpr std::size_t IBCS_CONTROL_OFF_SERVICE_RESERVED = 52U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_ACCEPTED = 1U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_RUNNING = 2U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_PENDING_A = 3U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_PENDING_STOP = 4U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_UNKNOWN = 5U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_FAILURE = 6U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_SERVICE_STATE = 7U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_OBS_STATUS = 8U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_OBS_REASON = 9U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_RESULT = 10U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_REASON = 11U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_COMMAND = 16U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_INSTANCE = 24U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_SERVICE_RUN = 32U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_OBS_RUN = 40U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_OBS_SEQ = 48U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_ADOPT_RUN = 56U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_ADOPT_SEQ = 64U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_CONFLICT_STARTS = 72U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_CONFLICT_ATTEMPTS = 80U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_BLOCKED = 88U;
constexpr std::size_t IBCS_CONTROL_OFF_DECISION_RETRIES = 96U;
/* Poll slice for cross-process marker and gate files. */
constexpr std::uint32_t IBCS_CONTROL_POLL_SLICE_MS = 5U;
/* Bounded extra requests a card tolerates for mutation evidence. */
constexpr std::uint32_t IBCS_CONTROL_CARD_EXTRA_REQUESTS = 12U;
/* Pending flag bits stored in card service snapshots. */
constexpr std::uint8_t IBCS_CONTROL_FLAG_PENDING_START = 0x01U;
constexpr std::uint8_t IBCS_CONTROL_FLAG_PENDING_STOP = 0x02U;

/* Host request payload carried in Event.data for one control command. */
struct IBCS_CONTROL_REQUEST_T
{
    std::uint8_t action;     /* Business action byte. */
    std::uint8_t mode;       /* Card fixture mode byte. */
    std::uint64_t commandId; /* Unique command identifier. */
};

/* Card reply payload carried in Event.data for one control command. */
struct IBCS_CONTROL_REPLY_T
{
    std::uint8_t result;       /* Business result byte. */
    std::uint8_t action;       /* Echoed action byte. */
    std::uint8_t state;        /* Service observation state byte. */
    std::uint64_t commandId;   /* Echoed command identifier. */
    std::uint64_t instance;    /* Service instance identifier. */
    std::uint64_t run;         /* Active run batch or zero. */
    std::uint64_t observedRun; /* Carried observation run or zero. */
    std::uint64_t observedSeq; /* Carried observation sequence or zero. */
};

/* Host decision payload recorded after each scripted or blocked step. */
struct IBCS_CONTROL_DECISION_T
{
    bool accepted;                  /* START accepted into pending/effective. */
    bool running;                   /* Service observation is running. */
    bool pendingA;                  /* Unresolved START A remains pending. */
    bool pendingStop;               /* STOP remains pending. */
    bool resultUnknown;             /* Remote outcome unknown after timeout. */
    bool startFailure;              /* Explicit business rejection observed. */
    std::uint8_t serviceState;      /* Last observed service state. */
    std::uint8_t observationStatus; /* None, accepted or rejected. */
    std::uint8_t observationReason; /* Rejection reason code. */
    std::uint8_t decisionResult;    /* Latest reply result or none marker. */
    std::uint8_t decisionReason;    /* Host application decision reason. */
    std::uint64_t commandId;        /* Command identifier of this decision. */
    std::uint64_t serviceInstance;  /* Observed instance identifier. */
    std::uint64_t serviceRun;       /* Observed active run batch. */
    std::uint64_t observedRun;      /* Observation run from last reply. */
    std::uint64_t observedSeq;      /* Observation sequence from last reply. */
    std::uint64_t adoptedRun;       /* Last adopted observation run. */
    std::uint64_t adoptedSeq;       /* Last adopted observation sequence. */
    std::uint64_t conflictingStarts; /* Conflicting STARTs actually sent. */
    std::uint64_t conflictingStartAttempts; /* Blocked START attempts. */
    std::uint64_t blockedCommands; /* Commands blocked by pending state. */
    std::uint64_t autoRetries;     /* Automatic retries; must stay zero. */
};

/* Card-side business state used by the S03 service fixture. */
struct IBCS_CONTROL_CARD_STATE_T
{
    std::uint8_t state;            /* Service state value. */
    std::uint64_t run;             /* Active run batch or zero. */
    std::uint64_t pendingStartRun; /* Deferred start run batch. */
    bool pendingStart;             /* Accepted start waits for activation. */
    bool pendingStop;              /* Stop accepted but not completed. */
    std::uint64_t requestCount;    /* Requests processed so far. */
    std::uint64_t startCount;      /* START commands accepted or executed. */
};

/* Host application state keeping observation and pending operation apart. */
struct IBCS_CONTROL_HOST_STATE_T
{
    std::uint8_t serviceState;       /* Last observed remote state. */
    std::uint64_t serviceInstance;   /* Observed instance identifier. */
    std::uint64_t serviceRun;        /* Observed active run batch. */
    bool accepted;                   /* Last START accepted/tracked. */
    bool running;                    /* Derived service observation running. */
    bool pendingA;                   /* Unresolved START A remains pending. */
    bool pendingStop;                /* STOP accepted and not yet confirmed. */
    bool resultUnknown;              /* Last timeout left outcome unknown. */
    bool startFailure;               /* Explicit business rejection observed. */
    std::uint64_t pendingCommandId;  /* Pending START command identifier. */
    bool hasRetiredRun;              /* Retired run batch is valid. */
    std::uint64_t retiredRun;        /* Batch retired by STOP. */
    std::uint8_t observationStatus;  /* Latest observation decision. */
    std::uint8_t observationReason;  /* Latest rejection reason. */
    std::uint64_t observedRun;       /* Observation run from last reply. */
    std::uint64_t observedSeq;       /* Observation sequence from last reply. */
    std::uint64_t adoptedRun;        /* Last adopted observation run. */
    std::uint64_t adoptedSeq;        /* Last adopted observation sequence. */
    std::uint64_t conflictingStarts; /* Conflicting STARTs actually sent. */
    std::uint64_t conflictingStartAttempts; /* Blocked START attempts. */
    std::uint64_t blockedCommands; /* Commands blocked by pending state. */
    std::uint64_t autoRetries;     /* Automatic retries; must stay zero. */
    std::uint8_t decisionResult;   /* Latest reply result or none marker. */
    std::uint8_t decisionReason;   /* Latest host decision reason. */
};

/* Shared service state used by the S06 dual-connection reply hook. */
struct IBCS_CONTROL_S06_SERVICE_T
{
    mutable std::mutex mutex;   /* Protects mutable service fields. */
    std::uint8_t state;         /* Service state value. */
    std::uint64_t instance;     /* Service instance identifier. */
    std::uint64_t run;          /* Active run batch or zero. */
    std::uint64_t startRun;     /* Run batch assigned to START. */
    std::uint64_t obsBase;      /* Observation sequence base. */
    std::uint64_t obsCounter;   /* Last allocated observation sequence. */
    std::uint64_t requestCount; /* Requests handled by the hook. */
    std::uint64_t startCount;   /* START commands handled by the hook. */
};

/*
 * Function Name:    appendU32
 * Input:            value - unsigned value to encode;
 *                   out - destination byte vector.
 * Output:           out - four network-order bytes appended.
 * Returns:          none
 * Description:      Append one 32-bit field in network byte order.
 */
void appendU32(std::uint32_t value, Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_CONTROL_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_CONTROL_U32_BYTES - 1U - i) * IBCS_CONTROL_BYTE_BITS;
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_CONTROL_BYTE_MASK));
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
void appendU64(std::uint64_t value, Bytes &out)
{
    for (std::uint32_t i = 0U; i < IBCS_CONTROL_U64_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_CONTROL_U64_BYTES - 1U - i) * IBCS_CONTROL_BYTE_BITS;
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_CONTROL_BYTE_MASK));
    }
}

/*
 * Function Name:    readU32
 * Input:            bytes - frame or payload bytes to read;
 *                   offset - field start offset inside bytes.
 * Output:           none
 * Returns:          Decoded network-order unsigned 32-bit value.
 * Description:      Read one 32-bit field after size validation.
 */
std::uint32_t readU32(const Bytes &bytes, std::size_t offset)
{
    std::uint32_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_CONTROL_U32_BYTES; ++i)
    {
        value = (value << IBCS_CONTROL_BYTE_BITS) |
                static_cast<std::uint32_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    readU64
 * Input:            bytes - frame or payload bytes to read;
 *                   offset - field start offset inside bytes.
 * Output:           none
 * Returns:          Decoded network-order unsigned 64-bit value.
 * Description:      Read one 64-bit field after size validation.
 */
std::uint64_t readU64(const Bytes &bytes, std::size_t offset)
{
    std::uint64_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_CONTROL_U64_BYTES; ++i)
    {
        value = (value << IBCS_CONTROL_BYTE_BITS) |
                static_cast<std::uint64_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    opForAction
 * Input:            action - control action byte.
 * Output:           none
 * Returns:          Event op code or zero when invalid.
 * Description:      Map a business action byte to its Event op code.
 */
std::uint64_t opForAction(std::uint8_t action) noexcept
{
    if (IBCS_CONTROL_ACTION_START == action)
    {
        return IBCS_CONTROL_OP_START;
    }
    if (IBCS_CONTROL_ACTION_QUERY == action)
    {
        return IBCS_CONTROL_OP_QUERY;
    }
    if (IBCS_CONTROL_ACTION_STOP == action)
    {
        return IBCS_CONTROL_OP_STOP;
    }
    return 0U;
}

/*
 * Function Name:    actionValid
 * Input:            action - candidate control action byte.
 * Output:           none
 * Returns:          True when the action is START, QUERY or STOP.
 * Description:      Validate a control request action byte.
 */
bool actionValid(std::uint8_t action) noexcept
{
    return (IBCS_CONTROL_ACTION_START == action) ||
           (IBCS_CONTROL_ACTION_QUERY == action) ||
           (IBCS_CONTROL_ACTION_STOP == action);
}

/*
 * Function Name:    encodeRequestPayload
 * Input:            request - request fields to serialize.
 * Output:           none
 * Returns:          Twelve-byte network-order request payload.
 * Description:      Serialize one control request business payload.
 */
Bytes encodeRequestPayload(const IBCS_CONTROL_REQUEST_T &request)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_REQUEST_PAYLOAD_BYTES));
    out.push_back(IBCS_CONTROL_PAYLOAD_VERSION);
    out.push_back(request.action);
    out.push_back(request.mode);
    out.push_back(0U);
    appendU64(request.commandId, out);
    return out;
}

/*
 * Function Name:    decodeRequestPayload
 * Input:            data - candidate request payload bytes.
 * Output:           request - decoded request fields on success.
 * Returns:          True when length, version and fields match.
 * Description:      Validate and decode one control request payload.
 */
bool decodeRequestPayload(const Bytes &data, IBCS_CONTROL_REQUEST_T &request)
{
    if (data.size() !=
        static_cast<std::size_t>(IBCS_CONTROL_REQUEST_PAYLOAD_BYTES))
    {
        return false;
    }
    if ((data[IBCS_CONTROL_OFF_VERSION] != IBCS_CONTROL_PAYLOAD_VERSION) ||
        (data[IBCS_CONTROL_OFF_RESERVED] != 0U))
    {
        return false;
    }
    const std::uint8_t action = data[IBCS_CONTROL_OFF_ACTION];
    if (!actionValid(action))
    {
        return false;
    }
    request.action = action;
    request.mode = data[IBCS_CONTROL_OFF_MODE];
    request.commandId = readU64(data, IBCS_CONTROL_OFF_COMMAND_ID);
    return true;
}

/*
 * Function Name:    encodeReplyPayload
 * Input:            reply - reply fields to serialize.
 * Output:           none
 * Returns:          Forty-eight-byte network-order reply payload.
 * Description:      Serialize one control reply business payload.
 */
Bytes encodeReplyPayload(const IBCS_CONTROL_REPLY_T &reply)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_REPLY_FIXED_BYTES));
    out.push_back(IBCS_CONTROL_PAYLOAD_VERSION);
    out.push_back(reply.result);
    out.push_back(reply.action);
    out.push_back(reply.state);
    appendU64(reply.commandId, out);
    appendU64(reply.instance, out);
    appendU64(reply.run, out);
    appendU64(reply.observedRun, out);
    appendU64(reply.observedSeq, out);
    appendU32(0U, out);
    return out;
}

/*
 * Function Name:    decodeReplyPayload
 * Input:            data - candidate reply payload bytes.
 * Output:           reply - decoded reply fields on success.
 * Returns:          True when length, version and ranges match.
 * Description:      Validate and decode one control reply payload.
 */
bool decodeReplyPayload(const Bytes &data, IBCS_CONTROL_REPLY_T &reply)
{
    if (data.size() != static_cast<std::size_t>(IBCS_CONTROL_REPLY_FIXED_BYTES))
    {
        return false;
    }
    if ((data[IBCS_CONTROL_OFF_VERSION] != IBCS_CONTROL_PAYLOAD_VERSION) ||
        (readU32(data, IBCS_CONTROL_OFF_REPLY_RESERVED) != 0U))
    {
        return false;
    }
    const std::uint8_t result = data[IBCS_CONTROL_OFF_RESULT];
    const std::uint8_t action = data[IBCS_CONTROL_OFF_REPLY_ACTION];
    const std::uint8_t state = data[IBCS_CONTROL_OFF_STATE];
    if ((result > IBCS_CONTROL_RESULT_REJECTED) || !actionValid(action) ||
        (state > IBCS_CONTROL_STATE_STOPPING))
    {
        return false;
    }
    reply.result = result;
    reply.action = action;
    reply.state = state;
    reply.commandId = readU64(data, IBCS_CONTROL_OFF_REPLY_COMMAND);
    reply.instance = readU64(data, IBCS_CONTROL_OFF_INSTANCE);
    reply.run = readU64(data, IBCS_CONTROL_OFF_RUN);
    reply.observedRun = readU64(data, IBCS_CONTROL_OFF_OBS_RUN);
    reply.observedSeq = readU64(data, IBCS_CONTROL_OFF_OBS_SEQ);
    return true;
}

/*
 * Function Name:    encodeDecisionPayload
 * Input:            decision - host decision fields to serialize.
 * Output:           none
 * Returns:          104-byte network-order decision payload.
 * Description:      Serialize one host application decision record.
 */
Bytes encodeDecisionPayload(const IBCS_CONTROL_DECISION_T &decision)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_DECISION_FIXED_BYTES));
    out.push_back(IBCS_CONTROL_PAYLOAD_VERSION);
    out.push_back(decision.accepted ? 1U : 0U);
    out.push_back(decision.running ? 1U : 0U);
    out.push_back(decision.pendingA ? 1U : 0U);
    out.push_back(decision.pendingStop ? 1U : 0U);
    out.push_back(decision.resultUnknown ? 1U : 0U);
    out.push_back(decision.startFailure ? 1U : 0U);
    out.push_back(decision.serviceState);
    out.push_back(decision.observationStatus);
    out.push_back(decision.observationReason);
    out.push_back(decision.decisionResult);
    out.push_back(decision.decisionReason);
    appendU32(0U, out);
    appendU64(decision.commandId, out);
    appendU64(decision.serviceInstance, out);
    appendU64(decision.serviceRun, out);
    appendU64(decision.observedRun, out);
    appendU64(decision.observedSeq, out);
    appendU64(decision.adoptedRun, out);
    appendU64(decision.adoptedSeq, out);
    appendU64(decision.conflictingStarts, out);
    appendU64(decision.conflictingStartAttempts, out);
    appendU64(decision.blockedCommands, out);
    appendU64(decision.autoRetries, out);
    return out;
}

/*
 * Function Name:    encodeServicePayload
 * Input:            service - card service snapshot to serialize.
 * Output:           none
 * Returns:          Fifty-six-byte network-order service payload.
 * Description:      Serialize one card true service state snapshot.
 */
Bytes encodeServicePayload(const IBCS_CONTROL_SERVICE_T &service)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_SERVICE_FIXED_BYTES));
    out.push_back(IBCS_CONTROL_PAYLOAD_VERSION);
    out.push_back(service.state);
    out.push_back(service.flags);
    out.push_back(0U);
    appendU64(service.commandId, out);
    appendU64(service.instance, out);
    appendU64(service.run, out);
    appendU64(service.pendingRun, out);
    appendU64(service.requestCount, out);
    appendU64(service.startCount, out);
    appendU32(0U, out);
    return out;
}

/*
 * Function Name:    makeControlEvent
 * Input:            kind - event kind byte;
 *                   status - event status byte;
 *                   op - operation identifier;
 *                   seq - sequence number;
 *                   run - run field value;
 *                   source - observation source identifier;
 *                   data - payload bytes.
 * Output:           none
 * Returns:          Scenario Event with fixed control instance and payload.
 * Description:      Build one control fixture event with shared fields.
 */
Event makeControlEvent(std::uint8_t kind, std::uint8_t status, std::uint64_t op,
                       std::uint64_t seq, std::uint64_t run,
                       std::uint64_t source, const Bytes &data)
{
    Event event{};
    event.kind = kind;
    event.status = status;
    event.op = op;
    event.instance = IBCS_CONTROL_INSTANCE;
    event.run = run;
    event.source = source;
    event.seq = seq;
    event.data = data;
    return event;
}

/*
 * Function Name:    writeMarkerFile
 * Input:            path - marker file path to create.
 * Output:           none
 * Returns:          True when the marker was written and closed.
 * Description:      Publish one cross-process fixture gate or marker.
 */
bool writeMarkerFile(const std::string &path)
{
    std::ofstream marker(path.c_str(), std::ios::out | std::ios::trunc);
    if (!marker.is_open())
    {
        return false;
    }
    marker << "ready\n";
    marker.flush();
    const bool ok = marker.good();
    marker.close();
    return ok;
}

/*
 * Function Name:    waitMarkerFile
 * Input:            path - marker file path to observe;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True when the marker file became readable in time.
 * Description:      Poll a fixture marker in bounded slices with a finite
 *                   deadline so failed runs still exit.
 */
bool waitMarkerFile(const std::string &path, std::uint32_t timeoutMs)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        std::ifstream marker(path.c_str());
        if (marker.is_open())
        {
            return true;
        }
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_CONTROL_POLL_SLICE_MS));
    }
    return false;
}

/*
 * Function Name:    parseLoopbackPort
 * Input:            endpoint - canonical tcp://127.0.0.1:<port> text.
 * Output:           none
 * Returns:          Port number or zero when malformed.
 * Description:      Extract the loopback port for fixed-port peer binding.
 */
std::uint16_t parseLoopbackPort(const std::string &endpoint)
{
    const std::string prefix = "tcp://127.0.0.1:";
    if (endpoint.rfind(prefix, 0U) != 0U)
    {
        return 0U;
    }
    std::uint32_t port = 0U;
    if (endpoint.size() <= prefix.size())
    {
        return 0U;
    }
    for (std::size_t index = prefix.size(); index < endpoint.size(); ++index)
    {
        const char digit = endpoint[index];
        if ((digit < '0') || (digit > '9'))
        {
            return 0U;
        }
        port = (port * 10U) + static_cast<std::uint32_t>(digit - '0');
        if (port > 65535U)
        {
            return 0U;
        }
    }
    return static_cast<std::uint16_t>(port);
}

/*
 * Function Name:    makeStep
 * Input:            seq - command sequence number;
 *                   action - business action byte;
 *                   mode - card fixture mode byte;
 *                   wire - true when the host sends this step;
 *                   newRun - run batch assigned by START or zero;
 *                   result - expected reply result byte;
 *                   state - expected reply state byte;
 *                   run - expected reply active run or zero;
 *                   obsRun - observation run in reply or zero;
 *                   obsSeq - observation sequence in reply or zero;
 *                   timeoutMs - M1 call budget in milliseconds.
 * Output:           none
 * Returns:          Initialized S03 fixture step.
 * Description:      Build one S03 scripted control step table entry.
 */
IBCS_CONTROL_STEP_T makeStep(std::uint64_t seq, IBCS_CONTROL_ACTION_E action,
                             std::uint8_t mode, bool wire, std::uint64_t newRun,
                             std::uint8_t result, std::uint8_t state,
                             std::uint64_t run, std::uint64_t obsRun,
                             std::uint64_t obsSeq, std::uint32_t timeoutMs)
{
    IBCS_CONTROL_STEP_T step{};
    step.seq = seq;
    step.action = static_cast<std::uint8_t>(action);
    step.mode = mode;
    step.wire = wire;
    step.newRun = newRun;
    step.result = result;
    step.state = state;
    step.run = run;
    step.obsRun = obsRun;
    step.obsSeq = obsSeq;
    step.timeoutMs = timeoutMs;
    return step;
}

/*
 * Function Name:    fillServiceSnapshot
 * Input:            state - card business state to snapshot;
 *                   commandId - command triggering the snapshot.
 * Output:           service - filled service snapshot.
 * Returns:          none
 * Description:      Convert card state into the logged service snapshot.
 */
void fillServiceSnapshot(const IBCS_CONTROL_CARD_STATE_T &state,
                         std::uint64_t commandId,
                         IBCS_CONTROL_SERVICE_T &service)
{
    service = {};
    service.state = state.state;
    service.flags = static_cast<std::uint8_t>(
        (state.pendingStart ? IBCS_CONTROL_FLAG_PENDING_START : 0U) |
        (state.pendingStop ? IBCS_CONTROL_FLAG_PENDING_STOP : 0U));
    service.commandId = commandId;
    service.instance = IBCS_CONTROL_INSTANCE;
    service.run = state.run;
    service.pendingRun = state.pendingStart ? state.pendingStartRun : 0U;
    service.requestCount = state.requestCount;
    service.startCount = state.startCount;
}

/*
 * Function Name:    writeCardState
 * Input:            log - card endpoint event recorder;
 *                   operation - state or execute operation label;
 *                   requestOp - request operation identifier;
 *                   commandId - command sequence identifier;
 *                   state - card business state to snapshot;
 *                   source - observation source identifier.
 * Output:           log - one service snapshot record appended.
 * Returns:          none
 * Description:      Record the card's true service state with pending flags.
 */
void writeCardState(IBCS_SCENARIO_EVENT_LOG_T &log, const char *operation,
                    std::uint64_t requestOp, std::uint64_t commandId,
                    const IBCS_CONTROL_CARD_STATE_T &state,
                    std::uint64_t source)
{
    IBCS_CONTROL_SERVICE_T service{};
    fillServiceSnapshot(state, commandId, service);
    const Bytes payload = encodeServicePayload(service);
    const Event event =
        makeControlEvent(IBCS_CONTROL_KIND_SERVICE, state.state, requestOp,
                         commandId, state.run, source, payload);
    log.write(operation, commandId, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    logCardGate
 * Input:            log - card endpoint event recorder;
 *                   commandId - command waiting for the timeout gate;
 *                   op - request operation identifier;
 *                   gateOk - true when the gate file was observed;
 *                   source - observation source identifier.
 * Output:           log - one gate record appended.
 * Returns:          none
 * Description:      Record the card's bounded wait for the host timeout gate.
 */
void logCardGate(IBCS_SCENARIO_EVENT_LOG_T &log, std::uint64_t commandId,
                 std::uint64_t op, bool gateOk, std::uint64_t source)
{
    const Event event =
        makeControlEvent(IBCS_CONTROL_KIND_SERVICE, gateOk ? 0U : 1U, op,
                         commandId, 0U, source, Bytes());
    log.write("gate", commandId, event, 0U, gateOk ? 0 : -1, Bytes(), Bytes());
}

/*
 * Function Name:    nextWireSeq
 * Input:            fromSeq - first sequence number to consider.
 * Output:           none
 * Returns:          Next scripted wire sequence number or UINT64_MAX.
 * Description:      Find the next host-sent S03 step at or after fromSeq.
 */
std::uint64_t nextWireSeq(std::uint64_t fromSeq)
{
    const std::vector<IBCS_CONTROL_STEP_T> &steps = controlSteps();
    for (std::size_t i = 0U; i < steps.size(); ++i)
    {
        if (steps[i].wire && (steps[i].seq >= fromSeq))
        {
            return steps[i].seq;
        }
    }
    return UINT64_MAX;
}

/*
 * Function Name:    processCardStep
 * Input:            step - scripted S03 step to apply;
 *                   requestEvent - received request event;
 *                   request - decoded request payload;
 *                   state - card business state updated in place;
 *                   profilePath - shared profile path for gate files;
 *                   source - observation source identifier;
 *                   log - card endpoint event recorder;
 *                   reply - filled reply payload on success;
 *                   postExecute - true when execution follows the reply;
 *                   postRun - run batch executed after the reply;
 *                   gateOk - true when an exec-timeout gate was observed.
 * Output:           state, reply and post flags updated.
 * Returns:          True when the step matched the card script.
 * Description:      Apply one scripted S03 card action, recording true
 *                   service state and any bounded gate wait.
 */
bool processCardStep(const IBCS_CONTROL_STEP_T &step, const Event &requestEvent,
                     const IBCS_CONTROL_REQUEST_T &request,
                     IBCS_CONTROL_CARD_STATE_T &state,
                     const std::string &profilePath, std::uint64_t source,
                     IBCS_SCENARIO_EVENT_LOG_T &log,
                     IBCS_CONTROL_REPLY_T &reply, bool &postExecute,
                     std::uint64_t &postRun, bool &gateOk)
{
    postExecute = false;
    postRun = 0U;
    gateOk = false;
    reply = {};
    reply.action = request.action;
    reply.commandId = request.commandId;
    reply.instance = IBCS_CONTROL_INSTANCE;
    reply.observedRun = step.obsRun;
    reply.observedSeq = step.obsSeq;
    bool transition = false;
    if (IBCS_CONTROL_ACTION_START == step.action)
    {
        if (IBCS_CONTROL_MODE_START_IMMEDIATE == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_RUNNING;
            state.run = step.newRun;
            state.pendingStart = false;
            state.pendingStop = false;
            state.startCount += 1U;
            transition = true;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_RUNNING;
            reply.run = step.newRun;
        }
        else if (IBCS_CONTROL_MODE_START_ASYNC == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_STARTING;
            state.run = step.newRun;
            state.pendingStart = true;
            state.pendingStartRun = step.newRun;
            state.pendingStop = false;
            state.startCount += 1U;
            reply.result = IBCS_CONTROL_RESULT_ACCEPTED;
            reply.state = IBCS_CONTROL_STATE_STARTING;
            reply.run = step.newRun;
        }
        else if (IBCS_CONTROL_MODE_START_REJECT == step.mode)
        {
            reply.result = IBCS_CONTROL_RESULT_REJECTED;
            reply.state = state.state;
            reply.run = state.run;
        }
        else if (IBCS_CONTROL_MODE_START_EXEC_TIMEOUT == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_RUNNING;
            state.run = step.newRun;
            state.pendingStart = false;
            state.pendingStop = false;
            state.startCount += 1U;
            transition = true;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_RUNNING;
            reply.run = step.newRun;
            reply.observedRun = step.obsRun;
            reply.observedSeq = step.obsSeq;
        }
        else if (IBCS_CONTROL_MODE_START_DEFER_ACCEPTED == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_STARTING;
            state.run = step.newRun;
            state.pendingStart = true;
            state.pendingStartRun = step.newRun;
            state.pendingStop = false;
            state.startCount += 1U;
            reply.result = IBCS_CONTROL_RESULT_ACCEPTED;
            reply.state = IBCS_CONTROL_STATE_STARTING;
            reply.run = step.newRun;
        }
        else
        {
            return false;
        }
    }
    else if (IBCS_CONTROL_ACTION_QUERY == step.action)
    {
        if (IBCS_CONTROL_MODE_QUERY_NORMAL == step.mode)
        {
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = state.state;
            reply.run =
                (IBCS_CONTROL_STATE_IDLE == state.state) ? 0U : state.run;
            reply.observedRun = step.obsRun;
            reply.observedSeq = step.obsSeq;
        }
        else if (IBCS_CONTROL_MODE_QUERY_ACTIVATE == step.mode)
        {
            if (state.pendingStart)
            {
                state.state = IBCS_CONTROL_STATE_RUNNING;
                state.run = state.pendingStartRun;
                state.pendingStart = false;
                state.startCount += 1U;
                transition = true;
            }
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = state.state;
            reply.run = state.run;
            reply.observedRun = step.obsRun;
            reply.observedSeq = step.obsSeq;
        }
        else if (IBCS_CONTROL_MODE_QUERY_STOPPING == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_STOPPING;
            state.pendingStop = true;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_STOPPING;
            reply.run = state.run;
            reply.observedRun = step.obsRun;
            reply.observedSeq = step.obsSeq;
        }
        else if (IBCS_CONTROL_MODE_QUERY_STOP_DONE == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_IDLE;
            state.run = 0U;
            state.pendingStop = false;
            state.pendingStart = false;
            transition = true;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_IDLE;
            reply.run = 0U;
        }
        else if (IBCS_CONTROL_MODE_QUERY_IDLE_SAMPLE == step.mode)
        {
            if (state.pendingStart)
            {
                postExecute = true;
                postRun = state.pendingStartRun;
            }
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_IDLE;
            reply.run = 0U;
        }
        else if (IBCS_CONTROL_MODE_QUERY_STALE_OBS == step.mode)
        {
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = state.state;
            reply.run = state.run;
            reply.observedRun = step.obsRun;
            reply.observedSeq = step.obsSeq;
        }
        else
        {
            return false;
        }
    }
    else if (IBCS_CONTROL_ACTION_STOP == step.action)
    {
        if (IBCS_CONTROL_MODE_STOP_IMMEDIATE == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_IDLE;
            state.run = 0U;
            state.pendingStart = false;
            state.pendingStop = false;
            transition = true;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_IDLE;
            reply.run = 0U;
        }
        else if (IBCS_CONTROL_MODE_STOP_NONPREEMPTIVE == step.mode)
        {
            state.state = IBCS_CONTROL_STATE_STOPPING;
            state.pendingStop = true;
            transition = true;
            reply.result = IBCS_CONTROL_RESULT_ACCEPTED;
            reply.state = IBCS_CONTROL_STATE_STOPPING;
            reply.run = state.run;
        }
        else
        {
            return false;
        }
    }
    else
    {
        return false;
    }
    const std::uint64_t reqOp = requestEvent.op;
    if (transition)
    {
        writeCardState(log, "execute", reqOp, request.commandId, state, source);
    }
    writeCardState(log, "state", reqOp, request.commandId, state, source);
    if ((IBCS_CONTROL_ACTION_START == step.action) &&
        (IBCS_CONTROL_MODE_START_EXEC_TIMEOUT == step.mode))
    {
        const std::string gatePath = profilePath + ".gate.timeout";
        gateOk = waitMarkerFile(gatePath, IBCS_CONTROL_GATE_WAIT_MS);
        logCardGate(log, request.commandId, reqOp, gateOk, source);
    }
    return true;
}

/*
 * Function Name:    processGenericRequest
 * Input:            requestEvent - received request event;
 *                   request - decoded request payload;
 *                   state - card state updated for generic commands;
 *                   source - observation source identifier;
 *                   log - card endpoint event recorder;
 *                   reply - filled generic reply payload.
 * Output:           reply updated.
 * Returns:          none
 * Description:      Answer an unexpected request without moving the
 *                   scripted step cursor so mutation runs remain observable.
 */
void processGenericRequest(const Event &requestEvent,
                           const IBCS_CONTROL_REQUEST_T &request,
                           IBCS_CONTROL_CARD_STATE_T &state,
                           std::uint64_t source, IBCS_SCENARIO_EVENT_LOG_T &log,
                           IBCS_CONTROL_REPLY_T &reply)
{
    reply = {};
    reply.action = request.action;
    reply.commandId = request.commandId;
    reply.instance = IBCS_CONTROL_INSTANCE;
    if (IBCS_CONTROL_ACTION_START == request.action)
    {
        reply.result = IBCS_CONTROL_RESULT_REJECTED;
        reply.state = state.state;
        reply.run = state.run;
    }
    else if (IBCS_CONTROL_ACTION_QUERY == request.action)
    {
        reply.result = IBCS_CONTROL_RESULT_OK;
        reply.state = state.state;
        reply.run = (IBCS_CONTROL_STATE_IDLE == state.state) ? 0U : state.run;
    }
    else
    {
        state.state = IBCS_CONTROL_STATE_IDLE;
        state.run = 0U;
        state.pendingStart = false;
        state.pendingStop = false;
        reply.result = IBCS_CONTROL_RESULT_OK;
        reply.state = IBCS_CONTROL_STATE_IDLE;
        reply.run = 0U;
    }
    writeCardState(log, "state", requestEvent.op, request.commandId, state,
                   source);
}

/*
 * Function Name:    sendControlReply
 * Input:            channel - card RPC server channel;
 *                   requestEvent - received request event;
 *                   reply - reply business fields;
 *                   source - observation source identifier;
 *                   log - card endpoint event recorder.
 * Output:           log - reply record appended.
 * Returns:          IBCS send status.
 * Description:      Encode one control reply event and send it on the
 *                   card RPC server channel, recording the attempt.
 */
IBCS_STATUS_E sendControlReply(IBCS_CHANNEL_T *channel,
                               const Event &requestEvent,
                               const IBCS_CONTROL_REPLY_T &reply,
                               std::uint64_t source,
                               IBCS_SCENARIO_EVENT_LOG_T &log)
{
    const Bytes payload = encodeReplyPayload(reply);
    Event replyEvent = makeControlEvent(IBCS_SCENARIO_KIND_REPLY, reply.result,
                                        requestEvent.op, requestEvent.seq,
                                        reply.run, source, payload);
    replyEvent.instance = IBCS_CONTROL_INSTANCE;
    const Bytes frame = encode(replyEvent);
    const IBCS_INPUT_T inputView = {frame.data(),
                                    static_cast<std::uint32_t>(frame.size())};
    const IBCS_STATUS_E sendStatus =
        ibcsSend(channel, &inputView, IBCS_CONTROL_IO_TIMEOUT_MS);
    log.write("reply", requestEvent.seq, replyEvent, frame.size(),
              static_cast<std::int64_t>(sendStatus), frame, payload);
    return sendStatus;
}
}  // namespace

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
const std::vector<IBCS_CONTROL_STEP_T> &controlSteps()
{
    static const std::vector<IBCS_CONTROL_STEP_T> steps = {
        makeStep(0U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(1U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_IMMEDIATE, true, 1U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING, 1U, 1U,
                 101U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(2U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 1U, 1U, 102U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(3U, IBCS_CONTROL_ACTION_STOP, IBCS_CONTROL_MODE_STOP_IMMEDIATE,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(4U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(5U, IBCS_CONTROL_ACTION_START, IBCS_CONTROL_MODE_START_ASYNC,
                 true, 7U, IBCS_CONTROL_RESULT_ACCEPTED,
                 IBCS_CONTROL_STATE_STARTING, 7U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(6U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_IMMEDIATE, false, 0U,
                 IBCS_CONTROL_RESULT_REJECTED, IBCS_CONTROL_STATE_IDLE, 0U, 0U,
                 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(7U, IBCS_CONTROL_ACTION_QUERY,
                 IBCS_CONTROL_MODE_QUERY_ACTIVATE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING, 7U, 7U,
                 701U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(8U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 7U, 7U, 702U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(9U, IBCS_CONTROL_ACTION_STOP,
                 IBCS_CONTROL_MODE_STOP_NONPREEMPTIVE, true, 0U,
                 IBCS_CONTROL_RESULT_ACCEPTED, IBCS_CONTROL_STATE_STOPPING, 7U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(10U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_IMMEDIATE, false, 0U,
                 IBCS_CONTROL_RESULT_REJECTED, IBCS_CONTROL_STATE_IDLE, 0U, 0U,
                 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(11U, IBCS_CONTROL_ACTION_QUERY,
                 IBCS_CONTROL_MODE_QUERY_STOPPING, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_STOPPING, 7U, 7U,
                 703U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(12U, IBCS_CONTROL_ACTION_QUERY,
                 IBCS_CONTROL_MODE_QUERY_STOP_DONE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(13U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_IMMEDIATE, true, 8U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING, 8U, 8U,
                 801U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(14U, IBCS_CONTROL_ACTION_QUERY,
                 IBCS_CONTROL_MODE_QUERY_STALE_OBS, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING, 8U, 7U,
                 704U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(15U, IBCS_CONTROL_ACTION_STOP,
                 IBCS_CONTROL_MODE_STOP_IMMEDIATE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(16U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(17U, IBCS_CONTROL_ACTION_START, IBCS_CONTROL_MODE_START_REJECT,
                 true, 0U, IBCS_CONTROL_RESULT_REJECTED,
                 IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(18U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(19U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_DEFER_ACCEPTED, true, 10U,
                 IBCS_CONTROL_RESULT_ACCEPTED, IBCS_CONTROL_STATE_STARTING, 10U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(20U, IBCS_CONTROL_ACTION_QUERY,
                 IBCS_CONTROL_MODE_QUERY_IDLE_SAMPLE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(21U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_IMMEDIATE, false, 0U,
                 IBCS_CONTROL_RESULT_REJECTED, IBCS_CONTROL_STATE_IDLE, 0U, 0U,
                 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(22U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 10U, 10U, 1001U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(23U, IBCS_CONTROL_ACTION_STOP,
                 IBCS_CONTROL_MODE_STOP_IMMEDIATE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(24U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(25U, IBCS_CONTROL_ACTION_START,
                 IBCS_CONTROL_MODE_START_EXEC_TIMEOUT, true, 9U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING, 9U, 9U,
                 900U, IBCS_CONTROL_SHORT_TIMEOUT_MS),
        makeStep(26U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 9U, 9U, 901U, IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(27U, IBCS_CONTROL_ACTION_STOP,
                 IBCS_CONTROL_MODE_STOP_IMMEDIATE, true, 0U,
                 IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
                 IBCS_CONTROL_IO_TIMEOUT_MS),
        makeStep(28U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE, 0U,
                 0U, 0U, IBCS_CONTROL_IO_TIMEOUT_MS),
    };
    return steps;
}

/*
 * Function Name:    findControlStep
 * Input:            seq - command sequence number.
 * Output:           none
 * Returns:          Matching step pointer or nullptr when absent.
 * Description:      Look up one S03 scripted step by sequence number.
 */
const IBCS_CONTROL_STEP_T *findControlStep(std::uint64_t seq)
{
    const std::vector<IBCS_CONTROL_STEP_T> &steps = controlSteps();
    for (std::size_t i = 0U; i < steps.size(); ++i)
    {
        if (steps[i].seq == seq)
        {
            return &steps[i];
        }
    }
    return nullptr;
}

/*
 * Function Name:    validateControlProfile
 * Input:            profile - parsed control profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits S03 or S06 limits.
 * Description:      Confirm the profile case, counts, payload sizes,
 *                   zero timing, request template and shared vectors.
 */
bool validateControlProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                            std::string &error)
{
    std::uint64_t expectedCount = 0U;
    if (profile.caseName == "S03")
    {
        expectedCount = static_cast<std::uint64_t>(IBCS_CONTROL_S03_WIRE_COUNT);
    }
    else if (profile.caseName == "S06")
    {
        expectedCount = static_cast<std::uint64_t>(IBCS_CONTROL_S06_WIRE_COUNT);
    }
    else
    {
        error = "control profile requires case=S03 or case=S06";
        return false;
    }
    if (profile.count != expectedCount)
    {
        error = "control profile count does not match fixture";
        return false;
    }
    if ((profile.inputBytes !=
         static_cast<std::uint64_t>(IBCS_CONTROL_REQUEST_PAYLOAD_BYTES)) ||
        (profile.outputBytes !=
         static_cast<std::uint64_t>(IBCS_CONTROL_REPLY_FIXED_BYTES)))
    {
        error = "control profile byte counts do not match fixture";
        return false;
    }
    if ((profile.intervalMs != 0U) || (profile.processingMs != 0U) ||
        (profile.pauseAt != -1))
    {
        error = "control profile requires zero timing and no pause";
        return false;
    }
    if (profile.payload.size() !=
        static_cast<std::size_t>(IBCS_CONTROL_REQUEST_PAYLOAD_BYTES))
    {
        error = "control profile payload must be twelve bytes";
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

namespace
{
/*
 * Function Name:    initHostState
 * Input:            none
 * Output:           none
 * Returns:          Initialized host application state.
 * Description:      Start with unknown remote service and no pending work.
 */
IBCS_CONTROL_HOST_STATE_T initHostState()
{
    IBCS_CONTROL_HOST_STATE_T state{};
    state.serviceState = IBCS_CONTROL_STATE_UNKNOWN;
    state.serviceInstance = IBCS_CONTROL_INSTANCE;
    state.serviceRun = 0U;
    state.accepted = false;
    state.running = false;
    state.pendingA = false;
    state.pendingStop = false;
    state.resultUnknown = false;
    state.startFailure = false;
    state.pendingCommandId = 0U;
    state.hasRetiredRun = false;
    state.retiredRun = 0U;
    state.observationStatus = IBCS_CONTROL_OBSERVATION_NONE;
    state.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NONE;
    state.observedRun = 0U;
    state.observedSeq = 0U;
    state.adoptedRun = 0U;
    state.adoptedSeq = 0U;
    state.conflictingStarts = 0U;
    state.conflictingStartAttempts = 0U;
    state.blockedCommands = 0U;
    state.autoRetries = 0U;
    state.decisionResult = IBCS_CONTROL_RESULT_NONE;
    state.decisionReason = IBCS_CONTROL_DECISION_REASON_OK;
    return state;
}

/*
 * Function Name:    buildRequestEvent
 * Input:            step - scripted host step;
 *                   source - observation source identifier;
 *                   payload - receives encoded request payload;
 *                   request - receives decoded request fields.
 * Output:           payload, request and returned frame updated.
 * Returns:          Encoded request scenario frame.
 * Description:      Build the Event and business payload for one step.
 */
Bytes buildRequestEvent(const IBCS_CONTROL_STEP_T &step, std::uint64_t source,
                        Bytes &payload, IBCS_CONTROL_REQUEST_T &request)
{
    request = {};
    request.action = step.action;
    request.mode = step.mode;
    request.commandId = step.seq;
    payload = encodeRequestPayload(request);
    const Event event = makeControlEvent(IBCS_SCENARIO_KIND_REQUEST, 0U,
                                         opForAction(step.action), step.seq, 0U,
                                         source, payload);
    return encode(event);
}

/*
 * Function Name:    logHostDecision
 * Input:            log - host endpoint event recorder;
 *                   profile - shared profile with source identifier;
 *                   step - scripted step whose decision is recorded;
 *                   host - host application state snapshot;
 *                   callStatus - latest IBCS call status;
 *                   replyFrame - raw reply frame or empty.
 * Output:           log - decision record appended.
 * Returns:          none
 * Description:      Encode and append one host application decision record
 *                   with observations and pending operation state separated.
 */
void logHostDecision(IBCS_SCENARIO_EVENT_LOG_T &log,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     const IBCS_CONTROL_STEP_T &step,
                     const IBCS_CONTROL_HOST_STATE_T &host,
                     IBCS_STATUS_E callStatus, const Bytes &replyFrame)
{
    IBCS_CONTROL_DECISION_T decision{};
    decision.accepted = host.accepted;
    decision.running = host.running;
    decision.pendingA = host.pendingA;
    decision.pendingStop = host.pendingStop;
    decision.resultUnknown = host.resultUnknown;
    decision.startFailure = host.startFailure;
    decision.serviceState = host.serviceState;
    decision.observationStatus = host.observationStatus;
    decision.observationReason = host.observationReason;
    decision.decisionResult = host.decisionResult;
    decision.decisionReason = host.decisionReason;
    decision.commandId = step.seq;
    decision.serviceInstance = host.serviceInstance;
    decision.serviceRun = host.serviceRun;
    decision.observedRun = host.observedRun;
    decision.observedSeq = host.observedSeq;
    decision.adoptedRun = host.adoptedRun;
    decision.adoptedSeq = host.adoptedSeq;
    decision.conflictingStarts = host.conflictingStarts;
    decision.conflictingStartAttempts = host.conflictingStartAttempts;
    decision.blockedCommands = host.blockedCommands;
    decision.autoRetries = host.autoRetries;
    const Bytes payload = encodeDecisionPayload(decision);
    const Event event =
        makeControlEvent(IBCS_CONTROL_KIND_DECISION, host.decisionResult,
                         opForAction(step.action), step.seq, host.serviceRun,
                         profile.source, payload);
    log.write("decision", step.seq, event, replyFrame.size(),
              static_cast<std::int64_t>(callStatus), replyFrame, payload);
}

/*
 * Function Name:    applyObservation
 * Input:            reply - validated reply business fields;
 *                   host - host state updated with observation result.
 * Output:           host observation status, reason and adopted fields.
 * Returns:          none
 * Description:      Accept only observations for the active running batch,
 *                   rejecting retired, mismatched or inactive batch data.
 */
void applyObservation(const IBCS_CONTROL_REPLY_T &reply,
                      IBCS_CONTROL_HOST_STATE_T &host)
{
    host.observedRun = reply.observedRun;
    host.observedSeq = reply.observedSeq;
    if ((0U == reply.observedRun) && (0U == reply.observedSeq))
    {
        host.observationStatus = IBCS_CONTROL_OBSERVATION_NONE;
        host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NONE;
        return;
    }
    if (host.hasRetiredRun && (reply.observedRun == host.retiredRun))
    {
        host.observationStatus = IBCS_CONTROL_OBSERVATION_REJECTED;
        host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_OLD_BATCH;
        return;
    }
    if (IBCS_CONTROL_STATE_RUNNING != reply.state)
    {
        host.observationStatus = IBCS_CONTROL_OBSERVATION_REJECTED;
        host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NO_ACTIVE_RUN;
        return;
    }
    if ((reply.observedRun != reply.run) || (reply.run != host.serviceRun) ||
        (0U == reply.observedRun))
    {
        host.observationStatus = IBCS_CONTROL_OBSERVATION_REJECTED;
        host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_RUN_MISMATCH;
        return;
    }
    host.observationStatus = IBCS_CONTROL_OBSERVATION_ACCEPTED;
    host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NONE;
    host.adoptedRun = reply.observedRun;
    host.adoptedSeq = reply.observedSeq;
}

/*
 * Function Name:    applyReplyMismatch
 * Input:            host - host state updated with mismatch decision.
 * Output:           host observation and decision fields updated.
 * Returns:          none
 * Description:      Record a reply that does not match its command without
 *                   adopting remote state or an observation.
 */
void applyReplyMismatch(IBCS_CONTROL_HOST_STATE_T &host)
{
    host.decisionResult = IBCS_CONTROL_RESULT_NONE;
    host.decisionReason = IBCS_CONTROL_DECISION_REASON_REPLY_MISMATCH;
    host.observationStatus = IBCS_CONTROL_OBSERVATION_REJECTED;
    host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_REPLY_MISMATCH;
    host.observedRun = 0U;
    host.observedSeq = 0U;
}

/*
 * Function Name:    applyControlReply
 * Input:            replyEvent - decoded reply scenario event;
 *                   reply - decoded reply business fields;
 *                   step - scripted request step;
 *                   source - observation source identifier;
 *                   host - host state updated from the reply.
 * Output:           host state updated.
 * Returns:          none
 * Description:      Validate reply association, update service observation
 *                   and pending operation separately, and adopt only valid
 *                   observations for the active batch.
 */
void applyControlReply(const Event &replyEvent,
                       const IBCS_CONTROL_REPLY_T &reply,
                       const IBCS_CONTROL_STEP_T &step, std::uint64_t source,
                       IBCS_CONTROL_HOST_STATE_T &host)
{
    const bool headerOk = (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
                          (replyEvent.status == reply.result) &&
                          (replyEvent.op == opForAction(step.action)) &&
                          (replyEvent.seq == step.seq) &&
                          (replyEvent.instance == IBCS_CONTROL_INSTANCE) &&
                          (replyEvent.source == source) &&
                          (reply.action == step.action) &&
                          (reply.commandId == step.seq) &&
                          (reply.instance == IBCS_CONTROL_INSTANCE);
    if (!headerOk)
    {
        applyReplyMismatch(host);
        return;
    }
    const std::uint8_t oldState = host.serviceState;
    const std::uint64_t oldRun = host.serviceRun;
    host.serviceState = reply.state;
    host.serviceInstance = reply.instance;
    host.serviceRun = reply.run;
    host.running = (IBCS_CONTROL_STATE_RUNNING == reply.state);
    host.decisionResult = reply.result;
    if (IBCS_CONTROL_ACTION_START == step.action)
    {
        host.pendingStop = false;
        if (IBCS_CONTROL_RESULT_REJECTED == reply.result)
        {
            host.accepted = false;
            host.pendingA = false;
            host.pendingCommandId = 0U;
            host.startFailure = true;
            host.resultUnknown = false;
            host.decisionReason = IBCS_CONTROL_DECISION_REASON_REJECTED;
        }
        else if (IBCS_CONTROL_RESULT_ACCEPTED == reply.result)
        {
            host.accepted = true;
            host.pendingA = true;
            host.pendingCommandId = step.seq;
            host.startFailure = false;
            host.resultUnknown = false;
            host.decisionReason = IBCS_CONTROL_DECISION_REASON_ACCEPTED;
        }
        else
        {
            host.accepted = true;
            host.pendingA = false;
            host.pendingCommandId = 0U;
            host.startFailure = false;
            host.resultUnknown = false;
            host.decisionReason = IBCS_CONTROL_DECISION_REASON_OK;
        }
    }
    else if (IBCS_CONTROL_ACTION_QUERY == step.action)
    {
        if (IBCS_CONTROL_RESULT_OK == reply.result)
        {
            if (IBCS_CONTROL_STATE_RUNNING == reply.state)
            {
                if (host.pendingA)
                {
                    host.pendingA = false;
                    host.pendingCommandId = 0U;
                    host.resultUnknown = false;
                    host.decisionReason = IBCS_CONTROL_DECISION_REASON_RESOLVED;
                }
                else
                {
                    host.decisionReason = IBCS_CONTROL_DECISION_REASON_OK;
                }
            }
            else
            {
                /* An idle or empty sample never clears pending A. */
                if (IBCS_CONTROL_STATE_IDLE == reply.state)
                {
                    if (host.pendingStop)
                    {
                        host.pendingStop = false;
                    }
                }
                host.decisionReason = IBCS_CONTROL_DECISION_REASON_OK;
            }
        }
        else
        {
            host.decisionReason = IBCS_CONTROL_DECISION_REASON_REPLY_MISMATCH;
        }
    }
    else if (IBCS_CONTROL_ACTION_STOP == step.action)
    {
        if ((IBCS_CONTROL_STATE_RUNNING == oldState) && (0U != oldRun))
        {
            host.hasRetiredRun = true;
            host.retiredRun = oldRun;
        }
        if (IBCS_CONTROL_STATE_IDLE == reply.state)
        {
            host.pendingStop = false;
        }
        else if (IBCS_CONTROL_RESULT_ACCEPTED == reply.result)
        {
            host.pendingStop = true;
        }
        else
        {
            host.pendingStop = false;
        }
        host.pendingA = false;
        host.pendingCommandId = 0U;
        host.accepted = false;
        host.resultUnknown = false;
        host.startFailure = false;
        host.decisionReason = (IBCS_CONTROL_RESULT_ACCEPTED == reply.result)
                                  ? IBCS_CONTROL_DECISION_REASON_ACCEPTED
                                  : IBCS_CONTROL_DECISION_REASON_OK;
    }
    else
    {
        host.decisionReason = IBCS_CONTROL_DECISION_REASON_OK;
    }
    applyObservation(reply, host);
    if (IBCS_CONTROL_OBSERVATION_REJECTED == host.observationStatus)
    {
        host.decisionReason = IBCS_CONTROL_DECISION_REASON_OBSERVATION_REJECTED;
    }
}

/*
 * Function Name:    applyTimeout
 * Input:            step - scripted step whose call timed out;
 *                   host - host state updated for unknown outcome.
 * Output:           host state updated.
 * Returns:          none
 * Description:      Record one committed timeout as an unknown outcome,
 *                   retaining pending A without declaring start failure.
 */
void applyTimeout(const IBCS_CONTROL_STEP_T &step,
                  IBCS_CONTROL_HOST_STATE_T &host)
{
    host.decisionResult = IBCS_CONTROL_RESULT_NONE;
    host.decisionReason = IBCS_CONTROL_DECISION_REASON_TIMEOUT_UNKNOWN;
    host.accepted = true;
    host.pendingA = true;
    host.pendingCommandId = step.seq;
    host.pendingStop = false;
    host.resultUnknown = true;
    host.startFailure = false;
    host.observationStatus = IBCS_CONTROL_OBSERVATION_NONE;
    host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NONE;
    host.observedRun = 0U;
    host.observedSeq = 0U;
}

/*
 * Function Name:    runHostStep
 * Input:            channel - host RPC client channel;
 *                   step - scripted step to execute or block;
 *                   profilePath - shared profile path for markers;
 *                   profile - shared profile with source identifier;
 *                   log - host endpoint event recorder;
 *                   host - host application state;
 *                   s06 - true for S06 marker waits and no gate write;
 *                   ok - false when a fixture synchronization failed.
 * Output:           host state, event log and ok updated.
 * Returns:          True when the step completed without fatal I/O error.
 * Description:      Run one host control step, keeping blocked conflicting
 *                   commands local and recording send, receive and decision.
 */
bool runHostStep(IBCS_CHANNEL_T *channel, const IBCS_CONTROL_STEP_T &step,
                 const std::string &profilePath,
                 const IBCS_SCENARIO_PROFILE_T &profile,
                 IBCS_SCENARIO_EVENT_LOG_T &log,
                 IBCS_CONTROL_HOST_STATE_T &host, bool s06, bool &ok)
{
    Bytes requestPayload;
    IBCS_CONTROL_REQUEST_T request{};
    const Bytes requestFrame =
        buildRequestEvent(step, profile.source, requestPayload, request);
    Event requestDecoded{};
    static_cast<void>(decode(requestFrame, requestDecoded));
    if (!step.wire)
    {
        const bool pendingConflict =
            host.pendingA || host.pendingStop ||
            (IBCS_CONTROL_STATE_STARTING == host.serviceState) ||
            (IBCS_CONTROL_STATE_STOPPING == host.serviceState);
        if (pendingConflict)
        {
            host.blockedCommands += 1U;
            host.conflictingStartAttempts += 1U;
            host.decisionResult = IBCS_CONTROL_RESULT_NONE;
            host.decisionReason = IBCS_CONTROL_DECISION_REASON_BLOCKED_CONFLICT;
            host.observationStatus = IBCS_CONTROL_OBSERVATION_NONE;
            host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_NONE;
            host.observedRun = 0U;
            host.observedSeq = 0U;
            log.write("blocked", step.seq, requestDecoded, requestFrame.size(),
                      0, requestFrame, requestPayload);
            logHostDecision(log, profile, step, host, IBCS_OK, Bytes());
            return true;
        }
        host.conflictingStarts += 1U;
    }
    if (s06 && step.wire && ((3U == step.seq) || (7U == step.seq)))
    {
        const std::string markerPath =
            profilePath + ((3U == step.seq) ? ".s06.phase1.released"
                                            : ".s06.phase2.reply_done");
        const bool waitOk =
            waitMarkerFile(markerPath, IBCS_CONTROL_MARKER_WAIT_MS);
        const Event waitEvent =
            makeControlEvent(IBCS_CONTROL_KIND_SERVICE, 0U, 0U, step.seq, 0U,
                             profile.source, Bytes());
        log.write("wait", step.seq, waitEvent, 0U, waitOk ? 0 : -1, Bytes(),
                  Bytes());
        if (!waitOk)
        {
            ok = false;
            return false;
        }
    }
    Bytes replyBuffer(
        static_cast<std::size_t>(IBCS_CONTROL_MAX_REPLY_FRAME_BYTES), 0U);
    IBCS_OUTPUT_T replyView = {replyBuffer.data(),
                               IBCS_CONTROL_MAX_REPLY_FRAME_BYTES, 0U};
    const IBCS_INPUT_T requestView = {
        requestFrame.data(), static_cast<std::uint32_t>(requestFrame.size())};
    const IBCS_STATUS_E callStatus =
        ibcsCall(channel, &requestView, &replyView, step.timeoutMs);
    log.write("send", step.seq, requestDecoded, requestFrame.size(),
              static_cast<std::int64_t>(callStatus), requestFrame,
              requestPayload);
    Bytes replyFrame;
    Event replyEvent{};
    bool replyDecoded = false;
    if ((IBCS_OK == callStatus) &&
        (replyView.len <= IBCS_CONTROL_MAX_REPLY_FRAME_BYTES))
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
    if (IBCS_OK == callStatus)
    {
        if (replyDecoded)
        {
            IBCS_CONTROL_REPLY_T reply{};
            if (decodeReplyPayload(replyEvent.data, reply))
            {
                applyControlReply(replyEvent, reply, step, profile.source,
                                  host);
            }
            else
            {
                applyReplyMismatch(host);
            }
        }
        else
        {
            applyReplyMismatch(host);
        }
    }
    else if (IBCS_TIMEOUT == callStatus)
    {
        applyTimeout(step, host);
        if (!s06 && (IBCS_CONTROL_ACTION_START == step.action) &&
            (IBCS_CONTROL_MODE_START_EXEC_TIMEOUT == step.mode))
        {
            const std::string gatePath = profilePath + ".gate.timeout";
            const bool gateOk = writeMarkerFile(gatePath);
            const Event gateEvent =
                makeControlEvent(IBCS_CONTROL_KIND_SERVICE, 0U, 0U, step.seq,
                                 0U, profile.source, Bytes());
            log.write("gate", step.seq, gateEvent, 0U, gateOk ? 0 : -1, Bytes(),
                      Bytes());
            if (!gateOk)
            {
                ok = false;
            }
        }
    }
    else
    {
        host.decisionResult = IBCS_CONTROL_RESULT_NONE;
        host.decisionReason = IBCS_CONTROL_DECISION_REASON_CALL_FAILED;
        host.observationStatus = IBCS_CONTROL_OBSERVATION_REJECTED;
        host.observationReason = IBCS_CONTROL_OBSERVATION_REASON_REPLY_MISMATCH;
        ok = false;
    }
    logHostDecision(log, profile, step, host, callStatus, replyFrame);
    return ok;
}

/*
 * Function Name:    executeHostSteps
 * Input:            channel - host RPC client channel;
 *                   steps - fully prepared script steps to run in order;
 *                   profilePath - shared profile path for markers;
 *                   profile - shared profile with source identifier;
 *                   log - host endpoint event recorder;
 *                   host - host application state;
 *                   s06 - true for S06 marker waits;
 *                   ok - false when any step failed fatally.
 * Output:           host state, log and ok updated.
 * Returns:          True when every step completed.
 * Description:      Run a contiguous host step list on one open channel.
 */
bool executeHostSteps(IBCS_CHANNEL_T *channel,
                      const std::vector<IBCS_CONTROL_STEP_T> &steps,
                      const std::string &profilePath,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      IBCS_SCENARIO_EVENT_LOG_T &log,
                      IBCS_CONTROL_HOST_STATE_T &host, bool s06, bool &ok)
{
    for (std::size_t i = 0U; i < steps.size(); ++i)
    {
        if (!runHostStep(channel, steps[i], profilePath, profile, log, host,
                         s06, ok))
        {
            return false;
        }
    }
    return true;
}

/*
 * Function Name:    makeS06HostSteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S06 host script with one blocked conflict.
 * Description:      Build the two-phase S06 host script covering delayed
 *                   request arrival, idle query, conflict block, running
 *                   confirmation, stop, and delayed reply timeout.
 */
std::vector<IBCS_CONTROL_STEP_T> makeS06HostSteps()
{
    std::vector<IBCS_CONTROL_STEP_T> steps;
    steps.push_back(makeStep(
        0U, IBCS_CONTROL_ACTION_START, IBCS_CONTROL_MODE_START_IMMEDIATE, true,
        IBCS_CONTROL_S06_RUN_REQUEST, IBCS_CONTROL_RESULT_OK,
        IBCS_CONTROL_STATE_RUNNING, IBCS_CONTROL_S06_RUN_REQUEST, 0U, 0U,
        IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(1U, IBCS_CONTROL_ACTION_QUERY,
                             IBCS_CONTROL_MODE_QUERY_NORMAL, true, 0U,
                             IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE,
                             0U, 0U, 0U, IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(
        2U, IBCS_CONTROL_ACTION_START, IBCS_CONTROL_MODE_START_IMMEDIATE, false,
        0U, IBCS_CONTROL_RESULT_REJECTED, IBCS_CONTROL_STATE_IDLE, 0U, 0U, 0U,
        IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(
        makeStep(3U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 IBCS_CONTROL_S06_RUN_REQUEST, IBCS_CONTROL_S06_RUN_REQUEST, 0U,
                 IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(4U, IBCS_CONTROL_ACTION_STOP,
                             IBCS_CONTROL_MODE_STOP_IMMEDIATE, true, 0U,
                             IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE,
                             0U, 0U, 0U, IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(5U, IBCS_CONTROL_ACTION_QUERY,
                             IBCS_CONTROL_MODE_QUERY_NORMAL, true, 0U,
                             IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE,
                             0U, 0U, 0U, IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(
        6U, IBCS_CONTROL_ACTION_START, IBCS_CONTROL_MODE_START_IMMEDIATE, true,
        IBCS_CONTROL_S06_RUN_REPLY, IBCS_CONTROL_RESULT_OK,
        IBCS_CONTROL_STATE_RUNNING, IBCS_CONTROL_S06_RUN_REPLY, 0U, 0U,
        IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(
        makeStep(7U, IBCS_CONTROL_ACTION_QUERY, IBCS_CONTROL_MODE_QUERY_NORMAL,
                 true, 0U, IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_RUNNING,
                 IBCS_CONTROL_S06_RUN_REPLY, IBCS_CONTROL_S06_RUN_REPLY, 0U,
                 IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(8U, IBCS_CONTROL_ACTION_STOP,
                             IBCS_CONTROL_MODE_STOP_IMMEDIATE, true, 0U,
                             IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE,
                             0U, 0U, 0U, IBCS_CONTROL_S06_TIMEOUT_MS));
    steps.push_back(makeStep(9U, IBCS_CONTROL_ACTION_QUERY,
                             IBCS_CONTROL_MODE_QUERY_NORMAL, true, 0U,
                             IBCS_CONTROL_RESULT_OK, IBCS_CONTROL_STATE_IDLE,
                             0U, 0U, 0U, IBCS_CONTROL_S06_TIMEOUT_MS));
    return steps;
}

/*
 * Function Name:    runControlS03Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S03 profile;
 *                   jobEndpoint - card-side JOB endpoint.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when the scripted host run completed and closed.
 * Description:      Run the S03 host script over one RPC client channel.
 */
int runControlS03Host(const std::string &profilePath,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      const std::string &jobEndpoint)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);
    Event contextEvent =
        makeControlEvent(0U, 0U, 0U, 0U, 0U, profile.source, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        std::cerr << "[scenario_host] open failed status=" << openStatus
                  << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    IBCS_CONTROL_HOST_STATE_T host = initHostState();
    bool ok = true;
    executeHostSteps(channel, controlSteps(), profilePath, profile, log, host,
                     false, ok);
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (IBCS_OK != closeStatus)
    {
        ok = false;
        std::cerr << "[scenario_host] close failed status=" << closeStatus
                  << "\n";
    }
    if (ok)
    {
        std::cout << "[scenario_host] S03 ok steps=" << controlSteps().size()
                  << "\n";
    }
    log.close();
    return ok ? IBCS_CONTROL_EXIT_OK : IBCS_CONTROL_EXIT_FAIL;
}

/*
 * Function Name:    runControlS06Host
 * Input:            profilePath - shared profile path;
 *                   profile - validated S06 profile;
 *                   jobEndpoint - late-request peer endpoint;
 *                   resultEndpoint - late-reply peer endpoint.
 * Output:           host event file and diagnostics.
 * Returns:          Zero when both S06 phases completed and closed.
 * Description:      Run the S06 host control state machine against the
 *                   dual-connection timing fixture through public IBCS.
 */
int runControlS06Host(const std::string &profilePath,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      const std::string &jobEndpoint,
                      const std::string &resultEndpoint)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".host.events", "host", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);
    const std::vector<IBCS_CONTROL_STEP_T> allSteps = makeS06HostSteps();
    std::vector<IBCS_CONTROL_STEP_T> phaseOne(allSteps.begin(),
                                              allSteps.begin() + 6);
    std::vector<IBCS_CONTROL_STEP_T> phaseTwo(allSteps.begin() + 6,
                                              allSteps.end());
    bool ok = true;
    const std::string endpoints[2] = {jobEndpoint, resultEndpoint};
    const std::vector<IBCS_CONTROL_STEP_T> *phases[2] = {&phaseOne, &phaseTwo};
    for (std::uint64_t phase = 1U; phase <= 2U; ++phase)
    {
        const std::size_t index = static_cast<std::size_t>(phase - 1U);
        Event contextEvent =
            makeControlEvent(0U, 0U, 0U, phase, 0U, profile.source, Bytes());
        IBCS_CHANNEL_T *channel = nullptr;
        const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT,
                                       endpoints[index].c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
        log.write("open", phase, contextEvent, 0U,
                  static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
        if ((IBCS_OK != openStatus) || (nullptr == channel))
        {
            std::cerr << "[scenario_host] open phase=" << phase
                      << " failed status=" << openStatus << "\n";
            ok = false;
            break;
        }
        IBCS_CONTROL_HOST_STATE_T host = initHostState();
        executeHostSteps(channel, *phases[index], profilePath, profile, log,
                         host, true, ok);
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close", phase, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
        if (IBCS_OK != closeStatus)
        {
            ok = false;
            std::cerr << "[scenario_host] close phase=" << phase
                      << " failed status=" << closeStatus << "\n";
        }
        if (!ok)
        {
            break;
        }
    }
    const bool doneWritten = writeMarkerFile(profilePath + ".s06.host.done");
    Event doneEvent =
        makeControlEvent(0U, 0U, 0U, 0U, 0U, profile.source, Bytes());
    log.write("done", 0U, doneEvent, 0U, doneWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!doneWritten)
    {
        ok = false;
    }
    if (ok)
    {
        std::cout << "[scenario_host] S06 ok steps=" << allSteps.size() << "\n";
    }
    log.close();
    return ok ? IBCS_CONTROL_EXIT_OK : IBCS_CONTROL_EXIT_FAIL;
}

/*
 * Function Name:    runControlS03Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S03 profile;
 *                   jobEndpoint - card-side JOB endpoint.
 * Output:           card event file, ready marker and diagnostics.
 * Returns:          Zero when every scripted request was answered.
 * Description:      Run the S03 card service fixture with scripted modes,
 *                   logging its true service state before each reply.
 */
int runControlS03Card(const std::string &profilePath,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      const std::string &jobEndpoint)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".card.events", "card", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);
    Event contextEvent =
        makeControlEvent(0U, 0U, 0U, 0U, 0U, profile.source, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((IBCS_OK != openStatus) || (nullptr == channel))
    {
        std::cerr << "[scenario_card] open failed status=" << openStatus
                  << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
        std::cerr << "[scenario_card] cannot write ready marker\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " job=" << jobEndpoint << std::endl;

    IBCS_CONTROL_CARD_STATE_T state{};
    state.state = IBCS_CONTROL_STATE_IDLE;
    state.run = 0U;
    state.pendingStartRun = 0U;
    state.pendingStart = false;
    state.pendingStop = false;
    state.requestCount = 0U;
    state.startCount = 0U;
    std::uint64_t nextExpected = nextWireSeq(0U);
    bool ok = true;
    const std::uint32_t maxRequests =
        IBCS_CONTROL_S03_WIRE_COUNT + IBCS_CONTROL_CARD_EXTRA_REQUESTS;
    for (std::uint32_t received = 0U; received < maxRequests; ++received)
    {
        Bytes recvBuffer(
            static_cast<std::size_t>(IBCS_CONTROL_MAX_REQUEST_FRAME_BYTES), 0U);
        IBCS_OUTPUT_T outputView = {recvBuffer.data(),
                                    IBCS_CONTROL_MAX_REQUEST_FRAME_BYTES, 0U};
        const IBCS_STATUS_E recvStatus =
            ibcsRecv(channel, &outputView, IBCS_CONTROL_IO_TIMEOUT_MS);
        Bytes requestFrame;
        Event requestEvent{};
        bool requestDecoded = false;
        if ((IBCS_OK == recvStatus) &&
            (outputView.len <= IBCS_CONTROL_MAX_REQUEST_FRAME_BYTES))
        {
            requestFrame.assign(recvBuffer.begin(),
                                recvBuffer.begin() + outputView.len);
            requestDecoded = decode(requestFrame, requestEvent);
        }
        if (requestDecoded)
        {
            log.write("recv", requestEvent.seq, requestEvent,
                      requestFrame.size(),
                      static_cast<std::int64_t>(recvStatus), requestFrame,
                      requestEvent.data);
        }
        else
        {
            log.write("recv", 0U, Event{}, requestFrame.size(),
                      static_cast<std::int64_t>(recvStatus), requestFrame,
                      Bytes());
        }
        IBCS_CONTROL_REQUEST_T request{};
        const bool payloadValid =
            requestDecoded && decodeRequestPayload(requestEvent.data, request);
        const bool headerValid =
            payloadValid && (requestEvent.kind == IBCS_SCENARIO_KIND_REQUEST) &&
            (requestEvent.op == opForAction(request.action)) &&
            (requestEvent.instance == IBCS_CONTROL_INSTANCE) &&
            (requestEvent.source == profile.source);
        if ((IBCS_OK != recvStatus) || !headerValid)
        {
            ok = false;
            break;
        }
        state.requestCount += 1U;
        const IBCS_CONTROL_STEP_T *step = findControlStep(requestEvent.seq);
        const bool expected =
            (nullptr != step) && step->wire && (step->seq == nextExpected) &&
            (step->action == request.action) && (step->mode == request.mode) &&
            (request.commandId == requestEvent.seq);
        IBCS_CONTROL_REPLY_T reply{};
        if (expected)
        {
            bool postExecute = false;
            std::uint64_t postRun = 0U;
            bool gateOk = false;
            if (!processCardStep(*step, requestEvent, request, state,
                                 profilePath, profile.source, log, reply,
                                 postExecute, postRun, gateOk))
            {
                ok = false;
                break;
            }
            if ((IBCS_CONTROL_ACTION_START == step->action) &&
                (IBCS_CONTROL_MODE_START_EXEC_TIMEOUT == step->mode) &&
                (!gateOk))
            {
                ok = false;
            }
            nextExpected = nextWireSeq(step->seq + 1U);
            const IBCS_STATUS_E sendStatus = sendControlReply(
                channel, requestEvent, reply, profile.source, log);
            if (IBCS_OK != sendStatus)
            {
                ok = false;
                break;
            }
            if (postExecute)
            {
                state.state = IBCS_CONTROL_STATE_RUNNING;
                state.run = postRun;
                state.pendingStart = false;
                state.pendingStartRun = 0U;
                writeCardState(log, "execute", requestEvent.op,
                               request.commandId, state, profile.source);
                writeCardState(log, "state", requestEvent.op, request.commandId,
                               state, profile.source);
            }
            if (step->seq == IBCS_CONTROL_S03_LAST_SEQ)
            {
                break;
            }
        }
        else
        {
            log.write("unexpected", request.commandId, requestEvent,
                      requestFrame.size(), 0, requestFrame, requestEvent.data);
            processGenericRequest(requestEvent, request, state, profile.source,
                                  log, reply);
            const IBCS_STATUS_E sendStatus = sendControlReply(
                channel, requestEvent, reply, profile.source, log);
            if (IBCS_OK != sendStatus)
            {
                ok = false;
                break;
            }
        }
    }
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (IBCS_OK != closeStatus)
    {
        ok = false;
    }
    if (ok)
    {
        std::cout << "[scenario_card] S03 ok requests=" << state.requestCount
                  << "\n";
    }
    log.close();
    return ok ? IBCS_CONTROL_EXIT_OK : IBCS_CONTROL_EXIT_FAIL;
}

/*
 * Function Name:    s06ReplyHook
 * Input:            context - IBCS_CONTROL_S06_SERVICE_T pointer;
 *                   request - complete parsed request frame bytes;
 *                   executing - true when invoked at execution time.
 * Output:           none
 * Returns:          Encoded control reply Event frame.
 * Description:      Build the S03 business reply for a delayed S06 peer
 *                   request and update its simulated service state.
 */
Bytes s06ReplyHook(void *context, const std::vector<std::uint8_t> &request,
                   bool executing)
{
    static_cast<void>(executing);
    if (nullptr == context)
    {
        return Bytes();
    }
    IBCS_CONTROL_S06_SERVICE_T &service =
        *static_cast<IBCS_CONTROL_S06_SERVICE_T *>(context);
    Event requestEvent{};
    if (!decode(request, requestEvent))
    {
        return Bytes();
    }
    IBCS_CONTROL_REQUEST_T requestPayload{};
    if ((requestEvent.kind != IBCS_SCENARIO_KIND_REQUEST) ||
        (requestEvent.instance != IBCS_CONTROL_INSTANCE) ||
        !decodeRequestPayload(requestEvent.data, requestPayload) ||
        (requestEvent.op != opForAction(requestPayload.action)))
    {
        return Bytes();
    }
    IBCS_CONTROL_REPLY_T reply{};
    reply.action = requestPayload.action;
    reply.commandId = requestEvent.seq;
    reply.instance = IBCS_CONTROL_INSTANCE;
    {
        std::lock_guard<std::mutex> lock(service.mutex);
        service.requestCount += 1U;
        if (IBCS_CONTROL_ACTION_START == requestPayload.action)
        {
            if (IBCS_CONTROL_STATE_IDLE == service.state)
            {
                service.state = IBCS_CONTROL_STATE_RUNNING;
                service.run = service.startRun;
                service.startCount += 1U;
                service.obsCounter += 1U;
                reply.result = IBCS_CONTROL_RESULT_OK;
                reply.state = IBCS_CONTROL_STATE_RUNNING;
                reply.run = service.run;
                reply.observedRun = service.run;
                reply.observedSeq = service.obsCounter;
            }
            else
            {
                reply.result = IBCS_CONTROL_RESULT_REJECTED;
                reply.state = service.state;
                reply.run = service.run;
            }
        }
        else if (IBCS_CONTROL_ACTION_QUERY == requestPayload.action)
        {
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = service.state;
            if (IBCS_CONTROL_STATE_RUNNING == service.state)
            {
                service.obsCounter += 1U;
                reply.run = service.run;
                reply.observedRun = service.run;
                reply.observedSeq = service.obsCounter;
            }
            else
            {
                reply.run = 0U;
            }
        }
        else if (IBCS_CONTROL_ACTION_STOP == requestPayload.action)
        {
            service.state = IBCS_CONTROL_STATE_IDLE;
            service.run = 0U;
            reply.result = IBCS_CONTROL_RESULT_OK;
            reply.state = IBCS_CONTROL_STATE_IDLE;
            reply.run = 0U;
        }
        else
        {
            reply.result = IBCS_CONTROL_RESULT_REJECTED;
            reply.state = service.state;
            reply.run = service.run;
        }
    }
    const Bytes payload = encodeReplyPayload(reply);
    const Event replyEvent = makeControlEvent(
        IBCS_SCENARIO_KIND_REPLY, reply.result, requestEvent.op,
        requestEvent.seq, reply.run, requestEvent.source, payload);
    return encode(replyEvent);
}

/*
 * Function Name:    peerEventName
 * Input:            kind - fixture event kind value.
 * Output:           none
 * Returns:          Stable operation label for the card event log.
 * Description:      Map a delay peer event kind to its record name.
 */
const char *peerEventName(std::uint32_t kind) noexcept
{
    if (IBCS_DELAY_PEER_EVENT_HANDSHAKE == kind)
    {
        return "peer_handshake";
    }
    if (IBCS_DELAY_PEER_EVENT_REQUEST == kind)
    {
        return "peer_request";
    }
    if (IBCS_DELAY_PEER_EVENT_EXECUTE == kind)
    {
        return "peer_execute";
    }
    if (IBCS_DELAY_PEER_EVENT_REPLY == kind)
    {
        return "peer_reply";
    }
    if (IBCS_DELAY_PEER_EVENT_OLD_CLOSED == kind)
    {
        return "peer_old_closed";
    }
    if (IBCS_DELAY_PEER_EVENT_AWAIT_RECEIVE == kind)
    {
        return "peer_await_receive";
    }
    if (IBCS_DELAY_PEER_EVENT_BUFFERED == kind)
    {
        return "peer_buffered";
    }
    return "peer_unknown";
}

/*
 * Function Name:    logPeerReport
 * Input:            log - card endpoint event recorder;
 *                   report - fixture report snapshot to record;
 *                   profile - shared profile with source identifier.
 * Output:           log - one record per fixture event appended in order.
 * Returns:          none
 * Description:      Translate the ordered dual-connection fixture trace
 *                   into card event records for S06 evidence.
 */
void logPeerReport(IBCS_SCENARIO_EVENT_LOG_T &log,
                   const IBCS_DELAY_PEER_REPORT_T &report)
{
    for (std::size_t i = 0U; i < report.events.size(); ++i)
    {
        const IBCS_DELAY_PEER_EVENT_T &event = report.events[i];
        Event decoded{};
        const bool valid =
            (!event.payload.empty()) && decode(event.payload, decoded);
        const Event logged = valid ? decoded : Event{};
        const Bytes data = valid ? decoded.data : Bytes();
        const std::string operation = std::string(peerEventName(event.kind)) +
                                      "_c" + std::to_string(event.connection);
        log.write(operation, static_cast<std::uint64_t>(i), logged,
                  static_cast<std::uint64_t>(event.payload.size()),
                  static_cast<std::int64_t>(event.outcome), event.payload,
                  data);
    }
}

/*
 * Function Name:    logS06ServiceState
 * Input:            log - card endpoint event recorder;
 *                   phase - one-based S06 phase number;
 *                   service - timing fixture service state to snapshot;
 *                   source - observation source identifier.
 * Output:           log - one service snapshot record appended.
 * Returns:          none
 * Description:      Record the final true service state of one S06 phase.
 */
void logS06ServiceState(IBCS_SCENARIO_EVENT_LOG_T &log, std::uint64_t phase,
                        IBCS_CONTROL_S06_SERVICE_T &service,
                        std::uint64_t source)
{
    IBCS_CONTROL_SERVICE_T snapshot{};
    snapshot.state = IBCS_CONTROL_STATE_UNKNOWN;
    snapshot.flags = 0U;
    snapshot.instance = IBCS_CONTROL_INSTANCE;
    {
        std::lock_guard<std::mutex> lock(service.mutex);
        snapshot.state = service.state;
        snapshot.instance = service.instance;
        snapshot.run = service.run;
        snapshot.pendingRun = 0U;
        snapshot.requestCount = service.requestCount;
        snapshot.startCount = service.startCount;
    }
    const Bytes payload = encodeServicePayload(snapshot);
    const Event event =
        makeControlEvent(IBCS_CONTROL_KIND_SERVICE, snapshot.state, 0U, phase,
                         snapshot.run, source, payload);
    log.write("state", phase, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    waitFinalPeerExchange
 * Input:            peer - timing fixture instance to inspect;
 *                   finalSeq - final scripted request sequence number;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True when finalSeq request and reply were parsed.
 * Description:      Poll the fixture report until the final scripted
 *                   request and its reply appear so card shutdown cannot
 *                   cut off the reply write.
 */
bool waitFinalPeerExchange(IBCS_DELAY_PEER_T &peer, std::uint64_t finalSeq,
                           std::uint32_t timeoutMs)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        IBCS_DELAY_PEER_REPORT_T report{};
        peer.report(report);
        bool sawRequest = false;
        bool sawReply = false;
        for (std::size_t i = 0U; i < report.events.size(); ++i)
        {
            const IBCS_DELAY_PEER_EVENT_T &event = report.events[i];
            if (!event.payload.empty())
            {
                Event parsed{};
                if (decode(event.payload, parsed) && (parsed.seq == finalSeq))
                {
                    if (parsed.kind == IBCS_SCENARIO_KIND_REQUEST)
                    {
                        sawRequest = true;
                    }
                    else if (parsed.kind == IBCS_SCENARIO_KIND_REPLY)
                    {
                        sawReply = true;
                    }
                }
            }
        }
        if (sawRequest && sawReply)
        {
            return true;
        }
        std::this_thread::sleep_for(
            std::chrono::milliseconds(IBCS_CONTROL_POLL_SLICE_MS));
    }
    return false;
}

/*
 * Function Name:    logPhaseEvent
 * Input:            log - card endpoint event recorder;
 *                   operation - phase or marker operation label;
 *                   index - one-based phase index;
 *                   status - record status code;
 *                   source - observation source identifier.
 * Output:           log - one phase control record appended.
 * Returns:          none
 * Description:      Mark S06 phase boundaries and marker writes in the
 *                   card event file.
 */
void logPhaseEvent(IBCS_SCENARIO_EVENT_LOG_T &log, const char *operation,
                   std::uint64_t index, std::int64_t status,
                   std::uint64_t source)
{
    const Event event = makeControlEvent(IBCS_CONTROL_KIND_SERVICE, 0U, 0U,
                                         index, 0U, source, Bytes());
    log.write(operation, index, event, 0U, status, Bytes(), Bytes());
}

/*
 * Function Name:    runControlS06Card
 * Input:            profilePath - shared profile path;
 *                   profile - validated S06 profile;
 *                   jobEndpoint - late-request peer endpoint;
 *                   resultEndpoint - late-reply peer endpoint.
 * Output:           card event file, ready and sync markers.
 * Returns:          Zero when both timing phases completed.
 * Description:      Run two T016 delay-logic peers with business reply
 *                   hooks for S06 late request and late reply subcases.
 */
int runControlS06Card(const std::string &profilePath,
                      const IBCS_SCENARIO_PROFILE_T &profile,
                      const std::string &jobEndpoint,
                      const std::string &resultEndpoint)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    if (!log.open(profilePath + ".card.events", "card", profile.caseName,
                  error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);
    const std::uint16_t jobPort = parseLoopbackPort(jobEndpoint);
    const std::uint16_t resultPort = parseLoopbackPort(resultEndpoint);
    if ((0U == jobPort) || (0U == resultPort))
    {
        std::cerr << "[scenario_card] invalid S06 peer endpoints\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    IBCS_CONTROL_S06_SERVICE_T requestService{};
    requestService.state = IBCS_CONTROL_STATE_IDLE;
    requestService.instance = IBCS_CONTROL_INSTANCE;
    requestService.run = 0U;
    requestService.startRun = IBCS_CONTROL_S06_RUN_REQUEST;
    requestService.obsBase = IBCS_CONTROL_S06_OBS_BASE_REQUEST;
    requestService.obsCounter = IBCS_CONTROL_S06_OBS_BASE_REQUEST;
    requestService.requestCount = 0U;
    requestService.startCount = 0U;
    IBCS_CONTROL_S06_SERVICE_T replyService{};
    replyService.state = IBCS_CONTROL_STATE_IDLE;
    replyService.instance = IBCS_CONTROL_INSTANCE;
    replyService.run = 0U;
    replyService.startRun = IBCS_CONTROL_S06_RUN_REPLY;
    replyService.obsBase = IBCS_CONTROL_S06_OBS_BASE_REPLY;
    replyService.obsCounter = IBCS_CONTROL_S06_OBS_BASE_REPLY;
    replyService.requestCount = 0U;
    replyService.startCount = 0U;
    IBCS_DELAY_PEER_T requestPeer{};
    IBCS_DELAY_PEER_T replyPeer{};
    requestPeer.setReplyHandler(&s06ReplyHook, &requestService);
    replyPeer.setReplyHandler(&s06ReplyHook, &replyService);
    std::string boundJob;
    std::string boundResult;
    if (!requestPeer.startOnPort(IBCS_DELAY_PEER_HOLD_REQUEST, jobPort,
                                 boundJob) ||
        !replyPeer.startOnPort(IBCS_DELAY_PEER_HOLD_REPLY, resultPort,
                               boundResult))
    {
        std::cerr << "[scenario_card] cannot bind S06 peer ports\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    Event contextEvent =
        makeControlEvent(0U, 0U, 0U, 0U, 0U, profile.source, Bytes());
    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeMarkerFile(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        requestPeer.stop();
        replyPeer.stop();
        std::cerr << "[scenario_card] cannot write ready marker\n";
        return IBCS_CONTROL_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << profile.caseName
              << " job=" << boundJob << " result=" << boundResult << std::endl;
    bool ok = true;
    IBCS_DELAY_PEER_REPORT_T reportOne{};
    IBCS_DELAY_PEER_REPORT_T reportTwo{};
    logPhaseEvent(log, "phase", 1U, 0, profile.source);
    if (!requestPeer.waitBufferedFirst(IBCS_CONTROL_PEER_WAIT_MS) ||
        !requestPeer.waitRequests(1U, IBCS_CONTROL_PEER_WAIT_MS) ||
        !requestPeer.waitReplies(1U, IBCS_CONTROL_PEER_WAIT_MS))
    {
        ok = false;
    }
    if (ok && (!requestPeer.releaseHeldRequest() ||
               !requestPeer.waitExecutionsA(1U, IBCS_CONTROL_PEER_WAIT_MS) ||
               !requestPeer.waitReplies(2U, IBCS_CONTROL_PEER_WAIT_MS)))
    {
        ok = false;
    }
    const std::string phaseOneMarker = profilePath + ".s06.phase1.released";
    const bool markerOne = ok ? writeMarkerFile(phaseOneMarker) : false;
    logPhaseEvent(log, "marker", 1U, markerOne ? 0 : -1, profile.source);
    if (ok && (!markerOne || !waitFinalPeerExchange(requestPeer, 5U,
                                                    IBCS_CONTROL_PEER_WAIT_MS)))
    {
        ok = false;
    }
    requestPeer.report(reportOne);
    logPeerReport(log, reportOne);
    logS06ServiceState(log, 1U, requestService, profile.source);
    if (ok)
    {
        logPhaseEvent(log, "phase", 2U, 0, profile.source);
        if (!replyPeer.waitExecutionsA(1U, IBCS_CONTROL_PEER_WAIT_MS) ||
            !replyPeer.waitOldConnectionClosed(IBCS_CONTROL_PEER_WAIT_MS) ||
            !replyPeer.releaseFirstReply() ||
            !replyPeer.waitFirstReplySent(IBCS_CONTROL_PEER_WAIT_MS) ||
            !replyPeer.waitAwaitingReceive(IBCS_CONTROL_PEER_WAIT_MS))
        {
            ok = false;
        }
        const std::string phaseTwoMarker =
            profilePath + ".s06.phase2.reply_done";
        const bool markerTwo = ok ? writeMarkerFile(phaseTwoMarker) : false;
        logPhaseEvent(log, "marker", 2U, markerTwo ? 0 : -1, profile.source);
        if (ok && (!markerTwo || !waitFinalPeerExchange(
                                     replyPeer, 9U, IBCS_CONTROL_PEER_WAIT_MS)))
        {
            ok = false;
        }
        replyPeer.report(reportTwo);
        logPeerReport(log, reportTwo);
        logS06ServiceState(log, 2U, replyService, profile.source);
        if (ok)
        {
            const bool doneSeen = waitMarkerFile(profilePath + ".s06.host.done",
                                                 IBCS_CONTROL_MARKER_WAIT_MS);
            logPhaseEvent(log, "wait", 0U, doneSeen ? 0 : -1, profile.source);
            if (!doneSeen)
            {
                ok = false;
            }
        }
    }
    requestPeer.stop();
    replyPeer.stop();
    logPhaseEvent(log, "finish", 0U, ok ? 0 : -1, profile.source);
    if (ok)
    {
        std::cout << "[scenario_card] S06 ok requests="
                  << (requestService.requestCount + replyService.requestCount)
                  << "\n";
    }
    log.close();
    return ok ? IBCS_CONTROL_EXIT_OK : IBCS_CONTROL_EXIT_FAIL;
}
}  // namespace

/*
 * Function Name:    runControlHost
 * Input:            caseName - scenario case label S03 or S06;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated control profile.
 * Output:           event file, marker sync files and diagnostics.
 * Returns:          Zero when the scripted host run completed and closed.
 * Description:      Dispatch S03 or S06 host application fixture runs.
 */
int runControlHost(const std::string &caseName, const std::string &jobEndpoint,
                   const std::string &resultEndpoint,
                   const std::string &profilePath,
                   const IBCS_SCENARIO_PROFILE_T &profile)
{
    if ((caseName == "S03") && (profile.caseName == "S03"))
    {
        static_cast<void>(resultEndpoint);
        return runControlS03Host(profilePath, profile, jobEndpoint);
    }
    if ((caseName == "S06") && (profile.caseName == "S06"))
    {
        return runControlS06Host(profilePath, profile, jobEndpoint,
                                 resultEndpoint);
    }
    std::cerr << "[scenario_host] control case mismatch\n";
    return IBCS_CONTROL_EXIT_FAIL;
}

/*
 * Function Name:    runControlCard
 * Input:            caseName - scenario case label S03 or S06;
 *                   jobEndpoint - card-side JOB endpoint;
 *                   resultEndpoint - card-side RESULT endpoint;
 *                   profilePath - shared profile path;
 *                   profile - validated control profile.
 * Output:           event file, ready marker and diagnostics.
 * Returns:          Zero when every scripted request was answered.
 * Description:      Dispatch S03 card service or S06 timing fixture runs.
 */
int runControlCard(const std::string &caseName, const std::string &jobEndpoint,
                   const std::string &resultEndpoint,
                   const std::string &profilePath,
                   const IBCS_SCENARIO_PROFILE_T &profile)
{
    if ((caseName == "S03") && (profile.caseName == "S03"))
    {
        static_cast<void>(resultEndpoint);
        return runControlS03Card(profilePath, profile, jobEndpoint);
    }
    if ((caseName == "S06") && (profile.caseName == "S06"))
    {
        return runControlS06Card(profilePath, profile, jobEndpoint,
                                 resultEndpoint);
    }
    std::cerr << "[scenario_card] control case mismatch\n";
    return IBCS_CONTROL_EXIT_FAIL;
}

namespace
{
/* Fixed byte offsets inside the S08 control request payload. */
constexpr std::size_t IBCS_CONTROL_S08_OFF_VERSION = 0U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_ACTION = 1U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_MODE = 2U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_RESERVED = 3U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_COMMAND = 4U;
/* Fixed byte offsets inside the S08 control reply payload. */
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_RESULT = 1U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_ACTION = 2U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_STATE = 3U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_READY = 4U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_RESERVED = 5U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_COMMAND = 8U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_INSTANCE = 16U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_RUN = 24U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_OWNER = 32U;
constexpr std::size_t IBCS_CONTROL_S08_OFF_REPLY_TAIL = 40U;
/* Valid S08 action bytes. */
constexpr std::uint8_t IBCS_CONTROL_S08_ACTION_START = 1U;
constexpr std::uint8_t IBCS_CONTROL_S08_ACTION_QUERY = 2U;
}  // namespace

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
                       std::uint64_t commandId)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_S08_REQUEST_BYTES));
    out.push_back(1U);
    out.push_back(action);
    out.push_back(mode);
    out.push_back(0U);
    appendU64(commandId, out);
    return out;
}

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
                      std::uint8_t &mode, std::uint64_t &commandId)
{
    if (data.size() != static_cast<std::size_t>(IBCS_CONTROL_S08_REQUEST_BYTES))
    {
        return false;
    }
    if ((data[IBCS_CONTROL_S08_OFF_VERSION] != 1U) ||
        (data[IBCS_CONTROL_S08_OFF_RESERVED] != 0U))
    {
        return false;
    }
    const std::uint8_t decodedAction = data[IBCS_CONTROL_S08_OFF_ACTION];
    const std::uint8_t decodedMode = data[IBCS_CONTROL_S08_OFF_MODE];
    if ((decodedAction != IBCS_CONTROL_S08_ACTION_START) &&
        (decodedAction != IBCS_CONTROL_S08_ACTION_QUERY))
    {
        return false;
    }
    if ((decodedMode != 0U) &&
        (decodedMode != IBCS_CONTROL_S08_MODE_EXEC_EXIT) &&
        (decodedMode != IBCS_CONTROL_S08_MODE_SILENT))
    {
        return false;
    }
    action = decodedAction;
    mode = decodedMode;
    commandId = readU64(data, IBCS_CONTROL_S08_OFF_COMMAND);
    return true;
}

/*
 * Function Name:    encodeS08Reply
 * Input:            reply - S08 control reply fields.
 * Output:           none
 * Returns:          Forty-eight network-order reply payload bytes.
 * Description:      Encode one test-only S08 control reply payload.
 */
Bytes encodeS08Reply(const IBCS_CONTROL_S08_REPLY_T &reply)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_CONTROL_S08_REPLY_BYTES));
    out.push_back(1U);
    out.push_back(reply.result);
    out.push_back(reply.action);
    out.push_back(reply.state);
    out.push_back(reply.ready);
    out.push_back(0U);
    out.push_back(0U);
    out.push_back(0U);
    appendU64(reply.commandId, out);
    appendU64(reply.instance, out);
    appendU64(reply.run, out);
    appendU64(reply.owner, out);
    appendU64(0U, out);
    return out;
}

/*
 * Function Name:    decodeS08Reply
 * Input:            data - candidate reply payload bytes.
 * Output:           reply - decoded reply fields on success.
 * Returns:          True when version, action, result and state are valid.
 * Description:      Validate and decode one S08 control reply payload.
 */
bool decodeS08Reply(const Bytes &data, IBCS_CONTROL_S08_REPLY_T &reply)
{
    if (data.size() != static_cast<std::size_t>(IBCS_CONTROL_S08_REPLY_BYTES))
    {
        return false;
    }
    const std::uint8_t version = data[IBCS_CONTROL_S08_OFF_VERSION];
    const std::uint8_t result = data[IBCS_CONTROL_S08_OFF_REPLY_RESULT];
    const std::uint8_t action = data[IBCS_CONTROL_S08_OFF_REPLY_ACTION];
    const std::uint8_t state = data[IBCS_CONTROL_S08_OFF_REPLY_STATE];
    const std::uint8_t ready = data[IBCS_CONTROL_S08_OFF_REPLY_READY];
    bool reservedZero = true;
    for (std::size_t i = 0U; i < 3U; ++i)
    {
        if (data[IBCS_CONTROL_S08_OFF_REPLY_RESERVED + i] != 0U)
        {
            reservedZero = false;
        }
    }
    const std::uint64_t tail = readU64(data, IBCS_CONTROL_S08_OFF_REPLY_TAIL);
    const bool resultValid = (result == IBCS_CONTROL_RESULT_OK) ||
                             (result == IBCS_CONTROL_RESULT_ACCEPTED) ||
                             (result == IBCS_CONTROL_RESULT_REJECTED);
    const bool actionValid = (action == IBCS_CONTROL_S08_ACTION_START) ||
                             (action == IBCS_CONTROL_S08_ACTION_QUERY);
    const bool stateValid = (state <= IBCS_CONTROL_STATE_STOPPING) ||
                            (state == IBCS_CONTROL_S08_STATE_NOT_READY);
    if ((version != 1U) || !reservedZero || (tail != 0U) || !resultValid ||
        !actionValid || !stateValid || (ready > 1U))
    {
        return false;
    }
    IBCS_CONTROL_S08_REPLY_T decoded{};
    decoded.result = result;
    decoded.action = action;
    decoded.state = state;
    decoded.ready = ready;
    decoded.commandId = readU64(data, IBCS_CONTROL_S08_OFF_REPLY_COMMAND);
    decoded.instance = readU64(data, IBCS_CONTROL_S08_OFF_REPLY_INSTANCE);
    decoded.run = readU64(data, IBCS_CONTROL_S08_OFF_REPLY_RUN);
    decoded.owner = readU64(data, IBCS_CONTROL_S08_OFF_REPLY_OWNER);
    reply = decoded;
    return true;
}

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
                 std::uint64_t expectedRun, std::uint64_t expectedOwner)
{
    host = {};
    host.initialInstance = initialInstance;
    host.serviceInstance = initialInstance;
    host.newInstance = 0U;
    host.serviceState = IBCS_CONTROL_STATE_UNKNOWN;
    host.ready = 0U;
    host.serviceRun = 0U;
    host.serviceOwner = 0U;
    host.discovered = false;
    host.recovered = false;
    host.pendingStart = false;
    host.resultUnknown = false;
    host.expectedRun = expectedRun;
    host.expectedOwner = expectedOwner;
    host.discoverReason = IBCS_CONTROL_S08_DISCOVER_NONE;
    host.discoveryInstance = 0U;
    host.replayCount = 0U;
    host.autoStartCount = 0U;
    host.conflictingStartAttempts = 0U;
    host.queryCount = 0U;
    host.queryTimeoutCount = 0U;
}

/*
 * Function Name:    s08ApplyStartReply
 * Input:            host - host state updated in place;
 *                   reply - decoded START reply from the old instance.
 * Output:           host - active batch and ownership updated on success.
 * Returns:          True when the START reply matches the scripted batch.
 * Description:      Record a confirmed old-instance START before restart.
 */
bool s08ApplyStartReply(IBCS_CONTROL_S08_HOST_T &host,
                        const IBCS_CONTROL_S08_REPLY_T &reply)
{
    const bool valid =
        (reply.result == IBCS_CONTROL_RESULT_OK) &&
        (reply.action == IBCS_CONTROL_S08_ACTION_START) &&
        (reply.instance == host.initialInstance) && (reply.ready == 1U) &&
        (reply.state == IBCS_CONTROL_STATE_RUNNING) &&
        (reply.run == host.expectedRun) && (reply.owner == host.expectedOwner);
    if (!valid)
    {
        return false;
    }
    host.serviceInstance = reply.instance;
    host.serviceState = reply.state;
    host.ready = reply.ready;
    host.serviceRun = reply.run;
    host.serviceOwner = reply.owner;
    host.discovered = false;
    host.recovered = false;
    host.pendingStart = false;
    host.resultUnknown = false;
    return true;
}

/*
 * Function Name:    s08ApplyStartTimeout
 * Input:            host - host state updated in place.
 * Output:           host - discovery, pending and unknown flags updated.
 * Returns:          none
 * Description:      Treat a committed START timeout as discovery and keep
 *                   the old operation outcome unknown.
 */
void s08ApplyStartTimeout(IBCS_CONTROL_S08_HOST_T &host)
{
    host.discovered = true;
    host.discoverReason = IBCS_CONTROL_S08_DISCOVER_START_TIMEOUT;
    host.discoveryInstance = 0U;
    host.recovered = false;
    host.pendingStart = true;
    host.resultUnknown = true;
    host.serviceState = IBCS_CONTROL_STATE_UNKNOWN;
    host.ready = 0U;
    host.serviceRun = 0U;
    host.serviceOwner = 0U;
}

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
                       std::uint64_t observedInstance, std::uint8_t reason)
{
    host.discovered = true;
    host.discoverReason = reason;
    host.discoveryInstance = observedInstance;
    host.recovered = false;
    host.serviceState = IBCS_CONTROL_STATE_UNKNOWN;
    host.ready = 0U;
    host.serviceRun = 0U;
    host.serviceOwner = 0U;
    if (observedInstance != 0U)
    {
        host.newInstance = observedInstance;
        host.serviceInstance = observedInstance;
    }
}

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
    IBCS_CONTROL_S08_HOST_T &host, const IBCS_CONTROL_S08_REPLY_T &reply)
{
    if (reply.action != IBCS_CONTROL_S08_ACTION_QUERY)
    {
        return IBCS_CONTROL_S08_QUERY_REPLY_MISMATCH;
    }
    if (reply.result != IBCS_CONTROL_RESULT_OK)
    {
        return IBCS_CONTROL_S08_QUERY_RESULT_ERROR;
    }
    if ((reply.instance == host.initialInstance) ||
        ((host.newInstance != 0U) && (reply.instance != host.newInstance)))
    {
        host.recovered = false;
        return IBCS_CONTROL_S08_QUERY_INSTANCE_MISMATCH;
    }
    host.newInstance = reply.instance;
    host.serviceInstance = reply.instance;
    host.serviceState = reply.state;
    host.ready = reply.ready;
    host.serviceRun = reply.run;
    host.serviceOwner = reply.owner;
    host.recovered = false;
    if ((reply.ready == 0U) ||
        (reply.state == IBCS_CONTROL_S08_STATE_NOT_READY))
    {
        return IBCS_CONTROL_S08_QUERY_NOT_READY;
    }
    if (reply.state == IBCS_CONTROL_STATE_IDLE)
    {
        return IBCS_CONTROL_S08_QUERY_IDLE_UNKNOWN;
    }
    if (reply.state != IBCS_CONTROL_STATE_RUNNING)
    {
        return IBCS_CONTROL_S08_QUERY_NOT_READY;
    }
    if (reply.run != host.expectedRun)
    {
        return IBCS_CONTROL_S08_QUERY_BATCH_MISMATCH;
    }
    if (reply.owner != host.expectedOwner)
    {
        return IBCS_CONTROL_S08_QUERY_OWNER_MISMATCH;
    }
    host.recovered = true;
    return IBCS_CONTROL_S08_QUERY_VERIFIED;
}

}  // namespace ibcstest
