/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        server.cpp
 * Author:      IBCS Team
 * Description: Serialize one callback with a scripted card owner.
 * History:     2026-12-24  T401  migrate RPC fixtures to automatic replies.
 **********************************************************************/
#include "server.hpp"

#include <chrono>
#include <cstring>
#include <new>

namespace ibcstest
{
/*
 * Function Name:    start
 * Input:            endpoint - card bind address.
 * Output:           None.
 * Returns:          Combined open, registration and startup status.
 * Description:      Publish readiness only after the worker has started.
 */
IBCS_STATUS_E IBCS_SCENARIO_SERVER_T::start(const std::string &endpoint)
{
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, endpoint.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    IBCS_STATUS_E status = ibcsOpen(&channel, &options);
    if (IBCS_OK != status)
    {
        return status;
    }
    if (nullptr == channel)
    {
        return IBCS_STATE;
    }
    status = ibcsSetRequestHandler(channel, dispatchRequest, this);
    if (IBCS_OK == status)
    {
        status = ibcsStartServer(channel);
    }
    if (IBCS_OK != status)
    {
        const IBCS_STATUS_E cleanup = close();
        return (IBCS_OK == cleanup) ? status : cleanup;
    }
    return IBCS_OK;
}

/*
 * Function Name:    dispatchRequest
 * Input:            request - borrowed bytes, userData - per-card fixture.
 * Output:           reply - one response in the library buffer.
 * Returns:          OK to send, a terminal error to stop without a reply.
 * Description:      Keep both library descriptors on the worker thread.
 *                   A prepared reply wins over simultaneous shutdown.
 */
IBCS_STATUS_E IBCS_SCENARIO_SERVER_T::dispatchRequest(
    const IBCS_INPUT_T *request, IBCS_OUTPUT_T *reply, void *userData)
{
    if (nullptr == userData)
    {
        return IBCS_INVALID;
    }
    auto &server = *static_cast<IBCS_SCENARIO_SERVER_T *>(userData);
    std::unique_lock<std::mutex> lock(server.mutex);
    if (server.closing || (nullptr == request) || (nullptr == reply) ||
        ((0U != request->len) && (nullptr == request->data)) ||
        (request->len > IBCS_SCENARIO_MAX_FRAME_BYTES) ||
        (nullptr == reply->data) || (0U != reply->len) ||
        (IBCS_SCENARIO_MAX_FRAME_BYTES != reply->capacity))
    {
        server.error = IBCS_PROTOCOL;
        server.changed.notify_all();
        return server.error;
    }

    try
    {
        server.payload.resize(request->len);
    }
    catch (const std::bad_alloc &)
    {
        server.error = IBCS_NOMEM;
        server.changed.notify_all();
        return server.error;
    }
    if (0U != request->len)
    {
        std::memcpy(server.payload.data(), request->data, request->len);
    }
    server.slot = IBCS_REQUEST;
    server.changed.notify_all();

    /* Allow a full script marker wait plus the subsequent I/O budget. */
    constexpr auto budget =
        std::chrono::milliseconds(2U * IBCS_SCENARIO_IO_TIMEOUT_MS);
    const bool done = server.changed.wait_for(lock, budget, [&server]() {
        return server.closing || (IBCS_REPLY == server.slot) ||
               (IBCS_OK != server.error);
    });
    if (!done)
    {
        server.error = IBCS_TIMEOUT;
    }
    else if ((IBCS_OK == server.error) && (IBCS_REPLY != server.slot))
    {
        /* Includes S08 instance X exiting after executing START. */
        server.error = IBCS_PROTOCOL;
    }
    else if (IBCS_OK == server.error)
    {
        if (!server.payload.empty())
        {
            std::memcpy(reply->data, server.payload.data(),
                        server.payload.size());
        }
        reply->len = static_cast<std::uint32_t>(server.payload.size());
    }
    else
    {
        /* Preserve the script's reply preparation error. */
    }
    server.slot = IBCS_IDLE;
    server.changed.notify_all();
    return server.error;
}

/*
 * Function Name:    waitRequest
 * Input:            frame - script buffer, timeoutMs - local wait budget.
 * Output:           frame - request on success, length - actual byte count.
 * Returns:          TOO_SMALL for a short script buffer, TIMEOUT if idle.
 * Description:      Swap in the owned request only if it fits. The script
 *                   may still reject an oversized input with a reply.
 */
IBCS_STATUS_E IBCS_SCENARIO_SERVER_T::waitRequest(Bytes &frame,
                                                  std::uint32_t &length,
                                                  std::uint32_t timeoutMs)
{
    length = 0U;
    std::unique_lock<std::mutex> lock(mutex);
    if (IBCS_WORKING == slot)
    {
        return IBCS_STATE;
    }
    if (!changed.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this]() {
            return (IBCS_REQUEST == slot) || (IBCS_OK != error);
        }))
    {
        return IBCS_TIMEOUT;
    }
    if (IBCS_OK != error)
    {
        return error;
    }
    slot = IBCS_WORKING;
    length = static_cast<std::uint32_t>(payload.size());
    if (payload.size() > frame.size())
    {
        return IBCS_TOO_SMALL;
    }
    frame.swap(payload);
    return IBCS_OK;
}

/*
 * Function Name:    prepareReply
 * Input:            frame - complete encoded business reply.
 * Output:           None.
 * Returns:          Status of copying into the fixture's slot.
 * Description:      Let the worker complete the current callback.
 */
IBCS_STATUS_E IBCS_SCENARIO_SERVER_T::prepareReply(const Bytes &frame)
{
    std::lock_guard<std::mutex> lock(mutex);
    if (IBCS_WORKING != slot)
    {
        return (IBCS_OK == error) ? IBCS_STATE : error;
    }
    if (frame.size() > IBCS_SCENARIO_MAX_FRAME_BYTES)
    {
        error = IBCS_LIMIT;
    }
    else
    {
        try
        {
            payload = frame;
            slot = IBCS_REPLY;
        }
        catch (const std::bad_alloc &)
        {
            error = IBCS_NOMEM;
        }
    }
    changed.notify_all();
    return error;
}

/*
 * Function Name:    close
 * Input:            None.
 * Output:           None.
 * Returns:          Actual worker and channel close status.
 * Description:      Wake a blocked callback even on a script failure.
 *                   Never hold the fixture lock while joining the worker.
 */
IBCS_STATUS_E IBCS_SCENARIO_SERVER_T::close()
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        closing = true;
        changed.notify_all();
    }
    return ibcsClose(&channel);
}

/*
 * Function Name:    ~IBCS_SCENARIO_SERVER_T
 * Input:            None.
 * Output:           None.
 * Returns:          None.
 * Description:      Protect the callback context during stack unwinding.
 *                   Normal paths explicitly close and check the result.
 */
IBCS_SCENARIO_SERVER_T::~IBCS_SCENARIO_SERVER_T()
{
    if (nullptr != channel)
    {
        static_cast<void>(close());
    }
}
}  // namespace ibcstest
