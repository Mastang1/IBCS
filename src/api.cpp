/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        api.cpp
 * Author:      IBCS Team
 * Description: M1 C ABI boundary and argument validation.
 * History:     2026-12-23  T007  ABI guard for open and close entries.
 *              2026-12-23  T008  ABI guard for stream send and recv entries.
 *              2026-12-23  T009  ABI guard for the RPC call entry.
 *              2026-12-24  B07   ABI guard for the configured open entry.
 *              2026-12-24  B08   V2 configuration and data descriptors.
 **********************************************************************/
#include <exception>
#include <new>

#include "channel.hpp"
#include "deadline.hpp"
#include "ibcs.h"

/*
 * Function Name:    ibcsOpen
 * Input:            config - required role, endpoint and queue options.
 * Output:           channelOut - empty slot populated only on success.
 * Returns:          OK, INVALID, IO or NOMEM.
 * Description:      Copy the endpoint and open a single-owner channel.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsOpen(
    IBCS_CHANNEL_T **channelOut, const IBCS_CONFIG_T *config)
{
    try
    {
        if ((nullptr == channelOut) || (nullptr == config))
        {
            return IBCS_INVALID;
        }
        if (nullptr != *channelOut)
        {
            return IBCS_INVALID;
        }
        return ibcs::internal::openChannel(*config, channelOut);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    ibcsClose
 * Input:            channel - address of the owner slot.
 * Output:           channel - cleared after worker join and cleanup.
 * Returns:          OK, INVALID, IO or the first server error.
 * Description:      Wait for callbacks. Self-close returns STATE without
 * release.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsClose(
    IBCS_CHANNEL_T **channel)
{
    try
    {
        if (nullptr == channel)
        {
            return IBCS_INVALID;
        }
        if (nullptr == *channel)
        {
            return IBCS_OK;
        }
        return ibcs::internal::closeChannel(channel);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    ibcsCall
 * Input:            channel - client; request - bytes; timeoutMs - budget.
 * Output:           reply - caller storage and received or required length.
 * Returns:          OK or a communication status. No automatic replay.
 * Description:      Share one deadline across request and response.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsCall(
    IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request, IBCS_OUTPUT_T *reply,
    uint32_t timeoutMs)
{
    try
    {
        if (nullptr == reply)
        {
            return IBCS_INVALID;
        }
        reply->len = 0U;
        if ((nullptr == channel) || (nullptr == request) ||
            ((0U < request->len) && (nullptr == request->data)) ||
            ((0U < reply->capacity) && (nullptr == reply->data)))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::callChannel(channel, request->data, request->len,
                                           reply->data, reply->capacity,
                                           &reply->len, deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    ibcsSend
 * Input:            channel - Stream TX; message - bytes; timeoutMs.
 * Output:           None. The input is reusable upon return.
 * Returns:          OK indicates local acceptance, not delivery.
 * Description:      Send a Stream observation. DROP_OLDEST never waits.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsSend(
    IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message, uint32_t timeoutMs)
{
    try
    {
        if ((nullptr == channel) || (nullptr == message) ||
            ((0U < message->len) && (nullptr == message->data)))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::sendMessage(channel, message->data, message->len,
                                           deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    ibcsRecv
 * Input:            channel - Stream RX; timeoutMs - wait budget.
 * Output:           message - caller storage and actual or required length.
 * Returns:          OK or TOO_SMALL consumes a frame. TIMEOUT consumes none.
 * Description:      Receive a Stream observation.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsRecv(
    IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message, uint32_t timeoutMs)
{
    try
    {
        if (nullptr == message)
        {
            return IBCS_INVALID;
        }
        message->len = 0U;
        if ((nullptr == channel) ||
            ((0U < message->capacity) && (nullptr == message->data)))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::recvMessage(
            channel, message->data, message->capacity, &message->len, deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    ibcsSetRequestHandler
 * Input:            channel - idle RPC server; handler - required callback;
 *                   userData - optional context kept alive through close.
 * Output:           Stored registration, replaceable before start.
 * Returns:          OK, INVALID, STATE or NOMEM.
 * Description:      Set the handler without starting a worker.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E
ibcsSetRequestHandler(IBCS_CHANNEL_T *channel, IBCS_REQUEST_HANDLER_T handler,
                      void *userData)
{
    return ibcs::internal::setRequestHandler(channel, handler, userData);
}

/*
 * Function Name:    ibcsStartServer
 * Input:            channel - registered RPC server.
 * Output:           One asynchronous worker on success.
 * Returns:          OK, INVALID, STATE, IO or NOMEM.
 * Description:      Dispatch serially. Fill only reply bytes and len,
 *                   return OK to send. Do not call back into this channel.
 *                   Failure stops dispatch and is reported at close.
 */
extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsStartServer(
    IBCS_CHANNEL_T *channel)
{
    return ibcs::internal::startServer(channel);
}
