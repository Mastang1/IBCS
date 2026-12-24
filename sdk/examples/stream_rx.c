/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream_rx.c
 * Author:      IBCS Team
 * Description: Verify three observations in sequence.
 * History:     2026-12-24  T302  initial standalone C11 example.
 **********************************************************************/
#include <stdint.h>
#include <unistd.h>

#include "ibcs.h"

/* Maximum wait per operation in milliseconds, including peer startup. */
#define IBCS_DEMO_WAIT_MS (5000U)
/* Number of observations sent by this finite example. */
#define IBCS_DEMO_COUNT (3U)

/*
 * Function Name:    main
 * Input:            Optional TCP endpoint as the only argument.
 * Output:           One result line on success.
 * Returns:          Zero on success, 1..8 for IBCS failures, 9..11 locally.
 * Description:      Verify three observations in sequence.
 */
int main(int argc, char *argv[])
{
    if (argc > 2)
    {
        return 10;
    }

    /* Zero initialization selects the default queue and no worker. */
    IBCS_CONFIG_T config = {0};
    config.role = IBCS_STREAM_RX;
    config.endpoint = (2 == argc) ? argv[1] : "tcp://127.0.0.1:5502";
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = ibcsOpen(&channel, &config);
    if (IBCS_OK != status)
    {
        return -status;
    }

    /* Reuse the output descriptor. The library keeps capacity unchanged. */
    uint8_t bytes[3] = {0U};
    IBCS_OUTPUT_T message = {bytes, sizeof(bytes), 0U};
    uint32_t matched = 1U;
    for (uint8_t i = 0U; i < IBCS_DEMO_COUNT; ++i)
    {
        status = ibcsRecv(channel, &message, IBCS_DEMO_WAIT_MS);
        if (IBCS_OK != status)
        {
            break;
        }

        /* Check the actual length before interpreting any payload byte. */
        if ((sizeof(bytes) != message.len) || (i != bytes[0]) ||
            (0x00U != bytes[1]) || (0xA5U != bytes[2]))
        {
            matched = 0U;
            break;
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
    const char result[] = "stream_rx: 3 frames verified (0, 1, 2)\n";
    const ssize_t count = write(STDOUT_FILENO, result, sizeof(result) - 1U);
    return ((ssize_t)(sizeof(result) - 1U) == count) ? 0 : 11;
}
