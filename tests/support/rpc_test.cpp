/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc_test.cpp
 * Author:      IBCS Team
 * Description: Real RPC callback fixture for loopback TCP tests.
 * History:     2026-12-24  T401  verify automatic request dispatch.
 **********************************************************************/

#include "rpc_test.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstring>

namespace ibcstest
{
namespace
{
/* Upper bound for the deliberately withheld reply on a failed test. */
constexpr std::uint32_t IBCS_TEST_RELEASE_MS = 5000U;

/*
 * Function Name:    answerRequest
 * Input:            request - borrowed frame; userData - server fixture.
 * Output:           reply - bytes for the library to send automatically.
 * Returns:          OK for the next expected exchange, error otherwise.
 * Description:      Validate the complete inbound frame before producing
 *                   a response. Never retain library buffers.
 */
IBCS_STATUS_E answerRequest(const IBCS_INPUT_T *request, IBCS_OUTPUT_T *reply,
                            void *userData)
{
    if (nullptr == userData)
    {
        return IBCS_INVALID;
    }
    auto &server = *static_cast<IBCS_TEST_SERVER_T *>(userData);
    const std::size_t index = server.calls.fetch_add(1U);
    if ((nullptr == request) || (nullptr == reply) ||
        (nullptr == reply->data) || (0U != reply->len) ||
        (IBCS_MAX_MESSAGE_BYTES != reply->capacity) ||
        (index >= server.exchanges.size()))
    {
        return IBCS_INVALID;
    }
    const auto &entry = server.exchanges[index];
    if ((request->len != entry.request.size()) ||
        ((0U != request->len) &&
         ((nullptr == request->data) ||
          (0 !=
           std::memcmp(request->data, entry.request.data(), request->len)))))
    {
        return IBCS_PROTOCOL;
    }

    /* A delayed reply tests stale REQ isolation without a fixed sleep. */
    if ((nullptr != entry.gate) &&
        (std::future_status::ready !=
         entry.gate->wait_for(std::chrono::milliseconds(IBCS_TEST_RELEASE_MS))))
    {
        return IBCS_TIMEOUT;
    }
    if (entry.reply.size() > reply->capacity)
    {
        return IBCS_LIMIT;
    }
    if (!entry.reply.empty())
    {
        std::memcpy(reply->data, entry.reply.data(), entry.reply.size());
    }
    reply->len = static_cast<std::uint32_t>(entry.reply.size());
    return IBCS_OK;
}
}  // namespace

/*
 * Function Name:    ~IBCS_TEST_SERVER_T
 * Input:            none
 * Returns:          none
 * Description:      Keep the callback context alive through cleanup when
 *                   a fatal test assertion bypasses expectClose.
 */
IBCS_TEST_SERVER_T::~IBCS_TEST_SERVER_T()
{
    if (nullptr != channel)
    {
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    }
}

/*
 * Function Name:    start
 * Input:            none
 * Returns:          First registration or startup error, otherwise OK.
 * Description:      Start a real server on the already bound channel.
 */
IBCS_STATUS_E IBCS_TEST_SERVER_T::start()
{
    const auto status = ibcsSetRequestHandler(channel, answerRequest, this);
    if (IBCS_OK != status)
    {
        return status;
    }
    return ibcsStartServer(channel);
}

/*
 * Function Name:    startPair
 * Input:            uri - endpoint bound by this server.
 * Output:           client - connected public RPC client on success.
 * Returns:          First server startup or client open status.
 * Description:      Open the paired client only after server startup.
 */
IBCS_STATUS_E IBCS_TEST_SERVER_T::startPair(const std::string &uri,
                                            IBCS_CHANNEL_T *&client)
{
    const auto status = start();
    if (IBCS_OK != status)
    {
        return status;
    }
    const IBCS_CONFIG_T config = {IBCS_RPC_CLIENT, uri.c_str(),
                                  IBCS_QUEUE_POLICY_DEFAULT, 0U};
    return ibcsOpen(&client, &config);
}

/*
 * Function Name:    expectClose
 * Input:            expected - expected worker and close outcome.
 * Returns:          none
 * Description:      Join before checking that no request was skipped,
 *                   duplicated or dispatched after a protocol error.
 */
void IBCS_TEST_SERVER_T::expectClose(IBCS_STATUS_E expected)
{
    EXPECT_EQ(ibcsClose(&channel), expected);
    EXPECT_EQ(channel, nullptr);
    EXPECT_EQ(calls.load(), exchanges.size());
}
}  // namespace ibcstest
