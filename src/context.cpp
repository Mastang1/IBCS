/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        context.cpp
 * Author:      IBCS Team
 * Description: M6 process-wide ZeroMQ context singleton implementation.
 * History:     2026-12-23  T005  initial context implementation.
 **********************************************************************/
#include "context.hpp"

namespace ibcs::internal
{
/*
 * Function Name:    getContext
 * Input:            none
 * Output:           none
 * Returns:          Reference to the process-wide ZeroMQ context.
 * Description:      Return the process-wide context with one I/O thread.
 *                   The function-local static pointer is initialized once
 *                   in a thread-safe way; the context is never deleted and
 *                   zmq_ctx_term is never called.
 */
zmq::context_t &getContext()
{
    static zmq::context_t *const pContext = new zmq::context_t();
    return *pContext;
}

}  // namespace ibcs::internal
