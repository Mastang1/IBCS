/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        main.cpp
 * Author:      IBCS Team
 * Description: Minimal C++17 consumer for installed IBCS package checks.
 * History:     2026-12-23  T011  initial typed binding and API checks.
 *              2026-12-24  T025  scenario hosts and local paired send.
 *              2026-12-24  T401  installed callback server over TCP.
 **********************************************************************/
/*
 * Consumes only the installed public header and shared library through
 * IBCS::ibcs. Without arguments it binds the seven public functions to
 * exact typed function pointers and checks deterministic entry statuses.
 * With one endpoint, it checks the callback path over TCP.
 * With CASE CTRL JOB RESULT PROFILE it acts as an independent host client
 * for the S01, S02, S03 and S04 scenario fixtures or runs the local paired
 * stream send positive example. It never sends on a host request handle.
 */
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

#include "ibcs.h"

/* Exact function pointer types bound to the seven public entries. */
typedef IBCS_STATUS_E (*IBCS_CONSUMER_OPEN_FN_T)(IBCS_CHANNEL_T **,
                                                 const IBCS_CONFIG_T *);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_CLOSE_FN_T)(IBCS_CHANNEL_T **);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_CALL_FN_T)(IBCS_CHANNEL_T *,
                                                 const IBCS_INPUT_T *,
                                                 IBCS_OUTPUT_T *, uint32_t);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_SEND_FN_T)(IBCS_CHANNEL_T *,
                                                 const IBCS_INPUT_T *,
                                                 uint32_t);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_RECV_FN_T)(IBCS_CHANNEL_T *,
                                                 IBCS_OUTPUT_T *, uint32_t);

/* Specify callback and server entry types independently of the SDK. */
typedef IBCS_STATUS_E (*IBCS_CONSUMER_HANDLER_T)(const IBCS_INPUT_T *request,
                                                 IBCS_OUTPUT_T *reply,
                                                 void *userData);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_SET_FN_T)(IBCS_CHANNEL_T *channel,
                                                IBCS_CONSUMER_HANDLER_T handler,
                                                void *userData);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_START_FN_T)(IBCS_CHANNEL_T *channel);

/* Exact 03 section 1 function signatures checked in C++17. */
static_assert(std::is_same<decltype(&ibcsOpen), IBCS_CONSUMER_OPEN_FN_T>::value,
              "ibcsOpen signature mismatch");
static_assert(
    std::is_same<decltype(&ibcsClose), IBCS_CONSUMER_CLOSE_FN_T>::value,
    "ibcsClose signature mismatch");
static_assert(std::is_same<decltype(&ibcsCall), IBCS_CONSUMER_CALL_FN_T>::value,
              "ibcsCall signature mismatch");
static_assert(std::is_same<decltype(&ibcsSend), IBCS_CONSUMER_SEND_FN_T>::value,
              "ibcsSend signature mismatch");
static_assert(std::is_same<decltype(&ibcsRecv), IBCS_CONSUMER_RECV_FN_T>::value,
              "ibcsRecv signature mismatch");

static_assert(std::is_same_v<IBCS_REQUEST_HANDLER_T, IBCS_CONSUMER_HANDLER_T>,
              "request handler signature mismatch");
static_assert(
    std::is_same_v<decltype(&ibcsSetRequestHandler), IBCS_CONSUMER_SET_FN_T>,
    "ibcsSetRequestHandler signature mismatch");
static_assert(
    std::is_same_v<decltype(&ibcsStartServer), IBCS_CONSUMER_START_FN_T>,
    "ibcsStartServer signature mismatch");

/* Role and status values from interface design section 1. */
static_assert(IBCS_RPC_CLIENT == 1, "IBCS_RPC_CLIENT value");
static_assert(IBCS_RPC_SERVER == 2, "IBCS_RPC_SERVER value");
static_assert(IBCS_STREAM_TX == 3, "IBCS_STREAM_TX value");
static_assert(IBCS_STREAM_RX == 4, "IBCS_STREAM_RX value");
static_assert(IBCS_QUEUE_POLICY_DEFAULT == 0, "default queue policy value");
static_assert(IBCS_QUEUE_POLICY_DROP_OLDEST == 1, "drop-oldest value");
static_assert(IBCS_OK == 0, "IBCS_OK value");
static_assert(IBCS_INVALID == -1, "IBCS_INVALID value");
static_assert(IBCS_STATE == -2, "IBCS_STATE value");
static_assert(IBCS_TIMEOUT == -3, "IBCS_TIMEOUT value");
static_assert(IBCS_TOO_SMALL == -4, "IBCS_TOO_SMALL value");
static_assert(IBCS_LIMIT == -5, "IBCS_LIMIT value");
static_assert(IBCS_IO == -6, "IBCS_IO value");
static_assert(IBCS_PROTOCOL == -7, "IBCS_PROTOCOL value");
static_assert(IBCS_NOMEM == -8, "IBCS_NOMEM value");

namespace
{
/* Endpoint text used only for deterministic local status checks. */
constexpr char IBCS_CONSUMER_ENDPOINT[] = "tcp://127.0.0.1:1";
/* Pre-set length value that error paths must clear to zero. */
constexpr uint32_t IBCS_CONSUMER_PRESET_LEN = 99U;
/* Scenario protocol constants fixed by the T018 test fixture. */
constexpr uint8_t IBCS_CONSUMER_KIND_REQUEST = 1U;
constexpr uint8_t IBCS_CONSUMER_KIND_REPLY = 2U;
constexpr uint64_t IBCS_CONSUMER_INSTANCE = 0x494E5354ULL;
constexpr uint64_t IBCS_CONSUMER_RUN = 1ULL;
constexpr uint32_t IBCS_CONSUMER_HEADER_BYTES = 46U;
constexpr uint32_t IBCS_CONSUMER_IO_TIMEOUT_MS = 10000U;
constexpr uint32_t IBCS_CONSUMER_CTRL_TIMEOUT_MS = 5000U;
constexpr uint32_t IBCS_CONSUMER_SHORT_TIMEOUT_MS = 120U;
constexpr uint32_t IBCS_CONSUMER_S01_REPLY_CAP = 110U;
constexpr uint32_t IBCS_CONSUMER_S02_FRAME_CAP = 86U;
constexpr uint32_t IBCS_CONSUMER_S03_REPLY_CAP = 94U;
constexpr uint32_t IBCS_CONSUMER_S04_FRAME_CAP = 128U;
constexpr uint32_t IBCS_CONSUMER_S04_REPLY_CAP = 96U;
constexpr uint8_t IBCS_CONSUMER_S04_SENTINEL = 0xA5U;
constexpr uint8_t IBCS_CONSUMER_S04_FILL = 0x5AU;
constexpr uint32_t IBCS_CONSUMER_MAX_TARGETS = 4U;
constexpr uint8_t IBCS_CONSUMER_S01_STATUS_OK = 0U;
constexpr uint8_t IBCS_CONSUMER_S01_STATUS_UNAVAILABLE = 1U;
constexpr uint8_t IBCS_CONSUMER_S01_STATUS_MODEL_NOT_READY = 2U;
constexpr uint8_t IBCS_CONSUMER_S01_STATUS_INFERENCE_FAILED = 3U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_CACHE_ONLY = 1U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_STREAM = 2U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_TRIGGER = 3U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_NONE = 4U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_MODEL = 5U;
constexpr uint8_t IBCS_CONSUMER_S01_INJECT_INFER = 6U;
constexpr uint64_t IBCS_CONSUMER_CTRL_OP_START = 0x53544152ULL;
constexpr uint64_t IBCS_CONSUMER_CTRL_OP_QUERY = 0x51554552ULL;
constexpr uint64_t IBCS_CONSUMER_CTRL_OP_STOP = 0x53544F50ULL;
constexpr uint8_t IBCS_CONSUMER_CTRL_ACTION_START = 1U;
constexpr uint8_t IBCS_CONSUMER_CTRL_ACTION_QUERY = 2U;
constexpr uint8_t IBCS_CONSUMER_CTRL_ACTION_STOP = 3U;
constexpr uint8_t IBCS_CONSUMER_CTRL_OK = 0U;
constexpr uint8_t IBCS_CONSUMER_CTRL_ACCEPTED = 1U;
constexpr uint8_t IBCS_CONSUMER_CTRL_REJECTED = 2U;
constexpr uint8_t IBCS_CONSUMER_CTRL_STATE_IDLE = 1U;
constexpr uint8_t IBCS_CONSUMER_CTRL_STATE_STARTING = 2U;
constexpr uint8_t IBCS_CONSUMER_CTRL_STATE_RUNNING = 3U;
constexpr uint8_t IBCS_CONSUMER_CTRL_STATE_STOPPING = 4U;
constexpr uint8_t IBCS_CONSUMER_RESULT_OBS_KIND = 0x41U;
constexpr uint64_t IBCS_CONSUMER_RESULT_OP = 0x5245534CULL;
constexpr uint8_t IBCS_CONSUMER_S02_SOURCE_WRONG = 2U;
constexpr uint8_t IBCS_CONSUMER_S02_STATE_IDLE = 1U;
constexpr uint8_t IBCS_CONSUMER_S02_STATE_RUNNING = 2U;
constexpr uint64_t IBCS_CONSUMER_S02_RUN_ONE = 5ULL;
constexpr uint64_t IBCS_CONSUMER_S02_RUN_TWO = 6ULL;
constexpr uint64_t IBCS_CONSUMER_S04_OP_REVERSE = 0x42524556ULL;
constexpr uint64_t IBCS_CONSUMER_S04_OP_CYCLIC = 0x42435943ULL;
constexpr uint64_t IBCS_CONSUMER_S04_OP_UNKNOWN = 0x42444144ULL;
constexpr uint8_t IBCS_CONSUMER_S04_STATUS_OK = 0U;
constexpr uint8_t IBCS_CONSUMER_S04_STATUS_REJECTED = 1U;
constexpr uint8_t IBCS_CONSUMER_S04_STATUS_GENERIC = 2U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_NONE = 0U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_SHORT = 1U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_LENGTH = 2U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_OVERFLOW = 3U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_WRAP = 4U;
constexpr uint8_t IBCS_CONSUMER_S04_MALFORMED_UNKNOWN = 5U;
constexpr uint8_t IBCS_CONSUMER_S04_MODE_REVERSE = 1U;
constexpr uint8_t IBCS_CONSUMER_S04_MODE_CYCLIC = 2U;
constexpr uint8_t IBCS_CONSUMER_S04_MODE_MALFORMED = 3U;
constexpr uint8_t IBCS_CONSUMER_S04_MODE_LOCAL_LIMIT = 4U;
constexpr uint8_t IBCS_CONSUMER_S04_EXPECT_OK = 1U;
constexpr uint8_t IBCS_CONSUMER_S04_EXPECT_REJECTED = 2U;
constexpr uint8_t IBCS_CONSUMER_S04_EXPECT_GENERIC = 3U;
constexpr uint8_t IBCS_CONSUMER_S04_EXPECT_TOO_SMALL = 4U;
constexpr uint8_t IBCS_CONSUMER_S04_EXPECT_LIMIT = 5U;

/* Public API call counters for one consumer process run. */
struct IBCS_CONSUMER_OPS_T
{
    uint32_t opens;
    uint32_t closes;
    uint32_t calls;
    uint32_t recvs;
    uint32_t sends;
};

/* Decoded scenario event header and payload view. */
struct IBCS_CONSUMER_EVENT_T
{
    uint8_t kind;
    uint8_t status;
    uint64_t op;
    uint64_t instance;
    uint64_t run;
    uint64_t source;
    uint64_t seq;
    uint32_t dataLen;
};

/* One scripted S01 host request with expected reply targets. */
struct IBCS_CONSUMER_S01_STEP_T
{
    uint64_t op;
    uint64_t seq;
    uint8_t policy;
    uint8_t injection;
    uint64_t artifact;
    uint8_t expectedStatus;
    uint8_t targetCount;
    uint64_t targets[2];
};

/* One scripted S02 observation with expected host qualification. */
struct IBCS_CONSUMER_S02_OBS_T
{
    uint64_t source;
    uint64_t run;
    uint64_t seq;
    uint8_t status;
    uint8_t adopt;
    uint8_t count;
    uint64_t targets[IBCS_CONSUMER_MAX_TARGETS];
};

/* S02 host qualification state and adoption counters. */
struct IBCS_CONSUMER_S02_HOST_T
{
    bool activeValid;
    uint64_t activeRun;
    bool retiredValid;
    uint64_t retiredRun;
    bool lastSeqValid;
    uint64_t lastSeq;
    uint32_t adoptedBatch1;
    uint32_t batch1Counts[4];
    uint32_t emptySeqs[2];
    uint32_t emptyCount;
    uint32_t adoptedBatch2;
    uint32_t staleDeliveries;
};

/* One scripted S03 wire control request with expected reply fields. */
struct IBCS_CONSUMER_S03_STEP_T
{
    uint64_t seq;
    uint8_t action;
    uint8_t mode;
    uint8_t result;
    uint8_t state;
    uint64_t run;
    uint64_t obsRun;
    uint64_t obsSeq;
    uint32_t timeoutMs;
};

/* One scripted S04 binary input step. */
struct IBCS_CONSUMER_S04_STEP_T
{
    uint64_t seq;
    uint64_t op;
    uint8_t mode;
    uint8_t malformed;
    uint8_t expect;
    uint8_t recvShort;
    uint8_t replyExtra;
    uint64_t rows;
    uint64_t cols;
    uint64_t elementBytes;
    const uint8_t *input;
    size_t inputLen;
};

const IBCS_CONSUMER_S01_STEP_T IBCS_CONSUMER_S01_STEPS[] = {
    {0x4C4F4341ULL,
     0ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {201ULL, 202ULL}},
    {0x4C4F4342ULL,
     1ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_TRIGGER,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     0U,
     {0ULL, 0ULL}},
    {0x4C4F4343ULL,
     2ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {301ULL, 302ULL}},
    {0x4C4F4344ULL,
     3ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_CACHE_ONLY,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_UNAVAILABLE,
     0U,
     {0ULL, 0ULL}},
    {0x4C4F4345ULL,
     4ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {401ULL, 402ULL}},
    {0x4C4F4346ULL,
     5ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_NONE,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_UNAVAILABLE,
     0U,
     {0ULL, 0ULL}},
    {0x4C4F4347ULL,
     6ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {501ULL, 502ULL}},
    {0x4C4F4348ULL,
     7ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_MODEL,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_MODEL_NOT_READY,
     0U,
     {0ULL, 0ULL}},
    {0x4C4F4349ULL,
     8ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {601ULL, 602ULL}},
    {0x4C4F434AULL,
     9ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_INFER,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_INFERENCE_FAILED,
     0U,
     {0ULL, 0ULL}},
    {0x4C4F434BULL,
     10ULL,
     1U,
     IBCS_CONSUMER_S01_INJECT_CACHE_ONLY,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     1U,
     {8101ULL, 0ULL}},
    {0x4C4F434CULL,
     11ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     1ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {701ULL, 702ULL}},
    {0x4C4F434DULL,
     12ULL,
     0U,
     IBCS_CONSUMER_S01_INJECT_STREAM,
     2ULL,
     IBCS_CONSUMER_S01_STATUS_OK,
     2U,
     {801ULL, 802ULL}},
};

const IBCS_CONSUMER_S02_OBS_T IBCS_CONSUMER_S02_OBS[] = {
    {0ULL, 4ULL, 99ULL, 0U, 0U, 1U, {71ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 100ULL, 0U, 1U, 2U, {11ULL, 12ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 101ULL, 0U, 1U, 0U, {0ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 102ULL, 0U, 1U, 0U, {0ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 103ULL, 0U, 1U, 3U, {31ULL, 32ULL, 33ULL, 0ULL}},
    {0ULL, 5ULL, 104ULL, 1U, 0U, 0U, {0ULL, 0ULL, 0ULL, 0ULL}},
    {2ULL, 5ULL, 105ULL, 0U, 0U, 1U, {9ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 106ULL, 0U, 0U, 1U, {8ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 5ULL, 107ULL, 0U, 0U, 1U, {7ULL, 0ULL, 0ULL, 0ULL}},
    {0ULL, 6ULL, 200ULL, 0U, 1U, 2U, {41ULL, 42ULL, 0ULL, 0ULL}},
    {0ULL, 6ULL, 201ULL, 0U, 1U, 0U, {0ULL, 0ULL, 0ULL, 0ULL}},
};

const IBCS_CONSUMER_S03_STEP_T IBCS_CONSUMER_S03_STEPS[] = {
    {0ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {1ULL, IBCS_CONSUMER_CTRL_ACTION_START, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 1ULL, 1ULL, 101ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {2ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 1ULL, 1ULL, 102ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {3ULL, IBCS_CONSUMER_CTRL_ACTION_STOP, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {4ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {5ULL, IBCS_CONSUMER_CTRL_ACTION_START, 1U, IBCS_CONSUMER_CTRL_ACCEPTED,
     IBCS_CONSUMER_CTRL_STATE_STARTING, 7ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {7ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 1U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 7ULL, 7ULL, 701ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {8ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 7ULL, 7ULL, 702ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {9ULL, IBCS_CONSUMER_CTRL_ACTION_STOP, 1U, IBCS_CONSUMER_CTRL_ACCEPTED,
     IBCS_CONSUMER_CTRL_STATE_STOPPING, 7ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {11ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 2U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_STOPPING, 7ULL, 7ULL, 703ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {12ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 3U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {13ULL, IBCS_CONSUMER_CTRL_ACTION_START, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 8ULL, 8ULL, 801ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {14ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 5U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 8ULL, 7ULL, 704ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {15ULL, IBCS_CONSUMER_CTRL_ACTION_STOP, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {16ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {17ULL, IBCS_CONSUMER_CTRL_ACTION_START, 2U, IBCS_CONSUMER_CTRL_REJECTED,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {18ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {19ULL, IBCS_CONSUMER_CTRL_ACTION_START, 4U, IBCS_CONSUMER_CTRL_ACCEPTED,
     IBCS_CONSUMER_CTRL_STATE_STARTING, 10ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {20ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 4U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {22ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 10ULL, 10ULL, 1001ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {23ULL, IBCS_CONSUMER_CTRL_ACTION_STOP, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {24ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {25ULL, IBCS_CONSUMER_CTRL_ACTION_START, 3U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 9ULL, 9ULL, 900ULL,
     IBCS_CONSUMER_SHORT_TIMEOUT_MS},
    {26ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_RUNNING, 9ULL, 9ULL, 901ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {27ULL, IBCS_CONSUMER_CTRL_ACTION_STOP, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
    {28ULL, IBCS_CONSUMER_CTRL_ACTION_QUERY, 0U, IBCS_CONSUMER_CTRL_OK,
     IBCS_CONSUMER_CTRL_STATE_IDLE, 0ULL, 0ULL, 0ULL,
     IBCS_CONSUMER_CTRL_TIMEOUT_MS},
};

const uint8_t IBCS_CONSUMER_CANONICAL[4] = {0x41U, 0x00U, 0xFFU, 0x42U};
const uint8_t IBCS_CONSUMER_TINY[2] = {0xAAU, 0x00U};
const uint8_t IBCS_CONSUMER_THREE[3] = {0x10U, 0x20U, 0x30U};
const uint8_t IBCS_CONSUMER_CYCLIC_SMALL[5] = {0x01U, 0x02U, 0x03U, 0x04U,
                                               0x05U};
const uint8_t IBCS_CONSUMER_ALT_THREE[3] = {0x7EU, 0x00U, 0x7FU};
const uint8_t IBCS_CONSUMER_TWO_BB[2] = {0xAAU, 0xBBU};
const uint8_t IBCS_CONSUMER_FINAL[2] = {0x55U, 0x66U};

const IBCS_CONSUMER_S04_STEP_T IBCS_CONSUMER_S04_STEPS[] = {
    {1ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {2ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_TINY, 2U},
    {3ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_TOO_SMALL, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {4ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_THREE, 3U},
    {5ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 0U},
    {6ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_MALFORMED,
     IBCS_CONSUMER_S04_MALFORMED_SHORT, IBCS_CONSUMER_S04_EXPECT_GENERIC, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {7ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_MALFORMED,
     IBCS_CONSUMER_S04_MALFORMED_LENGTH, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {8ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_MALFORMED,
     IBCS_CONSUMER_S04_MALFORMED_OVERFLOW, IBCS_CONSUMER_S04_EXPECT_REJECTED,
     0U, 0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {9ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_MALFORMED,
     IBCS_CONSUMER_S04_MALFORMED_WRAP, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {10ULL, IBCS_CONSUMER_S04_OP_UNKNOWN, IBCS_CONSUMER_S04_MODE_MALFORMED,
     IBCS_CONSUMER_S04_MALFORMED_UNKNOWN, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {11ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_GENERIC, 1U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {12ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_ALT_THREE, 3U},
    {13ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 8U,
     2ULL, 5ULL, 1ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {14ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     3ULL, 1ULL, 1ULL, IBCS_CONSUMER_CYCLIC_SMALL, 5U},
    {15ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 4ULL, 1ULL, 1ULL, IBCS_CONSUMER_CYCLIC_SMALL, 0U},
    {16ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0ULL, 4ULL, 1ULL, IBCS_CONSUMER_TWO_BB, 2U},
    {17ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 0xFFFFFFFFULL, 0xFFFFFFFFULL, 0xFFFFFFFFULL, IBCS_CONSUMER_TWO_BB, 2U},
    {18ULL, IBCS_CONSUMER_S04_OP_CYCLIC, IBCS_CONSUMER_S04_MODE_CYCLIC,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_REJECTED, 0U,
     0U, 4096ULL, 4096ULL, 1024ULL, IBCS_CONSUMER_TWO_BB, 2U},
    {19ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_LOCAL_LIMIT,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_LIMIT, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_CANONICAL, 4U},
    {20ULL, IBCS_CONSUMER_S04_OP_REVERSE, IBCS_CONSUMER_S04_MODE_REVERSE,
     IBCS_CONSUMER_S04_MALFORMED_NONE, IBCS_CONSUMER_S04_EXPECT_OK, 0U, 0U,
     0ULL, 0ULL, 0ULL, IBCS_CONSUMER_FINAL, 2U},
};

/*
 * Function Name:    consumerCheckRoles
 * Input:            none.
 * Output:           none.
 * Returns:          0U when all four roles match the ABI values; 1U
 *                   otherwise.
 * Description:      Compares the role constants item by item at run time.
 */
std::uint32_t consumerCheckRoles()
{
    if ((1 != IBCS_RPC_CLIENT) || (2 != IBCS_RPC_SERVER) ||
        (3 != IBCS_STREAM_TX) || (4 != IBCS_STREAM_RX))
    {
        return 1U;
    }
    return 0U;
}

/*
 * Function Name:    consumerCheckStatuses
 * Input:            none.
 * Output:           none.
 * Returns:          0U when all nine status codes match the ABI values;
 *                   1U otherwise.
 * Description:      Compares the status constants item by item at run time.
 */
std::uint32_t consumerCheckStatuses()
{
    if ((0 != IBCS_OK) || (-1 != IBCS_INVALID) || (-2 != IBCS_STATE) ||
        (-3 != IBCS_TIMEOUT) || (-4 != IBCS_TOO_SMALL) || (-5 != IBCS_LIMIT) ||
        (-6 != IBCS_IO) || (-7 != IBCS_PROTOCOL) || (-8 != IBCS_NOMEM))
    {
        return 1U;
    }
    return 0U;
}

/*
 * Function Name:    consumerPutU32
 * Input:            out - destination bytes; value - value to store.
 * Output:           out - four network-order bytes written.
 * Returns:          none.
 * Description:      Store one unsigned 32-bit field in network order.
 */
void consumerPutU32(uint8_t *out, uint32_t value)
{
    for (uint32_t i = 0U; i < 4U; ++i)
    {
        const uint32_t shift = (3U - i) * 8U;
        out[i] = static_cast<uint8_t>((value >> shift) & 0xFFU);
    }
}

/*
 * Function Name:    consumerPutU64
 * Input:            out - destination bytes; value - value to store.
 * Output:           out - eight network-order bytes written.
 * Returns:          none.
 * Description:      Store one unsigned 64-bit field in network order.
 */
void consumerPutU64(uint8_t *out, uint64_t value)
{
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        const uint32_t shift = (7U - i) * 8U;
        out[i] = static_cast<uint8_t>((value >> shift) & 0xFFU);
    }
}

/*
 * Function Name:    consumerReadU32
 * Input:            in - source bytes.
 * Output:           none.
 * Returns:          Network-order 32-bit value or zero when too short.
 * Description:      Read one unsigned 32-bit big-endian field.
 */
uint32_t consumerReadU32(const uint8_t *in)
{
    uint32_t value = 0U;
    for (uint32_t i = 0U; i < 4U; ++i)
    {
        value = (value << 8U) | static_cast<uint32_t>(in[i]);
    }
    return value;
}

/*
 * Function Name:    consumerReadU64
 * Input:            in - source bytes.
 * Output:           none.
 * Returns:          Network-order 64-bit value or zero when too short.
 * Description:      Read one unsigned 64-bit big-endian field.
 */
uint64_t consumerReadU64(const uint8_t *in)
{
    uint64_t value = 0U;
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        value = (value << 8U) | static_cast<uint64_t>(in[i]);
    }
    return value;
}

/*
 * Function Name:    consumerWriteHeader
 * Input:            out - frame buffer of at least 46 bytes;
 *                   kind - event kind; status - event status;
 *                   op - operation; instance - service instance;
 *                   run - run batch; source - source identifier;
 *                   seq - sequence number; dataLen - payload byte count.
 * Output:           out - fixed 46-byte network-order header written.
 * Returns:          none.
 * Description:      Serialize one scenario event header.
 */
void consumerWriteHeader(uint8_t *out, uint8_t kind, uint8_t status,
                         uint64_t op, uint64_t instance, uint64_t run,
                         uint64_t source, uint64_t seq, uint32_t dataLen)
{
    out[0] = kind;
    out[1] = status;
    consumerPutU64(out + 2U, op);
    consumerPutU64(out + 10U, instance);
    consumerPutU64(out + 18U, run);
    consumerPutU64(out + 26U, source);
    consumerPutU64(out + 34U, seq);
    consumerPutU32(out + 42U, dataLen);
}

/*
 * Function Name:    consumerEncodeEvent
 * Input:            out - frame buffer; cap - buffer capacity;
 *                   kind/status/op/instance/run/source/seq - header fields;
 *                   data - payload bytes; dataLen - payload byte count.
 * Output:           out - complete encoded frame.
 * Returns:          Total frame length or zero when capacity is too small.
 * Description:      Encode one event with fixed 46-byte header and payload.
 */
size_t consumerEncodeEvent(uint8_t *out, size_t cap, uint8_t kind,
                           uint8_t status, uint64_t op, uint64_t instance,
                           uint64_t run, uint64_t source, uint64_t seq,
                           const uint8_t *data, size_t dataLen)
{
    const size_t total =
        static_cast<size_t>(IBCS_CONSUMER_HEADER_BYTES) + dataLen;
    if ((total > cap) || (dataLen > 0xFFFFFFFFU))
    {
        return 0U;
    }
    consumerWriteHeader(out, kind, status, op, instance, run, source, seq,
                        static_cast<uint32_t>(dataLen));
    if (dataLen > 0U)
    {
        std::memcpy(out + IBCS_CONSUMER_HEADER_BYTES, data, dataLen);
    }
    return total;
}

/*
 * Function Name:    consumerDecodeEvent
 * Input:            frame - candidate frame; frameLen - length in bytes.
 * Output:           event - decoded fields on success;
 *                   payload - pointer to declared payload bytes.
 * Returns:          True when header and declared length match exactly.
 * Description:      Decode one scenario event header and bind payload.
 */
bool consumerDecodeEvent(const uint8_t *frame, size_t frameLen,
                         IBCS_CONSUMER_EVENT_T &event, const uint8_t **payload)
{
    if (frameLen < static_cast<size_t>(IBCS_CONSUMER_HEADER_BYTES))
    {
        return false;
    }
    event.kind = frame[0];
    event.status = frame[1];
    event.op = consumerReadU64(frame + 2U);
    event.instance = consumerReadU64(frame + 10U);
    event.run = consumerReadU64(frame + 18U);
    event.source = consumerReadU64(frame + 26U);
    event.seq = consumerReadU64(frame + 34U);
    event.dataLen = consumerReadU32(frame + 42U);
    if (static_cast<size_t>(event.dataLen) !=
        (frameLen - static_cast<size_t>(IBCS_CONSUMER_HEADER_BYTES)))
    {
        return false;
    }
    *payload = frame + IBCS_CONSUMER_HEADER_BYTES;
    return true;
}

/*
 * Function Name:    consumerReadSource
 * Input:            path - PROFILE file path.
 * Output:           source - parsed source identifier.
 * Returns:          True when one decimal source key was read.
 * Description:      Read the shared test fixture source value from PROFILE.
 */
bool consumerReadSource(const std::string &path, uint64_t &source)
{
    std::ifstream input(path.c_str());
    if (!input.is_open())
    {
        return false;
    }
    bool found = false;
    std::string line;
    while (std::getline(input, line))
    {
        while ((!line.empty()) &&
               ((line.back() == '\r') || (line.back() == ' ') ||
                (line.back() == '\t')))
        {
            line.pop_back();
        }
        const std::string key = "source=";
        if (line.rfind(key, 0U) != 0U)
        {
            continue;
        }
        if (found || (line.size() <= key.size()))
        {
            return false;
        }
        uint64_t parsed = 0U;
        for (size_t i = key.size(); i < line.size(); ++i)
        {
            const char digit = line[i];
            if ((digit < '0') || (digit > '9'))
            {
                return false;
            }
            const uint64_t next =
                (parsed * 10U) + static_cast<uint64_t>(digit - '0');
            if (next < parsed)
            {
                return false;
            }
            parsed = next;
        }
        source = parsed;
        found = true;
    }
    return found;
}

/*
 * Function Name:    consumerOpen
 * Input:            ops - call counters; channel - output slot;
 *                   role - channel role; endpoint - endpoint text.
 * Output:           channel - new handle on success.
 * Returns:          IBCS status from ibcsOpen.
 * Description:      Count and open one public channel handle.
 */
IBCS_STATUS_E consumerOpen(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T **channel,
                           IBCS_ROLE_E role, const char *endpoint)
{
    ops->opens += 1U;
    const IBCS_CONFIG_T options = {role, endpoint, IBCS_QUEUE_POLICY_DEFAULT,
                                   0U};
    return ibcsOpen(channel, &options);
}

/*
 * Function Name:    consumerClose
 * Input:            ops - call counters; channel - handle slot to close.
 * Output:           channel - cleared by the public entry on success.
 * Returns:          IBCS status from ibcsClose.
 * Description:      Count and close one public channel handle.
 */
IBCS_STATUS_E consumerClose(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T **channel)
{
    ops->closes += 1U;
    return ibcsClose(channel);
}

/*
 * Function Name:    consumerCall
 * Input:            ops - call counters; channel - RPC client handle;
 *                   request/requestLen - frame bytes;
 *                   reply/replyCap - reply buffer; replyLen - length slot;
 *                   timeoutMs - single wait budget.
 * Output:           reply - reply bytes on success; replyLen - its size.
 * Returns:          IBCS status from ibcsCall.
 * Description:      Count and invoke one public RPC request/reply call.
 */
IBCS_STATUS_E consumerCall(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T *channel,
                           const uint8_t *request, size_t requestLen,
                           uint8_t *reply, uint32_t replyCap,
                           uint32_t *replyLen, uint32_t timeoutMs)
{
    ops->calls += 1U;
    const IBCS_INPUT_T requestView = {request,
                                      static_cast<uint32_t>(requestLen)};
    IBCS_OUTPUT_T replyView = {reply, replyCap, 0U};
    const IBCS_STATUS_E ioStatus =
        ibcsCall(channel, &requestView, &replyView, timeoutMs);
    *replyLen = replyView.len;
    return ioStatus;
}

/*
 * Function Name:    consumerRecv
 * Input:            ops - call counters; channel - receive channel;
 *                   buffer/cap - destination; actualLen - length slot;
 *                   timeoutMs - single wait budget.
 * Output:           buffer - received frame bytes on success.
 * Returns:          IBCS status from ibcsRecv.
 * Description:      Count and invoke one public message receive.
 */
IBCS_STATUS_E consumerRecv(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T *channel,
                           uint8_t *buffer, uint32_t cap, uint32_t *actualLen,
                           uint32_t timeoutMs)
{
    ops->recvs += 1U;
    IBCS_OUTPUT_T outputView = {buffer, cap, 0U};
    const IBCS_STATUS_E ioStatus = ibcsRecv(channel, &outputView, timeoutMs);
    *actualLen = outputView.len;
    return ioStatus;
}

/*
 * Function Name:    consumerSend
 * Input:            ops - call counters; channel - send channel;
 *                   data/dataLen - frame bytes; timeoutMs - budget.
 * Output:           none.
 * Returns:          IBCS status from ibcsSend.
 * Description:      Count and invoke one public message send.
 */
IBCS_STATUS_E consumerSend(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T *channel,
                           const uint8_t *data, size_t dataLen,
                           uint32_t timeoutMs)
{
    ops->sends += 1U;
    const IBCS_INPUT_T inputView = {data, static_cast<uint32_t>(dataLen)};
    return ibcsSend(channel, &inputView, timeoutMs);
}

/*
 * Function Name:    consumerRunS01
 * Input:            jobEndpoint - card JOB endpoint; source - profile source;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          True when all thirteen locate exchanges verified.
 * Description:      Drive S01 as RPC client using open, call and close with
 *                   legal roles and verify reply association and targets.
 */
bool consumerRunS01(const std::string &jobEndpoint, uint64_t source,
                    IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = nullptr;
    bool ok = true;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint.c_str());
    if ((status != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[consumer_cpp] S01 open failed status=" << status << "\n";
        return false;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S01_STEPS) / sizeof(IBCS_CONSUMER_S01_STEPS[0]);
    for (size_t index = 0U; ok && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S01_STEP_T &step = IBCS_CONSUMER_S01_STEPS[index];
        uint8_t payload[12] = {1U, step.policy, step.injection, 0U};
        consumerPutU64(payload + 4U, step.artifact);
        uint8_t frame[64] = {0U};
        const size_t frameLen = consumerEncodeEvent(
            frame, sizeof(frame), IBCS_CONSUMER_KIND_REQUEST, 0U, step.op,
            IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN, source, step.seq,
            payload, sizeof(payload));
        uint8_t reply[IBCS_CONSUMER_S01_REPLY_CAP] = {0U};
        uint32_t replyLen = 0U;
        status =
            consumerCall(ops, channel, frame, frameLen, reply, sizeof(reply),
                         &replyLen, IBCS_CONSUMER_IO_TIMEOUT_MS);
        if ((frameLen == 0U) || (status != IBCS_OK) ||
            (replyLen > sizeof(reply)))
        {
            std::cerr << "[consumer_cpp] S01 call failed seq=" << step.seq
                      << " status=" << status << "\n";
            ok = false;
            break;
        }
        IBCS_CONSUMER_EVENT_T event{};
        const uint8_t *replyPayload = nullptr;
        if (!consumerDecodeEvent(reply, replyLen, event, &replyPayload))
        {
            ok = false;
            break;
        }
        const size_t payloadLen =
            static_cast<size_t>(replyLen) - IBCS_CONSUMER_HEADER_BYTES;
        bool stepOk =
            (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
            (event.status == step.expectedStatus) && (event.op == step.op) &&
            (event.instance == IBCS_CONSUMER_INSTANCE) &&
            (event.run == IBCS_CONSUMER_RUN) && (event.source == source) &&
            (event.seq == step.seq) && (payloadLen >= 48U) &&
            (replyPayload[0] == 1U) && (replyPayload[2] == step.policy) &&
            ((replyPayload[3] & 0xFEU) == 0U) &&
            (consumerReadU64(replyPayload + 4U) == step.artifact);
        if (stepOk)
        {
            const uint32_t count = consumerReadU32(replyPayload + 44U);
            const bool statusOk = ((replyPayload[1] != 0U) ? 1U : 0U) ==
                                  ((event.status == 0U) ? 1U : 0U);
            stepOk = statusOk && (count == step.targetCount) &&
                     (payloadLen == (48U + (8U * count)));
            for (uint32_t i = 0U; stepOk && (i < step.targetCount); ++i)
            {
                if (consumerReadU64(replyPayload + 48U + (8U * i)) !=
                    step.targets[i])
                {
                    stepOk = false;
                }
            }
        }
        if (!stepOk)
        {
            std::cerr << "[consumer_cpp] S01 reply mismatch seq=" << step.seq
                      << "\n";
            ok = false;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != nullptr))
    {
        std::cerr << "[consumer_cpp] S01 close failed status=" << closeStatus
                  << "\n";
        ok = false;
    }
    return ok;
}

/*
 * Function Name:    consumerS02Control
 * Input:            ops - call counters; channel - CTRL client handle;
 *                   source - profile source; action - control action;
 *                   op - operation value; commandId - command number;
 *                   expectedResult/State/Run - expected reply fields.
 * Output:           none.
 * Returns:          True when call and reply fields all match.
 * Description:      Perform one S02 control request over RPC client.
 */
bool consumerS02Control(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T *channel,
                        uint64_t source, uint8_t action, uint64_t op,
                        uint64_t commandId, uint8_t expectedResult,
                        uint8_t expectedState, uint64_t expectedRun)
{
    uint8_t payload[12] = {1U, action, 0U, 0U};
    consumerPutU64(payload + 4U, commandId);
    uint8_t frame[64] = {0U};
    const size_t frameLen =
        consumerEncodeEvent(frame, sizeof(frame), IBCS_CONSUMER_KIND_REQUEST,
                            0U, op, IBCS_CONSUMER_INSTANCE, 0U, source,
                            commandId, payload, sizeof(payload));
    uint8_t reply[IBCS_CONSUMER_S02_FRAME_CAP] = {0U};
    uint32_t replyLen = 0U;
    const IBCS_STATUS_E status =
        consumerCall(ops, channel, frame, frameLen, reply, sizeof(reply),
                     &replyLen, IBCS_CONSUMER_CTRL_TIMEOUT_MS);
    if ((frameLen == 0U) || (status != IBCS_OK) ||
        (replyLen != IBCS_CONSUMER_S02_FRAME_CAP))
    {
        std::cerr << "[consumer_cpp] S02 control call failed cmd=" << commandId
                  << " status=" << status << "\n";
        return false;
    }
    IBCS_CONSUMER_EVENT_T event{};
    const uint8_t *replyPayload = nullptr;
    if (!consumerDecodeEvent(reply, replyLen, event, &replyPayload))
    {
        return false;
    }
    const size_t payloadLen =
        static_cast<size_t>(replyLen) - IBCS_CONSUMER_HEADER_BYTES;
    if ((event.kind != IBCS_CONSUMER_KIND_REPLY) ||
        (event.status != expectedResult) || (event.op != op) ||
        (event.instance != IBCS_CONSUMER_INSTANCE) ||
        (event.run != expectedRun) || (event.source != source) ||
        (event.seq != commandId) || (payloadLen != 40U))
    {
        return false;
    }
    return (replyPayload[0] == 1U) && (replyPayload[1] == expectedResult) &&
           (replyPayload[2] == action) && (replyPayload[3] == expectedState) &&
           (consumerReadU64(replyPayload + 4U) == commandId) &&
           (consumerReadU64(replyPayload + 12U) == IBCS_CONSUMER_INSTANCE) &&
           (consumerReadU64(replyPayload + 20U) == expectedRun) &&
           (consumerReadU32(replyPayload + 36U) == 0U);
}

/*
 * Function Name:    consumerS02Receive
 * Input:            ops - call counters; channel - RESULT receive handle;
 *                   row - expected observation description;
 *                   profileSource - expected source identifier;
 *                   budgetMs - receive wait budget; host - host state.
 * Output:           host - eligibility, counters and sequence updated.
 * Returns:          True when frame and qualification decision match.
 * Description:      Receive one S02 observation, validate fields and
 *                   apply host batch/source/sequence qualification rules.
 */
bool consumerS02Receive(IBCS_CONSUMER_OPS_T *ops, IBCS_CHANNEL_T *channel,
                        const IBCS_CONSUMER_S02_OBS_T &row,
                        uint64_t profileSource, uint32_t budgetMs,
                        IBCS_CONSUMER_S02_HOST_T &host)
{
    uint8_t frame[IBCS_CONSUMER_S02_FRAME_CAP] = {0U};
    uint32_t frameLen = 0U;
    const IBCS_STATUS_E status =
        consumerRecv(ops, channel, frame, sizeof(frame), &frameLen, budgetMs);
    if ((status != IBCS_OK) || (frameLen > sizeof(frame)))
    {
        std::cerr << "[consumer_cpp] S02 recv failed seq=" << row.seq
                  << " status=" << status << "\n";
        return false;
    }
    IBCS_CONSUMER_EVENT_T event{};
    const uint8_t *payload = nullptr;
    if (!consumerDecodeEvent(frame, frameLen, event, &payload))
    {
        return false;
    }
    const size_t payloadLen =
        static_cast<size_t>(frameLen) - IBCS_CONSUMER_HEADER_BYTES;
    const uint64_t wantSource =
        (row.source == 0U) ? profileSource : IBCS_CONSUMER_S02_SOURCE_WRONG;
    bool fieldOk = (event.kind == IBCS_CONSUMER_RESULT_OBS_KIND) &&
                   (event.op == IBCS_CONSUMER_RESULT_OP) &&
                   (event.instance == IBCS_CONSUMER_INSTANCE) &&
                   (event.status == row.status) &&
                   (event.source == wantSource) && (event.run == row.run) &&
                   (event.seq == row.seq) && (payloadLen >= 8U) &&
                   (payload[0] == 1U) && (payload[1] == 0U) &&
                   (payload[2] == 0U) && (payload[3] == 0U);
    if (!fieldOk)
    {
        std::cerr << "[consumer_cpp] S02 observation mismatch seq=" << row.seq
                  << "\n";
        return false;
    }
    const uint32_t count = consumerReadU32(payload + 4U);
    if ((count != row.count) || (count > IBCS_CONSUMER_MAX_TARGETS) ||
        (payloadLen != (8U + (8U * count))))
    {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i)
    {
        if (consumerReadU64(payload + 8U + (8U * i)) != row.targets[i])
        {
            return false;
        }
    }
    const bool deliver = host.activeValid && (event.source == profileSource) &&
                         (event.status == 0U) &&
                         (event.run == host.activeRun) &&
                         ((!host.lastSeqValid) || (event.seq > host.lastSeq));
    if (deliver != (row.adopt != 0U))
    {
        std::cerr << "[consumer_cpp] S02 adoption mismatch seq=" << row.seq
                  << " deliver=" << (deliver ? 1 : 0) << "\n";
        return false;
    }
    if (deliver)
    {
        if (host.activeRun == IBCS_CONSUMER_S02_RUN_ONE)
        {
            if (host.adoptedBatch1 < 4U)
            {
                host.batch1Counts[host.adoptedBatch1] = count;
                if ((count == 0U) && (host.emptyCount < 2U))
                {
                    host.emptySeqs[host.emptyCount] = event.seq;
                    host.emptyCount += 1U;
                }
            }
            host.adoptedBatch1 += 1U;
        }
        else if (host.activeRun == IBCS_CONSUMER_S02_RUN_TWO)
        {
            host.adoptedBatch2 += 1U;
        }
        host.lastSeq = event.seq;
        host.lastSeqValid = true;
    }
    return true;
}

/*
 * Function Name:    consumerRunS02
 * Input:            ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint;
 *                   source - profile source; ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          True when continuous result fixture verified.
 * Description:      Open RESULT before CTRL, receive observations with
 *                   recv, run START/STOP controls with call, verify empty
 *                   sets and stale batch isolation, then close channels.
 */
bool consumerRunS02(const std::string &ctrlEndpoint,
                    const std::string &resultEndpoint, uint64_t source,
                    IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *resultChannel = nullptr;
    IBCS_CHANNEL_T *ctrlChannel = nullptr;
    bool ok = true;
    IBCS_STATUS_E status = consumerOpen(ops, &resultChannel, IBCS_STREAM_RX,
                                        resultEndpoint.c_str());
    if ((status != IBCS_OK) || (resultChannel == nullptr))
    {
        std::cerr << "[consumer_cpp] S02 open RESULT failed status=" << status
                  << "\n";
        return false;
    }
    status =
        consumerOpen(ops, &ctrlChannel, IBCS_RPC_CLIENT, ctrlEndpoint.c_str());
    if ((status != IBCS_OK) || (ctrlChannel == nullptr))
    {
        std::cerr << "[consumer_cpp] S02 open CTRL failed status=" << status
                  << "\n";
        ok = false;
    }
    IBCS_CONSUMER_S02_HOST_T host{};
    if (ok && !consumerS02Receive(ops, resultChannel, IBCS_CONSUMER_S02_OBS[0],
                                  source, IBCS_CONSUMER_CTRL_TIMEOUT_MS, host))
    {
        ok = false;
    }
    if (ok && !consumerS02Control(
                  ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_START,
                  IBCS_CONSUMER_CTRL_OP_START, 0U, IBCS_CONSUMER_CTRL_OK,
                  IBCS_CONSUMER_S02_STATE_RUNNING, IBCS_CONSUMER_S02_RUN_ONE))
    {
        ok = false;
    }
    if (ok)
    {
        host.activeValid = true;
        host.activeRun = IBCS_CONSUMER_S02_RUN_ONE;
        host.lastSeqValid = false;
        for (uint32_t i = 1U; ok && (i <= 6U); ++i)
        {
            if (!consumerS02Receive(ops, resultChannel,
                                    IBCS_CONSUMER_S02_OBS[i], source,
                                    IBCS_CONSUMER_CTRL_TIMEOUT_MS, host))
            {
                ok = false;
            }
        }
    }
    if (ok)
    {
        uint8_t probe[IBCS_CONSUMER_S02_FRAME_CAP] = {0U};
        uint32_t probeLen = 0U;
        status = consumerRecv(ops, resultChannel, probe, sizeof(probe),
                              &probeLen, IBCS_CONSUMER_SHORT_TIMEOUT_MS);
        if ((status != IBCS_TIMEOUT) || (probeLen != 0U))
        {
            std::cerr << "[consumer_cpp] S02 timeout probe failed status="
                      << status << "\n";
            ok = false;
        }
    }
    if (ok)
    {
        host.activeValid = false;
        host.retiredValid = true;
        host.retiredRun = IBCS_CONSUMER_S02_RUN_ONE;
        host.lastSeqValid = false;
        if (!consumerS02Control(
                ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_STOP,
                IBCS_CONSUMER_CTRL_OP_STOP, 1U, IBCS_CONSUMER_CTRL_OK,
                IBCS_CONSUMER_CTRL_STATE_IDLE, 0U))
        {
            ok = false;
        }
    }
    if (ok && !consumerS02Receive(ops, resultChannel, IBCS_CONSUMER_S02_OBS[7],
                                  source, IBCS_CONSUMER_CTRL_TIMEOUT_MS, host))
    {
        ok = false;
    }
    if (ok && !consumerS02Control(
                  ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_START,
                  IBCS_CONSUMER_CTRL_OP_START, 2U, IBCS_CONSUMER_CTRL_OK,
                  IBCS_CONSUMER_S02_STATE_RUNNING, IBCS_CONSUMER_S02_RUN_TWO))
    {
        ok = false;
    }
    if (ok)
    {
        host.activeValid = true;
        host.activeRun = IBCS_CONSUMER_S02_RUN_TWO;
        host.lastSeqValid = false;
        for (uint32_t i = 8U; ok && (i <= 10U); ++i)
        {
            if (!consumerS02Receive(ops, resultChannel,
                                    IBCS_CONSUMER_S02_OBS[i], source,
                                    IBCS_CONSUMER_CTRL_TIMEOUT_MS, host))
            {
                ok = false;
            }
        }
    }
    if (ok && !consumerS02Control(
                  ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_STOP,
                  IBCS_CONSUMER_CTRL_OP_STOP, 3U, IBCS_CONSUMER_CTRL_OK,
                  IBCS_CONSUMER_CTRL_STATE_IDLE, 0U))
    {
        ok = false;
    }
    if (ok)
    {
        const bool countsOk =
            (host.adoptedBatch1 == 4U) && (host.batch1Counts[0] == 2U) &&
            (host.batch1Counts[1] == 0U) && (host.batch1Counts[2] == 0U) &&
            (host.batch1Counts[3] == 3U) && (host.emptyCount == 2U) &&
            (host.emptySeqs[0] != host.emptySeqs[1]) &&
            (host.adoptedBatch2 == 2U) && (host.staleDeliveries == 0U);
        if (!countsOk)
        {
            std::cerr << "[consumer_cpp] S02 empty/stale checks failed\n";
            ok = false;
        }
    }
    if (ctrlChannel != nullptr)
    {
        const IBCS_STATUS_E closeStatus = consumerClose(ops, &ctrlChannel);
        if ((closeStatus != IBCS_OK) || (ctrlChannel != nullptr))
        {
            ok = false;
        }
    }
    const IBCS_STATUS_E closeResult = consumerClose(ops, &resultChannel);
    if ((closeResult != IBCS_OK) || (resultChannel != nullptr))
    {
        ok = false;
    }
    return ok;
}

/*
 * Function Name:    consumerS03Op
 * Input:            action - control action byte.
 * Output:           none.
 * Returns:          Event operation value for the action.
 * Description:      Map START, QUERY and STOP actions to operation values.
 */
uint64_t consumerS03Op(uint8_t action)
{
    if (action == IBCS_CONSUMER_CTRL_ACTION_START)
    {
        return IBCS_CONSUMER_CTRL_OP_START;
    }
    if (action == IBCS_CONSUMER_CTRL_ACTION_QUERY)
    {
        return IBCS_CONSUMER_CTRL_OP_QUERY;
    }
    return IBCS_CONSUMER_CTRL_OP_STOP;
}

/*
 * Function Name:    consumerRunS03
 * Input:            jobEndpoint - card JOB endpoint; profilePath - PROFILE;
 *                   source - profile source; ops - call counters.
 * Output:           gate marker file for the execution timeout step.
 * Returns:          True when all scripted control exchanges verified.
 * Description:      Drive S03 as RPC client: send wire steps, verify
 *                   replies, handle the short-timeout step and its gate
 *                   marker, then close the channel.
 */
bool consumerRunS03(const std::string &jobEndpoint,
                    const std::string &profilePath, uint64_t source,
                    IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = nullptr;
    bool ok = true;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint.c_str());
    if ((status != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[consumer_cpp] S03 open failed status=" << status << "\n";
        return false;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S03_STEPS) / sizeof(IBCS_CONSUMER_S03_STEPS[0]);
    for (size_t index = 0U; ok && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S03_STEP_T &step = IBCS_CONSUMER_S03_STEPS[index];
        const uint64_t op = consumerS03Op(step.action);
        uint8_t payload[12] = {1U, step.action, step.mode, 0U};
        consumerPutU64(payload + 4U, step.seq);
        uint8_t frame[64] = {0U};
        const size_t frameLen = consumerEncodeEvent(
            frame, sizeof(frame), IBCS_CONSUMER_KIND_REQUEST, 0U, op,
            IBCS_CONSUMER_INSTANCE, 0U, source, step.seq, payload,
            sizeof(payload));
        uint8_t reply[IBCS_CONSUMER_S03_REPLY_CAP] = {0U};
        uint32_t replyLen = 0U;
        status = consumerCall(ops, channel, frame, frameLen, reply,
                              sizeof(reply), &replyLen, step.timeoutMs);
        if (frameLen == 0U)
        {
            ok = false;
            break;
        }
        if ((step.seq == 25U) && (step.mode == 3U))
        {
            if ((status != IBCS_TIMEOUT) || (replyLen != 0U))
            {
                std::cerr << "[consumer_cpp] S03 timeout step mismatch\n";
                ok = false;
                break;
            }
            const std::string gatePath = profilePath + ".gate.timeout";
            std::ofstream marker(gatePath.c_str(),
                                 std::ios::out | std::ios::trunc);
            bool gateOk = marker.is_open();
            if (gateOk)
            {
                marker << "ready\n";
                marker.flush();
                gateOk = marker.good();
                marker.close();
            }
            if (!gateOk)
            {
                std::cerr << "[consumer_cpp] S03 gate marker write failed\n";
                ok = false;
            }
            continue;
        }
        if ((status != IBCS_OK) || (replyLen != sizeof(reply)))
        {
            std::cerr << "[consumer_cpp] S03 call failed seq=" << step.seq
                      << " status=" << status << "\n";
            ok = false;
            break;
        }
        IBCS_CONSUMER_EVENT_T event{};
        const uint8_t *replyPayload = nullptr;
        if (!consumerDecodeEvent(reply, replyLen, event, &replyPayload))
        {
            ok = false;
            break;
        }
        const size_t payloadLen =
            static_cast<size_t>(replyLen) - IBCS_CONSUMER_HEADER_BYTES;
        const bool replyOk =
            (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
            (event.status == step.result) && (event.op == op) &&
            (event.instance == IBCS_CONSUMER_INSTANCE) &&
            (event.run == step.run) && (event.source == source) &&
            (event.seq == step.seq) && (payloadLen == 48U) &&
            (replyPayload[0] == 1U) && (replyPayload[1] == step.result) &&
            (replyPayload[2] == step.action) &&
            (replyPayload[3] == step.state) &&
            (consumerReadU64(replyPayload + 4U) == step.seq) &&
            (consumerReadU64(replyPayload + 12U) == IBCS_CONSUMER_INSTANCE) &&
            (consumerReadU64(replyPayload + 20U) == step.run) &&
            (consumerReadU64(replyPayload + 28U) == step.obsRun) &&
            (consumerReadU64(replyPayload + 36U) == step.obsSeq) &&
            (consumerReadU32(replyPayload + 44U) == 0U);
        if (!replyOk)
        {
            std::cerr << "[consumer_cpp] S03 reply mismatch seq=" << step.seq
                      << "\n";
            ok = false;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != nullptr))
    {
        std::cerr << "[consumer_cpp] S03 close failed status=" << closeStatus
                  << "\n";
        ok = false;
    }
    return ok;
}

/*
 * Function Name:    consumerS04ExpectedOutput
 * Input:            step - scripted S04 step.
 * Output:           output - expected reply payload bytes.
 * Returns:          True when output was recomputed by host indices.
 * Description:      Independently recompute reverse or cyclic output for
 *                   valid steps without sharing card code.
 */
bool consumerS04ExpectedOutput(const IBCS_CONSUMER_S04_STEP_T &step,
                               std::vector<uint8_t> &output)
{
    output.clear();
    if (step.inputLen == 0U)
    {
        return false;
    }
    if (step.mode == IBCS_CONSUMER_S04_MODE_REVERSE)
    {
        output.reserve(step.inputLen);
        for (size_t i = 0U; i < step.inputLen; ++i)
        {
            output.push_back(step.input[(step.inputLen - 1U) - i]);
        }
        return true;
    }
    if ((step.rows == 0U) || (step.cols == 0U) || (step.elementBytes == 0U))
    {
        return false;
    }
    if ((step.rows > (0xFFFFFFFFFFFFFFFFULL / step.cols)) ||
        ((step.rows * step.cols) > (0xFFFFFFFFFFFFFFFFULL / step.elementBytes)))
    {
        return false;
    }
    const uint64_t target = (step.rows * step.cols) * step.elementBytes;
    if (target > 64U)
    {
        return false;
    }
    output.reserve(static_cast<size_t>(target));
    for (uint64_t j = 0U; j < target; ++j)
    {
        const size_t offset =
            static_cast<size_t>(j % static_cast<uint64_t>(step.inputLen));
        output.push_back(step.input[(step.inputLen - 1U) - offset]);
    }
    return true;
}

/*
 * Function Name:    consumerS04BuildFrame
 * Input:            step - scripted step; source - profile source;
 *                   frame/cap - request buffer; frameLen - total length.
 * Output:           frame - encoded request bytes including malformed
 *                   variants; frameLen - actual bytes to submit.
 * Returns:          True when the request frame was built.
 * Description:      Build S04 reverse, cyclic or malformed request frames.
 */
bool consumerS04BuildFrame(const IBCS_CONSUMER_S04_STEP_T &step,
                           uint64_t source, uint8_t *frame, size_t cap,
                           size_t &frameLen)
{
    uint8_t payload[64] = {0U};
    size_t payloadLen = 0U;
    if (step.mode == IBCS_CONSUMER_S04_MODE_CYCLIC)
    {
        payload[0] = 1U;
        consumerPutU32(payload + 4U, static_cast<uint32_t>(step.rows));
        consumerPutU32(payload + 8U, static_cast<uint32_t>(step.cols));
        consumerPutU32(payload + 12U, static_cast<uint32_t>(step.elementBytes));
        if (step.inputLen > 0U)
        {
            std::memcpy(payload + 16U, step.input, step.inputLen);
        }
        payloadLen = 16U + step.inputLen;
    }
    else if (step.inputLen > 0U)
    {
        std::memcpy(payload, step.input, step.inputLen);
        payloadLen = step.inputLen;
    }
    frameLen =
        consumerEncodeEvent(frame, cap, IBCS_CONSUMER_KIND_REQUEST, 0U, step.op,
                            IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN, source,
                            step.seq, payload, payloadLen);
    if (frameLen == 0U)
    {
        return false;
    }
    if (step.malformed == IBCS_CONSUMER_S04_MALFORMED_SHORT)
    {
        frameLen = IBCS_CONSUMER_HEADER_BYTES - 1U;
    }
    else if (step.malformed == IBCS_CONSUMER_S04_MALFORMED_LENGTH)
    {
        consumerPutU32(frame + 42U, static_cast<uint32_t>(step.inputLen + 1U));
    }
    else if (step.malformed == IBCS_CONSUMER_S04_MALFORMED_OVERFLOW)
    {
        consumerPutU32(frame + 42U, 0xFFFFFFFFU);
    }
    else if (step.malformed == IBCS_CONSUMER_S04_MALFORMED_WRAP)
    {
        consumerPutU32(frame + 42U, 0xFFFFFFD6U);
    }
    return true;
}

/*
 * Function Name:    consumerS04ReplyCap
 * Input:            step - scripted S04 step.
 * Output:           none.
 * Returns:          Reply buffer capacity for this step.
 * Description:      Choose equal, one-short, extra or local-limit reply
 *                   capacity for one S04 submission.
 */
uint32_t consumerS04ReplyCap(const IBCS_CONSUMER_S04_STEP_T &step)
{
    if (step.expect == IBCS_CONSUMER_S04_EXPECT_LIMIT)
    {
        return IBCS_CONSUMER_HEADER_BYTES + 4U;
    }
    if (step.expect == IBCS_CONSUMER_S04_EXPECT_TOO_SMALL)
    {
        return IBCS_CONSUMER_HEADER_BYTES +
               static_cast<uint32_t>(step.inputLen) - 1U;
    }
    if (step.expect == IBCS_CONSUMER_S04_EXPECT_OK)
    {
        uint64_t size = 0U;
        if (step.mode == IBCS_CONSUMER_S04_MODE_CYCLIC)
        {
            size = IBCS_CONSUMER_HEADER_BYTES +
                   ((step.rows * step.cols) * step.elementBytes);
        }
        else
        {
            size = IBCS_CONSUMER_HEADER_BYTES + step.inputLen;
        }
        return static_cast<uint32_t>(size + step.replyExtra);
    }
    return IBCS_CONSUMER_HEADER_BYTES;
}

/*
 * Function Name:    consumerS04RejectedCheck
 * Input:            reply/len - raw reply bytes; step - scripted step;
 *                   source - profile source.
 * Output:           none.
 * Returns:          True when the business or generic reject matched.
 * Description:      Validate rejected and generic reject reply frames.
 */
bool consumerS04RejectedCheck(const uint8_t *reply, uint32_t len,
                              const IBCS_CONSUMER_S04_STEP_T &step,
                              uint64_t source)
{
    IBCS_CONSUMER_EVENT_T event{};
    const uint8_t *payload = nullptr;
    if (!consumerDecodeEvent(reply, len, event, &payload))
    {
        return false;
    }
    static_cast<void>(payload);
    if (step.expect == IBCS_CONSUMER_S04_EXPECT_GENERIC)
    {
        return (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
               (event.status == IBCS_CONSUMER_S04_STATUS_GENERIC) &&
               (event.op == 0U) && (event.seq == 0U) &&
               (event.instance == IBCS_CONSUMER_INSTANCE) &&
               (event.run == 0U) && (event.source == source) &&
               (len == IBCS_CONSUMER_HEADER_BYTES);
    }
    return (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
           (event.status == IBCS_CONSUMER_S04_STATUS_REJECTED) &&
           (event.op == step.op) &&
           (event.instance == IBCS_CONSUMER_INSTANCE) &&
           (event.run == IBCS_CONSUMER_RUN) && (event.source == source) &&
           (event.seq == step.seq) && (len == IBCS_CONSUMER_HEADER_BYTES);
}

/*
 * Function Name:    consumerRunS04
 * Input:            jobEndpoint - card JOB endpoint; source - profile source;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          True when all twenty scripted steps verified.
 * Description:      Drive S04 as RPC client: reverse, cyclic, malformed,
 *                   capacity, local M+1 limit and rejection steps, then
 *                   close the channel.
 */
bool consumerRunS04(const std::string &jobEndpoint, uint64_t source,
                    IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = nullptr;
    bool ok = true;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint.c_str());
    if ((status != IBCS_OK) || (channel == nullptr))
    {
        std::cerr << "[consumer_cpp] S04 open failed status=" << status << "\n";
        return false;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S04_STEPS) / sizeof(IBCS_CONSUMER_S04_STEPS[0]);
    for (size_t index = 0U; ok && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S04_STEP_T &step = IBCS_CONSUMER_S04_STEPS[index];
        uint8_t reply[IBCS_CONSUMER_S04_REPLY_CAP];
        std::memset(reply, IBCS_CONSUMER_S04_SENTINEL, sizeof(reply));
        const uint32_t replyCap = consumerS04ReplyCap(step);
        uint32_t replyLen = 0U;
        if (step.mode == IBCS_CONSUMER_S04_MODE_LOCAL_LIMIT)
        {
            const size_t frameLen =
                static_cast<size_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
            std::vector<uint8_t> frame(frameLen, IBCS_CONSUMER_S04_FILL);
            consumerWriteHeader(
                frame.data(), IBCS_CONSUMER_KIND_REQUEST, 0U, step.op,
                IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN, source, step.seq,
                static_cast<uint32_t>(
                    frameLen -
                    static_cast<size_t>(IBCS_CONSUMER_HEADER_BYTES)));
            status =
                consumerCall(ops, channel, frame.data(), frameLen, reply,
                             replyCap, &replyLen, IBCS_CONSUMER_IO_TIMEOUT_MS);
            bool intact = (status == IBCS_LIMIT) && (replyLen == 0U);
            for (uint32_t i = 0U; intact && (i < replyCap); ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    intact = false;
                }
            }
            if (!intact)
            {
                std::cerr << "[consumer_cpp] S04 local limit mismatch\n";
                ok = false;
            }
            continue;
        }
        uint8_t frame[IBCS_CONSUMER_S04_FRAME_CAP] = {0U};
        size_t frameLen = 0U;
        if (!consumerS04BuildFrame(step, source, frame, sizeof(frame),
                                   frameLen))
        {
            ok = false;
            break;
        }
        status = consumerCall(ops, channel, frame, frameLen, reply, replyCap,
                              &replyLen, IBCS_CONSUMER_IO_TIMEOUT_MS);
        if (step.expect == IBCS_CONSUMER_S04_EXPECT_TOO_SMALL)
        {
            const uint32_t needed = IBCS_CONSUMER_HEADER_BYTES +
                                    static_cast<uint32_t>(step.inputLen);
            bool intact = (status == IBCS_TOO_SMALL) && (replyLen == needed);
            for (uint32_t i = 0U; intact && (i < replyCap); ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    intact = false;
                }
            }
            if (!intact)
            {
                std::cerr << "[consumer_cpp] S04 reply too small mismatch\n";
                ok = false;
            }
            continue;
        }
        if (status != IBCS_OK)
        {
            std::cerr << "[consumer_cpp] S04 call failed seq=" << step.seq
                      << " status=" << status << "\n";
            ok = false;
            break;
        }
        if (step.expect == IBCS_CONSUMER_S04_EXPECT_OK)
        {
            std::vector<uint8_t> expected;
            if (!consumerS04ExpectedOutput(step, expected))
            {
                ok = false;
                break;
            }
            IBCS_CONSUMER_EVENT_T event{};
            const uint8_t *payload = nullptr;
            const size_t expectLen =
                IBCS_CONSUMER_HEADER_BYTES + expected.size();
            bool stepOk =
                (replyLen == expectLen) &&
                consumerDecodeEvent(reply, replyLen, event, &payload) &&
                (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
                (event.status == IBCS_CONSUMER_S04_STATUS_OK) &&
                (event.op == step.op) &&
                (event.instance == IBCS_CONSUMER_INSTANCE) &&
                (event.run == IBCS_CONSUMER_RUN) && (event.source == source) &&
                (event.seq == step.seq) &&
                (std::memcmp(payload, expected.data(), expected.size()) == 0);
            for (uint32_t i = replyLen; stepOk && (i < sizeof(reply)); ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    stepOk = false;
                }
            }
            if (stepOk && (step.seq == 1U))
            {
                stepOk = (expected.size() == 4U) && (payload[0] == 0x42U) &&
                         (payload[1] == 0xFFU) && (payload[2] == 0x00U) &&
                         (payload[3] == 0x41U);
            }
            if (!stepOk)
            {
                std::cerr << "[consumer_cpp] S04 reply mismatch seq="
                          << step.seq << "\n";
                ok = false;
            }
        }
        else if (!consumerS04RejectedCheck(reply, replyLen, step, source))
        {
            std::cerr << "[consumer_cpp] S04 reject mismatch seq=" << step.seq
                      << "\n";
            ok = false;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != nullptr))
    {
        std::cerr << "[consumer_cpp] S04 close failed status=" << closeStatus
                  << "\n";
        ok = false;
    }
    return ok;
}

/*
 * Function Name:    consumerRunLocalSend
 * Input:            pairEndpoint - shared loopback endpoint;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          True when local paired stream send verified bytes.
 * Description:      Open STREAM_TX (bind server side) and STREAM_RX
 *                   (connect) locally, send four bytes on STREAM_TX and
 *                   verify the received payload, then close both.
 */
bool consumerRunLocalSend(const std::string &pairEndpoint,
                          IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *txChannel = nullptr;
    IBCS_CHANNEL_T *rxChannel = nullptr;
    bool ok = true;
    IBCS_STATUS_E status =
        consumerOpen(ops, &txChannel, IBCS_STREAM_TX, pairEndpoint.c_str());
    if ((status != IBCS_OK) || (txChannel == nullptr))
    {
        std::cerr << "[consumer_cpp] local open TX failed status=" << status
                  << "\n";
        return false;
    }
    status =
        consumerOpen(ops, &rxChannel, IBCS_STREAM_RX, pairEndpoint.c_str());
    if ((status != IBCS_OK) || (rxChannel == nullptr))
    {
        std::cerr << "[consumer_cpp] local open RX failed status=" << status
                  << "\n";
        ok = false;
    }
    const uint8_t payload[4] = {0x41U, 0x00U, 0xFFU, 0x42U};
    if (ok)
    {
        status = consumerSend(ops, txChannel, payload, sizeof(payload),
                              IBCS_CONSUMER_CTRL_TIMEOUT_MS);
        if (status != IBCS_OK)
        {
            std::cerr << "[consumer_cpp] local send failed status=" << status
                      << "\n";
            ok = false;
        }
    }
    if (ok)
    {
        uint8_t received[16] = {0U};
        uint32_t receivedLen = 0U;
        status = consumerRecv(ops, rxChannel, received, sizeof(received),
                              &receivedLen, IBCS_CONSUMER_CTRL_TIMEOUT_MS);
        if ((status != IBCS_OK) || (receivedLen != sizeof(payload)) ||
            (std::memcmp(received, payload, sizeof(payload)) != 0))
        {
            std::cerr << "[consumer_cpp] local recv mismatch status=" << status
                      << "\n";
            ok = false;
        }
    }
    if (rxChannel != nullptr)
    {
        const IBCS_STATUS_E closeStatus = consumerClose(ops, &rxChannel);
        if ((closeStatus != IBCS_OK) || (rxChannel != nullptr))
        {
            ok = false;
        }
    }
    const IBCS_STATUS_E closeTx = consumerClose(ops, &txChannel);
    if ((closeTx != IBCS_OK) || (txChannel != nullptr))
    {
        ok = false;
    }
    return ok;
}

/*
 * Function Name:    consumerPrintConfig
 * Input:            caseName - scenario case label.
 * Output:           stdout config report line.
 * Returns:          none.
 * Description:      Report effective compile-time macros used by this
 *                   consumer for evidence of default and override runs.
 */
void consumerPrintConfig(const std::string &caseName)
{
    std::cout << "CONSUMER_CONFIG lang=cpp case=" << caseName << " max_bytes="
              << static_cast<unsigned long long>(IBCS_MAX_MESSAGE_BYTES)
              << " sndhwm=" << static_cast<unsigned long long>(IBCS_SNDHWM)
              << " rcvhwm=" << static_cast<unsigned long long>(IBCS_RCVHWM)
              << " timeout_ms="
              << static_cast<unsigned long long>(IBCS_DEFAULT_TIMEOUT_MS)
              << " prefer_latest="
              << static_cast<unsigned long long>(IBCS_RESULT_PREFER_LATEST)
              << "\n";
}

/*
 * Function Name:    consumerPrintOps
 * Input:            caseName - scenario case label;
 *                   ops - accumulated API call counters.
 * Output:           stdout operations report line.
 * Returns:          none.
 * Description:      Report actual public API call counts per legal role.
 */
void consumerPrintOps(const std::string &caseName,
                      const IBCS_CONSUMER_OPS_T &ops)
{
    std::cout << "CONSUMER_OPS lang=cpp case=" << caseName
              << " open=" << ops.opens << " call=" << ops.calls
              << " recv=" << ops.recvs << " close=" << ops.closes
              << " send=" << ops.sends << "\n";
}

/*
 * Function Name:    consumerRunScenarioMode
 * Input:            argc - argument count; argv - argument vector.
 * Output:           stdout reports and stderr diagnostics.
 * Returns:          Zero on verified success, nonzero on failure/usage.
 * Description:      Validate CASE CTRL JOB RESULT PROFILE, read PROFILE
 *                   source and run one scenario or local paired send.
 */
int consumerRunScenarioMode(int argc, char **argv)
{
    if (argc != 6)
    {
        std::cerr << "usage: ibcs_consumer_cpp CASE CTRL JOB RESULT PROFILE\n";
        return 2;
    }
    const std::string caseName = argv[1];
    const std::string ctrlEndpoint = argv[2];
    const std::string jobEndpoint = argv[3];
    const std::string resultEndpoint = argv[4];
    const std::string profilePath = argv[5];
    const bool knownCase = (caseName == "S01") || (caseName == "S02") ||
                           (caseName == "S03") || (caseName == "S04") ||
                           (caseName == "local");
    if ((!knownCase) || ctrlEndpoint.empty() || jobEndpoint.empty() ||
        resultEndpoint.empty() || profilePath.empty() ||
        (ctrlEndpoint == jobEndpoint) || (jobEndpoint == resultEndpoint) ||
        (ctrlEndpoint == resultEndpoint))
    {
        std::cerr << "[consumer_cpp] invalid scenario arguments\n";
        return 2;
    }
    uint64_t source = 0U;
    if (!consumerReadSource(profilePath, source))
    {
        std::cerr << "[consumer_cpp] cannot read PROFILE source\n";
        return 1;
    }
    IBCS_CONSUMER_OPS_T ops{};
    consumerPrintConfig(caseName);
    bool ok = false;
    if (caseName == "S01")
    {
        ok = consumerRunS01(jobEndpoint, source, &ops);
    }
    else if (caseName == "S02")
    {
        ok = consumerRunS02(ctrlEndpoint, resultEndpoint, source, &ops);
    }
    else if (caseName == "S03")
    {
        ok = consumerRunS03(jobEndpoint, profilePath, source, &ops);
    }
    else if (caseName == "S04")
    {
        ok = consumerRunS04(jobEndpoint, source, &ops);
    }
    else
    {
        ok = consumerRunLocalSend(ctrlEndpoint, &ops);
    }
    consumerPrintOps(caseName, ops);
    if (caseName == "local")
    {
        std::cout << "CONSUMER_LOCAL lang=cpp status=" << (ok ? "OK" : "FAIL")
                  << " bytes=4\n";
    }
    else
    {
        std::cout << "CONSUMER_PATH lang=cpp path=" << caseName
                  << " status=" << (ok ? "OK" : "FAIL") << "\n";
    }
    return ok ? 0 : 1;
}
/*
 * An empty request asks for the byte supplied by the registering owner.
 * Validate the installed capacity macro before touching borrowed storage.
 */
static IBCS_STATUS_E consumerWriteByte(const IBCS_INPUT_T *request,
                                       IBCS_OUTPUT_T *reply, void *userData)
{
    if ((nullptr == request) || (nullptr == reply) || (nullptr == userData) ||
        (0U != request->len) || (nullptr == reply->data) ||
        (IBCS_MAX_MESSAGE_BYTES != reply->capacity) || (0U != reply->len))
    {
        return IBCS_INVALID;
    }
    (void)std::memcpy(reply->data, userData, sizeof(uint8_t));
    reply->len = sizeof(uint8_t);
    return IBCS_OK;
}

/*
 * Run both endpoints on the calling thread. A synchronous server startup
 * would block the client here and trip the external process timeout.
 */
static int32_t consumerCheckCallback(const char *endpoint)
{
    IBCS_CHANNEL_T *server = nullptr;
    IBCS_CHANNEL_T *client = nullptr;
    IBCS_CONFIG_T config = {IBCS_RPC_SERVER, endpoint,
                            IBCS_QUEUE_POLICY_DEFAULT, 0U};

    /* Keep this registration context alive through server shutdown. */
    uint8_t expected = 0xA5U;
    uint8_t received = 0U;
    const IBCS_INPUT_T request = {nullptr, 0U};
    IBCS_OUTPUT_T reply = {&received, sizeof(received), 0U};
    IBCS_STATUS_E status = ibcsOpen(&server, &config);
    if (IBCS_OK == status)
    {
        status = ibcsSetRequestHandler(server, &consumerWriteByte, &expected);
    }
    if (IBCS_OK == status)
    {
        status = ibcsStartServer(server);
    }
    if (IBCS_OK == status)
    {
        config.role = IBCS_RPC_CLIENT;
        status = ibcsOpen(&client, &config);
    }
    if (IBCS_OK == status)
    {
        status =
            ibcsCall(client, &request, &reply, IBCS_CONSUMER_IO_TIMEOUT_MS);
    }

    /* Close both slots even if only the server opened successfully. */
    const IBCS_STATUS_E clientStatus = ibcsClose(&client);
    const IBCS_STATUS_E serverStatus = ibcsClose(&server);
    if ((IBCS_OK != status) || (IBCS_OK != clientStatus) ||
        (IBCS_OK != serverStatus) || (nullptr != client) ||
        (nullptr != server) || (sizeof(received) != reply.len) ||
        (expected != received))
    {
        return 12;
    }
    return 0;
}

}  // namespace

/*
 * Function Name:    main
 * Input:            argc - argument count; argv - argument vector.
 * Output:           report lines or diagnostic text.
 * Returns:          0 on success; a distinct nonzero code otherwise.
 * Description:      With no arguments bind the seven public functions and
 *                   check roles, policies, statuses and deterministic
 *                   call results;
 *                   with an endpoint run the callback pair, otherwise
 *                   run one scenario consumer mode.
 */
int main(int argc, char **argv)
{
    if (2 == argc)
    {
        return consumerCheckCallback(argv[1]);
    }
    if (argc != 1)
    {
        return consumerRunScenarioMode(argc, argv);
    }
    IBCS_CONSUMER_OPEN_FN_T const openFn = &ibcsOpen;
    IBCS_CONSUMER_CLOSE_FN_T const closeFn = &ibcsClose;
    IBCS_CONSUMER_CALL_FN_T const callFn = &ibcsCall;
    IBCS_CONSUMER_SEND_FN_T const sendFn = &ibcsSend;
    IBCS_CONSUMER_RECV_FN_T const recvFn = &ibcsRecv;
    IBCS_CONSUMER_SET_FN_T const setFn = &ibcsSetRequestHandler;
    IBCS_CONSUMER_START_FN_T const startFn = &ibcsStartServer;
    IBCS_CHANNEL_T *channel = nullptr;
    IBCS_STATUS_E status = IBCS_IO;

    if (0U != consumerCheckRoles())
    {
        return 1;
    }
    if (0U != consumerCheckStatuses())
    {
        return 2;
    }

    /* Invalid role is rejected before any socket operation. */
    const IBCS_CONFIG_T invalidOptions = {static_cast<IBCS_ROLE_E>(0),
                                          IBCS_CONSUMER_ENDPOINT,
                                          IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = openFn(&channel, &invalidOptions);
    if ((IBCS_INVALID != status) || (nullptr != channel))
    {
        return 3;
    }

    /* A connect role opens without a peer and rejects send and recv. */
    const IBCS_CONFIG_T clientOptions = {
        IBCS_RPC_CLIENT, IBCS_CONSUMER_ENDPOINT, IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = openFn(&channel, &clientOptions);
    if ((IBCS_OK != status) || (nullptr == channel))
    {
        return 4;
    }
    const IBCS_INPUT_T requestView = {nullptr, 0U};
    IBCS_OUTPUT_T replyView = {nullptr, 0U, IBCS_CONSUMER_PRESET_LEN};
    status = callFn(channel, &requestView, &replyView, 0U);
    if ((IBCS_TIMEOUT != status) || (0U != replyView.len))
    {
        return 5;
    }
    const IBCS_INPUT_T inputView = {nullptr, 0U};
    status = sendFn(channel, &inputView, 0U);
    if (IBCS_STATE != status)
    {
        return 6;
    }
    IBCS_OUTPUT_T outputView = {nullptr, 0U, IBCS_CONSUMER_PRESET_LEN};
    status = recvFn(channel, &outputView, 0U);
    if ((IBCS_STATE != status) || (0U != outputView.len))
    {
        return 7;
    }

    /* Neither callback entry may turn a client into a server. */
    const IBCS_STATUS_E setStatus = setFn(channel, &consumerWriteByte, nullptr);
    const IBCS_STATUS_E startStatus = startFn(channel);
    status = closeFn(&channel);
    if ((IBCS_STATE != setStatus) || (IBCS_STATE != startStatus))
    {
        return 13;
    }
    if ((IBCS_OK != status) || (nullptr != channel))
    {
        return 8;
    }
    status = closeFn(nullptr);
    if (IBCS_INVALID != status)
    {
        return 9;
    }
    return 0;
}
