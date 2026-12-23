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
 **********************************************************************/
/*
 * Consumes only the installed public header and shared library through
 * IBCS::ibcs. Binds the five public functions to exact typed function
 * pointers, compares role and status values item by item, and checks
 * deterministic entry-level status results through the bound pointers.
 */
#include <cstdint>
#include <type_traits>

#include "ibcs.h"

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

/* Exact 03 section 1 function signatures checked in C++17. */
static_assert(
    std::is_same<decltype(&ibcsOpenChannel), IBCS_CONSUMER_OPEN_FN_T>::value,
    "ibcsOpenChannel signature mismatch");
static_assert(
    std::is_same<decltype(&ibcsCloseChannel), IBCS_CONSUMER_CLOSE_FN_T>::value,
    "ibcsCloseChannel signature mismatch");
static_assert(
    std::is_same<decltype(&ibcsCallChannel), IBCS_CONSUMER_CALL_FN_T>::value,
    "ibcsCallChannel signature mismatch");
static_assert(
    std::is_same<decltype(&ibcsSendMessage), IBCS_CONSUMER_SEND_FN_T>::value,
    "ibcsSendMessage signature mismatch");
static_assert(
    std::is_same<decltype(&ibcsRecvMessage), IBCS_CONSUMER_RECV_FN_T>::value,
    "ibcsRecvMessage signature mismatch");

/* Role and status values from interface design section 1. */
static_assert(IBCS_RPC_CLIENT == 1, "IBCS_RPC_CLIENT value");
static_assert(IBCS_RPC_SERVER == 2, "IBCS_RPC_SERVER value");
static_assert(IBCS_STREAM_TX == 3, "IBCS_STREAM_TX value");
static_assert(IBCS_STREAM_RX == 4, "IBCS_STREAM_RX value");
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
}  // namespace

/*
 * Function Name:    main
 * Input:            none.
 * Output:           none.
 * Returns:          0 on success; a distinct nonzero code on the first
 *                   failed check.
 * Description:      Binds the five public functions and checks roles,
 *                   statuses and deterministic call results.
 */
int main()
{
    IBCS_CONSUMER_OPEN_FN_T const openFn = &ibcsOpenChannel;
    IBCS_CONSUMER_CLOSE_FN_T const closeFn = &ibcsCloseChannel;
    IBCS_CONSUMER_CALL_FN_T const callFn = &ibcsCallChannel;
    IBCS_CONSUMER_SEND_FN_T const sendFn = &ibcsSendMessage;
    IBCS_CONSUMER_RECV_FN_T const recvFn = &ibcsRecvMessage;
    IBCS_CHANNEL_T *channel = nullptr;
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
    status =
        openFn(&channel, static_cast<IBCS_ROLE_E>(0), IBCS_CONSUMER_ENDPOINT);
    if ((IBCS_INVALID != status) || (nullptr != channel))
    {
        return 3;
    }

    /* A connect role opens without a peer and rejects send and recv. */
    status = openFn(&channel, IBCS_RPC_CLIENT, IBCS_CONSUMER_ENDPOINT);
    if ((IBCS_OK != status) || (nullptr == channel))
    {
        return 4;
    }
    status = callFn(channel, nullptr, 0U, nullptr, 0U, &replyLength, 0U);
    if ((IBCS_TIMEOUT != status) || (0U != replyLength))
    {
        return 5;
    }
    status = sendFn(channel, nullptr, 0U, 0U);
    if (IBCS_STATE != status)
    {
        return 6;
    }
    actualLength = IBCS_CONSUMER_PRESET_LEN;
    status = recvFn(channel, nullptr, 0U, &actualLength, 0U);
    if ((IBCS_STATE != status) || (0U != actualLength))
    {
        return 7;
    }
    status = closeFn(&channel);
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
