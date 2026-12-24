/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        main.c
 * Author:      IBCS Team
 * Description: Minimal C11 consumer for installed IBCS package checks.
 * History:     2026-12-23  T011  initial typed binding and API checks.
 *              2026-12-24  T025  scenario hosts and local paired send.
 *              2026-12-24  T401  installed callback server over TCP.
 **********************************************************************/
/*
 * Consumes only the installed public header and shared library through
 * IBCS::ibcs. Without arguments it binds the seven public functions to
 * exact typed function pointers, compares role and status values item by
 * item, and checks deterministic entry-level status results through the
 * bound pointers. A single endpoint checks the callback path over TCP.
 * With CASE CTRL JOB RESULT PROFILE it acts as an
 * independent host client for the S01, S02, S03 and S04 scenario fixtures
 * or runs the local paired stream send positive example. It never sends
 * on a host request handle.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ibcs.h"

/* Endpoint text used only for deterministic local status checks. */
#define IBCS_CONSUMER_ENDPOINT ("tcp://127.0.0.1:1")
/* Pre-set length value that error paths must clear to zero. */
#define IBCS_CONSUMER_PRESET_LEN (99U)
/* Scenario protocol constants fixed by the T018 test fixture. */
#define IBCS_CONSUMER_KIND_REQUEST (1U)
#define IBCS_CONSUMER_KIND_REPLY (2U)
#define IBCS_CONSUMER_INSTANCE (0x494E5354ULL)
#define IBCS_CONSUMER_RUN (1ULL)
#define IBCS_CONSUMER_HEADER_BYTES (46U)
#define IBCS_CONSUMER_IO_TIMEOUT_MS (10000U)
#define IBCS_CONSUMER_CTRL_TIMEOUT_MS (5000U)
#define IBCS_CONSUMER_SHORT_TIMEOUT_MS (120U)
#define IBCS_CONSUMER_S01_REPLY_CAP (110U)
#define IBCS_CONSUMER_S02_FRAME_CAP (86U)
#define IBCS_CONSUMER_S03_REPLY_CAP (94U)
#define IBCS_CONSUMER_S04_FRAME_CAP (128U)
#define IBCS_CONSUMER_S04_REPLY_CAP (96U)
#define IBCS_CONSUMER_S04_SENTINEL (0xA5U)
#define IBCS_CONSUMER_S04_FILL (0x5AU)
#define IBCS_CONSUMER_MAX_TARGETS (4U)
#define IBCS_CONSUMER_S01_STATUS_OK (0U)
#define IBCS_CONSUMER_S01_STATUS_UNAVAILABLE (1U)
#define IBCS_CONSUMER_S01_STATUS_MODEL_NOT_READY (2U)
#define IBCS_CONSUMER_S01_STATUS_INFERENCE_FAILED (3U)
#define IBCS_CONSUMER_S01_INJECT_CACHE_ONLY (1U)
#define IBCS_CONSUMER_S01_INJECT_STREAM (2U)
#define IBCS_CONSUMER_S01_INJECT_TRIGGER (3U)
#define IBCS_CONSUMER_S01_INJECT_NONE (4U)
#define IBCS_CONSUMER_S01_INJECT_MODEL (5U)
#define IBCS_CONSUMER_S01_INJECT_INFER (6U)
#define IBCS_CONSUMER_CTRL_OP_START (0x53544152ULL)
#define IBCS_CONSUMER_CTRL_OP_QUERY (0x51554552ULL)
#define IBCS_CONSUMER_CTRL_OP_STOP (0x53544F50ULL)
#define IBCS_CONSUMER_CTRL_ACTION_START (1U)
#define IBCS_CONSUMER_CTRL_ACTION_QUERY (2U)
#define IBCS_CONSUMER_CTRL_ACTION_STOP (3U)
#define IBCS_CONSUMER_CTRL_OK (0U)
#define IBCS_CONSUMER_CTRL_ACCEPTED (1U)
#define IBCS_CONSUMER_CTRL_REJECTED (2U)
#define IBCS_CONSUMER_CTRL_STATE_IDLE (1U)
#define IBCS_CONSUMER_CTRL_STATE_STARTING (2U)
#define IBCS_CONSUMER_CTRL_STATE_RUNNING (3U)
#define IBCS_CONSUMER_CTRL_STATE_STOPPING (4U)
#define IBCS_CONSUMER_RESULT_OBS_KIND (0x41U)
#define IBCS_CONSUMER_RESULT_OP (0x5245534CULL)
#define IBCS_CONSUMER_S02_SOURCE_WRONG (2U)
#define IBCS_CONSUMER_S02_STATE_IDLE (1U)
#define IBCS_CONSUMER_S02_STATE_RUNNING (2U)
#define IBCS_CONSUMER_S02_RUN_ONE (5ULL)
#define IBCS_CONSUMER_S02_RUN_TWO (6ULL)
#define IBCS_CONSUMER_S04_OP_REVERSE (0x42524556ULL)
#define IBCS_CONSUMER_S04_OP_CYCLIC (0x42435943ULL)
#define IBCS_CONSUMER_S04_OP_UNKNOWN (0x42444144ULL)
#define IBCS_CONSUMER_S04_STATUS_OK (0U)
#define IBCS_CONSUMER_S04_STATUS_REJECTED (1U)
#define IBCS_CONSUMER_S04_STATUS_GENERIC (2U)
#define IBCS_CONSUMER_S04_MALFORMED_NONE (0U)
#define IBCS_CONSUMER_S04_MALFORMED_SHORT (1U)
#define IBCS_CONSUMER_S04_MALFORMED_LENGTH (2U)
#define IBCS_CONSUMER_S04_MALFORMED_OVERFLOW (3U)
#define IBCS_CONSUMER_S04_MALFORMED_WRAP (4U)
#define IBCS_CONSUMER_S04_MALFORMED_UNKNOWN (5U)
#define IBCS_CONSUMER_S04_MODE_REVERSE (1U)
#define IBCS_CONSUMER_S04_MODE_CYCLIC (2U)
#define IBCS_CONSUMER_S04_MODE_MALFORMED (3U)
#define IBCS_CONSUMER_S04_MODE_LOCAL_LIMIT (4U)
#define IBCS_CONSUMER_S04_EXPECT_OK (1U)
#define IBCS_CONSUMER_S04_EXPECT_REJECTED (2U)
#define IBCS_CONSUMER_S04_EXPECT_GENERIC (3U)
#define IBCS_CONSUMER_S04_EXPECT_TOO_SMALL (4U)
#define IBCS_CONSUMER_S04_EXPECT_LIMIT (5U)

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

/* Exact 03 section 1 function signatures checked in C11. */
_Static_assert(_Generic(&ibcsOpen, IBCS_CONSUMER_OPEN_FN_T : 1, default : 0) ==
                   1,
               "ibcsOpen signature mismatch");
_Static_assert(_Generic(&ibcsClose, IBCS_CONSUMER_CLOSE_FN_T : 1,
                        default : 0) == 1,
               "ibcsClose signature mismatch");
_Static_assert(_Generic(&ibcsCall, IBCS_CONSUMER_CALL_FN_T : 1, default : 0) ==
                   1,
               "ibcsCall signature mismatch");
_Static_assert(_Generic(&ibcsSend, IBCS_CONSUMER_SEND_FN_T : 1, default : 0) ==
                   1,
               "ibcsSend signature mismatch");
_Static_assert(_Generic(&ibcsRecv, IBCS_CONSUMER_RECV_FN_T : 1, default : 0) ==
                   1,
               "ibcsRecv signature mismatch");

_Static_assert(_Generic((IBCS_REQUEST_HANDLER_T)NULL,
                        IBCS_CONSUMER_HANDLER_T : 1, default : 0) == 1,
               "request handler signature mismatch");
_Static_assert(_Generic(&ibcsSetRequestHandler, IBCS_CONSUMER_SET_FN_T : 1,
                        default : 0) == 1,
               "ibcsSetRequestHandler signature mismatch");
_Static_assert(_Generic(&ibcsStartServer, IBCS_CONSUMER_START_FN_T : 1,
                        default : 0) == 1,
               "ibcsStartServer signature mismatch");

/* Role and status values from interface design section 1. */
_Static_assert(IBCS_RPC_CLIENT == 1, "IBCS_RPC_CLIENT value");
_Static_assert(IBCS_RPC_SERVER == 2, "IBCS_RPC_SERVER value");
_Static_assert(IBCS_STREAM_TX == 3, "IBCS_STREAM_TX value");
_Static_assert(IBCS_STREAM_RX == 4, "IBCS_STREAM_RX value");
_Static_assert(IBCS_QUEUE_POLICY_DEFAULT == 0, "default queue policy value");
_Static_assert(IBCS_QUEUE_POLICY_DROP_OLDEST == 1, "drop-oldest value");
_Static_assert(IBCS_OK == 0, "IBCS_OK value");
_Static_assert(IBCS_INVALID == -1, "IBCS_INVALID value");
_Static_assert(IBCS_STATE == -2, "IBCS_STATE value");
_Static_assert(IBCS_TIMEOUT == -3, "IBCS_TIMEOUT value");
_Static_assert(IBCS_TOO_SMALL == -4, "IBCS_TOO_SMALL value");
_Static_assert(IBCS_LIMIT == -5, "IBCS_LIMIT value");
_Static_assert(IBCS_IO == -6, "IBCS_IO value");
_Static_assert(IBCS_PROTOCOL == -7, "IBCS_PROTOCOL value");
_Static_assert(IBCS_NOMEM == -8, "IBCS_NOMEM value");

/* Public API call counters for one consumer process run. */
typedef struct IBCS_CONSUMER_OPS_T
{
    uint32_t opens;
    uint32_t closes;
    uint32_t calls;
    uint32_t recvs;
    uint32_t sends;
} IBCS_CONSUMER_OPS_T;

/* Decoded scenario event header and payload view. */
typedef struct IBCS_CONSUMER_EVENT_T
{
    uint8_t kind;
    uint8_t status;
    uint64_t op;
    uint64_t instance;
    uint64_t run;
    uint64_t source;
    uint64_t seq;
    uint32_t dataLen;
} IBCS_CONSUMER_EVENT_T;

/* One scripted S01 host request with expected reply targets. */
typedef struct IBCS_CONSUMER_S01_STEP_T
{
    uint64_t op;
    uint64_t seq;
    uint8_t policy;
    uint8_t injection;
    uint64_t artifact;
    uint8_t expectedStatus;
    uint8_t targetCount;
    uint64_t targets[2];
} IBCS_CONSUMER_S01_STEP_T;

/* One scripted S02 observation with expected host qualification. */
typedef struct IBCS_CONSUMER_S02_OBS_T
{
    uint64_t source;
    uint64_t run;
    uint64_t seq;
    uint8_t status;
    uint8_t adopt;
    uint8_t count;
    uint64_t targets[IBCS_CONSUMER_MAX_TARGETS];
} IBCS_CONSUMER_S02_OBS_T;

/* S02 host qualification state and adoption counters. */
typedef struct IBCS_CONSUMER_S02_HOST_T
{
    uint32_t activeValid;
    uint64_t activeRun;
    uint32_t retiredValid;
    uint64_t retiredRun;
    uint32_t lastSeqValid;
    uint64_t lastSeq;
    uint32_t adoptedBatch1;
    uint32_t batch1Counts[4];
    uint32_t emptySeqs[2];
    uint32_t emptyCount;
    uint32_t adoptedBatch2;
    uint32_t staleDeliveries;
} IBCS_CONSUMER_S02_HOST_T;

/* One scripted S03 wire control request with expected reply fields. */
typedef struct IBCS_CONSUMER_S03_STEP_T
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
} IBCS_CONSUMER_S03_STEP_T;

/* One scripted S04 binary input step. */
typedef struct IBCS_CONSUMER_S04_STEP_T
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
} IBCS_CONSUMER_S04_STEP_T;

static const IBCS_CONSUMER_S01_STEP_T IBCS_CONSUMER_S01_STEPS[] = {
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

static const IBCS_CONSUMER_S02_OBS_T IBCS_CONSUMER_S02_OBS[] = {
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

static const IBCS_CONSUMER_S03_STEP_T IBCS_CONSUMER_S03_STEPS[] = {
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

static const uint8_t IBCS_CONSUMER_CANONICAL[4] = {0x41U, 0x00U, 0xFFU, 0x42U};
static const uint8_t IBCS_CONSUMER_TINY[2] = {0xAAU, 0x00U};
static const uint8_t IBCS_CONSUMER_THREE[3] = {0x10U, 0x20U, 0x30U};
static const uint8_t IBCS_CONSUMER_CYCLIC_SMALL[5] = {0x01U, 0x02U, 0x03U,
                                                      0x04U, 0x05U};
static const uint8_t IBCS_CONSUMER_ALT_THREE[3] = {0x7EU, 0x00U, 0x7FU};
static const uint8_t IBCS_CONSUMER_TWO_BB[2] = {0xAAU, 0xBBU};
static const uint8_t IBCS_CONSUMER_FINAL[2] = {0x55U, 0x66U};

static const IBCS_CONSUMER_S04_STEP_T IBCS_CONSUMER_S04_STEPS[] = {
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
static uint32_t consumerCheckRoles(void)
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
static uint32_t consumerCheckStatuses(void)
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
static void consumerPutU32(uint8_t *out, uint32_t value)
{
    for (uint32_t i = 0U; i < 4U; ++i)
    {
        const uint32_t shift = (3U - i) * 8U;
        out[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

/*
 * Function Name:    consumerPutU64
 * Input:            out - destination bytes; value - value to store.
 * Output:           out - eight network-order bytes written.
 * Returns:          none.
 * Description:      Store one unsigned 64-bit field in network order.
 */
static void consumerPutU64(uint8_t *out, uint64_t value)
{
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        const uint32_t shift = (7U - i) * 8U;
        out[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

/*
 * Function Name:    consumerReadU32
 * Input:            in - source bytes.
 * Output:           none.
 * Returns:          Network-order 32-bit value.
 * Description:      Read one unsigned 32-bit big-endian field.
 */
static uint32_t consumerReadU32(const uint8_t *in)
{
    uint32_t value = 0U;
    for (uint32_t i = 0U; i < 4U; ++i)
    {
        value = (value << 8U) | (uint32_t)in[i];
    }
    return value;
}

/*
 * Function Name:    consumerReadU64
 * Input:            in - source bytes.
 * Output:           none.
 * Returns:          Network-order 64-bit value.
 * Description:      Read one unsigned 64-bit big-endian field.
 */
static uint64_t consumerReadU64(const uint8_t *in)
{
    uint64_t value = 0U;
    for (uint32_t i = 0U; i < 8U; ++i)
    {
        value = (value << 8U) | (uint64_t)in[i];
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
static void consumerWriteHeader(uint8_t *out, uint8_t kind, uint8_t status,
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
static size_t consumerEncodeEvent(uint8_t *out, size_t cap, uint8_t kind,
                                  uint8_t status, uint64_t op,
                                  uint64_t instance, uint64_t run,
                                  uint64_t source, uint64_t seq,
                                  const uint8_t *data, size_t dataLen)
{
    const size_t total = (size_t)IBCS_CONSUMER_HEADER_BYTES + dataLen;
    if ((total > cap) || (dataLen > 0xFFFFFFFFU))
    {
        return 0U;
    }
    consumerWriteHeader(out, kind, status, op, instance, run, source, seq,
                        (uint32_t)dataLen);
    if (dataLen > 0U)
    {
        memcpy(out + IBCS_CONSUMER_HEADER_BYTES, data, dataLen);
    }
    return total;
}

/*
 * Function Name:    consumerDecodeEvent
 * Input:            frame - candidate frame; frameLen - length in bytes.
 * Output:           event - decoded fields on success;
 *                   payload - pointer to declared payload bytes.
 * Returns:          1U when header and declared length match; 0U otherwise.
 * Description:      Decode one scenario event header and bind payload.
 */
static uint32_t consumerDecodeEvent(const uint8_t *frame, size_t frameLen,
                                    IBCS_CONSUMER_EVENT_T *event,
                                    const uint8_t **payload)
{
    if (frameLen < (size_t)IBCS_CONSUMER_HEADER_BYTES)
    {
        return 0U;
    }
    event->kind = frame[0];
    event->status = frame[1];
    event->op = consumerReadU64(frame + 2U);
    event->instance = consumerReadU64(frame + 10U);
    event->run = consumerReadU64(frame + 18U);
    event->source = consumerReadU64(frame + 26U);
    event->seq = consumerReadU64(frame + 34U);
    event->dataLen = consumerReadU32(frame + 42U);
    if ((size_t)event->dataLen !=
        (frameLen - (size_t)IBCS_CONSUMER_HEADER_BYTES))
    {
        return 0U;
    }
    *payload = frame + IBCS_CONSUMER_HEADER_BYTES;
    return 1U;
}

/*
 * Function Name:    consumerReadSource
 * Input:            path - PROFILE file path.
 * Output:           source - parsed source identifier.
 * Returns:          1U when one decimal source key was read; 0U otherwise.
 * Description:      Read the shared test fixture source value from PROFILE.
 */
static uint32_t consumerReadSource(const char *path, uint64_t *source)
{
    FILE *input = fopen(path, "rb");
    if (input == NULL)
    {
        return 0U;
    }
    char line[512];
    uint32_t found = 0U;
    uint64_t parsedSource = 0U;
    while (fgets(line, (int)sizeof(line), input) != NULL)
    {
        size_t len = strlen(line);
        while ((len > 0U) &&
               ((line[len - 1U] == '\n') || (line[len - 1U] == '\r') ||
                (line[len - 1U] == ' ') || (line[len - 1U] == '\t')))
        {
            line[len - 1U] = '\0';
            len -= 1U;
        }
        if ((len <= 7U) || (strncmp(line, "source=", 7U) != 0))
        {
            continue;
        }
        if (found != 0U)
        {
            fclose(input);
            return 0U;
        }
        uint64_t parsed = 0U;
        for (size_t i = 7U; i < len; ++i)
        {
            const char digit = line[i];
            if ((digit < '0') || (digit > '9'))
            {
                fclose(input);
                return 0U;
            }
            const uint64_t next = (parsed * 10U) + (uint64_t)(digit - '0');
            if (next < parsed)
            {
                fclose(input);
                return 0U;
            }
            parsed = next;
        }
        parsedSource = parsed;
        found = 1U;
    }
    fclose(input);
    if (found == 0U)
    {
        return 0U;
    }
    *source = parsedSource;
    return 1U;
}

/*
 * Function Name:    consumerOpen
 * Input:            ops - call counters; channel - output slot;
 *                   role - channel role; endpoint - endpoint text.
 * Output:           channel - new handle on success.
 * Returns:          IBCS status from ibcsOpen.
 * Description:      Count and open one public channel handle.
 */
static IBCS_STATUS_E consumerOpen(IBCS_CONSUMER_OPS_T *ops,
                                  IBCS_CHANNEL_T **channel, IBCS_ROLE_E role,
                                  const char *endpoint)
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
static IBCS_STATUS_E consumerClose(IBCS_CONSUMER_OPS_T *ops,
                                   IBCS_CHANNEL_T **channel)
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
static IBCS_STATUS_E consumerCall(IBCS_CONSUMER_OPS_T *ops,
                                  IBCS_CHANNEL_T *channel,
                                  const uint8_t *request, size_t requestLen,
                                  uint8_t *reply, uint32_t replyCap,
                                  uint32_t *replyLen, uint32_t timeoutMs)
{
    ops->calls += 1U;
    const IBCS_INPUT_T requestView = {request, (uint32_t)requestLen};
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
static IBCS_STATUS_E consumerRecv(IBCS_CONSUMER_OPS_T *ops,
                                  IBCS_CHANNEL_T *channel, uint8_t *buffer,
                                  uint32_t cap, uint32_t *actualLen,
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
static IBCS_STATUS_E consumerSend(IBCS_CONSUMER_OPS_T *ops,
                                  IBCS_CHANNEL_T *channel, const uint8_t *data,
                                  size_t dataLen, uint32_t timeoutMs)
{
    ops->sends += 1U;
    const IBCS_INPUT_T inputView = {data, (uint32_t)dataLen};
    return ibcsSend(channel, &inputView, timeoutMs);
}

/*
 * Function Name:    consumerRunS01
 * Input:            jobEndpoint - card JOB endpoint; source - profile source;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          1U when all thirteen locate exchanges verified; 0U
 *                   otherwise.
 * Description:      Drive S01 as RPC client using open, call and close with
 *                   legal roles and verify reply association and targets.
 */
static uint32_t consumerRunS01(const char *jobEndpoint, uint64_t source,
                               IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = NULL;
    uint32_t ok = 1U;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint);
    if ((status != IBCS_OK) || (channel == NULL))
    {
        fprintf(stderr, "[consumer_c] S01 open failed status=%d\n",
                (int)status);
        return 0U;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S01_STEPS) / sizeof(IBCS_CONSUMER_S01_STEPS[0]);
    for (size_t index = 0U; (ok != 0U) && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S01_STEP_T *step = &IBCS_CONSUMER_S01_STEPS[index];
        uint8_t payload[12] = {1U, step->policy, step->injection, 0U};
        consumerPutU64(payload + 4U, step->artifact);
        uint8_t frame[64] = {0U};
        const size_t frameLen = consumerEncodeEvent(
            frame, sizeof(frame), IBCS_CONSUMER_KIND_REQUEST, 0U, step->op,
            IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN, source, step->seq,
            payload, sizeof(payload));
        uint8_t reply[IBCS_CONSUMER_S01_REPLY_CAP] = {0U};
        uint32_t replyLen = 0U;
        status = consumerCall(ops, channel, frame, frameLen, reply,
                              (uint32_t)sizeof(reply), &replyLen,
                              IBCS_CONSUMER_IO_TIMEOUT_MS);
        if ((frameLen == 0U) || (status != IBCS_OK) ||
            (replyLen > sizeof(reply)))
        {
            fprintf(stderr, "[consumer_c] S01 call failed seq=%llu status=%d\n",
                    (unsigned long long)step->seq, (int)status);
            ok = 0U;
            break;
        }
        IBCS_CONSUMER_EVENT_T event;
        const uint8_t *replyPayload = NULL;
        if (consumerDecodeEvent(reply, replyLen, &event, &replyPayload) == 0U)
        {
            ok = 0U;
            break;
        }
        const size_t payloadLen =
            (size_t)replyLen - (size_t)IBCS_CONSUMER_HEADER_BYTES;
        uint32_t stepOk =
            (event.kind == IBCS_CONSUMER_KIND_REPLY) &&
            (event.status == step->expectedStatus) && (event.op == step->op) &&
            (event.instance == IBCS_CONSUMER_INSTANCE) &&
            (event.run == IBCS_CONSUMER_RUN) && (event.source == source) &&
            (event.seq == step->seq) && (payloadLen >= 48U) &&
            (replyPayload[0] == 1U) && (replyPayload[2] == step->policy) &&
            ((replyPayload[3] & 0xFEU) == 0U) &&
            (consumerReadU64(replyPayload + 4U) == step->artifact);
        if (stepOk != 0U)
        {
            const uint32_t count = consumerReadU32(replyPayload + 44U);
            const uint32_t statusOk = ((replyPayload[1] != 0U) ? 1U : 0U) ==
                                      ((event.status == 0U) ? 1U : 0U);
            if ((statusOk == 0U) || (count != step->targetCount) ||
                (payloadLen != (48U + (8U * (size_t)count))))
            {
                stepOk = 0U;
            }
            for (uint32_t i = 0U; (stepOk != 0U) && (i < step->targetCount);
                 ++i)
            {
                if (consumerReadU64(replyPayload + 48U + (8U * (size_t)i)) !=
                    step->targets[i])
                {
                    stepOk = 0U;
                }
            }
        }
        if (stepOk == 0U)
        {
            fprintf(stderr, "[consumer_c] S01 reply mismatch seq=%llu\n",
                    (unsigned long long)step->seq);
            ok = 0U;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != NULL))
    {
        fprintf(stderr, "[consumer_c] S01 close failed status=%d\n",
                (int)closeStatus);
        ok = 0U;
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
 * Returns:          1U when call and reply fields all match; 0U otherwise.
 * Description:      Perform one S02 control request over RPC client.
 */
static uint32_t consumerS02Control(IBCS_CONSUMER_OPS_T *ops,
                                   IBCS_CHANNEL_T *channel, uint64_t source,
                                   uint8_t action, uint64_t op,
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
    const IBCS_STATUS_E status = consumerCall(
        ops, channel, frame, frameLen, reply, (uint32_t)sizeof(reply),
        &replyLen, IBCS_CONSUMER_CTRL_TIMEOUT_MS);
    if ((frameLen == 0U) || (status != IBCS_OK) ||
        (replyLen != IBCS_CONSUMER_S02_FRAME_CAP))
    {
        fprintf(stderr, "[consumer_c] S02 control call failed cmd=%llu\n",
                (unsigned long long)commandId);
        return 0U;
    }
    IBCS_CONSUMER_EVENT_T event;
    const uint8_t *replyPayload = NULL;
    if (consumerDecodeEvent(reply, replyLen, &event, &replyPayload) == 0U)
    {
        return 0U;
    }
    const size_t payloadLen =
        (size_t)replyLen - (size_t)IBCS_CONSUMER_HEADER_BYTES;
    if ((event.kind != IBCS_CONSUMER_KIND_REPLY) ||
        (event.status != expectedResult) || (event.op != op) ||
        (event.instance != IBCS_CONSUMER_INSTANCE) ||
        (event.run != expectedRun) || (event.source != source) ||
        (event.seq != commandId) || (payloadLen != 40U))
    {
        return 0U;
    }
    return (uint32_t)((replyPayload[0] == 1U) &&
                      (replyPayload[1] == expectedResult) &&
                      (replyPayload[2] == action) &&
                      (replyPayload[3] == expectedState) &&
                      (consumerReadU64(replyPayload + 4U) == commandId) &&
                      (consumerReadU64(replyPayload + 12U) ==
                       IBCS_CONSUMER_INSTANCE) &&
                      (consumerReadU64(replyPayload + 20U) == expectedRun) &&
                      (consumerReadU32(replyPayload + 36U) == 0U));
}

/*
 * Function Name:    consumerS02Receive
 * Input:            ops - call counters; channel - RESULT receive handle;
 *                   row - expected observation description;
 *                   profileSource - expected source identifier;
 *                   budgetMs - receive wait budget; host - host state.
 * Output:           host - eligibility, counters and sequence updated.
 * Returns:          1U when frame and qualification decision match; 0U
 *                   otherwise.
 * Description:      Receive one S02 observation, validate fields and
 *                   apply host batch/source/sequence qualification rules.
 */
static uint32_t consumerS02Receive(IBCS_CONSUMER_OPS_T *ops,
                                   IBCS_CHANNEL_T *channel,
                                   const IBCS_CONSUMER_S02_OBS_T *row,
                                   uint64_t profileSource, uint32_t budgetMs,
                                   IBCS_CONSUMER_S02_HOST_T *host)
{
    uint8_t frame[IBCS_CONSUMER_S02_FRAME_CAP] = {0U};
    uint32_t frameLen = 0U;
    const IBCS_STATUS_E status = consumerRecv(
        ops, channel, frame, (uint32_t)sizeof(frame), &frameLen, budgetMs);
    if ((status != IBCS_OK) || (frameLen > sizeof(frame)))
    {
        fprintf(stderr, "[consumer_c] S02 recv failed seq=%llu status=%d\n",
                (unsigned long long)row->seq, (int)status);
        return 0U;
    }
    IBCS_CONSUMER_EVENT_T event;
    const uint8_t *payload = NULL;
    if (consumerDecodeEvent(frame, frameLen, &event, &payload) == 0U)
    {
        return 0U;
    }
    const size_t payloadLen =
        (size_t)frameLen - (size_t)IBCS_CONSUMER_HEADER_BYTES;
    const uint64_t wantSource =
        (row->source == 0U) ? profileSource : IBCS_CONSUMER_S02_SOURCE_WRONG;
    if ((event.kind != IBCS_CONSUMER_RESULT_OBS_KIND) ||
        (event.op != IBCS_CONSUMER_RESULT_OP) ||
        (event.instance != IBCS_CONSUMER_INSTANCE) ||
        (event.status != row->status) || (event.source != wantSource) ||
        (event.run != row->run) || (event.seq != row->seq) ||
        (payloadLen < 8U) || (payload[0] != 1U) || (payload[1] != 0U) ||
        (payload[2] != 0U) || (payload[3] != 0U))
    {
        fprintf(stderr, "[consumer_c] S02 observation mismatch seq=%llu\n",
                (unsigned long long)row->seq);
        return 0U;
    }
    const uint32_t count = consumerReadU32(payload + 4U);
    if ((count != row->count) || (count > IBCS_CONSUMER_MAX_TARGETS) ||
        (payloadLen != (8U + (8U * (size_t)count))))
    {
        return 0U;
    }
    for (uint32_t i = 0U; i < count; ++i)
    {
        if (consumerReadU64(payload + 8U + (8U * (size_t)i)) != row->targets[i])
        {
            return 0U;
        }
    }
    const uint32_t deliver =
        (uint32_t)((host->activeValid != 0U) &&
                   (event.source == profileSource) && (event.status == 0U) &&
                   (event.run == host->activeRun) &&
                   ((host->lastSeqValid == 0U) || (event.seq > host->lastSeq)));
    if (deliver != (uint32_t)(row->adopt != 0U))
    {
        fprintf(stderr, "[consumer_c] S02 adoption mismatch seq=%llu\n",
                (unsigned long long)row->seq);
        return 0U;
    }
    if (deliver != 0U)
    {
        if (host->activeRun == IBCS_CONSUMER_S02_RUN_ONE)
        {
            if (host->adoptedBatch1 < 4U)
            {
                host->batch1Counts[host->adoptedBatch1] = count;
                if ((count == 0U) && (host->emptyCount < 2U))
                {
                    host->emptySeqs[host->emptyCount] = (uint32_t)event.seq;
                    host->emptyCount += 1U;
                }
            }
            host->adoptedBatch1 += 1U;
        }
        else if (host->activeRun == IBCS_CONSUMER_S02_RUN_TWO)
        {
            host->adoptedBatch2 += 1U;
        }
        host->lastSeq = event.seq;
        host->lastSeqValid = 1U;
    }
    return 1U;
}

/*
 * Function Name:    consumerRunS02
 * Input:            ctrlEndpoint - card CTRL endpoint;
 *                   resultEndpoint - card RESULT endpoint;
 *                   source - profile source; ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          1U when continuous result fixture verified; 0U
 *                   otherwise.
 * Description:      Open RESULT before CTRL, receive observations with
 *                   recv, run START/STOP controls with call, verify empty
 *                   sets and stale batch isolation, then close channels.
 */
static uint32_t consumerRunS02(const char *ctrlEndpoint,
                               const char *resultEndpoint, uint64_t source,
                               IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *resultChannel = NULL;
    IBCS_CHANNEL_T *ctrlChannel = NULL;
    uint32_t ok = 1U;
    IBCS_STATUS_E status =
        consumerOpen(ops, &resultChannel, IBCS_STREAM_RX, resultEndpoint);
    if ((status != IBCS_OK) || (resultChannel == NULL))
    {
        fprintf(stderr, "[consumer_c] S02 open RESULT failed status=%d\n",
                (int)status);
        return 0U;
    }
    status = consumerOpen(ops, &ctrlChannel, IBCS_RPC_CLIENT, ctrlEndpoint);
    if ((status != IBCS_OK) || (ctrlChannel == NULL))
    {
        fprintf(stderr, "[consumer_c] S02 open CTRL failed status=%d\n",
                (int)status);
        ok = 0U;
    }
    IBCS_CONSUMER_S02_HOST_T host;
    memset(&host, 0, sizeof(host));
    if ((ok != 0U) && (consumerS02Receive(
                           ops, resultChannel, &IBCS_CONSUMER_S02_OBS[0],
                           source, IBCS_CONSUMER_CTRL_TIMEOUT_MS, &host) == 0U))
    {
        ok = 0U;
    }
    if ((ok != 0U) &&
        (consumerS02Control(
             ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_START,
             IBCS_CONSUMER_CTRL_OP_START, 0U, IBCS_CONSUMER_CTRL_OK,
             IBCS_CONSUMER_S02_STATE_RUNNING, IBCS_CONSUMER_S02_RUN_ONE) == 0U))
    {
        ok = 0U;
    }
    if (ok != 0U)
    {
        host.activeValid = 1U;
        host.activeRun = IBCS_CONSUMER_S02_RUN_ONE;
        host.lastSeqValid = 0U;
        for (uint32_t i = 1U; (ok != 0U) && (i <= 6U); ++i)
        {
            if (consumerS02Receive(ops, resultChannel,
                                   &IBCS_CONSUMER_S02_OBS[i], source,
                                   IBCS_CONSUMER_CTRL_TIMEOUT_MS, &host) == 0U)
            {
                ok = 0U;
            }
        }
    }
    if (ok != 0U)
    {
        uint8_t probe[IBCS_CONSUMER_S02_FRAME_CAP] = {0U};
        uint32_t probeLen = 0U;
        status =
            consumerRecv(ops, resultChannel, probe, (uint32_t)sizeof(probe),
                         &probeLen, IBCS_CONSUMER_SHORT_TIMEOUT_MS);
        if ((status != IBCS_TIMEOUT) || (probeLen != 0U))
        {
            fprintf(stderr, "[consumer_c] S02 timeout probe failed status=%d\n",
                    (int)status);
            ok = 0U;
        }
    }
    if (ok != 0U)
    {
        host.activeValid = 0U;
        host.retiredValid = 1U;
        host.retiredRun = IBCS_CONSUMER_S02_RUN_ONE;
        host.lastSeqValid = 0U;
        if (consumerS02Control(
                ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_STOP,
                IBCS_CONSUMER_CTRL_OP_STOP, 1U, IBCS_CONSUMER_CTRL_OK,
                IBCS_CONSUMER_CTRL_STATE_IDLE, 0U) == 0U)
        {
            ok = 0U;
        }
    }
    if ((ok != 0U) && (consumerS02Receive(
                           ops, resultChannel, &IBCS_CONSUMER_S02_OBS[7],
                           source, IBCS_CONSUMER_CTRL_TIMEOUT_MS, &host) == 0U))
    {
        ok = 0U;
    }
    if ((ok != 0U) &&
        (consumerS02Control(
             ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_START,
             IBCS_CONSUMER_CTRL_OP_START, 2U, IBCS_CONSUMER_CTRL_OK,
             IBCS_CONSUMER_S02_STATE_RUNNING, IBCS_CONSUMER_S02_RUN_TWO) == 0U))
    {
        ok = 0U;
    }
    if (ok != 0U)
    {
        host.activeValid = 1U;
        host.activeRun = IBCS_CONSUMER_S02_RUN_TWO;
        host.lastSeqValid = 0U;
        for (uint32_t i = 8U; (ok != 0U) && (i <= 10U); ++i)
        {
            if (consumerS02Receive(ops, resultChannel,
                                   &IBCS_CONSUMER_S02_OBS[i], source,
                                   IBCS_CONSUMER_CTRL_TIMEOUT_MS, &host) == 0U)
            {
                ok = 0U;
            }
        }
    }
    if ((ok != 0U) &&
        (consumerS02Control(
             ops, ctrlChannel, source, IBCS_CONSUMER_CTRL_ACTION_STOP,
             IBCS_CONSUMER_CTRL_OP_STOP, 3U, IBCS_CONSUMER_CTRL_OK,
             IBCS_CONSUMER_CTRL_STATE_IDLE, 0U) == 0U))
    {
        ok = 0U;
    }
    if (ok != 0U)
    {
        const uint32_t countsOk =
            (uint32_t)((host.adoptedBatch1 == 4U) &&
                       (host.batch1Counts[0] == 2U) &&
                       (host.batch1Counts[1] == 0U) &&
                       (host.batch1Counts[2] == 0U) &&
                       (host.batch1Counts[3] == 3U) &&
                       (host.emptyCount == 2U) &&
                       (host.emptySeqs[0] != host.emptySeqs[1]) &&
                       (host.adoptedBatch2 == 2U) &&
                       (host.staleDeliveries == 0U));
        if (countsOk == 0U)
        {
            fprintf(stderr, "[consumer_c] S02 empty/stale checks failed\n");
            ok = 0U;
        }
    }
    if (ctrlChannel != NULL)
    {
        const IBCS_STATUS_E closeStatus = consumerClose(ops, &ctrlChannel);
        if ((closeStatus != IBCS_OK) || (ctrlChannel != NULL))
        {
            ok = 0U;
        }
    }
    const IBCS_STATUS_E closeResult = consumerClose(ops, &resultChannel);
    if ((closeResult != IBCS_OK) || (resultChannel != NULL))
    {
        ok = 0U;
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
static uint64_t consumerS03Op(uint8_t action)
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
 * Function Name:    consumerWriteGateMarker
 * Input:            profilePath - shared PROFILE path.
 * Output:           gate marker file for the S03 timeout step.
 * Returns:          1U when the marker was written; 0U otherwise.
 * Description:      Publish the timeout gate expected by the card fixture.
 */
static uint32_t consumerWriteGateMarker(const char *profilePath)
{
    char path[600];
    const int written =
        snprintf(path, sizeof(path), "%s.gate.timeout", profilePath);
    if ((written < 0) || ((size_t)written >= sizeof(path)))
    {
        return 0U;
    }
    FILE *marker = fopen(path, "wb");
    if (marker == NULL)
    {
        return 0U;
    }
    const int put = fputs("ready\n", marker);
    const int flushed = fflush(marker);
    fclose(marker);
    return (uint32_t)((put >= 0) && (flushed == 0));
}

/*
 * Function Name:    consumerRunS03
 * Input:            jobEndpoint - card JOB endpoint; profilePath - PROFILE;
 *                   source - profile source; ops - call counters.
 * Output:           gate marker file for the execution timeout step.
 * Returns:          1U when all scripted control exchanges verified; 0U
 *                   otherwise.
 * Description:      Drive S03 as RPC client: send wire steps, verify
 *                   replies, handle the short-timeout step and its gate
 *                   marker, then close the channel.
 */
static uint32_t consumerRunS03(const char *jobEndpoint, const char *profilePath,
                               uint64_t source, IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = NULL;
    uint32_t ok = 1U;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint);
    if ((status != IBCS_OK) || (channel == NULL))
    {
        fprintf(stderr, "[consumer_c] S03 open failed status=%d\n",
                (int)status);
        return 0U;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S03_STEPS) / sizeof(IBCS_CONSUMER_S03_STEPS[0]);
    for (size_t index = 0U; (ok != 0U) && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S03_STEP_T *step = &IBCS_CONSUMER_S03_STEPS[index];
        const uint64_t op = consumerS03Op(step->action);
        uint8_t payload[12] = {1U, step->action, step->mode, 0U};
        consumerPutU64(payload + 4U, step->seq);
        uint8_t frame[64] = {0U};
        const size_t frameLen = consumerEncodeEvent(
            frame, sizeof(frame), IBCS_CONSUMER_KIND_REQUEST, 0U, op,
            IBCS_CONSUMER_INSTANCE, 0U, source, step->seq, payload,
            sizeof(payload));
        uint8_t reply[IBCS_CONSUMER_S03_REPLY_CAP] = {0U};
        uint32_t replyLen = 0U;
        status =
            consumerCall(ops, channel, frame, frameLen, reply,
                         (uint32_t)sizeof(reply), &replyLen, step->timeoutMs);
        if (frameLen == 0U)
        {
            ok = 0U;
            break;
        }
        if ((step->seq == 25U) && (step->mode == 3U))
        {
            if ((status != IBCS_TIMEOUT) || (replyLen != 0U))
            {
                fprintf(stderr, "[consumer_c] S03 timeout step mismatch\n");
                ok = 0U;
                break;
            }
            if (consumerWriteGateMarker(profilePath) == 0U)
            {
                fprintf(stderr, "[consumer_c] S03 gate marker write failed\n");
                ok = 0U;
            }
            continue;
        }
        if ((status != IBCS_OK) || (replyLen != sizeof(reply)))
        {
            fprintf(stderr, "[consumer_c] S03 call failed seq=%llu status=%d\n",
                    (unsigned long long)step->seq, (int)status);
            ok = 0U;
            break;
        }
        IBCS_CONSUMER_EVENT_T event;
        const uint8_t *replyPayload = NULL;
        if (consumerDecodeEvent(reply, replyLen, &event, &replyPayload) == 0U)
        {
            ok = 0U;
            break;
        }
        const size_t payloadLen =
            (size_t)replyLen - (size_t)IBCS_CONSUMER_HEADER_BYTES;
        const uint32_t replyOk =
            (uint32_t)((event.kind == IBCS_CONSUMER_KIND_REPLY) &&
                       (event.status == step->result) && (event.op == op) &&
                       (event.instance == IBCS_CONSUMER_INSTANCE) &&
                       (event.run == step->run) && (event.source == source) &&
                       (event.seq == step->seq) && (payloadLen == 48U) &&
                       (replyPayload[0] == 1U) &&
                       (replyPayload[1] == step->result) &&
                       (replyPayload[2] == step->action) &&
                       (replyPayload[3] == step->state) &&
                       (consumerReadU64(replyPayload + 4U) == step->seq) &&
                       (consumerReadU64(replyPayload + 12U) ==
                        IBCS_CONSUMER_INSTANCE) &&
                       (consumerReadU64(replyPayload + 20U) == step->run) &&
                       (consumerReadU64(replyPayload + 28U) == step->obsRun) &&
                       (consumerReadU64(replyPayload + 36U) == step->obsSeq) &&
                       (consumerReadU32(replyPayload + 44U) == 0U));
        if (replyOk == 0U)
        {
            fprintf(stderr, "[consumer_c] S03 reply mismatch seq=%llu\n",
                    (unsigned long long)step->seq);
            ok = 0U;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != NULL))
    {
        fprintf(stderr, "[consumer_c] S03 close failed status=%d\n",
                (int)closeStatus);
        ok = 0U;
    }
    return ok;
}

/*
 * Function Name:    consumerS04ExpectedOutput
 * Input:            step - scripted S04 step.
 * Output:           output - expected reply payload bytes;
 *                   outputLen - expected payload byte count.
 * Returns:          1U when output was recomputed by host indices; 0U
 *                   otherwise.
 * Description:      Independently recompute reverse or cyclic output for
 *                   valid steps without sharing card code.
 */
static uint32_t consumerS04ExpectedOutput(const IBCS_CONSUMER_S04_STEP_T *step,
                                          uint8_t *output, uint32_t *outputLen)
{
    *outputLen = 0U;
    if (step->inputLen == 0U)
    {
        return 0U;
    }
    if (step->mode == IBCS_CONSUMER_S04_MODE_REVERSE)
    {
        if (step->inputLen > 64U)
        {
            return 0U;
        }
        for (size_t i = 0U; i < step->inputLen; ++i)
        {
            output[i] = step->input[(step->inputLen - 1U) - i];
        }
        *outputLen = (uint32_t)step->inputLen;
        return 1U;
    }
    if ((step->rows == 0U) || (step->cols == 0U) || (step->elementBytes == 0U))
    {
        return 0U;
    }
    if ((step->rows > (0xFFFFFFFFFFFFFFFFULL / step->cols)) ||
        ((step->rows * step->cols) >
         (0xFFFFFFFFFFFFFFFFULL / step->elementBytes)))
    {
        return 0U;
    }
    const uint64_t target = (step->rows * step->cols) * step->elementBytes;
    if (target > 64U)
    {
        return 0U;
    }
    for (uint64_t j = 0U; j < target; ++j)
    {
        const size_t offset = (size_t)(j % (uint64_t)step->inputLen);
        output[j] = step->input[(step->inputLen - 1U) - offset];
    }
    *outputLen = (uint32_t)target;
    return 1U;
}

/*
 * Function Name:    consumerS04BuildFrame
 * Input:            step - scripted step; source - profile source;
 *                   frame/cap - request buffer; frameLen - total length.
 * Output:           frame - encoded request bytes including malformed
 *                   variants; frameLen - actual bytes to submit.
 * Returns:          1U when the request frame was built; 0U otherwise.
 * Description:      Build S04 reverse, cyclic or malformed request frames.
 */
static uint32_t consumerS04BuildFrame(const IBCS_CONSUMER_S04_STEP_T *step,
                                      uint64_t source, uint8_t *frame,
                                      size_t cap, size_t *frameLen)
{
    uint8_t payload[64] = {0U};
    size_t payloadLen = 0U;
    if (step->mode == IBCS_CONSUMER_S04_MODE_CYCLIC)
    {
        payload[0] = 1U;
        consumerPutU32(payload + 4U, (uint32_t)step->rows);
        consumerPutU32(payload + 8U, (uint32_t)step->cols);
        consumerPutU32(payload + 12U, (uint32_t)step->elementBytes);
        if (step->inputLen > 0U)
        {
            memcpy(payload + 16U, step->input, step->inputLen);
        }
        payloadLen = 16U + step->inputLen;
    }
    else if (step->inputLen > 0U)
    {
        memcpy(payload, step->input, step->inputLen);
        payloadLen = step->inputLen;
    }
    *frameLen =
        consumerEncodeEvent(frame, cap, IBCS_CONSUMER_KIND_REQUEST, 0U,
                            step->op, IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN,
                            source, step->seq, payload, payloadLen);
    if (*frameLen == 0U)
    {
        return 0U;
    }
    if (step->malformed == IBCS_CONSUMER_S04_MALFORMED_SHORT)
    {
        *frameLen = (size_t)IBCS_CONSUMER_HEADER_BYTES - 1U;
    }
    else if (step->malformed == IBCS_CONSUMER_S04_MALFORMED_LENGTH)
    {
        consumerPutU32(frame + 42U, (uint32_t)(step->inputLen + 1U));
    }
    else if (step->malformed == IBCS_CONSUMER_S04_MALFORMED_OVERFLOW)
    {
        consumerPutU32(frame + 42U, 0xFFFFFFFFU);
    }
    else if (step->malformed == IBCS_CONSUMER_S04_MALFORMED_WRAP)
    {
        consumerPutU32(frame + 42U, 0xFFFFFFD6U);
    }
    return 1U;
}

/*
 * Function Name:    consumerS04ReplyCap
 * Input:            step - scripted S04 step.
 * Output:           none.
 * Returns:          Reply buffer capacity for this step.
 * Description:      Choose equal, one-short, extra or local-limit reply
 *                   capacity for one S04 submission.
 */
static uint32_t consumerS04ReplyCap(const IBCS_CONSUMER_S04_STEP_T *step)
{
    if (step->expect == IBCS_CONSUMER_S04_EXPECT_LIMIT)
    {
        return IBCS_CONSUMER_HEADER_BYTES + 4U;
    }
    if (step->expect == IBCS_CONSUMER_S04_EXPECT_TOO_SMALL)
    {
        return (uint32_t)(IBCS_CONSUMER_HEADER_BYTES +
                          (uint32_t)step->inputLen - 1U);
    }
    if (step->expect == IBCS_CONSUMER_S04_EXPECT_OK)
    {
        uint64_t size = 0U;
        if (step->mode == IBCS_CONSUMER_S04_MODE_CYCLIC)
        {
            size = (uint64_t)IBCS_CONSUMER_HEADER_BYTES +
                   ((step->rows * step->cols) * step->elementBytes);
        }
        else
        {
            size = (uint64_t)IBCS_CONSUMER_HEADER_BYTES + step->inputLen;
        }
        return (uint32_t)(size + step->replyExtra);
    }
    return IBCS_CONSUMER_HEADER_BYTES;
}

/*
 * Function Name:    consumerS04RejectedCheck
 * Input:            reply/len - raw reply bytes; step - scripted step;
 *                   source - profile source.
 * Output:           none.
 * Returns:          1U when the business or generic reject matched; 0U
 *                   otherwise.
 * Description:      Validate rejected and generic reject reply frames.
 */
static uint32_t consumerS04RejectedCheck(const uint8_t *reply, uint32_t len,
                                         const IBCS_CONSUMER_S04_STEP_T *step,
                                         uint64_t source)
{
    IBCS_CONSUMER_EVENT_T event;
    const uint8_t *payload = NULL;
    if (consumerDecodeEvent(reply, len, &event, &payload) == 0U)
    {
        return 0U;
    }
    (void)payload;
    if (step->expect == IBCS_CONSUMER_S04_EXPECT_GENERIC)
    {
        return (uint32_t)((event.kind == IBCS_CONSUMER_KIND_REPLY) &&
                          (event.status == IBCS_CONSUMER_S04_STATUS_GENERIC) &&
                          (event.op == 0U) && (event.seq == 0U) &&
                          (event.instance == IBCS_CONSUMER_INSTANCE) &&
                          (event.run == 0U) && (event.source == source) &&
                          (len == IBCS_CONSUMER_HEADER_BYTES));
    }
    return (uint32_t)((event.kind == IBCS_CONSUMER_KIND_REPLY) &&
                      (event.status == IBCS_CONSUMER_S04_STATUS_REJECTED) &&
                      (event.op == step->op) &&
                      (event.instance == IBCS_CONSUMER_INSTANCE) &&
                      (event.run == IBCS_CONSUMER_RUN) &&
                      (event.source == source) && (event.seq == step->seq) &&
                      (len == IBCS_CONSUMER_HEADER_BYTES));
}

/*
 * Function Name:    consumerRunS04
 * Input:            jobEndpoint - card JOB endpoint; source - profile source;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          1U when all twenty scripted steps verified; 0U
 *                   otherwise.
 * Description:      Drive S04 as RPC client: reverse, cyclic, malformed,
 *                   capacity, local M+1 limit and rejection steps, then
 *                   close the channel.
 */
static uint32_t consumerRunS04(const char *jobEndpoint, uint64_t source,
                               IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *channel = NULL;
    uint32_t ok = 1U;
    IBCS_STATUS_E status =
        consumerOpen(ops, &channel, IBCS_RPC_CLIENT, jobEndpoint);
    if ((status != IBCS_OK) || (channel == NULL))
    {
        fprintf(stderr, "[consumer_c] S04 open failed status=%d\n",
                (int)status);
        return 0U;
    }
    const size_t stepCount =
        sizeof(IBCS_CONSUMER_S04_STEPS) / sizeof(IBCS_CONSUMER_S04_STEPS[0]);
    for (size_t index = 0U; (ok != 0U) && (index < stepCount); ++index)
    {
        const IBCS_CONSUMER_S04_STEP_T *step = &IBCS_CONSUMER_S04_STEPS[index];
        uint8_t reply[IBCS_CONSUMER_S04_REPLY_CAP];
        memset(reply, IBCS_CONSUMER_S04_SENTINEL, sizeof(reply));
        const uint32_t replyCap = consumerS04ReplyCap(step);
        uint32_t replyLen = 0U;
        if (step->mode == IBCS_CONSUMER_S04_MODE_LOCAL_LIMIT)
        {
            const size_t frameLen = (size_t)IBCS_MAX_MESSAGE_BYTES + 1U;
            uint8_t *frame = (uint8_t *)malloc(frameLen);
            if (frame == NULL)
            {
                ok = 0U;
                break;
            }
            memset(frame, IBCS_CONSUMER_S04_FILL, frameLen);
            consumerWriteHeader(
                frame, IBCS_CONSUMER_KIND_REQUEST, 0U, step->op,
                IBCS_CONSUMER_INSTANCE, IBCS_CONSUMER_RUN, source, step->seq,
                (uint32_t)(frameLen - (size_t)IBCS_CONSUMER_HEADER_BYTES));
            status =
                consumerCall(ops, channel, frame, frameLen, reply, replyCap,
                             &replyLen, IBCS_CONSUMER_IO_TIMEOUT_MS);
            free(frame);
            uint32_t intact =
                (uint32_t)((status == IBCS_LIMIT) && (replyLen == 0U));
            for (uint32_t i = 0U; (intact != 0U) && (i < replyCap); ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    intact = 0U;
                }
            }
            if (intact == 0U)
            {
                fprintf(stderr, "[consumer_c] S04 local limit mismatch\n");
                ok = 0U;
            }
            continue;
        }
        uint8_t frame[IBCS_CONSUMER_S04_FRAME_CAP] = {0U};
        size_t frameLen = 0U;
        if (consumerS04BuildFrame(step, source, frame, sizeof(frame),
                                  &frameLen) == 0U)
        {
            ok = 0U;
            break;
        }
        status = consumerCall(ops, channel, frame, frameLen, reply, replyCap,
                              &replyLen, IBCS_CONSUMER_IO_TIMEOUT_MS);
        if (step->expect == IBCS_CONSUMER_S04_EXPECT_TOO_SMALL)
        {
            const uint32_t needed =
                (uint32_t)(IBCS_CONSUMER_HEADER_BYTES + step->inputLen);
            uint32_t intact =
                (uint32_t)((status == IBCS_TOO_SMALL) && (replyLen == needed));
            for (uint32_t i = 0U; (intact != 0U) && (i < replyCap); ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    intact = 0U;
                }
            }
            if (intact == 0U)
            {
                fprintf(stderr, "[consumer_c] S04 reply too small mismatch\n");
                ok = 0U;
            }
            continue;
        }
        if (status != IBCS_OK)
        {
            fprintf(stderr, "[consumer_c] S04 call failed seq=%llu status=%d\n",
                    (unsigned long long)step->seq, (int)status);
            ok = 0U;
            break;
        }
        if (step->expect == IBCS_CONSUMER_S04_EXPECT_OK)
        {
            uint8_t expected[64] = {0U};
            uint32_t expectedLen = 0U;
            if (consumerS04ExpectedOutput(step, expected, &expectedLen) == 0U)
            {
                ok = 0U;
                break;
            }
            IBCS_CONSUMER_EVENT_T event;
            const uint8_t *payload = NULL;
            const size_t expectLen =
                (size_t)IBCS_CONSUMER_HEADER_BYTES + (size_t)expectedLen;
            uint32_t stepOk = 0U;
            if ((replyLen == expectLen) &&
                (consumerDecodeEvent(reply, replyLen, &event, &payload) != 0U))
            {
                stepOk =
                    (uint32_t)((event.kind == IBCS_CONSUMER_KIND_REPLY) &&
                               (event.status == IBCS_CONSUMER_S04_STATUS_OK) &&
                               (event.op == step->op) &&
                               (event.instance == IBCS_CONSUMER_INSTANCE) &&
                               (event.run == IBCS_CONSUMER_RUN) &&
                               (event.source == source) &&
                               (event.seq == step->seq) &&
                               (memcmp(payload, expected, expectedLen) == 0));
            }
            for (uint32_t i = replyLen; (stepOk != 0U) && (i < sizeof(reply));
                 ++i)
            {
                if (reply[i] != IBCS_CONSUMER_S04_SENTINEL)
                {
                    stepOk = 0U;
                }
            }
            if ((stepOk != 0U) && (step->seq == 1U))
            {
                stepOk =
                    (uint32_t)((expectedLen == 4U) && (payload[0] == 0x42U) &&
                               (payload[1] == 0xFFU) && (payload[2] == 0x00U) &&
                               (payload[3] == 0x41U));
            }
            if (stepOk == 0U)
            {
                fprintf(stderr, "[consumer_c] S04 reply mismatch seq=%llu\n",
                        (unsigned long long)step->seq);
                ok = 0U;
            }
        }
        else if (consumerS04RejectedCheck(reply, replyLen, step, source) == 0U)
        {
            fprintf(stderr, "[consumer_c] S04 reject mismatch seq=%llu\n",
                    (unsigned long long)step->seq);
            ok = 0U;
        }
    }
    const IBCS_STATUS_E closeStatus = consumerClose(ops, &channel);
    if ((closeStatus != IBCS_OK) || (channel != NULL))
    {
        fprintf(stderr, "[consumer_c] S04 close failed status=%d\n",
                (int)closeStatus);
        ok = 0U;
    }
    return ok;
}

/*
 * Function Name:    consumerRunLocalSend
 * Input:            pairEndpoint - shared loopback endpoint;
 *                   ops - call counters.
 * Output:           stderr diagnostic text on failure.
 * Returns:          1U when local paired stream send verified bytes; 0U
 *                   otherwise.
 * Description:      Open STREAM_TX (bind server side) and STREAM_RX
 *                   (connect) locally, send four bytes on STREAM_TX and
 *                   verify the received payload, then close both.
 */
static uint32_t consumerRunLocalSend(const char *pairEndpoint,
                                     IBCS_CONSUMER_OPS_T *ops)
{
    IBCS_CHANNEL_T *txChannel = NULL;
    IBCS_CHANNEL_T *rxChannel = NULL;
    uint32_t ok = 1U;
    IBCS_STATUS_E status =
        consumerOpen(ops, &txChannel, IBCS_STREAM_TX, pairEndpoint);
    if ((status != IBCS_OK) || (txChannel == NULL))
    {
        fprintf(stderr, "[consumer_c] local open TX failed status=%d\n",
                (int)status);
        return 0U;
    }
    status = consumerOpen(ops, &rxChannel, IBCS_STREAM_RX, pairEndpoint);
    if ((status != IBCS_OK) || (rxChannel == NULL))
    {
        fprintf(stderr, "[consumer_c] local open RX failed status=%d\n",
                (int)status);
        ok = 0U;
    }
    const uint8_t payload[4] = {0x41U, 0x00U, 0xFFU, 0x42U};
    if (ok != 0U)
    {
        status = consumerSend(ops, txChannel, payload, sizeof(payload),
                              IBCS_CONSUMER_CTRL_TIMEOUT_MS);
        if (status != IBCS_OK)
        {
            fprintf(stderr, "[consumer_c] local send failed status=%d\n",
                    (int)status);
            ok = 0U;
        }
    }
    if (ok != 0U)
    {
        uint8_t received[16] = {0U};
        uint32_t receivedLen = 0U;
        status =
            consumerRecv(ops, rxChannel, received, (uint32_t)sizeof(received),
                         &receivedLen, IBCS_CONSUMER_CTRL_TIMEOUT_MS);
        if ((status != IBCS_OK) || (receivedLen != sizeof(payload)) ||
            (memcmp(received, payload, sizeof(payload)) != 0))
        {
            fprintf(stderr, "[consumer_c] local recv mismatch status=%d\n",
                    (int)status);
            ok = 0U;
        }
    }
    if (rxChannel != NULL)
    {
        const IBCS_STATUS_E closeStatus = consumerClose(ops, &rxChannel);
        if ((closeStatus != IBCS_OK) || (rxChannel != NULL))
        {
            ok = 0U;
        }
    }
    const IBCS_STATUS_E closeTx = consumerClose(ops, &txChannel);
    if ((closeTx != IBCS_OK) || (txChannel != NULL))
    {
        ok = 0U;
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
static void consumerPrintConfig(const char *caseName)
{
    fprintf(stdout,
            "CONSUMER_CONFIG lang=c11 case=%s max_bytes=%llu sndhwm=%llu "
            "rcvhwm=%llu timeout_ms=%llu prefer_latest=%llu\n",
            caseName, (unsigned long long)IBCS_MAX_MESSAGE_BYTES,
            (unsigned long long)IBCS_SNDHWM, (unsigned long long)IBCS_RCVHWM,
            (unsigned long long)IBCS_DEFAULT_TIMEOUT_MS,
            (unsigned long long)IBCS_RESULT_PREFER_LATEST);
}

/*
 * Function Name:    consumerPrintOps
 * Input:            caseName - scenario case label;
 *                   ops - accumulated API call counters.
 * Output:           stdout operations report line.
 * Returns:          none.
 * Description:      Report actual public API call counts per legal role.
 */
static void consumerPrintOps(const char *caseName,
                             const IBCS_CONSUMER_OPS_T *ops)
{
    fprintf(stdout,
            "CONSUMER_OPS lang=c11 case=%s open=%u call=%u recv=%u close=%u "
            "send=%u\n",
            caseName, (unsigned int)ops->opens, (unsigned int)ops->calls,
            (unsigned int)ops->recvs, (unsigned int)ops->closes,
            (unsigned int)ops->sends);
}

/*
 * Function Name:    consumerRunScenarioMode
 * Input:            argc - argument count; argv - argument vector.
 * Output:           stdout reports and stderr diagnostics.
 * Returns:          0 on verified success; nonzero on failure or usage.
 * Description:      Validate CASE CTRL JOB RESULT PROFILE, read PROFILE
 *                   source and run one scenario or local paired send.
 */
static int consumerRunScenarioMode(int argc, char **argv)
{
    if (argc != 6)
    {
        fprintf(stderr,
                "usage: ibcs_consumer_c CASE CTRL JOB RESULT PROFILE\n");
        return 2;
    }
    const char *caseName = argv[1];
    const char *ctrlEndpoint = argv[2];
    const char *jobEndpoint = argv[3];
    const char *resultEndpoint = argv[4];
    const char *profilePath = argv[5];
    const uint32_t knownCase = (uint32_t)((strcmp(caseName, "S01") == 0) ||
                                          (strcmp(caseName, "S02") == 0) ||
                                          (strcmp(caseName, "S03") == 0) ||
                                          (strcmp(caseName, "S04") == 0) ||
                                          (strcmp(caseName, "local") == 0));
    if ((knownCase == 0U) || (ctrlEndpoint[0] == '\0') ||
        (jobEndpoint[0] == '\0') || (resultEndpoint[0] == '\0') ||
        (profilePath[0] == '\0') || (strcmp(ctrlEndpoint, jobEndpoint) == 0) ||
        (strcmp(jobEndpoint, resultEndpoint) == 0) ||
        (strcmp(ctrlEndpoint, resultEndpoint) == 0))
    {
        fprintf(stderr, "[consumer_c] invalid scenario arguments\n");
        return 2;
    }
    uint64_t source = 0U;
    if (consumerReadSource(profilePath, &source) == 0U)
    {
        fprintf(stderr, "[consumer_c] cannot read PROFILE source\n");
        return 1;
    }
    IBCS_CONSUMER_OPS_T ops;
    memset(&ops, 0, sizeof(ops));
    consumerPrintConfig(caseName);
    uint32_t ok = 0U;
    if (strcmp(caseName, "S01") == 0)
    {
        ok = consumerRunS01(jobEndpoint, source, &ops);
    }
    else if (strcmp(caseName, "S02") == 0)
    {
        ok = consumerRunS02(ctrlEndpoint, resultEndpoint, source, &ops);
    }
    else if (strcmp(caseName, "S03") == 0)
    {
        ok = consumerRunS03(jobEndpoint, profilePath, source, &ops);
    }
    else if (strcmp(caseName, "S04") == 0)
    {
        ok = consumerRunS04(jobEndpoint, source, &ops);
    }
    else
    {
        ok = consumerRunLocalSend(ctrlEndpoint, &ops);
    }
    consumerPrintOps(caseName, &ops);
    if (strcmp(caseName, "local") == 0)
    {
        fprintf(stdout, "CONSUMER_LOCAL lang=c11 status=%s bytes=4\n",
                (ok != 0U) ? "OK" : "FAIL");
    }
    else
    {
        fprintf(stdout, "CONSUMER_PATH lang=c11 path=%s status=%s\n", caseName,
                (ok != 0U) ? "OK" : "FAIL");
    }
    return (ok != 0U) ? 0 : 1;
}

/*
 * An empty request asks for the byte supplied by the registering owner.
 * Validate the installed capacity macro before touching borrowed storage.
 */
static IBCS_STATUS_E consumerWriteByte(const IBCS_INPUT_T *request,
                                       IBCS_OUTPUT_T *reply, void *userData)
{
    if ((NULL == request) || (NULL == reply) || (NULL == userData) ||
        (0U != request->len) || (NULL == reply->data) ||
        (IBCS_MAX_MESSAGE_BYTES != reply->capacity) || (0U != reply->len))
    {
        return IBCS_INVALID;
    }
    (void)memcpy(reply->data, userData, sizeof(uint8_t));
    reply->len = sizeof(uint8_t);
    return IBCS_OK;
}

/*
 * Run both endpoints on the calling thread. A synchronous server startup
 * would block the client here and trip the external process timeout.
 */
static int32_t consumerCheckCallback(const char *endpoint)
{
    IBCS_CHANNEL_T *server = NULL;
    IBCS_CHANNEL_T *client = NULL;
    IBCS_CONFIG_T config = {IBCS_RPC_SERVER, endpoint,
                            IBCS_QUEUE_POLICY_DEFAULT, 0U};

    /* Keep this registration context alive through server shutdown. */
    uint8_t expected = 0xA5U;
    uint8_t received = 0U;
    const IBCS_INPUT_T request = {NULL, 0U};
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
        (IBCS_OK != serverStatus) || (NULL != client) || (NULL != server) ||
        (sizeof(received) != reply.len) || (expected != received))
    {
        return 12;
    }
    return 0;
}

/*
 * Function Name:    main
 * Input:            argc - argument count; argv - argument vector.
 * Output:           report lines or diagnostic text.
 * Returns:          0 on success; a distinct nonzero code on the first
 *                   failed check.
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
    IBCS_CHANNEL_T *channel = NULL;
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
    const IBCS_CONFIG_T invalidOptions = {
        (IBCS_ROLE_E)0, IBCS_CONSUMER_ENDPOINT, IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = openFn(&channel, &invalidOptions);
    if ((IBCS_INVALID != status) || (NULL != channel))
    {
        return 3;
    }

    /* C callers can pass values outside the C++ enum value range. */
    const IBCS_CONFIG_T badRole = {(IBCS_ROLE_E)UINT32_MAX,
                                   IBCS_CONSUMER_ENDPOINT,
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_CONFIG_T badPolicy = {IBCS_STREAM_RX, IBCS_CONSUMER_ENDPOINT,
                                     (IBCS_QUEUE_POLICY_E)2U, 1U};
    if ((IBCS_INVALID != openFn(&channel, &badRole)) || (NULL != channel))
    {
        return 10;
    }
    if ((IBCS_INVALID != openFn(&channel, &badPolicy)) || (NULL != channel))
    {
        return 11;
    }

    /* A connect role opens without a peer and rejects send and recv. */
    const IBCS_CONFIG_T clientOptions = {
        IBCS_RPC_CLIENT, IBCS_CONSUMER_ENDPOINT, IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = openFn(&channel, &clientOptions);
    if ((IBCS_OK != status) || (NULL == channel))
    {
        return 4;
    }
    const IBCS_INPUT_T requestView = {NULL, 0U};
    IBCS_OUTPUT_T replyView = {NULL, 0U, IBCS_CONSUMER_PRESET_LEN};
    status = callFn(channel, &requestView, &replyView, 0U);
    if ((IBCS_TIMEOUT != status) || (0U != replyView.len))
    {
        return 5;
    }
    const IBCS_INPUT_T inputView = {NULL, 0U};
    status = sendFn(channel, &inputView, 0U);
    if (IBCS_STATE != status)
    {
        return 6;
    }
    IBCS_OUTPUT_T outputView = {NULL, 0U, IBCS_CONSUMER_PRESET_LEN};
    status = recvFn(channel, &outputView, 0U);
    if ((IBCS_STATE != status) || (0U != outputView.len))
    {
        return 7;
    }

    /* Neither callback entry may turn a client into a server. */
    const IBCS_STATUS_E setStatus = setFn(channel, &consumerWriteByte, NULL);
    const IBCS_STATUS_E startStatus = startFn(channel);
    status = closeFn(&channel);
    if ((IBCS_STATE != setStatus) || (IBCS_STATE != startStatus))
    {
        return 13;
    }
    if ((IBCS_OK != status) || (NULL != channel))
    {
        return 8;
    }
    status = closeFn(NULL);
    if (IBCS_INVALID != status)
    {
        return 9;
    }
    return 0;
}
