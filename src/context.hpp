/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        context.hpp
 * Author:      IBCS Team
 * Description: Internal M6 process-wide ZeroMQ context interface.
 * History:     2026-12-23  T005  initial context interface.
 **********************************************************************/
#ifndef IBCS_SRC_CONTEXT_HPP
#define IBCS_SRC_CONTEXT_HPP

#include <zmq.hpp>

namespace ibcs::internal
{
/*
 * Function Name:    getContext
 * Input:            none
 * Output:           none
 * Returns:          Reference to the process-wide ZeroMQ context.
 * Description:      Return the process-wide context with one I/O thread; the
 *                   first call creates it in a thread-safe way. The reference
 *                   stays stable and zmq_ctx_term is never called.
 */
zmq::context_t &getContext();

}  // namespace ibcs::internal

#endif  // IBCS_SRC_CONTEXT_HPP
