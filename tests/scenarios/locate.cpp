/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        locate.cpp
 * Author:      IBCS Team
 * Description: Test-only S01 single localization host and card fixture.
 * History:     2026-12-23  T019  initial S01 fixture.
 **********************************************************************/
/*
 * Business messages and capture evidence are test-fixture constructs only;
 * they are carried inside scenario Event payloads and never enter the IBCS
 * interface or wire protocol (R-29).
 */
#include "locate.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "ibcs.h"

namespace ibcstest
{
namespace
{
/* Process exit codes returned by the S01 fixture runners. */
constexpr int IBCS_LOCATE_EXIT_OK = 0;
constexpr int IBCS_LOCATE_EXIT_FAIL = 1;
/* Payload format version written by every S01 business message. */
constexpr std::uint8_t IBCS_LOCATE_PAYLOAD_VERSION = 1U;
/* Byte lengths and bit widths used by network-order field helpers. */
constexpr std::uint32_t IBCS_LOCATE_U32_BYTES = 4U;
constexpr std::uint32_t IBCS_LOCATE_U64_BYTES = 8U;
constexpr std::uint32_t IBCS_LOCATE_BYTE_BITS = 8U;
constexpr std::uint32_t IBCS_LOCATE_BYTE_MASK = 0xFFU;
/* Fixed payload field offsets for the S01 fixture messages. */
constexpr std::size_t IBCS_LOCATE_OFF_VERSION = 0U;
constexpr std::size_t IBCS_LOCATE_OFF_STATUS = 1U;
constexpr std::size_t IBCS_LOCATE_OFF_POLICY = 1U;
constexpr std::size_t IBCS_LOCATE_OFF_REPLY_POLICY = 2U;
constexpr std::size_t IBCS_LOCATE_OFF_INJECTION = 2U;
constexpr std::size_t IBCS_LOCATE_OFF_RESERVED = 3U;
constexpr std::size_t IBCS_LOCATE_OFF_FLAGS = 3U;
constexpr std::size_t IBCS_LOCATE_OFF_ARTIFACT = 4U;
constexpr std::size_t IBCS_LOCATE_OFF_OBS_SEQ = 12U;
constexpr std::size_t IBCS_LOCATE_OFF_TRIGGER_TICK = 20U;
constexpr std::size_t IBCS_LOCATE_OFF_CAPTURE_TICK = 28U;
constexpr std::size_t IBCS_LOCATE_OFF_REPLY_MARKER = 36U;
constexpr std::size_t IBCS_LOCATE_OFF_TARGET_COUNT = 44U;
/* Qualification result value distinct from rejection reason values. */
constexpr std::uint8_t IBCS_LOCATE_QUALIFY_OK = 0U;

/* Host request payload carried in Event.data for one S01 call. */
struct IBCS_LOCATE_REQUEST_T
{
    std::uint8_t policy;    /* Capture policy byte. */
    std::uint8_t injection; /* Card injection mode byte. */
    std::uint64_t artifact; /* Current workpiece artifact identifier. */
};

/* Card reply payload carried in Event.data for one S01 call. */
struct IBCS_LOCATE_REPLY_T
{
    std::uint8_t ok;                    /* One when business status is OK. */
    std::uint8_t policy;                /* Echoed request policy byte. */
    std::uint8_t flags;                 /* Observation validity flags. */
    std::uint64_t artifact;             /* Observation or request artifact. */
    std::uint64_t observationSeq;       /* Selected frame sequence or zero. */
    std::uint64_t triggerTick;          /* Trigger boundary on capture clock. */
    std::uint64_t captureTick;          /* Selected capture time or zero. */
    std::uint64_t captureMarker;        /* Trigger marker or zero. */
    std::vector<std::uint64_t> targets; /* Selected target identifiers. */
};

/* Observation metadata logged by the card fixture for every candidate. */
struct IBCS_LOCATE_OBSERVATION_T
{
    std::uint8_t origin;                /* Cache, stream or trigger origin. */
    std::uint8_t flags;                 /* History and inference flags. */
    std::uint64_t artifact;             /* Observation artifact identifier. */
    std::uint64_t frameSeq;             /* Observation frame sequence number. */
    std::uint64_t captureTick;          /* Capture time on shared clock. */
    std::uint64_t triggerMarker;        /* Reliable trigger token or zero. */
    std::uint64_t inferenceTick;        /* Inference completion clock tick. */
    std::vector<std::uint64_t> targets; /* Observation targets. */
};

/* Trigger boundary payload logged by the card fixture. */
struct IBCS_LOCATE_TRIGGER_T
{
    std::uint8_t policy;        /* Request policy byte. */
    std::uint8_t injection;     /* Card injection mode byte. */
    std::uint64_t artifact;     /* Request artifact identifier. */
    std::uint64_t triggerTick;  /* Trigger boundary capture tick. */
    std::uint64_t triggerToken; /* Reliable token for triggered capture. */
};

/* Host decision payload logged after evaluating one reply. */
struct IBCS_LOCATE_DECISION_T
{
    std::uint8_t adopt;                 /* One when host accepts the result. */
    std::uint8_t reason;                /* Host decision reason code. */
    std::uint8_t policy;                /* Request policy byte. */
    std::uint64_t requestOp;            /* Request operation identifier. */
    std::uint64_t replyOp;              /* Reply operation identifier. */
    std::uint64_t requestArtifact;      /* Artifact requested by the host. */
    std::uint64_t currentArtifact;      /* Host artifact at decision time. */
    std::uint64_t replyArtifact;        /* Artifact reported by the card. */
    std::uint64_t observationSeq;       /* Reply observation sequence. */
    std::uint64_t triggerTick;          /* Reply trigger boundary tick. */
    std::uint64_t captureTick;          /* Reply capture time tick. */
    std::uint64_t captureMarker;        /* Reply trigger marker. */
    std::vector<std::uint64_t> targets; /* Resulting pose targets. */
};

/* Per-run card capture pipeline simulation state. */
struct IBCS_LOCATE_CARD_STATE_T
{
    std::uint64_t clock;             /* Shared logical capture clock. */
    std::uint64_t nextFrameSeq;      /* Next generated frame sequence. */
    IBCS_LOCATE_OBSERVATION_T cache; /* Pre-trigger cached observation. */
};

/* Per-run host pose and workpiece artifact state. */
struct IBCS_LOCATE_HOST_STATE_T
{
    std::uint64_t currentArtifact;          /* Current workpiece identifier. */
    std::vector<std::uint64_t> poseTargets; /* Last adopted pose targets. */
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
    for (std::uint32_t i = 0U; i < IBCS_LOCATE_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_LOCATE_U32_BYTES - 1U - i) * IBCS_LOCATE_BYTE_BITS;
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_LOCATE_BYTE_MASK));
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
    for (std::uint32_t i = 0U; i < IBCS_LOCATE_U64_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_LOCATE_U64_BYTES - 1U - i) * IBCS_LOCATE_BYTE_BITS;
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_LOCATE_BYTE_MASK));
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
    for (std::uint32_t i = 0U; i < IBCS_LOCATE_U32_BYTES; ++i)
    {
        value = (value << IBCS_LOCATE_BYTE_BITS) |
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
    for (std::uint32_t i = 0U; i < IBCS_LOCATE_U64_BYTES; ++i)
    {
        value = (value << IBCS_LOCATE_BYTE_BITS) |
                static_cast<std::uint64_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    encodeRequestPayload
 * Input:            request - host request fields to serialize.
 * Output:           none
 * Returns:          Twelve-byte network-order request payload.
 * Description:      Serialize one S01 host request business payload.
 */
Bytes encodeRequestPayload(const IBCS_LOCATE_REQUEST_T &request)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_REQUEST_PAYLOAD_BYTES));
    out.push_back(IBCS_LOCATE_PAYLOAD_VERSION);
    out.push_back(request.policy);
    out.push_back(request.injection);
    out.push_back(0U);
    appendU64(request.artifact, out);
    return out;
}

/*
 * Function Name:    decodeRequestPayload
 * Input:            data - candidate request payload bytes.
 * Output:           request - decoded request fields on success.
 * Returns:          True when length, version and field ranges match.
 * Description:      Validate and decode one S01 request payload.
 */
bool decodeRequestPayload(const Bytes &data, IBCS_LOCATE_REQUEST_T &request)
{
    if (data.size() !=
        static_cast<std::size_t>(IBCS_LOCATE_REQUEST_PAYLOAD_BYTES))
    {
        return false;
    }
    if (data[IBCS_LOCATE_OFF_VERSION] != IBCS_LOCATE_PAYLOAD_VERSION)
    {
        return false;
    }
    const std::uint8_t policy = data[IBCS_LOCATE_OFF_POLICY];
    const std::uint8_t injection = data[IBCS_LOCATE_OFF_INJECTION];
    if ((policy > IBCS_LOCATE_POLICY_ALLOW_HISTORY) ||
        (injection <
         static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_CACHE_ONLY)) ||
        (injection >
         static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_INFERENCE_FAILED)) ||
        (data[IBCS_LOCATE_OFF_RESERVED] != 0U))
    {
        return false;
    }
    request.policy = policy;
    request.injection = injection;
    request.artifact = readU64(data, IBCS_LOCATE_OFF_ARTIFACT);
    return true;
}

/*
 * Function Name:    encodeReplyPayload
 * Input:            reply - card reply fields and targets to serialize.
 * Output:           none
 * Returns:          Fixed 48-byte header plus target identifiers.
 * Description:      Serialize one S01 card reply business payload.
 */
Bytes encodeReplyPayload(const IBCS_LOCATE_REPLY_T &reply)
{
    if (reply.targets.size() >
        static_cast<std::size_t>(IBCS_LOCATE_MAX_TARGETS))
    {
        return Bytes();
    }
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_REPLY_FIXED_BYTES) +
                (reply.targets.size() * 8U));
    out.push_back(IBCS_LOCATE_PAYLOAD_VERSION);
    out.push_back(reply.ok);
    out.push_back(reply.policy);
    out.push_back(reply.flags);
    appendU64(reply.artifact, out);
    appendU64(reply.observationSeq, out);
    appendU64(reply.triggerTick, out);
    appendU64(reply.captureTick, out);
    appendU64(reply.captureMarker, out);
    appendU32(static_cast<std::uint32_t>(reply.targets.size()), out);
    for (std::size_t i = 0U; i < reply.targets.size(); ++i)
    {
        appendU64(reply.targets[i], out);
    }
    return out;
}

/*
 * Function Name:    decodeReplyPayload
 * Input:            data - candidate card reply payload bytes.
 * Output:           reply - decoded reply fields on success.
 * Returns:          True when fixed header and target count match.
 * Description:      Validate and decode one S01 reply business payload.
 */
bool decodeReplyPayload(const Bytes &data, IBCS_LOCATE_REPLY_T &reply)
{
    if (data.size() < static_cast<std::size_t>(IBCS_LOCATE_REPLY_FIXED_BYTES))
    {
        return false;
    }
    if (data[IBCS_LOCATE_OFF_VERSION] != IBCS_LOCATE_PAYLOAD_VERSION)
    {
        return false;
    }
    const std::uint32_t count = readU32(data, IBCS_LOCATE_OFF_TARGET_COUNT);
    if ((count > IBCS_LOCATE_MAX_TARGETS) ||
        (data.size() !=
         (static_cast<std::size_t>(IBCS_LOCATE_REPLY_FIXED_BYTES) +
          (static_cast<std::size_t>(count) * 8U))))
    {
        return false;
    }
    if ((data[IBCS_LOCATE_OFF_FLAGS] &
         static_cast<std::uint8_t>(~IBCS_LOCATE_FLAG_VALID_HISTORY)) != 0U)
    {
        return false;
    }
    IBCS_LOCATE_REPLY_T parsed{};
    parsed.ok = data[IBCS_LOCATE_OFF_STATUS];
    parsed.policy = data[IBCS_LOCATE_OFF_REPLY_POLICY];
    parsed.flags = data[IBCS_LOCATE_OFF_FLAGS];
    parsed.artifact = readU64(data, IBCS_LOCATE_OFF_ARTIFACT);
    parsed.observationSeq = readU64(data, IBCS_LOCATE_OFF_OBS_SEQ);
    parsed.triggerTick = readU64(data, IBCS_LOCATE_OFF_TRIGGER_TICK);
    parsed.captureTick = readU64(data, IBCS_LOCATE_OFF_CAPTURE_TICK);
    parsed.captureMarker = readU64(data, IBCS_LOCATE_OFF_REPLY_MARKER);
    for (std::uint32_t i = 0U; i < count; ++i)
    {
        const std::size_t offset =
            static_cast<std::size_t>(IBCS_LOCATE_REPLY_FIXED_BYTES) +
            (static_cast<std::size_t>(i) * 8U);
        parsed.targets.push_back(readU64(data, offset));
    }
    reply = std::move(parsed);
    return true;
}

/*
 * Function Name:    encodeObservationPayload
 * Input:            obs - observation metadata and targets to encode.
 * Output:           none
 * Returns:          Fixed 48-byte header plus target identifiers.
 * Description:      Serialize one card-side observation record payload.
 */
Bytes encodeObservationPayload(const IBCS_LOCATE_OBSERVATION_T &obs)
{
    if (obs.targets.size() > static_cast<std::size_t>(IBCS_LOCATE_MAX_TARGETS))
    {
        return Bytes();
    }
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_OBSERVATION_FIXED_BYTES) +
                (obs.targets.size() * 8U));
    out.push_back(IBCS_LOCATE_PAYLOAD_VERSION);
    out.push_back(obs.origin);
    out.push_back(obs.flags);
    out.push_back(0U);
    appendU64(obs.artifact, out);
    appendU64(obs.frameSeq, out);
    appendU64(obs.captureTick, out);
    appendU64(obs.triggerMarker, out);
    appendU64(obs.inferenceTick, out);
    appendU32(static_cast<std::uint32_t>(obs.targets.size()), out);
    for (std::size_t i = 0U; i < obs.targets.size(); ++i)
    {
        appendU64(obs.targets[i], out);
    }
    return out;
}

/*
 * Function Name:    encodeTriggerPayload
 * Input:            trigger - trigger boundary fields to serialize.
 * Output:           none
 * Returns:          Twenty-eight-byte network-order payload.
 * Description:      Serialize one card trigger boundary record payload.
 */
Bytes encodeTriggerPayload(const IBCS_LOCATE_TRIGGER_T &trigger)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_TRIGGER_PAYLOAD_BYTES));
    out.push_back(IBCS_LOCATE_PAYLOAD_VERSION);
    out.push_back(trigger.policy);
    out.push_back(trigger.injection);
    out.push_back(0U);
    appendU64(trigger.artifact, out);
    appendU64(trigger.triggerTick, out);
    appendU64(trigger.triggerToken, out);
    return out;
}

/*
 * Function Name:    encodeDecisionPayload
 * Input:            decision - host decision fields to serialize.
 * Output:           none
 * Returns:          Fixed 80-byte header plus pose target identifiers.
 * Description:      Serialize one host decision record payload.
 */
Bytes encodeDecisionPayload(const IBCS_LOCATE_DECISION_T &decision)
{
    if (decision.targets.size() >
        static_cast<std::size_t>(IBCS_LOCATE_MAX_TARGETS))
    {
        return Bytes();
    }
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_DECISION_FIXED_BYTES) +
                (decision.targets.size() * 8U));
    out.push_back(IBCS_LOCATE_PAYLOAD_VERSION);
    out.push_back(decision.adopt);
    out.push_back(decision.reason);
    out.push_back(decision.policy);
    appendU64(decision.requestOp, out);
    appendU64(decision.replyOp, out);
    appendU64(decision.requestArtifact, out);
    appendU64(decision.currentArtifact, out);
    appendU64(decision.replyArtifact, out);
    appendU64(decision.observationSeq, out);
    appendU64(decision.triggerTick, out);
    appendU64(decision.captureTick, out);
    appendU64(decision.captureMarker, out);
    appendU32(static_cast<std::uint32_t>(decision.targets.size()), out);
    for (std::size_t i = 0U; i < decision.targets.size(); ++i)
    {
        appendU64(decision.targets[i], out);
    }
    return out;
}

/*
 * Function Name:    encodeArtifactPayload
 * Input:            oldArtifact - artifact before the switch;
 *                   newArtifact - artifact after the switch.
 * Output:           none
 * Returns:          Sixteen-byte pair of network-order u64 values.
 * Description:      Serialize one host artifact switch record payload.
 */
Bytes encodeArtifactPayload(std::uint64_t oldArtifact,
                            std::uint64_t newArtifact)
{
    Bytes out;
    out.reserve(static_cast<std::size_t>(IBCS_LOCATE_ARTIFACT_PAYLOAD_BYTES));
    appendU64(oldArtifact, out);
    appendU64(newArtifact, out);
    return out;
}

/*
 * Function Name:    makeLocateEvent
 * Input:            kind - event kind byte;
 *                   status - event status byte;
 *                   op - operation identifier;
 *                   seq - sequence number;
 *                   source - observation source identifier;
 *                   data - payload bytes.
 * Output:           none
 * Returns:          Scenario Event with fixture fixed fields and payload.
 * Description:      Build one S01 event with shared instance and run.
 */
Event makeLocateEvent(std::uint8_t kind, std::uint8_t status, std::uint64_t op,
                      std::uint64_t seq, std::uint64_t source,
                      const Bytes &data)
{
    Event event{};
    event.kind = kind;
    event.status = status;
    event.op = op;
    event.instance = IBCS_SCENARIO_INSTANCE;
    event.run = IBCS_SCENARIO_RUN;
    event.source = source;
    event.seq = seq;
    event.data = data;
    return event;
}

/*
 * Function Name:    writeReadyMarker
 * Input:            path - ready marker path to create.
 * Output:           none
 * Returns:          True when the marker was written and closed.
 * Description:      Publish card readiness for the host driver.
 */
bool writeReadyMarker(const std::string &path)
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
 * Function Name:    logObservation
 * Input:            log - endpoint event recorder;
 *                   operation - operation label;
 *                   kind - event kind byte;
 *                   eventStatus - event status byte;
 *                   op - operation identifier;
 *                   source - observation source identifier;
 *                   obs - observation metadata and targets.
 * Output:           log - one observation record appended.
 * Returns:          none
 * Description:      Encode and record one card-side observation event.
 */
void logObservation(IBCS_SCENARIO_EVENT_LOG_T &log,
                    const std::string &operation, std::uint8_t kind,
                    std::uint8_t eventStatus, std::uint64_t op,
                    std::uint64_t source, const IBCS_LOCATE_OBSERVATION_T &obs)
{
    const Bytes payload = encodeObservationPayload(obs);
    const Event event =
        makeLocateEvent(kind, eventStatus, op, obs.frameSeq, source, payload);
    log.write(operation, obs.frameSeq, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logTrigger
 * Input:            log - endpoint event recorder;
 *                   requestEvent - received request event;
 *                   trigger - trigger boundary fields;
 *                   source - observation source identifier.
 * Output:           log - one trigger record appended.
 * Returns:          none
 * Description:      Record the trigger boundary time and token.
 */
void logTrigger(IBCS_SCENARIO_EVENT_LOG_T &log, const Event &requestEvent,
                const IBCS_LOCATE_TRIGGER_T &trigger, std::uint64_t source)
{
    const Bytes payload = encodeTriggerPayload(trigger);
    const Event event =
        makeLocateEvent(IBCS_LOCATE_KIND_TRIGGER, 0U, requestEvent.op,
                        requestEvent.seq, source, payload);
    log.write("trigger", requestEvent.seq, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logModel
 * Input:            log - endpoint event recorder;
 *                   requestEvent - received request event;
 *                   modelReady - true when the model is ready;
 *                   source - observation source identifier.
 * Output:           log - one model state record appended.
 * Returns:          none
 * Description:      Record model readiness checked for one request.
 */
void logModel(IBCS_SCENARIO_EVENT_LOG_T &log, const Event &requestEvent,
              bool modelReady, std::uint64_t source)
{
    const std::uint8_t state = modelReady ? 0U : 1U;
    const Event event =
        makeLocateEvent(IBCS_LOCATE_KIND_MODEL, state, requestEvent.op,
                        requestEvent.seq, source, Bytes());
    log.write("model", requestEvent.seq, event, 0U, 0, Bytes(), Bytes());
}

/*
 * Function Name:    logReject
 * Input:            log - endpoint event recorder;
 *                   requestEvent - received request event;
 *                   obs - rejected observation metadata;
 *                   reason - rejection reason code;
 *                   source - observation source identifier.
 * Output:           log - one rejection record appended.
 * Returns:          none
 * Description:      Record one candidate rejection and its reason.
 */
void logReject(IBCS_SCENARIO_EVENT_LOG_T &log, const Event &requestEvent,
               const IBCS_LOCATE_OBSERVATION_T &obs, std::uint8_t reason,
               std::uint64_t source)
{
    const Bytes payload = encodeObservationPayload(obs);
    const Event event =
        makeLocateEvent(IBCS_LOCATE_KIND_REJECT, reason, requestEvent.op,
                        obs.frameSeq, source, payload);
    log.write("reject", obs.frameSeq, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logSelect
 * Input:            log - endpoint event recorder;
 *                   requestEvent - received request event;
 *                   status - business status code;
 *                   obs - selected observation or zeroed observation;
 *                   source - observation source identifier.
 * Output:           log - one selection record appended.
 * Returns:          none
 * Description:      Record the business result and selected observation.
 */
void logSelect(IBCS_SCENARIO_EVENT_LOG_T &log, const Event &requestEvent,
               std::uint8_t status, const IBCS_LOCATE_OBSERVATION_T &obs,
               std::uint64_t source)
{
    const Bytes payload = encodeObservationPayload(obs);
    const Event event =
        makeLocateEvent(IBCS_LOCATE_KIND_SELECT, status, requestEvent.op,
                        obs.frameSeq, source, payload);
    log.write("select", obs.frameSeq, event, payload.size(), 0, Bytes(),
              payload);
}

/*
 * Function Name:    logArtifactSwitch
 * Input:            log - endpoint event recorder;
 *                   stepSeq - host request sequence number;
 *                   stepOp - host request operation identifier;
 *                   oldArtifact - artifact before the switch;
 *                   newArtifact - artifact after the switch;
 *                   source - observation source identifier.
 * Output:           log - one artifact switch record appended.
 * Returns:          none
 * Description:      Record a host workpiece artifact switch.
 */
void logArtifactSwitch(IBCS_SCENARIO_EVENT_LOG_T &log, std::uint64_t stepSeq,
                       std::uint64_t stepOp, std::uint64_t oldArtifact,
                       std::uint64_t newArtifact, std::uint64_t source)
{
    const Bytes payload = encodeArtifactPayload(oldArtifact, newArtifact);
    const Event event = makeLocateEvent(IBCS_LOCATE_KIND_ARTIFACT, 0U, stepOp,
                                        stepSeq, source, payload);
    log.write("artifact", stepSeq, event, payload.size(), 0, Bytes(), payload);
}

/*
 * Function Name:    advanceClock
 * Input:            state - card capture clock state.
 * Output:           state - clock advanced by one tick.
 * Returns:          New logical capture clock tick.
 * Description:      Advance and return the shared capture time base.
 */
std::uint64_t advanceClock(IBCS_LOCATE_CARD_STATE_T &state)
{
    state.clock += 1U;
    return state.clock;
}

/*
 * Function Name:    makeObservation
 * Input:            state - card capture pipeline state;
 *                   origin - cache, stream or trigger origin;
 *                   artifact - observation artifact identifier;
 *                   marker - reliable trigger marker or zero;
 *                   targets - observation target identifiers;
 *                   validHistory - history validity marker flag.
 * Output:           state - capture clock and frame sequence advanced.
 * Returns:          Newly captured observation metadata.
 * Description:      Create one observation at a capture time on the
 *                   shared card clock and allocate its frame sequence.
 */
IBCS_LOCATE_OBSERVATION_T makeObservation(
    IBCS_LOCATE_CARD_STATE_T &state, std::uint8_t origin,
    std::uint64_t artifact, std::uint64_t marker,
    const std::vector<std::uint64_t> &targets, bool validHistory)
{
    IBCS_LOCATE_OBSERVATION_T obs{};
    obs.origin = origin;
    obs.flags = validHistory ? IBCS_LOCATE_FLAG_VALID_HISTORY : 0U;
    obs.artifact = artifact;
    obs.frameSeq = state.nextFrameSeq;
    state.nextFrameSeq += 1U;
    obs.captureTick = advanceClock(state);
    obs.triggerMarker = marker;
    obs.inferenceTick = 0U;
    obs.targets = targets;
    return obs;
}

/*
 * Function Name:    completeInference
 * Input:            obs - observation receiving an inference result;
 *                   state - card capture pipeline state;
 *                   inferenceOk - true when inference succeeded.
 * Output:           obs - inference tick and flag updated;
 *                   state - capture clock advanced.
 * Returns:          none
 * Description:      Complete inference after capture on the shared clock
 *                   and record whether it succeeded.
 */
void completeInference(IBCS_LOCATE_OBSERVATION_T &obs,
                       IBCS_LOCATE_CARD_STATE_T &state, bool inferenceOk)
{
    obs.inferenceTick = advanceClock(state);
    if (inferenceOk)
    {
        obs.flags = static_cast<std::uint8_t>(obs.flags |
                                              IBCS_LOCATE_FLAG_INFERENCE_OK);
    }
    else
    {
        obs.flags = static_cast<std::uint8_t>(
            obs.flags &
            static_cast<std::uint8_t>(~IBCS_LOCATE_FLAG_INFERENCE_OK));
    }
}

/*
 * Function Name:    qualifyObservation
 * Input:            obs - candidate observation to check;
 *                   request - decoded host request payload;
 *                   requestOp - request operation identifier;
 *                   triggerTick - trigger boundary on the capture clock.
 * Output:           none
 * Returns:          Qualification result or rejection reason code.
 * Description:      Check artifact, inference, trigger marker and the
 *                   trigger boundary on the shared capture time base.
 */
std::uint8_t qualifyObservation(const IBCS_LOCATE_OBSERVATION_T &obs,
                                const IBCS_LOCATE_REQUEST_T &request,
                                std::uint64_t requestOp,
                                std::uint64_t triggerTick)
{
    if (obs.artifact != request.artifact)
    {
        return static_cast<std::uint8_t>(IBCS_LOCATE_REJECT_ARTIFACT_MISMATCH);
    }
    if ((obs.flags & IBCS_LOCATE_FLAG_INFERENCE_OK) == 0U)
    {
        return static_cast<std::uint8_t>(IBCS_LOCATE_REJECT_INFERENCE_FAILED);
    }
    if ((obs.origin == static_cast<std::uint8_t>(IBCS_LOCATE_ORIGIN_TRIGGER)) &&
        (obs.triggerMarker != requestOp))
    {
        return static_cast<std::uint8_t>(IBCS_LOCATE_REJECT_TRIGGER_MARKER);
    }
    if (obs.captureTick < triggerTick)
    {
        if (request.policy == IBCS_LOCATE_POLICY_ALLOW_HISTORY)
        {
            if ((obs.flags & IBCS_LOCATE_FLAG_VALID_HISTORY) != 0U)
            {
                return IBCS_LOCATE_QUALIFY_OK;
            }
            return static_cast<std::uint8_t>(
                IBCS_LOCATE_REJECT_NOT_HISTORY_VALID);
        }
        return static_cast<std::uint8_t>(IBCS_LOCATE_REJECT_PRE_TRIGGER);
    }
    return IBCS_LOCATE_QUALIFY_OK;
}

/*
 * Function Name:    observationBetter
 * Input:            candidate - new qualified candidate;
 *                   selected - current best qualified candidate.
 * Output:           none
 * Returns:          True when candidate is earlier on the capture clock.
 * Description:      Order qualified observations by capture time base,
 *                   then by frame sequence for deterministic ties.
 */
bool observationBetter(const IBCS_LOCATE_OBSERVATION_T &candidate,
                       const IBCS_LOCATE_OBSERVATION_T &selected)
{
    if (candidate.captureTick != selected.captureTick)
    {
        return candidate.captureTick < selected.captureTick;
    }
    return candidate.frameSeq < selected.frameSeq;
}

/*
 * Function Name:    selectLocateObservation
 * Input:            candidates - arrived observation candidates;
 *                   request - decoded host request payload;
 *                   requestOp - request operation identifier;
 *                   triggerTick - trigger boundary capture tick;
 *                   log - card event recorder;
 *                   requestEvent - received request event;
 *                   source - observation source identifier.
 * Output:           haveSelected - true when an observation was chosen;
 *                   selected - chosen observation metadata;
 *                   log - rejection records appended.
 * Returns:          Business status for the selection result.
 * Description:      Qualify candidates against the trigger boundary and
 *                   select the earliest qualified observation, recording
 *                   every rejected candidate with its reason.
 */
std::uint8_t selectLocateObservation(
    const std::vector<IBCS_LOCATE_OBSERVATION_T> &candidates,
    const IBCS_LOCATE_REQUEST_T &request, std::uint64_t requestOp,
    std::uint64_t triggerTick, IBCS_SCENARIO_EVENT_LOG_T &log,
    const Event &requestEvent, std::uint64_t source, bool &haveSelected,
    IBCS_LOCATE_OBSERVATION_T &selected)
{
    haveSelected = false;
    bool sawInferenceFailure = false;
    for (std::size_t i = 0U; i < candidates.size(); ++i)
    {
        const std::uint8_t reason =
            qualifyObservation(candidates[i], request, requestOp, triggerTick);
        if (reason == IBCS_LOCATE_QUALIFY_OK)
        {
            if ((!haveSelected) || observationBetter(candidates[i], selected))
            {
                selected = candidates[i];
                haveSelected = true;
            }
        }
        else
        {
            logReject(log, requestEvent, candidates[i], reason, source);
            if (reason ==
                static_cast<std::uint8_t>(IBCS_LOCATE_REJECT_INFERENCE_FAILED))
            {
                sawInferenceFailure = true;
            }
        }
    }
    if (haveSelected)
    {
        return IBCS_LOCATE_STATUS_OK;
    }
    if (sawInferenceFailure)
    {
        return IBCS_LOCATE_STATUS_INFERENCE_FAILED;
    }
    return IBCS_LOCATE_STATUS_UNAVAILABLE;
}

/*
 * Function Name:    makeStep
 * Input:            op - operation identifier;
 *                   seq - request sequence number;
 *                   policy - capture policy byte;
 *                   injection - card injection mode;
 *                   artifact - request artifact identifier;
 *                   switchAfter - artifact after call or zero;
 *                   targets - expected selected target identifiers.
 * Output:           none
 * Returns:          Initialized S01 fixture step.
 * Description:      Build one scripted S01 step table entry.
 */
IBCS_LOCATE_STEP_T makeStep(std::uint64_t op, std::uint64_t seq,
                            std::uint8_t policy, IBCS_LOCATE_INJECT_E injection,
                            std::uint64_t artifact, std::uint64_t switchAfter,
                            std::vector<std::uint64_t> targets)
{
    IBCS_LOCATE_STEP_T step{};
    step.op = op;
    step.seq = seq;
    step.policy = policy;
    step.injection = static_cast<std::uint8_t>(injection);
    step.requestArtifact = artifact;
    step.switchAfterCallArtifact = switchAfter;
    step.targets = std::move(targets);
    return step;
}
}  // namespace

/*
 * Function Name:    locateSteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S01 fixture step table.
 * Description:      Return the shared host and card request script for
 *                   single localization, frame selection and rejections.
 */
const std::vector<IBCS_LOCATE_STEP_T> &locateSteps()
{
    static const std::vector<IBCS_LOCATE_STEP_T> steps = {
        makeStep(IBCS_LOCATE_OP_A, 0U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {201U, 202U}),
        makeStep(IBCS_LOCATE_OP_B, 1U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_TRIGGER_NEW, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_SEED_STALE, 2U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {301U, 302U}),
        makeStep(IBCS_LOCATE_OP_STALE_ONLY, 3U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_CACHE_ONLY, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_SEED_NONE, 4U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {401U, 402U}),
        makeStep(IBCS_LOCATE_OP_NONE, 5U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_NONE, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_SEED_MODEL, 6U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {501U, 502U}),
        makeStep(IBCS_LOCATE_OP_MODEL_NOT_READY, 7U,
                 IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_MODEL_NOT_READY, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_SEED_INFER, 8U, IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {601U, 602U}),
        makeStep(IBCS_LOCATE_OP_INFERENCE_FAILED, 9U,
                 IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_INFERENCE_FAILED, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_HISTORY_CANDIDATE, 10U,
                 IBCS_LOCATE_POLICY_ALLOW_HISTORY,
                 IBCS_LOCATE_INJECT_CACHE_ONLY, 1U, 0U, {}),
        makeStep(IBCS_LOCATE_OP_SEED_SWITCH, 11U,
                 IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 1U, 0U, {701U, 702U}),
        makeStep(IBCS_LOCATE_OP_ARTIFACT_SWITCH, 12U,
                 IBCS_LOCATE_POLICY_REQUIRE_NEW,
                 IBCS_LOCATE_INJECT_STREAM_QUALIFIED, 2U, 3U, {801U, 802U}),
    };
    return steps;
}

/*
 * Function Name:    findLocateStep
 * Input:            seq - request sequence number.
 * Output:           none
 * Returns:          Matching step pointer or nullptr when absent.
 * Description:      Look up one S01 scripted step by request sequence.
 */
const IBCS_LOCATE_STEP_T *findLocateStep(std::uint64_t seq)
{
    const std::vector<IBCS_LOCATE_STEP_T> &steps = locateSteps();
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
 * Function Name:    validateLocateProfile
 * Input:            profile - parsed S01 profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits the S01 fixture limits.
 * Description:      Confirm the S01 profile case, step count, payload
 *                   sizes, zero timing and shared vector battery.
 */
bool validateLocateProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error)
{
    if (profile.caseName != "S01")
    {
        error = "locate profile requires case=S01";
        return false;
    }
    if (profile.count != static_cast<std::uint64_t>(IBCS_LOCATE_STEP_COUNT))
    {
        error = "locate profile requires count=13";
        return false;
    }
    if ((profile.inputBytes !=
         static_cast<std::uint64_t>(IBCS_LOCATE_REQUEST_PAYLOAD_BYTES)) ||
        (profile.outputBytes !=
         static_cast<std::uint64_t>(IBCS_LOCATE_MAX_REPLY_PAYLOAD_BYTES)))
    {
        error = "locate profile byte counts do not match fixture";
        return false;
    }
    if ((profile.intervalMs != 0U) || (profile.processingMs != 0U) ||
        (profile.pauseAt != -1))
    {
        error = "locate profile requires zero timing and no pause";
        return false;
    }
    if (profile.payload.size() !=
        static_cast<std::size_t>(IBCS_LOCATE_REQUEST_PAYLOAD_BYTES))
    {
        error = "locate profile payload must be twelve bytes";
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
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".card.events";
    if (!log.open(eventPath, "card", caseName, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_LOCATE_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    const Event contextEvent =
        makeLocateEvent(0U, 0U, 0U, 0U, profile.source, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((openStatus != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[scenario_card] open failed status=" << openStatus
                  << "\n";
        return IBCS_LOCATE_EXIT_FAIL;
    }

    IBCS_LOCATE_CARD_STATE_T state{};
    state.clock = IBCS_LOCATE_CACHE_CAPTURE_TICK - 1U;
    state.nextFrameSeq = IBCS_LOCATE_CACHE_FRAME_SEQ + 1U;
    state.cache.origin = static_cast<std::uint8_t>(IBCS_LOCATE_ORIGIN_CACHE);
    state.cache.flags = IBCS_LOCATE_FLAG_VALID_HISTORY;
    state.cache.artifact = IBCS_LOCATE_CACHE_ARTIFACT;
    state.cache.frameSeq = IBCS_LOCATE_CACHE_FRAME_SEQ;
    state.cache.captureTick = advanceClock(state);
    state.cache.triggerMarker = 0U;
    state.cache.inferenceTick = 0U;
    state.cache.targets.push_back(IBCS_LOCATE_CACHE_TARGET);
    logObservation(log, "capture", IBCS_LOCATE_KIND_CAPTURE, 0U, 0U,
                   profile.source, state.cache);

    const std::string readyPath = profilePath + ".card.ready";
    const bool readyWritten = writeReadyMarker(readyPath);
    log.write("ready", 0U, contextEvent, 0U, readyWritten ? 0 : -1, Bytes(),
              Bytes());
    if (!readyWritten)
    {
        const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
        log.write("close", 0U, contextEvent, 0U,
                  static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
        std::cerr << "[scenario_card] cannot write ready marker\n";
        return IBCS_LOCATE_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << caseName
              << " job=" << jobEndpoint << std::endl;

    bool ok = true;
    const std::uint32_t recvCap =
        static_cast<std::uint32_t>(IBCS_LOCATE_MAX_REQUEST_FRAME_BYTES);
    for (std::uint64_t index = 0U; index < profile.count; ++index)
    {
        Bytes recvBuffer(recvCap, 0U);
        IBCS_OUTPUT_T outputView = {recvBuffer.data(), recvCap, 0U};
        const IBCS_STATUS_E recvStatus =
            ibcsRecv(channel, &outputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
        Bytes requestFrame;
        Event requestEvent{};
        bool requestDecoded = false;
        if ((recvStatus == IBCS_OK) && (outputView.len <= recvCap))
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

        IBCS_LOCATE_REQUEST_T requestPayload{};
        const bool payloadValid =
            requestDecoded &&
            decodeRequestPayload(requestEvent.data, requestPayload);
        const IBCS_LOCATE_STEP_T *step =
            requestDecoded ? findLocateStep(requestEvent.seq) : nullptr;
        const bool requestValid =
            requestDecoded && payloadValid && (step != nullptr) &&
            (requestEvent.kind == IBCS_SCENARIO_KIND_REQUEST) &&
            (requestEvent.op == step->op) &&
            (requestEvent.instance == IBCS_SCENARIO_INSTANCE) &&
            (requestEvent.run == IBCS_SCENARIO_RUN) &&
            (requestEvent.source == profile.source) &&
            (requestPayload.policy == step->policy) &&
            (requestPayload.injection == step->injection) &&
            (requestPayload.artifact == step->requestArtifact);
        if ((recvStatus != IBCS_OK) || (!requestValid))
        {
            ok = false;
            IBCS_LOCATE_REPLY_T failureReply{};
            failureReply.artifact = requestPayload.artifact;
            const Bytes failurePayload = encodeReplyPayload(failureReply);
            const Event failureEvent = makeLocateEvent(
                IBCS_SCENARIO_KIND_REPLY, IBCS_LOCATE_STATUS_UNAVAILABLE,
                requestEvent.op, requestEvent.seq, profile.source,
                failurePayload);
            const Bytes failureFrame = encode(failureEvent);
            IBCS_STATUS_E sendStatus = IBCS_INVALID;
            if (recvStatus == IBCS_OK)
            {
                const IBCS_INPUT_T inputView = {
                    failureFrame.data(),
                    static_cast<std::uint32_t>(failureFrame.size())};
                sendStatus =
                    ibcsSend(channel, &inputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
            }
            log.write("reply", requestEvent.seq, failureEvent,
                      failureFrame.size(),
                      static_cast<std::int64_t>(sendStatus), failureFrame,
                      failurePayload);
            break;
        }

        const std::uint64_t triggerTick = advanceClock(state);
        IBCS_LOCATE_TRIGGER_T trigger{};
        trigger.policy = requestPayload.policy;
        trigger.injection = requestPayload.injection;
        trigger.artifact = requestPayload.artifact;
        trigger.triggerTick = triggerTick;
        trigger.triggerToken = requestEvent.op;
        logTrigger(log, requestEvent, trigger, profile.source);

        const bool modelReady =
            requestPayload.injection !=
            static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_MODEL_NOT_READY);
        logModel(log, requestEvent, modelReady, profile.source);

        std::vector<IBCS_LOCATE_OBSERVATION_T> candidates;
        const bool cacheInjected =
            (requestPayload.injection !=
             static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_NONE)) &&
            (requestPayload.injection !=
             static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_MODEL_NOT_READY));
        if (cacheInjected)
        {
            IBCS_LOCATE_OBSERVATION_T cacheObs = state.cache;
            completeInference(cacheObs, state, true);
            logObservation(log, "inference", IBCS_LOCATE_KIND_INFERENCE, 0U,
                           requestEvent.op, profile.source, cacheObs);
            candidates.push_back(cacheObs);
        }
        if (requestPayload.injection ==
                static_cast<std::uint8_t>(
                    IBCS_LOCATE_INJECT_STREAM_QUALIFIED) ||
            requestPayload.injection ==
                static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_INFERENCE_FAILED))
        {
            const bool inferenceOk =
                requestPayload.injection !=
                static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_INFERENCE_FAILED);
            IBCS_LOCATE_OBSERVATION_T obs = makeObservation(
                state, static_cast<std::uint8_t>(IBCS_LOCATE_ORIGIN_STREAM),
                requestPayload.artifact, 0U, step->targets, false);
            logObservation(log, "capture", IBCS_LOCATE_KIND_CAPTURE, 0U,
                           requestEvent.op, profile.source, obs);
            completeInference(obs, state, inferenceOk);
            logObservation(log, "inference", IBCS_LOCATE_KIND_INFERENCE,
                           inferenceOk ? 0U : 1U, requestEvent.op,
                           profile.source, obs);
            candidates.push_back(obs);
        }
        else if (requestPayload.injection ==
                 static_cast<std::uint8_t>(IBCS_LOCATE_INJECT_TRIGGER_NEW))
        {
            IBCS_LOCATE_OBSERVATION_T obs = makeObservation(
                state, static_cast<std::uint8_t>(IBCS_LOCATE_ORIGIN_TRIGGER),
                requestPayload.artifact, requestEvent.op, step->targets, false);
            logObservation(log, "capture", IBCS_LOCATE_KIND_CAPTURE, 0U,
                           requestEvent.op, profile.source, obs);
            completeInference(obs, state, true);
            logObservation(log, "inference", IBCS_LOCATE_KIND_INFERENCE, 0U,
                           requestEvent.op, profile.source, obs);
            candidates.push_back(obs);
        }

        IBCS_LOCATE_REPLY_T reply{};
        reply.ok = 0U;
        reply.policy = requestPayload.policy;
        reply.flags = 0U;
        reply.artifact = requestPayload.artifact;
        reply.observationSeq = 0U;
        reply.triggerTick = triggerTick;
        reply.captureTick = 0U;
        reply.captureMarker = 0U;

        IBCS_LOCATE_OBSERVATION_T selected{};
        bool haveSelected = false;
        std::uint8_t businessStatus = IBCS_LOCATE_STATUS_UNAVAILABLE;
        if (!modelReady)
        {
            businessStatus = IBCS_LOCATE_STATUS_MODEL_NOT_READY;
        }
        else
        {
            businessStatus = selectLocateObservation(
                candidates, requestPayload, requestEvent.op, triggerTick, log,
                requestEvent, profile.source, haveSelected, selected);
            if (haveSelected)
            {
                reply.ok = 1U;
                reply.flags = static_cast<std::uint8_t>(
                    selected.flags & IBCS_LOCATE_FLAG_VALID_HISTORY);
                reply.artifact = selected.artifact;
                reply.observationSeq = selected.frameSeq;
                reply.captureTick = selected.captureTick;
                reply.captureMarker = selected.triggerMarker;
                reply.targets = selected.targets;
            }
        }
        logSelect(log, requestEvent, businessStatus,
                  haveSelected ? selected : IBCS_LOCATE_OBSERVATION_T{},
                  profile.source);

        const Bytes replyPayload = encodeReplyPayload(reply);
        const Event replyEvent = makeLocateEvent(
            IBCS_SCENARIO_KIND_REPLY, businessStatus, requestEvent.op,
            requestEvent.seq, profile.source, replyPayload);
        const Bytes replyFrame = encode(replyEvent);
        const IBCS_INPUT_T inputView2 = {
            replyFrame.data(), static_cast<std::uint32_t>(replyFrame.size())};
        const IBCS_STATUS_E sendStatus =
            ibcsSend(channel, &inputView2, IBCS_SCENARIO_IO_TIMEOUT_MS);
        log.write("reply", requestEvent.seq, replyEvent, replyFrame.size(),
                  static_cast<std::int64_t>(sendStatus), replyFrame,
                  replyPayload);
        if ((sendStatus != IBCS_OK) || replyPayload.empty())
        {
            ok = false;
            std::cerr << "[scenario_card] reply failed status=" << sendStatus
                      << "\n";
            break;
        }
    }

    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (closeStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_card] close failed status=" << closeStatus
                  << "\n";
    }
    if (ok)
    {
        std::cout << "[scenario_card] S01 ok steps=" << profile.count << "\n";
    }
    log.close();
    return ok ? IBCS_LOCATE_EXIT_OK : IBCS_LOCATE_EXIT_FAIL;
}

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
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".host.events";
    if (!log.open(eventPath, "host", caseName, error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_LOCATE_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    const Event contextEvent =
        makeLocateEvent(0U, 0U, 0U, 0U, profile.source, Bytes());
    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, jobEndpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E openStatus = ibcsOpen(&channel, &options);
    log.write("open", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(openStatus), Bytes(), Bytes());
    if ((openStatus != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[scenario_host] open failed status=" << openStatus
                  << "\n";
        return IBCS_LOCATE_EXIT_FAIL;
    }

    const std::vector<IBCS_LOCATE_STEP_T> &steps = locateSteps();
    IBCS_LOCATE_HOST_STATE_T state{};
    state.currentArtifact = steps[0].requestArtifact;
    bool ok = true;
    const std::uint32_t replyCap =
        static_cast<std::uint32_t>(IBCS_LOCATE_MAX_REPLY_FRAME_BYTES);
    for (std::size_t index = 0U; index < steps.size(); ++index)
    {
        const IBCS_LOCATE_STEP_T &step = steps[index];
        if (state.currentArtifact != step.requestArtifact)
        {
            logArtifactSwitch(log, step.seq, step.op, state.currentArtifact,
                              step.requestArtifact, profile.source);
            state.currentArtifact = step.requestArtifact;
        }

        IBCS_LOCATE_REQUEST_T requestPayload{};
        requestPayload.policy = step.policy;
        requestPayload.injection = step.injection;
        requestPayload.artifact = step.requestArtifact;
        const Bytes requestPayloadBytes = encodeRequestPayload(requestPayload);
        const Event requestEvent =
            makeLocateEvent(IBCS_SCENARIO_KIND_REQUEST, 0U, step.op, step.seq,
                            profile.source, requestPayloadBytes);
        const Bytes requestFrame = encode(requestEvent);

        Bytes replyBuffer(replyCap, 0U);
        IBCS_OUTPUT_T replyView = {replyBuffer.data(), replyCap, 0U};
        IBCS_STATUS_E callStatus = IBCS_INVALID;
        if (requestFrame.size() ==
            static_cast<std::size_t>(IBCS_LOCATE_MAX_REQUEST_FRAME_BYTES))
        {
            const IBCS_INPUT_T requestView = {
                requestFrame.data(),
                static_cast<std::uint32_t>(requestFrame.size())};
            callStatus = ibcsCall(channel, &requestView, &replyView,
                                  IBCS_SCENARIO_IO_TIMEOUT_MS);
        }
        Bytes replyFrame;
        Event replyEvent{};
        bool replyDecoded = false;
        if ((callStatus == IBCS_OK) && (replyView.len <= replyCap))
        {
            replyFrame.assign(replyBuffer.begin(),
                              replyBuffer.begin() + replyView.len);
            replyDecoded = decode(replyFrame, replyEvent);
        }
        log.write("send", requestEvent.seq, requestEvent, requestFrame.size(),
                  static_cast<std::int64_t>(callStatus), requestFrame,
                  requestPayloadBytes);
        if (replyDecoded)
        {
            log.write("recv", replyEvent.seq, replyEvent, replyFrame.size(),
                      static_cast<std::int64_t>(callStatus), replyFrame,
                      replyEvent.data);
        }
        else
        {
            log.write("recv", 0U, Event{}, replyFrame.size(),
                      static_cast<std::int64_t>(callStatus), replyFrame,
                      Bytes());
        }

        if (step.switchAfterCallArtifact != 0U)
        {
            logArtifactSwitch(log, step.seq, step.op, state.currentArtifact,
                              step.switchAfterCallArtifact, profile.source);
            state.currentArtifact = step.switchAfterCallArtifact;
        }

        IBCS_LOCATE_DECISION_T decision{};
        decision.adopt = 0U;
        decision.reason =
            static_cast<std::uint8_t>(IBCS_LOCATE_DECISION_DECODE_FAIL);
        decision.policy = step.policy;
        decision.requestOp = step.op;
        decision.replyOp = 0U;
        decision.requestArtifact = step.requestArtifact;
        decision.currentArtifact = state.currentArtifact;
        decision.replyArtifact = 0U;
        decision.observationSeq = 0U;
        decision.triggerTick = 0U;
        decision.captureTick = 0U;
        decision.captureMarker = 0U;
        std::uint8_t businessStatus = 0xFFU;
        bool proceed = true;

        IBCS_LOCATE_REPLY_T replyPayload{};
        if (callStatus != IBCS_OK)
        {
            decision.reason =
                static_cast<std::uint8_t>(IBCS_LOCATE_DECISION_CALL_FAILED);
            state.poseTargets.clear();
            ok = false;
            proceed = false;
        }
        else if ((!replyDecoded) ||
                 (!decodeReplyPayload(replyEvent.data, replyPayload)))
        {
            decision.reason =
                static_cast<std::uint8_t>(IBCS_LOCATE_DECISION_DECODE_FAIL);
            state.poseTargets.clear();
            ok = false;
            proceed = false;
        }
        else
        {
            businessStatus = replyEvent.status;
            decision.replyOp = replyEvent.op;
            decision.replyArtifact = replyPayload.artifact;
            decision.observationSeq = replyPayload.observationSeq;
            decision.triggerTick = replyPayload.triggerTick;
            decision.captureTick = replyPayload.captureTick;
            decision.captureMarker = replyPayload.captureMarker;
            const bool headerOk =
                (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
                (replyEvent.op == step.op) && (replyEvent.seq == step.seq) &&
                (replyEvent.instance == IBCS_SCENARIO_INSTANCE) &&
                (replyEvent.run == IBCS_SCENARIO_RUN) &&
                (replyEvent.source == profile.source);
            const bool knownStatus =
                businessStatus <= IBCS_LOCATE_STATUS_INFERENCE_FAILED;
            const bool consistent = ((replyPayload.ok != 0U) ==
                                     (businessStatus == IBCS_LOCATE_STATUS_OK));
            if ((!headerOk) || (!knownStatus) ||
                (replyPayload.policy != step.policy) || (!consistent))
            {
                decision.reason = static_cast<std::uint8_t>(
                    IBCS_LOCATE_DECISION_REPLY_MISMATCH);
                state.poseTargets.clear();
            }
            else if ((state.currentArtifact != step.requestArtifact) ||
                     (replyPayload.artifact != state.currentArtifact))
            {
                decision.reason = static_cast<std::uint8_t>(
                    IBCS_LOCATE_DECISION_ARTIFACT_SWITCH);
                state.poseTargets.clear();
            }
            else if ((businessStatus != IBCS_LOCATE_STATUS_OK) ||
                     (replyPayload.ok == 0U))
            {
                decision.reason = static_cast<std::uint8_t>(
                    IBCS_LOCATE_DECISION_BUSINESS_REJECT);
                state.poseTargets.clear();
            }
            else
            {
                bool captureAllowed =
                    replyPayload.captureTick >= replyPayload.triggerTick;
                if (!captureAllowed)
                {
                    captureAllowed =
                        (step.policy == IBCS_LOCATE_POLICY_ALLOW_HISTORY) &&
                        ((replyPayload.flags &
                          IBCS_LOCATE_FLAG_VALID_HISTORY) != 0U);
                }
                if ((!captureAllowed) || (replyPayload.observationSeq == 0U))
                {
                    decision.reason =
                        static_cast<std::uint8_t>(IBCS_LOCATE_DECISION_NOT_NEW);
                    state.poseTargets.clear();
                }
                else if ((replyPayload.captureMarker != 0U) &&
                         (replyPayload.captureMarker != step.op))
                {
                    decision.reason = static_cast<std::uint8_t>(
                        IBCS_LOCATE_DECISION_TRIGGER_MARKER);
                    state.poseTargets.clear();
                }
                else
                {
                    decision.adopt = 1U;
                    decision.reason =
                        static_cast<std::uint8_t>(IBCS_LOCATE_DECISION_OK);
                    state.poseTargets = replyPayload.targets;
                }
            }
        }
        decision.targets = state.poseTargets;

        const Bytes decisionPayload = encodeDecisionPayload(decision);
        const Event decisionEvent =
            makeLocateEvent(IBCS_LOCATE_KIND_DECISION, businessStatus, step.op,
                            step.seq, profile.source, decisionPayload);
        log.write("decision", step.seq, decisionEvent, replyFrame.size(),
                  static_cast<std::int64_t>(callStatus), replyFrame,
                  decisionPayload);
        if (!proceed)
        {
            break;
        }
    }

    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    log.write("close", 0U, contextEvent, 0U,
              static_cast<std::int64_t>(closeStatus), Bytes(), Bytes());
    if (closeStatus != IBCS_OK)
    {
        ok = false;
        std::cerr << "[scenario_host] close failed status=" << closeStatus
                  << "\n";
    }
    if (ok)
    {
        std::cout << "[scenario_host] S01 ok steps=" << steps.size() << "\n";
    }
    log.close();
    return ok ? IBCS_LOCATE_EXIT_OK : IBCS_LOCATE_EXIT_FAIL;
}

}  // namespace ibcstest
