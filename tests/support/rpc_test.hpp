/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc_test.hpp
 * Author:      IBCS Team
 * Description: Real RPC callback fixture for loopback TCP tests.
 * History:     2026-12-24  T401  verify automatic request dispatch.
 **********************************************************************/
#ifndef IBCS_TEST_RPC_TEST_HPP
#define IBCS_TEST_RPC_TEST_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <future>
#include <string>
#include <vector>

#include "ibcs.h"

namespace ibcstest
{
/* One expected binary request and its application reply, in wire order. */
struct IBCS_TEST_EXCHANGE_T
{
    std::vector<std::uint8_t> request; /* Exact bytes the handler must see. */
    std::vector<std::uint8_t> reply;   /* Reply bytes, including empty. */
    std::future<void> *gate = nullptr; /* Optional client timeout barrier. */
};

/*
 * The test fills exchanges before start and checks the count after close.
 * The destructor joins a running worker on early assertion returns too.
 */
struct IBCS_TEST_SERVER_T
{
    IBCS_CHANNEL_T *channel = nullptr; /* Test thread owns the handle. */
    std::vector<IBCS_TEST_EXCHANGE_T> exchanges; /* Immutable while running. */
    std::atomic<std::size_t> calls{0U}; /* Even malformed calls count. */

    ~IBCS_TEST_SERVER_T();
    IBCS_STATUS_E start();
    IBCS_STATUS_E startPair(const std::string &uri, IBCS_CHANNEL_T *&client);
    void expectClose(IBCS_STATUS_E expected = IBCS_OK);
};
}  // namespace ibcstest
#endif /* IBCS_TEST_RPC_TEST_HPP */
