/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        fault_shim.cpp
 * Author:      IBCS Team
 * Description: Test-only LD_PRELOAD fault injection shim for WSL tests.
 * History:     2026-12-23  T014  symbol, thread, phase, sequence and
 *                                 socket one-shot fault injection.
 **********************************************************************/
#include "fault_shim.hpp"

#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <zmq.h>

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace
{
/* Real zmq_socket entry point resolved through the dynamic loader. */
using IBCS_FAULT_SOCKET_FN_T = void *(*)(void *, int);
/* Real zmq_setsockopt entry point resolved through the dynamic loader. */
using IBCS_FAULT_SETSOCKOPT_FN_T = int (*)(void *, int, const void *,
                                           std::size_t);
/* Real zmq_send entry point resolved through the dynamic loader. */
using IBCS_FAULT_SEND_FN_T = int (*)(void *, const void *, std::size_t, int);
/* Real zmq_msg_recv entry point resolved through the dynamic loader. */
using IBCS_FAULT_MSG_RECV_FN_T = int (*)(zmq_msg_t *, void *, int);

/* Decision returned from one intercepted call. */
struct IBCS_FAULT_DECISION_T
{
    bool inject;              /* True when the armed rule matched. */
    std::int32_t errorNumber; /* Errno to return for an injected fault. */
};

/* Process-wide shim state protected by one mutex. */
struct IBCS_FAULT_STATE_T
{
    std::mutex mutex;                   /* Protects rule and counters. */
    ibcstest::IBCS_FAULT_RULE_T rule;   /* Armed one-shot fault rule. */
    bool armed;                         /* True when rule may match. */
    ibcstest::IBCS_FAULT_HIT_T lastHit; /* Most recent injected hit. */
    std::uint64_t hitCount;             /* Injected hits since reset. */
    std::uint64_t callCounts[ibcstest::IBCS_FAULT_SYMBOL_LAST + 1U];
    std::atomic<IBCS_FAULT_SOCKET_FN_T> socketFn{nullptr};         /* Real. */
    std::atomic<IBCS_FAULT_SETSOCKOPT_FN_T> setsockoptFn{nullptr}; /* Real. */
    std::atomic<IBCS_FAULT_SEND_FN_T> sendFn{nullptr};             /* Real. */
    std::atomic<IBCS_FAULT_MSG_RECV_FN_T> msgRecvFn{nullptr};      /* Real. */
};

/* Process-wide shim state; scalar members zero-initialize before main. */
IBCS_FAULT_STATE_T gs_ibcsFaultState;
/* Operation phase stored for the calling thread. */
thread_local std::uint32_t gs_ibcsFaultPhase = ibcstest::IBCS_FAULT_PHASE_IDLE;
/* Last socket handle observed on the calling thread. */
thread_local void *gs_ibcsFaultLastSocket = nullptr;

/*
 * Function Name:    resolveReal
 * Input:            name - ZeroMQ symbol name;
 *                   slot - cached real function pointer slot.
 * Output:           none
 * Returns:          Real ZeroMQ entry point or NULL when unresolved.
 * Description:      Resolve and cache one real libzmq function through
 *                   RTLD_NEXT so non-injected calls reach the real library.
 */
template <typename Fn>
Fn resolveReal(const char *name, std::atomic<Fn> &slot)
{
    Fn fn = slot.load(std::memory_order_acquire);
    if (nullptr == fn)
    {
        void *const symbol = ::dlsym(RTLD_NEXT, name);
        if (nullptr != symbol)
        {
            static_assert(sizeof(Fn) == sizeof(void *),
                          "function pointer size mismatch");
            std::memcpy(&fn, &symbol, sizeof(fn));
            slot.store(fn, std::memory_order_release);
        }
    }
    return fn;
}

/*
 * Function Name:    currentThreadId
 * Input:            none
 * Output:           none
 * Returns:          Identifier of the calling thread.
 * Description:      Return a stable integer identifier for this thread.
 */
std::uint64_t currentThreadId() noexcept
{
    return static_cast<std::uint64_t>(::pthread_self());
}

/*
 * Function Name:    interceptCall
 * Input:            symbol - intercepted symbol identifier;
 *                   socket - socket handle argument, or NULL;
 *                   optionNumber - setsockopt option, or -1;
 *                   optionValue - setsockopt int value, or 0.
 * Output:           none
 * Returns:          Injection decision with errno for a matching call.
 * Description:      Count the call, match the armed one-shot rule on
 *                   symbol, thread, phase, per-symbol call sequence and
 *                   socket, then record the hit and consume the rule.
 */
IBCS_FAULT_DECISION_T interceptCall(std::uint32_t symbol, const void *socket,
                                    std::int32_t optionNumber,
                                    std::int32_t optionValue)
{
    const std::uint32_t phase = gs_ibcsFaultPhase;
    const std::uint64_t threadId = currentThreadId();
    IBCS_FAULT_DECISION_T decision = {false, 0};
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);

    std::uint64_t sequence = 0U;
    if (symbol <= ibcstest::IBCS_FAULT_SYMBOL_LAST)
    {
        sequence = ++gs_ibcsFaultState.callCounts[symbol];
    }
    if (!gs_ibcsFaultState.armed)
    {
        return decision;
    }
    const ibcstest::IBCS_FAULT_RULE_T &rule = gs_ibcsFaultState.rule;
    if ((rule.symbol != symbol) || (rule.phase != phase) ||
        (rule.threadId != threadId) || (rule.sequence != sequence) ||
        ((nullptr != rule.socket) && (rule.socket != socket)))
    {
        return decision;
    }

    /* A matching call consumes the one-shot rule and records one hit. */
    gs_ibcsFaultState.armed = false;
    ++gs_ibcsFaultState.hitCount;
    ibcstest::IBCS_FAULT_HIT_T &hit = gs_ibcsFaultState.lastHit;
    hit.hitCount = gs_ibcsFaultState.hitCount;
    hit.threadId = threadId;
    hit.sequence = sequence;
    hit.socket = socket;
    hit.processId = static_cast<std::int64_t>(::getpid());
    hit.errorNumber = rule.errorNumber;
    hit.optionNumber = optionNumber;
    hit.optionValue = optionValue;
    hit.symbol = symbol;
    hit.phase = phase;
    hit.reserved = 0U;

    decision.inject = true;
    decision.errorNumber = rule.errorNumber;
    return decision;
}

}  // namespace

extern "C" void *zmq_socket(void *context, int type)
{
    const IBCS_FAULT_SOCKET_FN_T fn =
        resolveReal("zmq_socket", gs_ibcsFaultState.socketFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return nullptr;
    }
    const IBCS_FAULT_DECISION_T decision =
        interceptCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET, nullptr, -1, 0);
    if (decision.inject)
    {
        errno = decision.errorNumber;
        return nullptr;
    }
    void *const handle = fn(context, type);
    if (nullptr != handle)
    {
        gs_ibcsFaultLastSocket = handle;
    }
    return handle;
}

extern "C" int zmq_setsockopt(void *socket, int option, const void *value,
                              std::size_t valueLen)
{
    const IBCS_FAULT_SETSOCKOPT_FN_T fn =
        resolveReal("zmq_setsockopt", gs_ibcsFaultState.setsockoptFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return -1;
    }

    std::int32_t optionValue = 0;
    if ((nullptr != value) && (sizeof(optionValue) == valueLen))
    {
        std::memcpy(&optionValue, value, sizeof(optionValue));
    }
    const IBCS_FAULT_DECISION_T decision =
        interceptCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT, socket,
                      static_cast<std::int32_t>(option), optionValue);
    if (decision.inject)
    {
        errno = decision.errorNumber;
        return -1;
    }
    return fn(socket, option, value, valueLen);
}

extern "C" int zmq_send(void *socket, const void *data, std::size_t len,
                        int flags)
{
    const IBCS_FAULT_SEND_FN_T fn =
        resolveReal("zmq_send", gs_ibcsFaultState.sendFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return -1;
    }
    const IBCS_FAULT_DECISION_T decision =
        interceptCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND, socket, -1, 0);
    if (decision.inject)
    {
        errno = decision.errorNumber;
        return -1;
    }
    return fn(socket, data, len, flags);
}

extern "C" int zmq_msg_recv(zmq_msg_t *message, void *socket, int flags)
{
    const IBCS_FAULT_MSG_RECV_FN_T fn =
        resolveReal("zmq_msg_recv", gs_ibcsFaultState.msgRecvFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return -1;
    }
    const IBCS_FAULT_DECISION_T decision =
        interceptCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV, socket, -1, 0);
    if (decision.inject)
    {
        errno = decision.errorNumber;
        return -1;
    }
    return fn(message, socket, flags);
}

extern "C" void ibcs_fault_reset()
{
    {
        std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
        gs_ibcsFaultState.rule = {};
        gs_ibcsFaultState.armed = false;
        gs_ibcsFaultState.lastHit = {};
        gs_ibcsFaultState.hitCount = 0U;
        for (std::uint32_t index = 0U;
             index <= ibcstest::IBCS_FAULT_SYMBOL_LAST; ++index)
        {
            gs_ibcsFaultState.callCounts[index] = 0U;
        }
    }
    gs_ibcsFaultPhase = ibcstest::IBCS_FAULT_PHASE_IDLE;
    gs_ibcsFaultLastSocket = nullptr;
}

extern "C" void ibcs_fault_disarm()
{
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    gs_ibcsFaultState.armed = false;
}

extern "C" bool ibcs_fault_arm(const ibcstest::IBCS_FAULT_RULE_T *rule)
{
    if ((nullptr == rule) ||
        (rule->symbol < ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET) ||
        (rule->symbol > ibcstest::IBCS_FAULT_SYMBOL_LAST) ||
        (0U == rule->threadId) || (0U == rule->sequence) ||
        (rule->errorNumber <= 0))
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    gs_ibcsFaultState.rule = *rule;
    gs_ibcsFaultState.armed = true;
    return true;
}

extern "C" void ibcs_fault_set_phase(std::uint32_t phase)
{
    gs_ibcsFaultPhase = phase;
}

extern "C" std::uint64_t ibcs_fault_current_thread()
{
    return currentThreadId();
}

extern "C" void *ibcs_fault_last_socket()
{
    return gs_ibcsFaultLastSocket;
}

extern "C" std::uint64_t ibcs_fault_call_count(std::uint32_t symbol)
{
    if (symbol > ibcstest::IBCS_FAULT_SYMBOL_LAST)
    {
        return 0U;
    }
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    return gs_ibcsFaultState.callCounts[symbol];
}

extern "C" std::uint64_t ibcs_fault_hit_count()
{
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    return gs_ibcsFaultState.hitCount;
}

extern "C" bool ibcs_fault_last_hit(ibcstest::IBCS_FAULT_HIT_T *out)
{
    if (nullptr == out)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    if (0U == gs_ibcsFaultState.hitCount)
    {
        return false;
    }
    *out = gs_ibcsFaultState.lastHit;
    return true;
}
