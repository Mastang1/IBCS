/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream_tx.c
 * Author:      IBCS Team
 * Description: Submit three observations to a Stream channel.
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
/* Number of observations sent by this finite example. */
#define IBCS_DEMO_COUNT (3U)

/*
 * Function Name:    main
 * Input:            Optional TCP endpoint as the only argument.
 * Output:           One result line on success.
 * Returns:          Zero on success, 1..8 for IBCS failures, 9..12 locally.
 * Description:      Submit three observations to a Stream channel.
 */
int main(int argc, char *argv[])
{
    if (argc > 2)
    {
        return 10;
    }

    /* Zero initialization selects the default queue and no worker. */
    IBCS_CONFIG_T config = {0};
    config.role = IBCS_STREAM_TX;
    config.endpoint = (2 == argc) ? argv[1] : "tcp://127.0.0.1:5502";
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = ibcsOpen(&channel, &config);
    if (IBCS_OK != status)
    {
        return -status;
    }

    /* Separate frames have distinct sequence bytes and an embedded zero. */
    for (uint8_t i = 0U; i < IBCS_DEMO_COUNT; ++i)
    {
        const uint8_t bytes[] = {i, 0x00U, 0xA5U};
        const IBCS_INPUT_T message = {bytes, sizeof(bytes)};
        status = ibcsSend(channel, &message, IBCS_DEMO_WAIT_MS);
        if (IBCS_OK != status)
        {
            break;
        }
    }
    /* Local acceptance does not acknowledge delivery. Check RX as well. */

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
    const char result[] = "stream_tx: 3 frames submitted\n";
    const ssize_t count = write(STDOUT_FILENO, result, sizeof(result) - 1U);
    return ((ssize_t)(sizeof(result) - 1U) == count) ? 0 : 11;
}
