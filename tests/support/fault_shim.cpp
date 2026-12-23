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
 *              2026-12-23  T015  poll/connect interception and call log.
 *              2026-12-23  T016  delayed pass-through injection mode.
 **********************************************************************/
#include "fault_shim.hpp"

#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <zmq.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>

namespace
{
/* Maximum retained observe-only call events between resets. */
constexpr std::uint32_t IBCS_FAULT_EVENT_CAPACITY = 128U;
/* Maximum injected delay accepted by arm validation in milliseconds. */
constexpr std::uint32_t IBCS_FAULT_MAX_DELAY_MS = 60000U;
/* Nanoseconds in one millisecond for injected delay deadlines. */
constexpr std::uint64_t IBCS_FAULT_NS_PER_MS = 1000000ULL;

/* Real zmq_socket entry point resolved through the dynamic loader. */
using IBCS_FAULT_SOCKET_FN_T = void *(*)(void *, int);
/* Real zmq_setsockopt entry point resolved through the dynamic loader. */
using IBCS_FAULT_SETSOCKOPT_FN_T = int (*)(void *, int, const void *,
                                           std::size_t);
/* Real zmq_send entry point resolved through the dynamic loader. */
using IBCS_FAULT_SEND_FN_T = int (*)(void *, const void *, std::size_t, int);
/* Real zmq_msg_recv entry point resolved through the dynamic loader. */
using IBCS_FAULT_MSG_RECV_FN_T = int (*)(zmq_msg_t *, void *, int);
/* Real zmq_poll entry point resolved through the dynamic loader. */
using IBCS_FAULT_POLL_FN_T = int (*)(zmq_pollitem_t *, int, long);
/* Real zmq_connect entry point resolved through the dynamic loader. */
using IBCS_FAULT_CONNECT_FN_T = int (*)(void *, const char *);

/* Per-call capture used to decide, record and log one intercepted call. */
struct IBCS_FAULT_CALL_T
{
    std::uint64_t clockNs;    /* Monotonic entry timestamp in ns. */
    std::uint64_t threadId;   /* Calling thread identifier. */
    std::uint64_t sequence;   /* Per-symbol ordinal since reset. */
    std::uint32_t phase;      /* Calling thread phase at entry. */
    std::uint32_t symbol;     /* Intercepted symbol identifier. */
    std::uint32_t ruleMode;   /* IBCS_FAULT_INJECT_E mode when matched. */
    std::uint32_t delayMs;    /* Inject delay in milliseconds. */
    std::int32_t errorNumber; /* Errno configured for the matched rule. */
    bool inject;              /* True when the rule matched. */
    const void *socket;       /* Socket argument when present. */
    std::int64_t value;       /* Option number or poll timeout ms. */
    std::int64_t detail;      /* Option value or poll event mask. */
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
    ibcstest::IBCS_FAULT_EVENT_T events[IBCS_FAULT_EVENT_CAPACITY];
    std::uint64_t eventCount;                              /* Logged calls. */
    std::atomic<IBCS_FAULT_SOCKET_FN_T> socketFn{nullptr}; /* Real. */
    std::atomic<IBCS_FAULT_SETSOCKOPT_FN_T> setsockoptFn{nullptr}; /* Real. */
    std::atomic<IBCS_FAULT_SEND_FN_T> sendFn{nullptr};             /* Real. */
    std::atomic<IBCS_FAULT_MSG_RECV_FN_T> msgRecvFn{nullptr};      /* Real. */
    std::atomic<IBCS_FAULT_POLL_FN_T> pollFn{nullptr};             /* Real. */
    std::atomic<IBCS_FAULT_CONNECT_FN_T> connectFn{nullptr};       /* Real. */
};

/* Process-wide shim state; scalar members zero-initialize before main. */
IBCS_FAULT_STATE_T gs_ibcsFaultState;
/* Operation phase stored for the calling thread. */
thread_local std::uint32_t gs_ibcsFaultPhase = ibcstest::IBCS_FAULT_PHASE_IDLE;
/* Last socket handle observed on the calling thread. */
thread_local void *gs_ibcsFaultLastSocket = nullptr;

/*
 * Function Name:    steadyNowNs
 * Input:            none
 * Output:           none
 * Returns:          Current monotonic steady_clock value in nanoseconds.
 * Description:      Timestamp intercepted calls for timing evidence using
 *                   the same monotonic clock domain as the test fixture.
 */
std::uint64_t steadyNowNs() noexcept
{
    const std::chrono::nanoseconds elapsed =
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch());
    const std::int64_t count = elapsed.count();
    if (count <= 0)
    {
        return 0U;
    }
    return static_cast<std::uint64_t>(count);
}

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
 * Function Name:    beginCall
 * Input:            symbol - intercepted symbol identifier;
 *                   socket - socket argument, or NULL;
 *                   value - setsockopt option or poll timeout ms;
 *                   detail - setsockopt int value or poll event mask.
 * Output:           none
 * Returns:          Captured call data with injection decision when a rule
 *                   matched.
 * Description:      Timestamp the call, count the per-symbol sequence,
 *                   match the armed one-shot rule on symbol, thread, phase,
 *                   sequence and socket, then record the hit and consume
 *                   the rule.
 */
IBCS_FAULT_CALL_T beginCall(std::uint32_t symbol, const void *socket,
                            std::int64_t value, std::int64_t detail)
{
    IBCS_FAULT_CALL_T call = {};
    call.clockNs = steadyNowNs();
    call.threadId = currentThreadId();
    call.phase = gs_ibcsFaultPhase;
    call.symbol = symbol;
    call.socket = socket;
    call.value = value;
    call.detail = detail;
    call.inject = false;

    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    if (symbol <= ibcstest::IBCS_FAULT_SYMBOL_LAST)
    {
        call.sequence = ++gs_ibcsFaultState.callCounts[symbol];
    }
    if (!gs_ibcsFaultState.armed)
    {
        return call;
    }
    const ibcstest::IBCS_FAULT_RULE_T &rule = gs_ibcsFaultState.rule;
    if ((rule.symbol != symbol) || (rule.phase != call.phase) ||
        (rule.threadId != call.threadId) || (rule.sequence != call.sequence) ||
        ((nullptr != rule.socket) && (rule.socket != socket)))
    {
        return call;
    }

    /* A matching call consumes the one-shot rule and records one hit. */
    gs_ibcsFaultState.armed = false;
    ++gs_ibcsFaultState.hitCount;
    ibcstest::IBCS_FAULT_HIT_T &hit = gs_ibcsFaultState.lastHit;
    hit.hitCount = gs_ibcsFaultState.hitCount;
    hit.threadId = call.threadId;
    hit.sequence = call.sequence;
    hit.socket = socket;
    hit.processId = static_cast<std::int64_t>(::getpid());
    hit.errorNumber = rule.errorNumber;
    hit.optionNumber = (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT == symbol)
                           ? static_cast<std::int32_t>(value)
                           : -1;
    hit.optionValue = (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT == symbol)
                          ? static_cast<std::int32_t>(detail)
                          : 0;
    hit.symbol = symbol;
    hit.phase = call.phase;
    hit.mode = rule.mode;

    call.inject = true;
    call.errorNumber = rule.errorNumber;
    call.ruleMode = rule.mode;
    call.delayMs = rule.delayMs;
    return call;
}

/*
 * Function Name:    recordEvent
 * Input:            call - captured call data;
 *                   outcome - observed or injected return value.
 * Output:           none
 * Returns:          none
 * Description:      Append one observe-only event while capacity remains
 *                   and always count the call for the event total.
 */
void recordEvent(const IBCS_FAULT_CALL_T &call, std::int32_t outcome)
{
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    if (gs_ibcsFaultState.eventCount < IBCS_FAULT_EVENT_CAPACITY)
    {
        ibcstest::IBCS_FAULT_EVENT_T &event =
            gs_ibcsFaultState.events[gs_ibcsFaultState.eventCount];
        event.clockNs = call.clockNs;
        event.threadId = call.threadId;
        event.sequence = call.sequence;
        event.socket = call.socket;
        event.value = call.value;
        event.detail = call.detail;
        event.outcome = outcome;
        event.symbol = call.symbol;
        event.injected = call.inject ? 1U : 0U;
        event.phase = call.phase;
    }
    ++gs_ibcsFaultState.eventCount;
}

/*
 * Function Name:    applyDelay
 * Input:            call - matched call whose rule may request a delay.
 * Output:           none
 * Returns:          none
 * Description:      Sleep for the rule delay before returning an injected
 *                   result so tests can model time spent in a wait slice.
 */
void applyDelay(const IBCS_FAULT_CALL_T &call) noexcept
{
    if (0U == call.delayMs)
    {
        return;
    }
    const std::uint64_t deadlineNs =
        steadyNowNs() +
        (static_cast<std::uint64_t>(call.delayMs) * IBCS_FAULT_NS_PER_MS);
    for (;;)
    {
        const std::uint64_t nowNs = steadyNowNs();
        if (nowNs >= deadlineNs)
        {
            break;
        }
        const std::uint64_t remainingNs = deadlineNs - nowNs;
        const std::uint32_t waitMs = static_cast<std::uint32_t>(
            (remainingNs + IBCS_FAULT_NS_PER_MS - 1U) / IBCS_FAULT_NS_PER_MS);
        std::this_thread::sleep_for(std::chrono::milliseconds(waitMs));
    }
}

/*
 * Function Name:    clearPollEvents
 * Input:            items - mutable poll item array;
 *                   nitems - number of poll items.
 * Output:           items - revents cleared when the array is valid.
 * Returns:          none
 * Description:      Match a real poll timeout by zeroing all revents fields.
 */
void clearPollEvents(zmq_pollitem_t *items, int nitems) noexcept
{
    if (nullptr == items)
    {
        return;
    }
    for (int index = 0; index < nitems; ++index)
    {
        items[index].revents = 0;
    }
}

/*
 * Function Name:    markPollReady
 * Input:            items - mutable poll item array;
 *                   nitems - number of poll items.
 * Output:           items - revents set to the requested event mask.
 * Returns:          none
 * Description:      Report spurious readiness without waiting on the real
 *                   socket so the caller must retry its operation.
 */
void markPollReady(zmq_pollitem_t *items, int nitems) noexcept
{
    if (nullptr == items)
    {
        return;
    }
    for (int index = 0; index < nitems; ++index)
    {
        items[index].revents = items[index].events;
    }
}

/*
 * Function Name:    injectPoll
 * Input:            call - matched poll call with mode and delay;
 *                   items - mutable poll item array;
 *                   nitems - number of poll items.
 * Output:           items - revents updated according to the mode.
 * Returns:          Injected poll return value.
 * Description:      Apply the configured delay and then return errno
 *                   failure, early zero or spurious readiness.
 */
std::int32_t injectPoll(const IBCS_FAULT_CALL_T &call, zmq_pollitem_t *items,
                        int nitems) noexcept
{
    applyDelay(call);
    if (ibcstest::IBCS_FAULT_INJECT_ERRNO == call.ruleMode)
    {
        clearPollEvents(items, nitems);
        return -1;
    }
    if (ibcstest::IBCS_FAULT_INJECT_POLL_ZERO == call.ruleMode)
    {
        clearPollEvents(items, nitems);
        return 0;
    }
    markPollReady(items, nitems);
    return (nitems > 0) ? nitems : 0;
}

/*
 * Function Name:    delayOnly
 * Input:            call - captured call data with injection decision.
 * Output:           none
 * Returns:          True when the rule delays a real pass-through call.
 * Description:      Identify the delayed pass-through mode that applies
 *                   the configured delay without replacing the real call.
 */
bool delayOnly(const IBCS_FAULT_CALL_T &call) noexcept
{
    return call.inject && (ibcstest::IBCS_FAULT_INJECT_DELAY == call.ruleMode);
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
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET, nullptr, -1, 0);
    if (call.inject && !delayOnly(call))
    {
        applyDelay(call);
        recordEvent(call, -1);
        errno = call.errorNumber;
        return nullptr;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    void *const handle = fn(context, type);
    const int savedErrno = errno;
    recordEvent(call, (nullptr != handle) ? 0 : -1);
    errno = savedErrno;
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
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT, socket,
                  static_cast<std::int64_t>(option),
                  static_cast<std::int64_t>(optionValue));
    if (call.inject && !delayOnly(call))
    {
        applyDelay(call);
        recordEvent(call, -1);
        errno = call.errorNumber;
        return -1;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    const int result = fn(socket, option, value, valueLen);
    const int savedErrno = errno;
    recordEvent(call, result);
    errno = savedErrno;
    return result;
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
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND, socket, -1, 0);
    if (call.inject && !delayOnly(call))
    {
        applyDelay(call);
        recordEvent(call, -1);
        errno = call.errorNumber;
        return -1;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    const int result = fn(socket, data, len, flags);
    const int savedErrno = errno;
    recordEvent(call, result);
    errno = savedErrno;
    return result;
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
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV, socket, -1, 0);
    if (call.inject && !delayOnly(call))
    {
        applyDelay(call);
        recordEvent(call, -1);
        errno = call.errorNumber;
        return -1;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    const int result = fn(message, socket, flags);
    const int savedErrno = errno;
    recordEvent(call, result);
    errno = savedErrno;
    return result;
}

extern "C" int zmq_connect(void *socket, const char *address)
{
    const IBCS_FAULT_CONNECT_FN_T fn =
        resolveReal("zmq_connect", gs_ibcsFaultState.connectFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return -1;
    }
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_CONNECT, socket, -1, 0);
    if (call.inject && !delayOnly(call))
    {
        applyDelay(call);
        recordEvent(call, -1);
        errno = call.errorNumber;
        return -1;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    const int result = fn(socket, address);
    const int savedErrno = errno;
    recordEvent(call, result);
    errno = savedErrno;
    return result;
}

extern "C" int zmq_poll(zmq_pollitem_t *items, int nitems, long timeout)
{
    const IBCS_FAULT_POLL_FN_T fn =
        resolveReal("zmq_poll", gs_ibcsFaultState.pollFn);
    if (nullptr == fn)
    {
        errno = ENOSYS;
        return -1;
    }

    const void *socket = nullptr;
    std::int64_t eventMask = 0;
    if ((nullptr != items) && (nitems > 0))
    {
        socket = items[0].socket;
        eventMask = static_cast<std::int64_t>(items[0].events);
    }
    const IBCS_FAULT_CALL_T call =
        beginCall(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL, socket,
                  static_cast<std::int64_t>(timeout), eventMask);
    if (call.inject && !delayOnly(call))
    {
        const std::int32_t outcome = injectPoll(call, items, nitems);
        recordEvent(call, outcome);
        if ((outcome < 0) &&
            (ibcstest::IBCS_FAULT_INJECT_ERRNO == call.ruleMode))
        {
            errno = call.errorNumber;
        }
        return outcome;
    }
    if (delayOnly(call))
    {
        applyDelay(call);
    }
    const int result = fn(items, nitems, timeout);
    const int savedErrno = errno;
    recordEvent(call, result);
    errno = savedErrno;
    return result;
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
        gs_ibcsFaultState.eventCount = 0U;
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
        (rule->mode > ibcstest::IBCS_FAULT_INJECT_DELAY) ||
        (rule->delayMs > IBCS_FAULT_MAX_DELAY_MS))
    {
        return false;
    }
    if (ibcstest::IBCS_FAULT_INJECT_DELAY == rule->mode)
    {
        if (0U == rule->delayMs)
        {
            return false;
        }
    }
    else if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL == rule->symbol)
    {
        if ((ibcstest::IBCS_FAULT_INJECT_ERRNO == rule->mode) &&
            (rule->errorNumber <= 0))
        {
            return false;
        }
    }
    else if ((ibcstest::IBCS_FAULT_INJECT_ERRNO != rule->mode) ||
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

extern "C" std::uint64_t ibcs_fault_event_count()
{
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    return gs_ibcsFaultState.eventCount;
}

extern "C" bool ibcs_fault_event_at(std::uint64_t index,
                                    ibcstest::IBCS_FAULT_EVENT_T *out)
{
    if (nullptr == out)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(gs_ibcsFaultState.mutex);
    if ((index >= gs_ibcsFaultState.eventCount) ||
        (index >= static_cast<std::uint64_t>(IBCS_FAULT_EVENT_CAPACITY)))
    {
        return false;
    }
    *out = gs_ibcsFaultState.events[index];
    return true;
}
