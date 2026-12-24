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

/* Channel roles used by ibcsOpenChannel. */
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

/* Channel configuration supplied to ibcsOpenChannelWithConfig. */
typedef struct
{
    IBCS_QUEUE_POLICY_E queuePolicy; /* Default wait or drop-oldest policy. */
    uint32_t queueDepth;             /* Drop-oldest depth N, range 1..1024. */
} IBCS_CHANNEL_CONFIG_T;

/*
 * Function:  ibcsOpenChannel
 * Input:     role - channel role; endpoint - tcp://<IPv4>:<port>.
 * Output:    channelOut - receives the new channel handle.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Open one IBCS channel for the given role and endpoint.
 */
IBCS_STATUS_E ibcsOpenChannel(IBCS_CHANNEL_T **channelOut, IBCS_ROLE_E role,
                              const char *endpoint);

/*
 * Function:  ibcsOpenChannelWithConfig
 * Input:     role - channel role; endpoint - tcp://<IPv4>:<port>;
 *            config - optional channel configuration, NULL for default.
 * Output:    channelOut - receives the new channel handle.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Open one IBCS channel with an explicit stream queue policy.
 */
IBCS_STATUS_E ibcsOpenChannelWithConfig(IBCS_CHANNEL_T **channelOut,
                                        IBCS_ROLE_E role, const char *endpoint,
                                        const IBCS_CHANNEL_CONFIG_T *config);

/*
 * Function:  ibcsCloseChannel
 * Input:     channel - address of the channel pointer to close.
 * Output:    channel - set to NULL after the local handle is released.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Close one IBCS channel without waiting for the peer.
 */
IBCS_STATUS_E ibcsCloseChannel(IBCS_CHANNEL_T **channel);

/*
 * Function:  ibcsCallChannel
 * Input:     channel, request, requestLen, replyCap, timeoutMs.
 * Output:    reply, replyLen - complete reply bytes and actual length.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Perform one request/reply exchange within one budget.
 */
IBCS_STATUS_E ibcsCallChannel(IBCS_CHANNEL_T *channel, const void *request,
                              uint32_t requestLen, void *reply,
                              uint32_t replyCap, uint32_t *replyLen,
                              uint32_t timeoutMs);

/*
 * Function:  ibcsSendMessage
 * Input:     channel, data, len, timeoutMs.
 * Output:    none.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Send one single-frame message on a send-capable channel.
 */
IBCS_STATUS_E ibcsSendMessage(IBCS_CHANNEL_T *channel, const void *data,
                              uint32_t len, uint32_t timeoutMs);

/*
 * Function:  ibcsRecvMessage
 * Input:     channel, data, cap, timeoutMs.
 * Output:    data, actualLen - message bytes and consumed length.
 * Returns:   IBCS_STATUS_E status code.
 * Purpose:   Receive one single-frame message on a receive-capable channel.
 */
IBCS_STATUS_E ibcsRecvMessage(IBCS_CHANNEL_T *channel, void *data, uint32_t cap,
                              uint32_t *actualLen, uint32_t timeoutMs);

#ifdef __cplusplus
}
#endif
#endif
