/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        server.hpp
 * Author:      IBCS Team
 * Description: Test-only coordination of card scripts and RPC callbacks.
 * History:     2026-12-24  T401  use a per-channel callback.
 **********************************************************************/
#ifndef IBCS_TESTS_SCENARIOS_SERVER_HPP
#define IBCS_TESTS_SCENARIOS_SERVER_HPP

#include <condition_variable>
#include <mutex>

#include "ibcs.h"
#include "wire.hpp"

namespace ibcstest
{
/* Only the script thread touches the channel and any separate RESULT
 * stream. The callback and the script exchange owned bytes in one slot.
 * The script's reply record describes preparation. Close reports any
 * service failure, and the host checks the actual response on the wire.
 */
class IBCS_SCENARIO_SERVER_T
{
public:
    ~IBCS_SCENARIO_SERVER_T();
    IBCS_STATUS_E start(const std::string &endpoint);
    IBCS_STATUS_E waitRequest(Bytes &frame, std::uint32_t &length,
                              std::uint32_t timeoutMs);
    IBCS_STATUS_E prepareReply(const Bytes &frame);
    IBCS_STATUS_E close();

private:
    /* Only one callback can arrive before its reply has been consumed. */
    enum IBCS_SLOT_E
    {
        IBCS_IDLE,
        IBCS_REQUEST,
        IBCS_WORKING,
        IBCS_REPLY
    };

    static IBCS_STATUS_E dispatchRequest(const IBCS_INPUT_T *request,
                                         IBCS_OUTPUT_T *reply, void *userData);

    IBCS_CHANNEL_T *channel = nullptr; /* Script owner only. */
    std::mutex mutex;                  /* Protects all fields below. */
    std::condition_variable changed;   /* Wake on handoff or shutdown. */
    Bytes payload;                     /* Never stores a borrowed view. */
    IBCS_SLOT_E slot = IBCS_IDLE;      /* Handoff phase. */
    IBCS_STATUS_E error = IBCS_OK;     /* Terminal callback error. */
    bool closing = false;              /* Stops unanswered requests. */
};
}  // namespace ibcstest
#endif
