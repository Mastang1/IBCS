/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc_client.c
 * Author:      IBCS Team
 * Description: Check one binary request and its echo.
 * History:     2026-12-24  T302  initial standalone C11 example.
 **********************************************************************/
#include <stdint.h>
#include <unistd.h>

#include "ibcs.h"

/* Maximum wait per operation in milliseconds, including peer startup. */
#define IBCS_DEMO_WAIT_MS (5000U)

/*
 * Function Name:    main
 * Input:            Optional TCP endpoint as the only argument.
 * Output:           One result line on success.
 * Returns:          Zero on success, 1..8 for IBCS failures, 9..11 locally.
 * Description:      Check one binary request and its echo.
 */
int main(int argc, char *argv[])
{
    if (argc > 2)
    {
        return 10;
    }

    /* Zero initialization selects the default queue and no worker. */
    IBCS_CONFIG_T config = {0};
    config.role = IBCS_RPC_CLIENT;
    config.endpoint = (2 == argc) ? argv[1] : "tcp://127.0.0.1:5501";
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = ibcsOpen(&channel, &config);
    if (IBCS_OK != status)
    {
        return -status;
    }

    /* A zero byte inside the payload is data, not a string terminator. */
    const uint8_t bytes[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_INPUT_T request = {bytes, sizeof(bytes)};
    uint8_t buffer[sizeof(bytes)] = {0U};
    IBCS_OUTPUT_T reply = {buffer, sizeof(buffer), 0U};

    /* The call shares one deadline. Never replay an uncertain command. */
    status = ibcsCall(channel, &request, &reply, IBCS_DEMO_WAIT_MS);
    uint32_t matched = 0U;
    if ((IBCS_OK == status) && (request.len == reply.len))
    {
        matched = 1U;
        for (uint32_t i = 0U; i < reply.len; ++i)
        {
            if (bytes[i] != buffer[i])
            {
                matched = 0U;
                break;
            }
        }
    }

    /* Release every successfully opened handle, even after a timeout. */
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    if (IBCS_OK != status)
    {
        return -status;
    }
    if (IBCS_OK != closeStatus)
    {
        return -closeStatus;
    }
    if (0U == matched)
    {
        return 9;
    }

    /* Report only what this endpoint has actually verified. */
    const char result[] = "rpc_client: echo verified (41 00 FF 42)\n";
    const ssize_t count = write(STDOUT_FILENO, result, sizeof(result) - 1U);
    return ((ssize_t)(sizeof(result) - 1U) == count) ? 0 : 11;
}
