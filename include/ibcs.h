/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ibcs.h
 * Author:      IBCS Team
 * Description: Public C ABI for IBCS cross-board communication.
 * History:     2026-12-23  T002  initial public interface.
 *              2026-12-23  V0.3  align names, types and style.
 *              2026-12-24  B07   add stream queue policy configuration.
 *              2026-12-24  B08   unify open and borrow data descriptors.
 **********************************************************************/
#ifndef IBCS_H
#define IBCS_H
#include <stddef.h>
#include <stdint.h>

#include "ibcs_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque channel handle owned by one application thread. */
typedef struct IBCS_CHANNEL_T IBCS_CHANNEL_T;

/* Channel roles used by ibcsOpen. */
typedef enum
{
    IBCS_RPC_CLIENT = 1,
    IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3,
    IBCS_STREAM_RX = 4
} IBCS_ROLE_E;

/* Status codes returned by all public IBCS functions. */
typedef enum
{
    IBCS_OK = 0,
    IBCS_INVALID = -1,
    IBCS_STATE = -2,
    IBCS_TIMEOUT = -3,
    IBCS_TOO_SMALL = -4,
    IBCS_LIMIT = -5,
    IBCS_IO = -6,
    IBCS_PROTOCOL = -7,
    IBCS_NOMEM = -8
} IBCS_STATUS_E;

/* Stream queue policies selected when opening a channel. */
typedef enum
{
    IBCS_QUEUE_POLICY_DEFAULT = 0,    /* Wait with timeout; no dropping. */
    IBCS_QUEUE_POLICY_DROP_OLDEST = 1 /* Fixed depth; drop oldest on full. */
} IBCS_QUEUE_POLICY_E;

/* Zero-initialize before assigning the required role and endpoint. */
typedef struct
{
    IBCS_ROLE_E role;                /* RPC client/server or Stream TX/RX. */
    const char *endpoint;            /* tcp://<IPv4>:<port>, copied on open. */
    IBCS_QUEUE_POLICY_E queuePolicy; /* Zero selects default behavior. */
    uint32_t queueDepth;             /* Only for Stream DROP_OLDEST: 1..1024. */
} IBCS_CONFIG_T;

/* Borrowed input, reusable after the operation returns. */
typedef struct
{
    const void *data; /* May be NULL only when len is zero. */
    uint32_t len;     /* Number of bytes to send. */
} IBCS_INPUT_T;

/* Caller-owned output. Only len changes in the descriptor. */
typedef struct
{
    void *data;        /* May be NULL only when capacity is zero. */
    uint32_t capacity; /* Available bytes, unchanged across calls. */
    uint32_t len;      /* Received, required on TOO_SMALL, else zero. */
} IBCS_OUTPUT_T;

/*
 * Function Name:    ibcsOpen
 * Input:            config - required role, endpoint and queue options.
 * Output:           channelOut - empty slot populated only on success.
 * Returns:          OK, INVALID, IO or NOMEM.
 * Description:      Copy the endpoint and open a single-owner channel.
 */
IBCS_STATUS_E ibcsOpen(IBCS_CHANNEL_T **channelOut,
                       const IBCS_CONFIG_T *config);

/*
 * Function Name:    ibcsClose
 * Input:            channel - address of the owner slot.
 * Output:           channel - cleared even on a cleanup error.
 * Returns:          OK for an empty slot, INVALID for NULL, IO on failure.
 * Description:      Release local resources without peer confirmation.
 */
IBCS_STATUS_E ibcsClose(IBCS_CHANNEL_T **channel);

/*
 * All descriptors are required, even for empty messages. Supply disjoint
 * input and output storage. Zero timeout means an immediate attempt.
 * On TOO_SMALL, the message was consumed, data is untouched and len is
 * the required size. Never retry a command just to retrieve its reply.
 */

/*
 * Function Name:    ibcsCall
 * Input:            channel - client; request - bytes; timeoutMs - budget.
 * Output:           reply - caller storage and received or required length.
 * Returns:          OK or a communication status. No automatic replay.
 * Description:      Share one deadline across request and response.
 */
IBCS_STATUS_E ibcsCall(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request,
                       IBCS_OUTPUT_T *reply, uint32_t timeoutMs);

/*
 * Function Name:    ibcsSend
 * Input:            channel - server or TX; message - bytes; timeoutMs.
 * Output:           None. The input is reusable upon return.
 * Returns:          OK indicates local acceptance, not delivery.
 * Description:      Send one reply or observation. DROP_OLDEST never waits.
 */
IBCS_STATUS_E ibcsSend(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message,
                       uint32_t timeoutMs);

/*
 * Function Name:    ibcsRecv
 * Input:            channel - server or RX; timeoutMs - wait budget.
 * Output:           message - caller storage and actual or required length.
 * Returns:          OK or TOO_SMALL consumes a frame. TIMEOUT consumes none.
 * Description:      Receive a request or observation. Reply to each request.
 */
IBCS_STATUS_E ibcsRecv(IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message,
                       uint32_t timeoutMs);

#ifdef __cplusplus
}
#endif
#endif
