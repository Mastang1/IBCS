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
 **********************************************************************/
/*
 * Consumes only the installed public header and shared library through
 * IBCS::ibcs. Binds the five public functions to exact typed function
 * pointers, compares role and status values item by item, and checks
 * deterministic entry-level status results through the bound pointers.
 */
#include <stddef.h>
#include <stdint.h>

#include "ibcs.h"

/* Endpoint text used only for deterministic local status checks. */
#define IBCS_CONSUMER_ENDPOINT ("tcp://127.0.0.1:1")
/* Pre-set length value that error paths must clear to zero. */
#define IBCS_CONSUMER_PRESET_LEN (99U)

/* Exact function pointer types bound to the five public entries. */
typedef IBCS_STATUS_E (*IBCS_CONSUMER_OPEN_FN_T)(IBCS_CHANNEL_T **, IBCS_ROLE_E,
                                                 const char *);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_CLOSE_FN_T)(IBCS_CHANNEL_T **);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_CALL_FN_T)(IBCS_CHANNEL_T *, const void *,
                                                 uint32_t, void *, uint32_t,
                                                 uint32_t *, uint32_t);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_SEND_FN_T)(IBCS_CHANNEL_T *, const void *,
                                                 uint32_t, uint32_t);
typedef IBCS_STATUS_E (*IBCS_CONSUMER_RECV_FN_T)(IBCS_CHANNEL_T *, void *,
                                                 uint32_t, uint32_t *,
                                                 uint32_t);

/* Exact 03 section 1 function signatures checked in C11. */
_Static_assert(_Generic(&ibcsOpenChannel, IBCS_CONSUMER_OPEN_FN_T : 1,
                        default : 0) == 1,
               "ibcsOpenChannel signature mismatch");
_Static_assert(_Generic(&ibcsCloseChannel, IBCS_CONSUMER_CLOSE_FN_T : 1,
                        default : 0) == 1,
               "ibcsCloseChannel signature mismatch");
_Static_assert(_Generic(&ibcsCallChannel, IBCS_CONSUMER_CALL_FN_T : 1,
                        default : 0) == 1,
               "ibcsCallChannel signature mismatch");
_Static_assert(_Generic(&ibcsSendMessage, IBCS_CONSUMER_SEND_FN_T : 1,
                        default : 0) == 1,
               "ibcsSendMessage signature mismatch");
_Static_assert(_Generic(&ibcsRecvMessage, IBCS_CONSUMER_RECV_FN_T : 1,
                        default : 0) == 1,
               "ibcsRecvMessage signature mismatch");

/* Role and status values from interface design section 1. */
_Static_assert(IBCS_RPC_CLIENT == 1, "IBCS_RPC_CLIENT value");
_Static_assert(IBCS_RPC_SERVER == 2, "IBCS_RPC_SERVER value");
_Static_assert(IBCS_STREAM_TX == 3, "IBCS_STREAM_TX value");
_Static_assert(IBCS_STREAM_RX == 4, "IBCS_STREAM_RX value");
_Static_assert(IBCS_OK == 0, "IBCS_OK value");
_Static_assert(IBCS_INVALID == -1, "IBCS_INVALID value");
_Static_assert(IBCS_STATE == -2, "IBCS_STATE value");
_Static_assert(IBCS_TIMEOUT == -3, "IBCS_TIMEOUT value");
_Static_assert(IBCS_TOO_SMALL == -4, "IBCS_TOO_SMALL value");
_Static_assert(IBCS_LIMIT == -5, "IBCS_LIMIT value");
_Static_assert(IBCS_IO == -6, "IBCS_IO value");
_Static_assert(IBCS_PROTOCOL == -7, "IBCS_PROTOCOL value");
_Static_assert(IBCS_NOMEM == -8, "IBCS_NOMEM value");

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
 * Function Name:    main
 * Input:            none.
 * Output:           none.
 * Returns:          0 on success; a distinct nonzero code on the first
 *                   failed check.
 * Description:      Binds the five public functions and checks roles,
 *                   statuses and deterministic call results.
 */
int main(void)
{
    IBCS_CONSUMER_OPEN_FN_T const openFn = &ibcsOpenChannel;
    IBCS_CONSUMER_CLOSE_FN_T const closeFn = &ibcsCloseChannel;
    IBCS_CONSUMER_CALL_FN_T const callFn = &ibcsCallChannel;
    IBCS_CONSUMER_SEND_FN_T const sendFn = &ibcsSendMessage;
    IBCS_CONSUMER_RECV_FN_T const recvFn = &ibcsRecvMessage;
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = IBCS_IO;
    uint32_t replyLength = IBCS_CONSUMER_PRESET_LEN;
    uint32_t actualLength = IBCS_CONSUMER_PRESET_LEN;

    if (0U != consumerCheckRoles())
    {
        return 1;
    }
    if (0U != consumerCheckStatuses())
    {
        return 2;
    }

    /* Invalid role is rejected before any socket operation. */
    status = openFn(&channel, (IBCS_ROLE_E)0, IBCS_CONSUMER_ENDPOINT);
    if ((IBCS_INVALID != status) || (NULL != channel))
    {
        return 3;
    }

    /* A connect role opens without a peer and rejects send and recv. */
    status = openFn(&channel, IBCS_RPC_CLIENT, IBCS_CONSUMER_ENDPOINT);
    if ((IBCS_OK != status) || (NULL == channel))
    {
        return 4;
    }
    status = callFn(channel, NULL, 0U, NULL, 0U, &replyLength, 0U);
    if ((IBCS_TIMEOUT != status) || (0U != replyLength))
    {
        return 5;
    }
    status = sendFn(channel, NULL, 0U, 0U);
    if (IBCS_STATE != status)
    {
        return 6;
    }
    actualLength = IBCS_CONSUMER_PRESET_LEN;
    status = recvFn(channel, NULL, 0U, &actualLength, 0U);
    if ((IBCS_STATE != status) || (0U != actualLength))
    {
        return 7;
    }
    status = closeFn(&channel);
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
