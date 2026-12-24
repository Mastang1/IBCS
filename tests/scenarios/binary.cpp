/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        binary.cpp
 * Author:      IBCS Team
 * Description: Test-only S04 binary input host and card fixture.
 * History:     2026-12-23  T022  initial S04 fixture.
 **********************************************************************/
/*
 * Business requests, responses, dimensions and reject records are test
 * fixture constructs only; they are carried inside scenario Event frames
 * and never enter the IBCS interface or wire protocol (R-29).
 */
#include "binary.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "ibcs.h"

namespace ibcstest
{
namespace
{
/* Process exit codes returned by the S04 fixture runners. */
constexpr int IBCS_BINARY_EXIT_OK = 0;
constexpr int IBCS_BINARY_EXIT_FAIL = 1;
/* Network-order helper widths and masks. */
constexpr std::uint32_t IBCS_BINARY_U32_BYTES = 4U;
constexpr std::uint32_t IBCS_BINARY_BYTE_BITS = 8U;
constexpr std::uint32_t IBCS_BINARY_BYTE_MASK = 0xFFU;
/* Offset of the data_len field inside the 46-byte fixture header. */
constexpr std::size_t IBCS_BINARY_OFF_DATA_LEN =
    static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) - 4U;
/* Payload byte used to fill oversized local-limit probe frames. */
constexpr std::uint8_t IBCS_BINARY_FILL_BYTE = 0x5AU;
/* Sentinel byte pre-filled into receive buffers for capacity checks. */
constexpr std::uint8_t IBCS_BINARY_SENTINEL = 0xA5U;
/* Forged declared payload lengths used by malformed frame steps. */
constexpr std::uint32_t IBCS_BINARY_OVERFLOW_LEN = 0xFFFFFFFFU;
constexpr std::uint32_t IBCS_BINARY_WRAP_LEN = 0xFFFFFFD6U;
/* Cyclic metadata dimensions used by the scripted edge steps. */
constexpr std::uint64_t IBCS_BINARY_DIM_MAX = 0xFFFFFFFFULL;
constexpr std::uint64_t IBCS_BINARY_DIM_ROWS = 4096ULL;
constexpr std::uint64_t IBCS_BINARY_DIM_COLS = 4096ULL;
constexpr std::uint64_t IBCS_BINARY_DIM_ELEM = 1024ULL;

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
    for (std::uint32_t i = 0U; i < IBCS_BINARY_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_BINARY_U32_BYTES - 1U - i) * IBCS_BINARY_BYTE_BITS;
        out.push_back(static_cast<std::uint8_t>((value >> shift) &
                                                IBCS_BINARY_BYTE_MASK));
    }
}

/*
 * Function Name:    readU32
 * Input:            bytes - source byte vector;
 *                   offset - field start offset inside bytes.
 * Output:           none
 * Returns:          Decoded network-order unsigned 32-bit value.
 * Description:      Read one 32-bit field from a validated payload.
 */
std::uint32_t readU32(const Bytes &bytes, std::size_t offset)
{
    std::uint32_t value = 0U;
    for (std::uint32_t i = 0U; i < IBCS_BINARY_U32_BYTES; ++i)
    {
        value = (value << IBCS_BINARY_BYTE_BITS) |
                static_cast<std::uint32_t>(bytes[offset + i]);
    }
    return value;
}

/*
 * Function Name:    patchDataLen
 * Input:            frame - encoded frame whose header is updated;
 *                   value - declared payload length to write.
 * Output:           frame - data_len field replaced in place.
 * Returns:          none
 * Description:      Overwrite the network-order data_len field for
 *                   malformed length injection steps.
 */
void patchDataLen(Bytes &frame, std::uint32_t value)
{
    for (std::uint32_t i = 0U; i < IBCS_BINARY_U32_BYTES; ++i)
    {
        const std::uint32_t shift =
            (IBCS_BINARY_U32_BYTES - 1U - i) * IBCS_BINARY_BYTE_BITS;
        frame[IBCS_BINARY_OFF_DATA_LEN + i] =
            static_cast<std::uint8_t>((value >> shift) & IBCS_BINARY_BYTE_MASK);
    }
}

/*
 * Function Name:    makeBinaryEvent
 * Input:            kind - event kind byte;
 *                   status - event status byte;
 *                   op - operation category or identifier;
 *                   instance - service instance identifier;
 *                   run - run metadata identifier;
 *                   source - observation source identifier;
 *                   seq - request sequence identifier;
 *                   data - payload bytes.
 * Output:           none
 * Returns:          Event carrying the supplied fields and payload.
 * Description:      Build one S04 scenario event for fixture frames,
 *                   reject records, execute records or decisions.
 */
Event makeBinaryEvent(std::uint8_t kind, std::uint8_t status, std::uint64_t op,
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
 * Function Name:    eventFromHeader
 * Input:            header - parsed scenario header fields;
 *                   data - payload bytes attached to the log event.
 * Output:           none
 * Returns:          Event mirroring the header fields.
 * Description:      Build a log event from decoded header fields when
 *                   the complete frame payload is not valid.
 */
Event eventFromHeader(const IBCS_SCENARIO_HEADER_T &header, const Bytes &data)
{
    return makeBinaryEvent(header.kind, header.status, header.op,
                           header.instance, header.run, header.source,
                           header.seq, data);
}

/*
 * Function Name:    encodeCyclicPayload
 * Input:            rows - cyclic rows dimension;
 *                   cols - cyclic cols dimension;
 *                   elementBytes - cyclic element byte width;
 *                   input - input tensor bytes.
 * Output:           none
 * Returns:          16-byte application metadata followed by input bytes.
 * Description:      Serialize the S04 cyclic request payload including
 *                   application metadata, so the declared length covers
 *                   both metadata and tensor bytes.
 */
Bytes encodeCyclicPayload(std::uint64_t rows, std::uint64_t cols,
                          std::uint64_t elementBytes, const Bytes &input)
{
    Bytes payload;
    payload.reserve(static_cast<std::size_t>(IBCS_BINARY_META_BYTES) +
                    input.size());
    payload.push_back(IBCS_BINARY_META_VERSION);
    payload.push_back(0U);
    payload.push_back(0U);
    payload.push_back(0U);
    appendU32(static_cast<std::uint32_t>(rows), payload);
    appendU32(static_cast<std::uint32_t>(cols), payload);
    appendU32(static_cast<std::uint32_t>(elementBytes), payload);
    payload.insert(payload.end(), input.begin(), input.end());
    return payload;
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
 * Function Name:    sentinelIntact
 * Input:            buffer - receive or reply buffer to inspect;
 *                   begin - first offset that must stay untouched.
 * Output:           none
 * Returns:          True when every byte from begin remains the sentinel.
 * Description:      Verify the caller pre-filled bytes were not modified
 *                   on capacity failure or beyond a short reply length.
 */
bool sentinelIntact(const Bytes &buffer, std::size_t begin)
{
    for (std::size_t i = begin; i < buffer.size(); ++i)
    {
        if (buffer[i] != IBCS_BINARY_SENTINEL)
        {
            return false;
        }
    }
    return true;
}

/*
 * Function Name:    executeReverse
 * Input:            payload - raw tensor input bytes;
 *                   output - reversed tensor bytes on success.
 * Output:           output - reversed input bytes.
 * Returns:          Zero on success or the reject reason on failure.
 * Description:      Reject empty data by fixture convention; otherwise
 *                   reverse every byte using the declared length.
 */
std::uint8_t executeReverse(const Bytes &payload, Bytes &output)
{
    output.clear();
    if (payload.empty())
    {
        return IBCS_BINARY_REJECT_EMPTY_INPUT;
    }
    output.reserve(payload.size());
    for (std::size_t i = payload.size(); i > 0U; --i)
    {
        output.push_back(payload[i - 1U]);
    }
    return 0U;
}

/*
 * Function Name:    executeCyclic
 * Input:            payload - cyclic metadata plus input tensor bytes;
 *                   output - target-length output bytes on success.
 * Output:           output - reverse cyclic output bytes.
 * Returns:          Zero on success or the reject reason on failure.
 * Description:      Validate metadata, zero dimensions, overflow and
 *                   maximum target length before computing; then repeat
 *                   the non-empty input in reverse order until target.
 */
std::uint8_t executeCyclic(const Bytes &payload, Bytes &output)
{
    output.clear();
    if (payload.size() < static_cast<std::size_t>(IBCS_BINARY_META_BYTES))
    {
        return IBCS_BINARY_REJECT_META_INVALID;
    }
    if ((payload[IBCS_BINARY_META_OFF_VERSION] != IBCS_BINARY_META_VERSION) ||
        (payload[IBCS_BINARY_META_OFF_VERSION + 1U] != 0U) ||
        (payload[IBCS_BINARY_META_OFF_VERSION + 2U] != 0U) ||
        (payload[IBCS_BINARY_META_OFF_VERSION + 3U] != 0U))
    {
        return IBCS_BINARY_REJECT_META_INVALID;
    }
    const std::uint64_t rows = readU32(payload, IBCS_BINARY_META_OFF_ROWS);
    const std::uint64_t cols = readU32(payload, IBCS_BINARY_META_OFF_COLS);
    const std::uint64_t elementBytes =
        readU32(payload, IBCS_BINARY_META_OFF_ELEM);
    const Bytes input(payload.begin() + IBCS_BINARY_META_BYTES, payload.end());
    if ((rows == 0U) || (cols == 0U) || (elementBytes == 0U))
    {
        return IBCS_BINARY_REJECT_ZERO_DIM;
    }
    const std::uint64_t maxValue = std::numeric_limits<std::uint64_t>::max();
    bool overflow = false;
    std::uint64_t target = 0U;
    if (rows > (maxValue / cols))
    {
        overflow = true;
    }
    else
    {
        const std::uint64_t rowCols = rows * cols;
        if (rowCols > (maxValue / elementBytes))
        {
            overflow = true;
        }
        else
        {
            target = rowCols * elementBytes;
        }
    }
    if (overflow)
    {
        return IBCS_BINARY_REJECT_DIM_OVERFLOW;
    }
    if (target > static_cast<std::uint64_t>(IBCS_SCENARIO_MAX_PAYLOAD_BYTES))
    {
        return IBCS_BINARY_REJECT_DIM_TOO_LARGE;
    }
    if (input.empty())
    {
        return IBCS_BINARY_REJECT_EMPTY_INPUT;
    }
    output.reserve(static_cast<std::size_t>(target));
    std::uint64_t written = 0U;
    while (written < target)
    {
        for (std::size_t i = input.size(); (i > 0U) && (written < target); --i)
        {
            output.push_back(input[i - 1U]);
            ++written;
        }
    }
    return 0U;
}

/*
 * Function Name:    hostExpectedOutput
 * Input:            step - scripted step with input and dimensions;
 *                   expected - independently recomputed output bytes.
 * Output:           expected - expected output bytes on success.
 * Returns:          True when the step has a computable valid request.
 * Description:      Recompute the expected response by index on the
 *                   host side without sharing card algorithm code.
 */
bool hostExpectedOutput(const IBCS_BINARY_STEP_T &step, Bytes &expected)
{
    expected.clear();
    if (step.input.empty())
    {
        return false;
    }
    if (step.mode == IBCS_BINARY_STEP_REVERSE)
    {
        for (std::size_t i = 0U; i < step.input.size(); ++i)
        {
            expected.push_back(step.input[(step.input.size() - 1U) - i]);
        }
        return true;
    }
    if (step.mode == IBCS_BINARY_STEP_CYCLIC)
    {
        if ((step.rows == 0U) || (step.cols == 0U) || (step.elementBytes == 0U))
        {
            return false;
        }
        const std::uint64_t maxValue =
            std::numeric_limits<std::uint64_t>::max();
        if ((step.rows > (maxValue / step.cols)) ||
            ((step.rows * step.cols) > (maxValue / step.elementBytes)))
        {
            return false;
        }
        const std::uint64_t target =
            (step.rows * step.cols) * step.elementBytes;
        if (target >
            static_cast<std::uint64_t>(IBCS_SCENARIO_MAX_PAYLOAD_BYTES))
        {
            return false;
        }
        const std::size_t inputSize = step.input.size();
        for (std::uint64_t j = 0U; j < target; ++j)
        {
            const std::size_t offset = static_cast<std::size_t>(
                j % static_cast<std::uint64_t>(inputSize));
            expected.push_back(step.input[(inputSize - 1U) - offset]);
        }
        return true;
    }
    return false;
}

/*
 * Function Name:    expectedRequestFrameSize
 * Input:            step - scripted S04 step.
 * Output:           none
 * Returns:          Expected wire frame byte count for the request.
 * Description:      Compute the expected request frame size so the card
 *                   can receive with an exactly sufficient buffer.
 */
std::size_t expectedRequestFrameSize(const IBCS_BINARY_STEP_T &step)
{
    if (step.mode == IBCS_BINARY_STEP_LOCAL_LIMIT)
    {
        return static_cast<std::size_t>(IBCS_SCENARIO_MAX_FRAME_BYTES) + 1U;
    }
    if (step.malformed == IBCS_BINARY_MALFORMED_SHORT_HEADER)
    {
        return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) - 1U;
    }
    if (step.mode == IBCS_BINARY_STEP_CYCLIC)
    {
        return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
               static_cast<std::size_t>(IBCS_BINARY_META_BYTES) +
               step.input.size();
    }
    return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
           step.input.size();
}

/*
 * Function Name:    expectedReplyFrameSize
 * Input:            step - scripted S04 step.
 * Output:           none
 * Returns:          Expected usable reply frame byte count; zero for local
 *                   limit steps that never reach the card.
 * Description:      Compute the required reply size for host buffer
 *                   capacity and reply length checks.
 */
std::size_t expectedReplyFrameSize(const IBCS_BINARY_STEP_T &step)
{
    if (step.expect == IBCS_BINARY_EXPECT_OK)
    {
        if (step.mode == IBCS_BINARY_STEP_CYCLIC)
        {
            const std::uint64_t target =
                step.rows * step.cols * step.elementBytes;
            return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
                   static_cast<std::size_t>(target);
        }
        return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
               step.input.size();
    }
    if (step.expect == IBCS_BINARY_EXPECT_REPLY_TOO_SMALL)
    {
        return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) +
               step.input.size();
    }
    if (step.expect == IBCS_BINARY_EXPECT_LOCAL_LIMIT)
    {
        return 0U;
    }
    return static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES);
}

/*
 * Function Name:    replyCapacityForStep
 * Input:            step - scripted S04 step.
 * Output:           none
 * Returns:          Host reply buffer capacity for the step.
 * Description:      Derive equal, one-short, extra or local-limit reply
 *                   capacity from the required reply frame size.
 */
std::uint32_t replyCapacityForStep(const IBCS_BINARY_STEP_T &step)
{
    std::uint64_t needed =
        static_cast<std::uint64_t>(expectedReplyFrameSize(step));
    if (step.expect == IBCS_BINARY_EXPECT_LOCAL_LIMIT)
    {
        needed = static_cast<std::uint64_t>(IBCS_SCENARIO_HEADER_BYTES) +
                 static_cast<std::uint64_t>(IBCS_BINARY_CANONICAL_INPUT_BYTES);
    }
    else if (step.expect == IBCS_BINARY_EXPECT_REPLY_TOO_SMALL)
    {
        needed -= 1U;
    }
    else
    {
        needed += static_cast<std::uint64_t>(step.replyExtra);
    }
    return static_cast<std::uint32_t>(needed);
}

/*
 * Function Name:    makeStep
 * Input:            seq - request sequence identifier;
 *                   op - operation category;
 *                   mode - step execution mode;
 *                   expect - expected host outcome class;
 *                   compute - one when the card computes output;
 *                   input - tensor input bytes.
 * Output:           none
 * Returns:          Step descriptor with default capacity settings.
 * Description:      Construct one scripted S04 step for the shared list.
 */
IBCS_BINARY_STEP_T makeStep(std::uint64_t seq, std::uint64_t op,
                            std::uint8_t mode, std::uint8_t expect,
                            std::uint8_t compute, const Bytes &input)
{
    IBCS_BINARY_STEP_T step{};
    step.seq = seq;
    step.op = op;
    step.mode = mode;
    step.expect = expect;
    step.compute = compute;
    step.input = input;
    return step;
}

/*
 * Function Name:    makeCyclicStep
 * Input:            seq - request sequence identifier;
 *                   expect - expected host outcome class;
 *                   compute - one when the card computes output;
 *                   rows - cyclic rows dimension;
 *                   cols - cyclic cols dimension;
 *                   elementBytes - cyclic element byte width;
 *                   input - tensor input bytes.
 * Output:           none
 * Returns:          Cyclic step descriptor with dimensions attached.
 * Description:      Construct one scripted cyclic S04 step.
 */
IBCS_BINARY_STEP_T makeCyclicStep(std::uint64_t seq, std::uint8_t expect,
                                  std::uint8_t compute, std::uint64_t rows,
                                  std::uint64_t cols,
                                  std::uint64_t elementBytes,
                                  const Bytes &input)
{
    IBCS_BINARY_STEP_T step =
        makeStep(seq, IBCS_BINARY_OP_CYCLIC, IBCS_BINARY_STEP_CYCLIC, expect,
                 compute, input);
    step.rows = rows;
    step.cols = cols;
    step.elementBytes = elementBytes;
    return step;
}

/*
 * Function Name:    makeBinarySteps
 * Input:            none
 * Output:           none
 * Returns:          Complete ordered S04 fixture script.
 * Description:      Build the twenty-step script covering reverse,
 *                   capacity, malformed frames, rejects, cyclic payloads
 *                   and the host-only local maximum plus one probe.
 */
std::vector<IBCS_BINARY_STEP_T> makeBinarySteps()
{
    const Bytes canonical = {0x41U, 0x00U, 0xFFU, 0x42U};
    std::vector<IBCS_BINARY_STEP_T> steps;

    IBCS_BINARY_STEP_T step =
        makeStep(1U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                 IBCS_BINARY_EXPECT_OK, 1U, canonical);
    steps.push_back(step);

    step = makeStep(2U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_OK, 1U, {0xAAU, 0x00U});
    steps.push_back(step);

    step = makeStep(3U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_REPLY_TOO_SMALL, 1U, canonical);
    steps.push_back(step);

    step = makeStep(4U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_OK, 1U, {0x10U, 0x20U, 0x30U});
    steps.push_back(step);

    step = makeStep(5U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_REJECTED, 0U, Bytes());
    step.rejectReason = IBCS_BINARY_REJECT_EMPTY_INPUT;
    steps.push_back(step);

    step = makeStep(6U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_MALFORMED,
                    IBCS_BINARY_EXPECT_GENERIC_REJECT, 0U, canonical);
    step.malformed = IBCS_BINARY_MALFORMED_SHORT_HEADER;
    step.rejectReason = IBCS_BINARY_REJECT_HEADER_TOO_SHORT;
    steps.push_back(step);

    step = makeStep(7U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_MALFORMED,
                    IBCS_BINARY_EXPECT_REJECTED, 0U, canonical);
    step.malformed = IBCS_BINARY_MALFORMED_LENGTH_MISMATCH;
    step.rejectReason = IBCS_BINARY_REJECT_LENGTH_INVALID;
    steps.push_back(step);

    step = makeStep(8U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_MALFORMED,
                    IBCS_BINARY_EXPECT_REJECTED, 0U, canonical);
    step.malformed = IBCS_BINARY_MALFORMED_LENGTH_OVERFLOW;
    step.rejectReason = IBCS_BINARY_REJECT_LENGTH_INVALID;
    steps.push_back(step);

    step = makeStep(9U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_MALFORMED,
                    IBCS_BINARY_EXPECT_REJECTED, 0U, canonical);
    step.malformed = IBCS_BINARY_MALFORMED_LENGTH_WRAP;
    step.rejectReason = IBCS_BINARY_REJECT_LENGTH_INVALID;
    steps.push_back(step);

    step = makeStep(10U, IBCS_BINARY_OP_UNKNOWN, IBCS_BINARY_STEP_MALFORMED,
                    IBCS_BINARY_EXPECT_REJECTED, 0U, canonical);
    step.malformed = IBCS_BINARY_MALFORMED_UNKNOWN_OP;
    step.rejectReason = IBCS_BINARY_REJECT_UNKNOWN_OP;
    steps.push_back(step);

    step = makeStep(11U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_GENERIC_REJECT, 0U, canonical);
    step.recvShort = 1U;
    step.rejectReason = IBCS_BINARY_REJECT_RECV_TOO_SMALL;
    steps.push_back(step);

    step = makeStep(12U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_OK, 1U, {0x7EU, 0x00U, 0x7FU});
    steps.push_back(step);

    step =
        makeCyclicStep(13U, IBCS_BINARY_EXPECT_OK, 1U, 2U, 5U, 1U, canonical);
    step.replyExtra = 8U;
    steps.push_back(step);

    step = makeCyclicStep(14U, IBCS_BINARY_EXPECT_OK, 1U, 3U, 1U, 1U,
                          {0x01U, 0x02U, 0x03U, 0x04U, 0x05U});
    steps.push_back(step);

    step = makeCyclicStep(15U, IBCS_BINARY_EXPECT_REJECTED, 0U, 4U, 1U, 1U,
                          Bytes());
    step.rejectReason = IBCS_BINARY_REJECT_EMPTY_INPUT;
    steps.push_back(step);

    step = makeCyclicStep(16U, IBCS_BINARY_EXPECT_REJECTED, 0U, 0U, 4U, 1U,
                          {0xAAU, 0xBBU});
    step.rejectReason = IBCS_BINARY_REJECT_ZERO_DIM;
    steps.push_back(step);

    step = makeCyclicStep(17U, IBCS_BINARY_EXPECT_REJECTED, 0U,
                          IBCS_BINARY_DIM_MAX, IBCS_BINARY_DIM_MAX,
                          IBCS_BINARY_DIM_MAX, {0xAAU, 0xBBU});
    step.rejectReason = IBCS_BINARY_REJECT_DIM_OVERFLOW;
    steps.push_back(step);

    step = makeCyclicStep(18U, IBCS_BINARY_EXPECT_REJECTED, 0U,
                          IBCS_BINARY_DIM_ROWS, IBCS_BINARY_DIM_COLS,
                          IBCS_BINARY_DIM_ELEM, {0xAAU, 0xBBU});
    step.rejectReason = IBCS_BINARY_REJECT_DIM_TOO_LARGE;
    steps.push_back(step);

    step = makeStep(19U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_LOCAL_LIMIT,
                    IBCS_BINARY_EXPECT_LOCAL_LIMIT, 0U, Bytes());
    steps.push_back(step);

    step = makeStep(20U, IBCS_BINARY_OP_REVERSE, IBCS_BINARY_STEP_REVERSE,
                    IBCS_BINARY_EXPECT_OK, 1U, {0x55U, 0x66U});
    steps.push_back(step);

    return steps;
}

/*
 * Function Name:    buildRequestFrame
 * Input:            step - scripted S04 step;
 *                   source - profile source identifier;
 *                   requestEvent - log event with request header fields;
 *                   frame - actual bytes passed to ibcsCall.
 * Output:           requestEvent and frame populated.
 * Returns:          True when the request was constructed.
 * Description:      Build valid or deliberately malformed Event frames
 *                   for host submission, including the M+1 probe.
 */
bool buildRequestFrame(const IBCS_BINARY_STEP_T &step, std::uint64_t source,
                       Event &requestEvent, Bytes &frame)
{
    if (step.mode == IBCS_BINARY_STEP_LOCAL_LIMIT)
    {
        const std::size_t dataSize =
            expectedRequestFrameSize(step) -
            static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES);
        Bytes payload(dataSize, IBCS_BINARY_FILL_BYTE);
        const Event oversized = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REQUEST, 0U, step.op, IBCS_SCENARIO_INSTANCE,
            IBCS_BINARY_RUN, source, step.seq, payload);
        frame = encode(oversized);
        requestEvent = makeBinaryEvent(IBCS_SCENARIO_KIND_REQUEST, 0U, step.op,
                                       IBCS_SCENARIO_INSTANCE, IBCS_BINARY_RUN,
                                       source, step.seq, Bytes());
        return frame.size() == expectedRequestFrameSize(step);
    }

    Bytes payload = step.input;
    if (step.mode == IBCS_BINARY_STEP_CYCLIC)
    {
        payload = encodeCyclicPayload(step.rows, step.cols, step.elementBytes,
                                      step.input);
    }
    const Event event = makeBinaryEvent(IBCS_SCENARIO_KIND_REQUEST, 0U, step.op,
                                        IBCS_SCENARIO_INSTANCE, IBCS_BINARY_RUN,
                                        source, step.seq, payload);
    frame = encode(event);
    requestEvent = event;
    if (step.malformed == IBCS_BINARY_MALFORMED_SHORT_HEADER)
    {
        frame.resize(static_cast<std::size_t>(IBCS_SCENARIO_HEADER_BYTES) - 1U);
    }
    else if (step.malformed == IBCS_BINARY_MALFORMED_LENGTH_MISMATCH)
    {
        patchDataLen(frame, static_cast<std::uint32_t>(step.input.size() + 1U));
    }
    else if (step.malformed == IBCS_BINARY_MALFORMED_LENGTH_OVERFLOW)
    {
        patchDataLen(frame, IBCS_BINARY_OVERFLOW_LEN);
    }
    else if (step.malformed == IBCS_BINARY_MALFORMED_LENGTH_WRAP)
    {
        patchDataLen(frame, IBCS_BINARY_WRAP_LEN);
    }
    return frame.size() == expectedRequestFrameSize(step);
}

/*
 * Function Name:    logReject
 * Input:            log - event recorder;
 *                   reason - reject reason code;
 *                   requestEvent - request fields when a header existed;
 *                   source - profile source identifier.
 * Output:           log - reject record appended.
 * Returns:          none
 * Description:      Record one card rejection without emitting execute.
 */
void logReject(IBCS_SCENARIO_EVENT_LOG_T &log, std::uint8_t reason,
               const Event &requestEvent, std::uint64_t source)
{
    Event rejectEvent{};
    rejectEvent.kind = IBCS_BINARY_KIND_REJECT;
    rejectEvent.status = reason;
    rejectEvent.op = requestEvent.op;
    rejectEvent.instance = IBCS_SCENARIO_INSTANCE;
    rejectEvent.run = IBCS_BINARY_RUN;
    rejectEvent.source = source;
    rejectEvent.seq = requestEvent.seq;
    log.write("reject", rejectEvent.seq, rejectEvent, 0U, 0, Bytes(), Bytes());
}

/*
 * Function Name:    logExecute
 * Input:            log - event recorder;
 *                   requestEvent - validated request fields;
 *                   output - computed output bytes.
 * Output:           log - execute record appended.
 * Returns:          none
 * Description:      Record one card algorithm execution with output bytes.
 */
void logExecute(IBCS_SCENARIO_EVENT_LOG_T &log, const Event &requestEvent,
                const Bytes &output)
{
    Event executeEvent = makeBinaryEvent(
        IBCS_BINARY_KIND_EXECUTE, 0U, requestEvent.op, requestEvent.instance,
        requestEvent.run, requestEvent.source, requestEvent.seq, output);
    log.write("execute", executeEvent.seq, executeEvent, output.size(), 0,
              Bytes(), output);
}

/*
 * Function Name:    sendCardReply
 * Input:            channel - card RPC_SERVER channel;
 *                   replyEvent - reply event to send;
 *                   log - event recorder.
 * Output:           log - reply record appended.
 * Returns:          ibcsSend status.
 * Description:      Encode and send one reply frame and record it.
 */
IBCS_STATUS_E sendCardReply(IBCS_CHANNEL_T *channel, const Event &replyEvent,
                            IBCS_SCENARIO_EVENT_LOG_T &log)
{
    const Bytes replyFrame = encode(replyEvent);
    const IBCS_INPUT_T inputView = {
        replyFrame.data(), static_cast<std::uint32_t>(replyFrame.size())};
    const IBCS_STATUS_E sendStatus =
        ibcsSend(channel, &inputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
    log.write("reply", replyEvent.seq, replyEvent, replyFrame.size(),
              static_cast<std::int64_t>(sendStatus), replyFrame,
              replyEvent.data);
    return sendStatus;
}

/*
 * Function Name:    processWireStep
 * Input:            channel - card RPC_SERVER channel;
 *                   step - scripted wire step to process;
 *                   profile - validated S04 profile;
 *                   log - event recorder.
 * Output:           log - recv, reject/execute and reply records appended.
 * Returns:          True when the step completed and reply was sent.
 * Description:      Receive one request, validate header, declared
 *                   length, association metadata and dimensions, then
 *                   reject without computing or execute and reply.
 */
bool processWireStep(IBCS_CHANNEL_T *channel, const IBCS_BINARY_STEP_T &step,
                     const IBCS_SCENARIO_PROFILE_T &profile,
                     IBCS_SCENARIO_EVENT_LOG_T &log)
{
    const std::size_t frameSize = expectedRequestFrameSize(step);
    const std::size_t cap = step.recvShort != 0U ? (frameSize - 1U) : frameSize;
    Bytes recvBuffer(cap, IBCS_BINARY_SENTINEL);
    IBCS_OUTPUT_T outputView = {recvBuffer.data(),
                                static_cast<std::uint32_t>(cap), 0U};
    const IBCS_STATUS_E recvStatus =
        ibcsRecv(channel, &outputView, IBCS_SCENARIO_IO_TIMEOUT_MS);
    if (step.recvShort != 0U)
    {
        if (recvStatus == IBCS_TOO_SMALL)
        {
            log.write("recv", 0U, Event{}, outputView.len,
                      static_cast<std::int64_t>(recvStatus), Bytes(), Bytes());
            const bool intact =
                sentinelIntact(recvBuffer, 0U) && (outputView.len == frameSize);
            if (!intact)
            {
                return false;
            }
            logReject(log, IBCS_BINARY_REJECT_RECV_TOO_SMALL, Event{},
                      profile.source);
            const Event replyEvent = makeBinaryEvent(
                IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_GENERIC_REJECT, 0U,
                IBCS_SCENARIO_INSTANCE, 0U, profile.source, 0U, Bytes());
            return sendCardReply(channel, replyEvent, log) == IBCS_OK;
        }
        if (recvStatus != IBCS_OK)
        {
            log.write("recv", 0U, Event{}, outputView.len,
                      static_cast<std::int64_t>(recvStatus), Bytes(), Bytes());
            return false;
        }
    }
    else if (recvStatus != IBCS_OK)
    {
        log.write("recv", 0U, Event{}, outputView.len,
                  static_cast<std::int64_t>(recvStatus), Bytes(), Bytes());
        return false;
    }

    if (outputView.len > cap)
    {
        return false;
    }
    Bytes frame(recvBuffer.begin(), recvBuffer.begin() + outputView.len);
    Event decodedEvent{};
    const bool decodedOk = decode(frame, decodedEvent);
    IBCS_SCENARIO_HEADER_T header{};
    const bool headerOk = decodeHeader(frame, header);
    if (decodedOk)
    {
        log.write("recv", decodedEvent.seq, decodedEvent, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame,
                  decodedEvent.data);
    }
    else if (headerOk)
    {
        const Event headerEvent = eventFromHeader(header, Bytes());
        log.write("recv", headerEvent.seq, headerEvent, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, Bytes());
    }
    else
    {
        log.write("recv", 0U, Event{}, frame.size(),
                  static_cast<std::int64_t>(recvStatus), frame, Bytes());
    }

    if (!headerOk)
    {
        logReject(log, IBCS_BINARY_REJECT_HEADER_TOO_SHORT, Event{},
                  profile.source);
        const Event replyEvent = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_GENERIC_REJECT, 0U,
            IBCS_SCENARIO_INSTANCE, 0U, profile.source, 0U, Bytes());
        return sendCardReply(channel, replyEvent, log) == IBCS_OK;
    }

    IBCS_SCENARIO_HEADER_T validated{};
    if (!validateEventFrame(frame, IBCS_SCENARIO_MAX_FRAME_BYTES, validated))
    {
        const Event headerEvent = eventFromHeader(header, Bytes());
        logReject(log, IBCS_BINARY_REJECT_LENGTH_INVALID, headerEvent,
                  profile.source);
        const Event replyEvent = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_REJECTED, header.op,
            header.instance, header.run, header.source, header.seq, Bytes());
        return sendCardReply(channel, replyEvent, log) == IBCS_OK;
    }

    const Bytes payload(frame.begin() + IBCS_SCENARIO_HEADER_BYTES,
                        frame.end());
    const Event requestEvent = eventFromHeader(validated, payload);
    if ((validated.kind != IBCS_SCENARIO_KIND_REQUEST) ||
        (validated.status != 0U) ||
        (validated.instance != IBCS_SCENARIO_INSTANCE) ||
        (validated.run != IBCS_BINARY_RUN) ||
        (validated.source != profile.source))
    {
        logReject(log, IBCS_BINARY_REJECT_HEADER_FIELDS, requestEvent,
                  profile.source);
        const Event replyEvent = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_REJECTED, validated.op,
            validated.instance, validated.run, validated.source, validated.seq,
            Bytes());
        return sendCardReply(channel, replyEvent, log) == IBCS_OK;
    }

    Bytes output;
    std::uint8_t reason = 0U;
    if (validated.op == IBCS_BINARY_OP_REVERSE)
    {
        reason = executeReverse(payload, output);
    }
    else if (validated.op == IBCS_BINARY_OP_CYCLIC)
    {
        reason = executeCyclic(payload, output);
    }
    else
    {
        reason = IBCS_BINARY_REJECT_UNKNOWN_OP;
    }
    if (reason != 0U)
    {
        logReject(log, reason, requestEvent, profile.source);
        const Event replyEvent = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_REJECTED,
            requestEvent.op, requestEvent.instance, requestEvent.run,
            requestEvent.source, requestEvent.seq, Bytes());
        return sendCardReply(channel, replyEvent, log) == IBCS_OK;
    }
    logExecute(log, requestEvent, output);
    const Event replyEvent = makeBinaryEvent(
        IBCS_SCENARIO_KIND_REPLY, IBCS_BINARY_STATUS_OK, requestEvent.op,
        requestEvent.instance, requestEvent.run, requestEvent.source,
        requestEvent.seq, output);
    return sendCardReply(channel, replyEvent, log) == IBCS_OK;
}

/*
 * Function Name:    expectedDecisionForStep
 * Input:            step - scripted S04 step.
 * Output:           none
 * Returns:          Expected host decision code for the step.
 * Description:      Map the expected outcome class to decision status.
 */
std::uint8_t expectedDecisionForStep(const IBCS_BINARY_STEP_T &step)
{
    if (step.expect == IBCS_BINARY_EXPECT_OK)
    {
        return IBCS_BINARY_DECISION_OK;
    }
    if (step.expect == IBCS_BINARY_EXPECT_REJECTED)
    {
        return IBCS_BINARY_DECISION_REJECTED;
    }
    if (step.expect == IBCS_BINARY_EXPECT_GENERIC_REJECT)
    {
        return IBCS_BINARY_DECISION_GENERIC_REJECT;
    }
    if (step.expect == IBCS_BINARY_EXPECT_REPLY_TOO_SMALL)
    {
        return IBCS_BINARY_DECISION_REPLY_TOO_SMALL;
    }
    return IBCS_BINARY_DECISION_LOCAL_LIMIT;
}

/*
 * Function Name:    validateHostStep
 * Input:            step - scripted S04 step;
 *                   callStatus - ibcsCall return value;
 *                   replyBuffer - caller reply buffer with sentinels;
 *                   replyLen - length reported by ibcsCall;
 *                   replyEvent - decoded reply event when available;
 *                   replyDecoded - whether reply frame decoded;
 *                   replyFrame - decoded reply frame when available.
 * Output:           replyDecoded and replyFrame populated on success.
 * Returns:          Host decision code for the step.
 * Description:      Independently validate call status, capacity/sentinel
 *                   behavior, reply association and expected bytes.
 */
std::uint8_t validateHostStep(const IBCS_BINARY_STEP_T &step,
                              std::uint64_t source, IBCS_STATUS_E callStatus,
                              const Bytes &replyBuffer, std::uint32_t replyLen,
                              Event &replyEvent, bool &replyDecoded,
                              Bytes &replyFrame)
{
    replyDecoded = false;
    replyFrame.clear();
    const std::uint32_t cap = static_cast<std::uint32_t>(replyBuffer.size());

    if (step.expect == IBCS_BINARY_EXPECT_REPLY_TOO_SMALL)
    {
        const std::uint32_t needed =
            static_cast<std::uint32_t>(expectedReplyFrameSize(step));
        if ((callStatus == IBCS_TOO_SMALL) && (replyLen == needed) &&
            sentinelIntact(replyBuffer, 0U))
        {
            return IBCS_BINARY_DECISION_REPLY_TOO_SMALL;
        }
        return IBCS_BINARY_DECISION_MISMATCH;
    }
    if (step.expect == IBCS_BINARY_EXPECT_LOCAL_LIMIT)
    {
        if ((callStatus == IBCS_LIMIT) && (replyLen == 0U) &&
            sentinelIntact(replyBuffer, 0U))
        {
            return IBCS_BINARY_DECISION_LOCAL_LIMIT;
        }
        return IBCS_BINARY_DECISION_MISMATCH;
    }

    const std::uint32_t needed =
        static_cast<std::uint32_t>(expectedReplyFrameSize(step));
    if ((callStatus != IBCS_OK) || (replyLen != needed) || (replyLen > cap))
    {
        return IBCS_BINARY_DECISION_MISMATCH;
    }
    if ((cap > replyLen) && (!sentinelIntact(replyBuffer, replyLen)))
    {
        return IBCS_BINARY_DECISION_MISMATCH;
    }
    replyFrame.assign(replyBuffer.begin(), replyBuffer.begin() + replyLen);
    replyDecoded = decode(replyFrame, replyEvent);
    if (!replyDecoded)
    {
        return IBCS_BINARY_DECISION_MISMATCH;
    }

    if (step.expect == IBCS_BINARY_EXPECT_OK)
    {
        Bytes expectedOutput;
        if (!hostExpectedOutput(step, expectedOutput))
        {
            return IBCS_BINARY_DECISION_MISMATCH;
        }
        const Event requestEvent = makeBinaryEvent(
            IBCS_SCENARIO_KIND_REQUEST, 0U, step.op, IBCS_SCENARIO_INSTANCE,
            IBCS_BINARY_RUN, source, step.seq, Bytes());
        const bool echoOk = (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
                            (replyEvent.status == IBCS_BINARY_STATUS_OK) &&
                            (replyEvent.op == requestEvent.op) &&
                            (replyEvent.instance == requestEvent.instance) &&
                            (replyEvent.run == requestEvent.run) &&
                            (replyEvent.source == requestEvent.source) &&
                            (replyEvent.seq == requestEvent.seq) &&
                            (replyEvent.data == expectedOutput);
        if (!echoOk)
        {
            return IBCS_BINARY_DECISION_MISMATCH;
        }
        return IBCS_BINARY_DECISION_OK;
    }
    if (step.expect == IBCS_BINARY_EXPECT_REJECTED)
    {
        const bool rejectOk =
            (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
            (replyEvent.status == IBCS_BINARY_STATUS_REJECTED) &&
            (replyEvent.op == step.op) && (replyEvent.source == source) &&
            (replyEvent.instance == IBCS_SCENARIO_INSTANCE) &&
            (replyEvent.run == IBCS_BINARY_RUN) &&
            (replyEvent.seq == step.seq) && replyEvent.data.empty();
        if (!rejectOk)
        {
            return IBCS_BINARY_DECISION_MISMATCH;
        }
        return IBCS_BINARY_DECISION_REJECTED;
    }
    if (step.expect == IBCS_BINARY_EXPECT_GENERIC_REJECT)
    {
        const bool genericOk =
            (replyEvent.kind == IBCS_SCENARIO_KIND_REPLY) &&
            (replyEvent.status == IBCS_BINARY_STATUS_GENERIC_REJECT) &&
            (replyEvent.op == 0U) && (replyEvent.seq == 0U) &&
            replyEvent.data.empty();
        if (!genericOk)
        {
            return IBCS_BINARY_DECISION_MISMATCH;
        }
        return IBCS_BINARY_DECISION_GENERIC_REJECT;
    }
    return IBCS_BINARY_DECISION_MISMATCH;
}
}  // namespace

/*
 * Function Name:    binarySteps
 * Input:            none
 * Output:           none
 * Returns:          Ordered S04 host and card fixture script.
 * Description:      Return the shared S04 step table covering reverse,
 *                   cyclic, capacity, malformed, limit and empty cases.
 */
const std::vector<IBCS_BINARY_STEP_T> &binarySteps()
{
    static const std::vector<IBCS_BINARY_STEP_T> steps = makeBinarySteps();
    return steps;
}

/*
 * Function Name:    validateBinaryProfile
 * Input:            profile - parsed S04 profile to validate.
 * Output:           error - diagnostic text on failure.
 * Returns:          True when the profile fits the S04 fixture limits.
 * Description:      Confirm the S04 profile case, counts, byte sizes,
 *                   canonical payload, zero timing and shared vectors.
 */
bool validateBinaryProfile(const IBCS_SCENARIO_PROFILE_T &profile,
                           std::string &error)
{
    if (profile.caseName != "S04")
    {
        error = "binary profile requires case=S04";
        return false;
    }
    if (profile.count != static_cast<std::uint64_t>(IBCS_BINARY_WIRE_COUNT))
    {
        error = "binary profile requires count=19";
        return false;
    }
    if ((profile.inputBytes !=
         static_cast<std::uint64_t>(IBCS_BINARY_CANONICAL_INPUT_BYTES)) ||
        (profile.outputBytes !=
         static_cast<std::uint64_t>(IBCS_BINARY_MAX_SCRIPT_OUTPUT_BYTES)))
    {
        error = "binary profile byte counts do not match fixture";
        return false;
    }
    if ((profile.intervalMs != 0U) || (profile.processingMs != 0U) ||
        (profile.pauseAt != -1))
    {
        error = "binary profile requires zero timing and no pause";
        return false;
    }
    const Bytes canonical = {0x41U, 0x00U, 0xFFU, 0x42U};
    if (profile.payload != canonical)
    {
        error = "binary profile payload must be 41 00 ff 42";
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
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".host.events";
    if (!log.open(eventPath, "host", caseName, error))
    {
        std::cerr << "[scenario_host] " << error << "\n";
        return IBCS_BINARY_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    const Event contextEvent =
        makeBinaryEvent(0U, 0U, 0U, 0U, 0U, profile.source, 0U, Bytes());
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
        return IBCS_BINARY_EXIT_FAIL;
    }

    bool ok = true;
    const std::vector<IBCS_BINARY_STEP_T> &steps = binarySteps();
    for (std::size_t index = 0U; index < steps.size(); ++index)
    {
        const IBCS_BINARY_STEP_T &step = steps[index];
        Event requestEvent{};
        Bytes requestFrame;
        if (!buildRequestFrame(step, profile.source, requestEvent,
                               requestFrame))
        {
            ok = false;
            std::cerr << "[scenario_host] request build failed seq=" << step.seq
                      << "\n";
            break;
        }
        const std::uint32_t replyCap = replyCapacityForStep(step);
        Bytes replyBuffer(replyCap, IBCS_BINARY_SENTINEL);
        IBCS_OUTPUT_T replyView = {replyBuffer.data(), replyCap, 0U};
        const IBCS_INPUT_T requestView = {
            requestFrame.data(),
            static_cast<std::uint32_t>(requestFrame.size())};
        const IBCS_STATUS_E callStatus = ibcsCall(
            channel, &requestView, &replyView, IBCS_SCENARIO_IO_TIMEOUT_MS);
        Event replyEvent{};
        bool replyDecoded = false;
        Bytes replyFrame;
        const std::uint8_t decision = validateHostStep(
            step, profile.source, callStatus, replyBuffer, replyView.len,
            replyEvent, replyDecoded, replyFrame);
        const std::uint8_t expectedDecision = expectedDecisionForStep(step);
        if (decision != expectedDecision)
        {
            std::cerr << "[scenario_host] decision mismatch seq=" << step.seq
                      << " decision=" << static_cast<std::uint32_t>(decision)
                      << "\n";
        }

        const Bytes sendFrame = (step.mode == IBCS_BINARY_STEP_LOCAL_LIMIT)
                                    ? Bytes()
                                    : requestFrame;
        log.write("send", step.seq, requestEvent, requestFrame.size(),
                  static_cast<std::int64_t>(callStatus), sendFrame,
                  requestEvent.data);
        if (replyDecoded)
        {
            log.write("recv", replyEvent.seq, replyEvent, replyView.len,
                      static_cast<std::int64_t>(callStatus), replyFrame,
                      replyEvent.data);
        }
        else
        {
            log.write("recv", 0U, Event{}, replyView.len,
                      static_cast<std::int64_t>(callStatus), replyFrame,
                      Bytes());
        }
        const Bytes decisionData = replyDecoded ? replyEvent.data : Bytes();
        const Event decisionEvent =
            makeBinaryEvent(IBCS_BINARY_KIND_DECISION, decision, step.op,
                            IBCS_SCENARIO_INSTANCE, IBCS_BINARY_RUN,
                            profile.source, step.seq, decisionData);
        log.write("decision", step.seq, decisionEvent, replyView.len,
                  static_cast<std::int64_t>(callStatus), replyFrame,
                  decisionData);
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
        std::cout << "[scenario_host] S04 ok steps=" << steps.size() << "\n";
    }
    log.close();
    return ok ? IBCS_BINARY_EXIT_OK : IBCS_BINARY_EXIT_FAIL;
}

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
                  const IBCS_SCENARIO_PROFILE_T &profile)
{
    IBCS_SCENARIO_EVENT_LOG_T log;
    std::string error;
    const std::string eventPath = profilePath + ".card.events";
    if (!log.open(eventPath, "card", caseName, error))
    {
        std::cerr << "[scenario_card] " << error << "\n";
        return IBCS_BINARY_EXIT_FAIL;
    }
    logDecodeVectors(log, profile);

    const Event contextEvent =
        makeBinaryEvent(0U, 0U, 0U, 0U, 0U, profile.source, 0U, Bytes());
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
        return IBCS_BINARY_EXIT_FAIL;
    }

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
        return IBCS_BINARY_EXIT_FAIL;
    }
    std::cout << "[scenario_card] ready case=" << caseName
              << " job=" << jobEndpoint << std::endl;

    bool ok = true;
    const std::vector<IBCS_BINARY_STEP_T> &steps = binarySteps();
    std::uint64_t wireCount = 0U;
    for (std::size_t index = 0U; (index < steps.size()) && ok; ++index)
    {
        const IBCS_BINARY_STEP_T &step = steps[index];
        if (step.mode == IBCS_BINARY_STEP_LOCAL_LIMIT)
        {
            continue;
        }
        ++wireCount;
        if (!processWireStep(channel, step, profile, log))
        {
            ok = false;
        }
    }
    if (wireCount != profile.count)
    {
        ok = false;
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
        std::cout << "[scenario_card] S04 ok wire=" << wireCount << "\n";
    }
    log.close();
    return ok ? IBCS_BINARY_EXIT_OK : IBCS_BINARY_EXIT_FAIL;
}

}  // namespace ibcstest
