/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        fault_shim.hpp
 * Author:      IBCS Team
 * Description: Test-only LD_PRELOAD fault injection shim interface.
 * History:     2026-12-23  T014  initial rule, hit and control interface.
 *              2026-12-23  T015  poll injection modes and call event log.
 *              2026-12-23  T016  delayed pass-through injection mode.
 **********************************************************************/
#ifndef IBCS_TESTS_SUPPORT_FAULT_SHIM_HPP
#define IBCS_TESTS_SUPPORT_FAULT_SHIM_HPP

#include <cstdint>

namespace ibcstest
{
/* Intercepted ZeroMQ entry points selectable for one injected fault. */
enum IBCS_FAULT_SYMBOL_E : std::uint32_t
{
    IBCS_FAULT_SYMBOL_ZMQ_SOCKET = 1U,     /* zmq_socket creation. */
    IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT = 2U, /* zmq_setsockopt option set. */
    IBCS_FAULT_SYMBOL_ZMQ_SEND = 3U,       /* zmq_send frame submission. */
    IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV = 4U,   /* zmq_msg_recv frame read. */
    IBCS_FAULT_SYMBOL_ZMQ_POLL = 5U,       /* zmq_poll wait. */
    IBCS_FAULT_SYMBOL_ZMQ_CONNECT = 6U,    /* zmq_connect endpoint. */
    IBCS_FAULT_SYMBOL_LAST = 6U            /* Highest valid identifier. */
};

/* Operation phases tracked by the harness for fault rule matching. */
enum IBCS_FAULT_PHASE_E : std::uint32_t
{
    IBCS_FAULT_PHASE_IDLE = 0U, /* Outside a targeted library call. */
    IBCS_FAULT_PHASE_OPEN = 1U, /* Channel open or socket rebuild. */
    IBCS_FAULT_PHASE_CALL = 2U, /* RPC client request and reply. */
    IBCS_FAULT_PHASE_RECV = 3U, /* Receive operation. */
    IBCS_FAULT_PHASE_SEND = 4U, /* Send or reply operation. */
    IBCS_FAULT_PHASE_CLOSE = 5U /* Normal channel close. */
};

/* Result selected for one matched fault injection. */
enum IBCS_FAULT_INJECT_E : std::uint32_t
{
    IBCS_FAULT_INJECT_ERRNO = 0U,      /* Return -1 with the rule errno. */
    IBCS_FAULT_INJECT_POLL_ZERO = 1U,  /* Poll returns 0 after the delay. */
    IBCS_FAULT_INJECT_POLL_READY = 2U, /* Poll reports spurious readiness. */
    IBCS_FAULT_INJECT_DELAY = 3U       /* Delay, then perform the real call. */
};

/* One-shot fault rule matched against one intercepted call. */
struct IBCS_FAULT_RULE_T
{
    std::uint64_t threadId;   /* Required target thread identifier. */
    std::uint64_t sequence;   /* Required 1-based ordinal per symbol. */
    const void *socket;       /* Target socket or nullptr for any. */
    std::uint32_t symbol;     /* IBCS_FAULT_SYMBOL_E value to match. */
    std::uint32_t phase;      /* Required operation phase value. */
    std::int32_t errorNumber; /* Errno returned for ERRNO injections. */
    std::uint32_t mode;       /* IBCS_FAULT_INJECT_E injection mode. */
    std::uint32_t delayMs;    /* Delay before result or real call. */
    std::uint32_t reserved;   /* Explicit alignment padding. */
};

/* Record of the most recent injected fault for assertions and evidence. */
struct IBCS_FAULT_HIT_T
{
    std::uint64_t hitCount;    /* One-based hit ordinal in this process. */
    std::uint64_t threadId;    /* Thread identifier that saw the fault. */
    std::uint64_t sequence;    /* Per-symbol call ordinal of the hit. */
    const void *socket;        /* Socket handle used by the matching call. */
    std::int64_t processId;    /* Process identifier recording the hit. */
    std::int32_t errorNumber;  /* Errno configured for the injected fault. */
    std::int32_t optionNumber; /* Setsockopt option, or -1 for other calls. */
    std::int32_t optionValue;  /* Setsockopt int value, or 0 when absent. */
    std::uint32_t symbol;      /* Intercepted symbol identifier. */
    std::uint32_t phase;       /* Operation phase active at the hit. */
    std::uint32_t mode;        /* IBCS_FAULT_INJECT_E mode of the hit. */
};

/* Observe-only record of one intercepted call for timing evidence. */
struct IBCS_FAULT_EVENT_T
{
    std::uint64_t clockNs;  /* Monotonic call entry timestamp in ns. */
    std::uint64_t threadId; /* Calling thread identifier. */
    std::uint64_t sequence; /* Per-symbol call ordinal since reset. */
    const void *socket;     /* Socket argument when present, or nullptr. */
    std::int64_t value;     /* Poll timeout ms or setsockopt option. */
    std::int64_t detail;    /* Poll event mask or setsockopt value. */
    std::int32_t outcome;   /* Real return value or injected result. */
    std::uint32_t symbol;   /* Intercepted symbol identifier. */
    std::uint32_t injected; /* 1 when the rule injected a fault. */
    std::uint32_t phase;    /* Operation phase active at call entry. */
};

}  // namespace ibcstest

#ifdef __cplusplus
extern "C" {
#endif

/* Clear rule, counters, hit record, events and caller phase. */
void ibcs_fault_reset();

/* Remove an armed rule while keeping counters and the hit record. */
void ibcs_fault_disarm();

/*
 * Function:  ibcs_fault_arm
 * Input:     rule - one-shot selector or NULL when invalid.
 * Returns:   true when the rule was validated and armed.
 * Purpose:   Arm one fault selected by symbol, thread, phase, call sequence
 *            and socket; sequence counts all calls to that symbol since the
 *            last reset. Poll rules may select errno, zero or ready modes.
 */
bool ibcs_fault_arm(const ibcstest::IBCS_FAULT_RULE_T *rule);

/* Set the calling thread's operation phase used for rule matching. */
void ibcs_fault_set_phase(std::uint32_t phase);

/* Return the calling thread identifier used for rule matching. */
std::uint64_t ibcs_fault_current_thread();

/* Return the last socket handle created on the calling thread, or NULL. */
void *ibcs_fault_last_socket();

/* Return total intercepted calls observed for one symbol since reset. */
std::uint64_t ibcs_fault_call_count(std::uint32_t symbol);

/* Return the number of injected fault hits since the last reset. */
std::uint64_t ibcs_fault_hit_count();

/* Copy the last hit record; returns false when no fault has hit yet. */
bool ibcs_fault_last_hit(ibcstest::IBCS_FAULT_HIT_T *out);

/* Return total intercepted calls logged since the last reset. */
std::uint64_t ibcs_fault_event_count();

/* Copy one logged call event by zero-based index when retained. */
bool ibcs_fault_event_at(std::uint64_t index,
                         ibcstest::IBCS_FAULT_EVENT_T *out);

#ifdef __cplusplus
}
#endif

#endif  // IBCS_TESTS_SUPPORT_FAULT_SHIM_HPP
