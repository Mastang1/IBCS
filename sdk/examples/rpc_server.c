/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc_server.c
 * Author:      IBCS Team
 * Description: Echo one complete binary request.
 * History:     2026-12-24  T302  initial standalone C11 example.
 **********************************************************************/
#include <poll.h>
#include <stdint.h>
#include <unistd.h>

#include "ibcs.h"

/* Maximum wait per operation in milliseconds, including peer startup. */
#define IBCS_DEMO_WAIT_MS (5000U)
/* Only for these short-lived producers, not a delivery guarantee. */
#define IBCS_DEMO_DRAIN_MS (200)

/*
 * Function Name:    main
 * Input:            Optional TCP endpoint as the only argument.
 * Output:           One result line on success.
 * Returns:          Zero on success, 1..8 for IBCS failures, 9..12 locally.
 * Description:      Echo one complete binary request.
 */
int main(int argc, char *argv[])
{
    if (argc > 2)
    {
        return 10;
    }

    /* Zero initialization selects the default queue and no worker. */
    IBCS_CONFIG_T config = {0};
    config.role = IBCS_RPC_SERVER;
    config.endpoint = (2 == argc) ? argv[1] : "tcp://127.0.0.1:5501";
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = ibcsOpen(&channel, &config);
    if (IBCS_OK != status)
    {
        return -status;
    }

    /* Use the received length, never the capacity, for the reply. */
    uint8_t bytes[32] = {0U};
    IBCS_OUTPUT_T request = {bytes, sizeof(bytes), 0U};
    status = ibcsRecv(channel, &request, IBCS_DEMO_WAIT_MS);
    if (IBCS_OK == status)
    {
        const IBCS_INPUT_T reply = {bytes, request.len};
        status = ibcsSend(channel, &reply, IBCS_DEMO_WAIT_MS);
    }
    /* TOO_SMALL also consumes a request. Here we close without retry. */

    /*
     * A one-shot process can exit before the asynchronous I/O thread runs.
     * Allow a brief drain interval. Only the receiver can confirm delivery.
     */
    const int32_t drainStatus =
        (IBCS_OK == status) ? poll(NULL, 0U, IBCS_DEMO_DRAIN_MS) : 0;
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    if (IBCS_OK != status)
    {
        return -status;
    }
    if (IBCS_OK != closeStatus)
    {
        return -closeStatus;
    }

    if (0 != drainStatus)
    {
        return 12;
    }

    /* Report only what this endpoint has actually verified. */
    const char result[] = "rpc_server: echo submitted\n";
    const ssize_t count = write(STDOUT_FILENO, result, sizeof(result) - 1U);
    return ((ssize_t)(sizeof(result) - 1U) == count) ? 0 : 11;
}
