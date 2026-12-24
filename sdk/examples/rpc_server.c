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
 *              2026-12-24  T401  callback and bounded completion wait.
 **********************************************************************/
#include <poll.h>
#include <stdint.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "ibcs.h"

/* Only the demo waits for a single request. The library serves a loop. */
#define IBCS_DEMO_WAIT_MS (5000U)

/* Give the short-lived producer time to flush its asynchronous I/O. */
#define IBCS_DEMO_DRAIN_MS (200U)

/*
 * Function Name:    demoEchoRequest
 * Input:            request - borrowed bytes, userData - notification fd.
 * Output:           reply - bytes and actual length for automatic send.
 * Returns:          OK to submit a reply, otherwise stop this server.
 * Description:      Copy only the payload. Neither view outlives this call.
 */
static IBCS_STATUS_E demoEchoRequest(const IBCS_INPUT_T *request,
                                     IBCS_OUTPUT_T *reply, void *userData)
{
    const int32_t *ready = userData;
    if ((NULL == request) || (NULL == reply) || (NULL == ready))
    {
        return IBCS_INVALID;
    }
    if (request->len > reply->capacity)
    {
        return IBCS_LIMIT;
    }
    if (0U != request->len)
    {
        if ((NULL == request->data) || (NULL == reply->data))
        {
            return IBCS_INVALID;
        }
        (void)memcpy(reply->data, request->data, request->len);
    }
    reply->len = request->len;

    /* This signal means prepared. The worker sends only after return. */
    return (0 == eventfd_write(*ready, 1U)) ? IBCS_OK : IBCS_IO;
}

/*
 * Function Name:    main
 * Input:            Optional TCP endpoint as the only argument.
 * Output:           One result line on success.
 * Returns:          Zero on success, 1..8 for IBCS failures, 10..12 locally.
 * Description:      Start a server and wait for a binary echo or timeout.
 */
int main(int argc, char *argv[])
{
    if (argc > 2)
    {
        return 10;
    }

    /* The owner keeps this descriptor valid until the worker has joined. */
    int32_t ready = eventfd(0U, EFD_NONBLOCK);
    if (0 > ready)
    {
        return 12;
    }

    IBCS_CONFIG_T config = {0};
    config.role = IBCS_RPC_SERVER;
    config.endpoint = (2 == argc) ? argv[1] : "tcp://127.0.0.1:5501";
    IBCS_CHANNEL_T *channel = NULL;
    IBCS_STATUS_E status = ibcsOpen(&channel, &config);
    if (IBCS_OK == status)
    {
        status = ibcsSetRequestHandler(channel, &demoEchoRequest, &ready);
    }
    if (IBCS_OK == status)
    {
        status = ibcsStartServer(channel);
    }

    /* A real service can continue other work until shutdown is requested. */
    int32_t waitStatus = 0;
    if (IBCS_OK == status)
    {
        struct pollfd signalFd = {ready, POLLIN, 0};
        const int32_t count = poll(&signalFd, 1U, IBCS_DEMO_WAIT_MS);
        if (0 == count)
        {
            status = IBCS_TIMEOUT;
        }
        else if ((1 != count) || (POLLIN != signalFd.revents))
        {
            waitStatus = 12;
        }
        else
        {
            /* Best effort only. The client must verify actual delivery. */
            if (0 != poll(NULL, 0U, IBCS_DEMO_DRAIN_MS))
            {
                waitStatus = 12;
            }
        }
    }

    /* Close waits for any in-flight callback and reply. Check its status
     * first, since an early worker failure can also leave the wait idle. */
    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    const int32_t fdStatus = close(ready);
    if (IBCS_OK != closeStatus)
    {
        return -closeStatus;
    }
    if (IBCS_OK != status)
    {
        return -status;
    }
    if ((0 != waitStatus) || (0 != fdStatus))
    {
        return 12;
    }

    /* Report only what this endpoint has actually verified. */
    const char result[] = "rpc_server: echo submitted\n";
    const ssize_t count = write(STDOUT_FILENO, result, sizeof(result) - 1U);
    return ((ssize_t)(sizeof(result) - 1U) == count) ? 0 : 11;
}
