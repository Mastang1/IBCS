/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        budget.cpp
 * Author:      IBCS Team
 * Description: Integration tests for offline channels and single budgets.
 * History:     2026-12-23  T015  offline, EINTR, early-zero, spurious,
 *                                 zero, one millisecond and long slice.
 **********************************************************************/
/*
 * Tests run in a WSL test process launched with LD_PRELOAD of the test-only
 * ibcs_fault_shim library. The IBCS side consumes only the public C header
 * and shared library; the independent cppzmq peer provides live endpoints.
 * Every M1 entry records one monotonic timestamp and each intercepted poll
 * event records the requested timeout, so explicit clock arithmetic checks
 * that every wait stays inside the single entry deadline.
 */
#include <arpa/inet.h>
#include <dlfcn.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"
#include "support/fault_shim.hpp"
#include "support/peer_process.hpp"

#ifndef IBCS_PEER_PATH
#error "IBCS_PEER_PATH must point to the ibcs_peer executable"
#endif

namespace
{
/* Nominal budget for the offline and split single-budget scenarios. */
constexpr std::uint32_t IBCS_BUDGET_NORMAL_MS = 100U;
/* Injected send delay inside a 100 ms budget, leaving about 30 ms. */
constexpr std::uint32_t IBCS_BUDGET_SPLIT_DELAY_MS = 70U;
/* Nominal budget and first injected slice for the long-slice scenario. */
constexpr std::uint32_t IBCS_BUDGET_LONG_MS = 300U;
constexpr std::uint32_t IBCS_BUDGET_LONG_SLICE_MS = 250U;
/* Explicit zero budget in milliseconds. */
constexpr std::uint32_t IBCS_BUDGET_ZERO_MS = 0U;
/* Smallest positive budget in milliseconds. */
constexpr std::uint32_t IBCS_BUDGET_ONE_MS = 1U;
/* Generous setup budgets for loopback connection, warm-up and follow-up. */
constexpr std::uint32_t IBCS_BUDGET_SETUP_MS = 2000U;
/* Finite budget for peer observation reads and child exit. */
constexpr std::uint32_t IBCS_BUDGET_PEER_MS = 2000U;
/* Short bounded read confirming no extra peer observation remains. */
constexpr std::uint32_t IBCS_BUDGET_SHORT_READ_MS = 100U;
/* Bounded attempts when allocating a fresh loopback port. */
constexpr std::uint32_t IBCS_BUDGET_PORT_ATTEMPTS = 16U;
/* Largest TCP port number accepted by loopback endpoint parsing. */
constexpr std::uint32_t IBCS_BUDGET_PORT_LIMIT = 65535U;
/* Decimal base used to assemble the endpoint port number. */
constexpr std::uint32_t IBCS_BUDGET_DECIMAL_BASE = 10U;
/* Preset length verifying that failed operations clear length slots. */
constexpr std::uint32_t IBCS_BUDGET_PRESET_LEN = 99U;
/* Receive storage size for reply and sentinel checks. */
constexpr std::uint32_t IBCS_BUDGET_BUFFER_BYTES = 8U;
/* Sentinel byte verifying untouched output storage. */
constexpr std::uint8_t IBCS_BUDGET_SENTINEL = 0xA5U;
/* Nanoseconds per millisecond for explicit clock arithmetic. */
constexpr std::uint64_t IBCS_BUDGET_NS_PER_MS = 1000000ULL;
/* Tolerance for millisecond rounding and shim entry overhead. */
constexpr std::uint64_t IBCS_BUDGET_WAIT_SLACK_NS = 10000000ULL;
/* Tolerance before a wait shorter than nominal is treated as early. */
constexpr std::uint64_t IBCS_BUDGET_EARLY_SLACK_NS = 10000000ULL;
/* Upper scheduling tolerance above the nominal budget. */
constexpr std::uint64_t IBCS_BUDGET_LATE_SLACK_NS = 100000000ULL;
/* Upper bound for zero-budget and one-millisecond immediate operations. */
constexpr std::uint64_t IBCS_BUDGET_IMMEDIATE_MAX_NS = 50000000ULL;
/* Lower elapsed bound for the one-millisecond rounding check. */
constexpr std::uint64_t IBCS_BUDGET_ONE_MS_MIN_NS = 500000ULL;
/* Tolerance for requested wait milliseconds around the expected value. */
constexpr std::int64_t IBCS_BUDGET_WAIT_TOLERANCE_MS = 10;
/* Fixed libzmq v4.3.5 option number for ZMQ_IMMEDIATE. */
constexpr std::int64_t IBCS_BUDGET_ZMQ_IMMEDIATE_OPTION = 39;
/* Enabled value written for ZMQ_IMMEDIATE on the request client. */
constexpr std::int64_t IBCS_BUDGET_ZMQ_IMMEDIATE_VALUE = 1;
/* Path of the independently built cppzmq peer executable. */
constexpr char IBCS_BUDGET_PEER_PATH[] = IBCS_PEER_PATH;

/* Four-byte identifier vectors containing embedded zero bytes. */
using IBCS_BUDGET_ID_T = std::array<std::uint8_t, 4U>;
/* Observed or expected payload bytes. */
using IBCS_BUDGET_BYTES_T = std::vector<std::uint8_t>;

/* Request and reply identifier vectors used across the budget cases. */
constexpr IBCS_BUDGET_ID_T IBCS_BUDGET_ID_A{0xA1U, 0x00U, 0x11U, 0xA2U};
constexpr IBCS_BUDGET_ID_T IBCS_BUDGET_ID_B{0xB1U, 0x00U, 0x22U, 0xB2U};
constexpr IBCS_BUDGET_ID_T IBCS_BUDGET_ID_C{0xC1U, 0x00U, 0x33U, 0xC2U};

/* Function pointers resolved from the preloaded fault shim at runtime. */
struct IBCS_BUDGET_API_T
{
    void (*resetOp)() = nullptr; /* Clear all state. */
    bool (*armOp)(const ibcstest::IBCS_FAULT_RULE_T *) = nullptr;
    void (*setPhaseOp)(std::uint32_t) = nullptr;           /* Set phase. */
    std::uint64_t (*currentThreadOp)() = nullptr;          /* Thread id. */
    void *(*lastSocketOp)() = nullptr;                     /* Last socket. */
    std::uint64_t (*callCountOp)(std::uint32_t) = nullptr; /* Calls. */
    std::uint64_t (*hitCountOp)() = nullptr;               /* Injected hits. */
    bool (*lastHitOp)(ibcstest::IBCS_FAULT_HIT_T *) = nullptr;
    std::uint64_t (*eventCountOp)() = nullptr; /* Logged calls. */
    bool (*eventAtOp)(std::uint64_t, ibcstest::IBCS_FAULT_EVENT_T *) = nullptr;
};

/* M1 entry window with explicit monotonic deadline arithmetic. */
struct IBCS_BUDGET_WINDOW_T
{
    std::uint64_t entryNs;    /* Monotonic time before the M1 call. */
    std::uint64_t finishNs;   /* Monotonic time after the M1 call. */
    std::uint64_t deadlineNs; /* Saturated entry plus requested budget. */
    std::uint32_t budgetMs;   /* Requested budget in milliseconds. */
};

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical tcp://127.0.0.1:<port> text, or empty text
 *                   when no ephemeral loopback port was obtained.
 * Description:      Ask the OS for a loopback TCP port, release the
 *                   temporary socket and format the endpoint text.
 */
std::string allocateLoopbackEndpoint()
{
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0)
    {
        return std::string();
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(0);
    if (::bind(socketFd, reinterpret_cast<sockaddr *>(&address),
               sizeof(address)) != 0)
    {
        static_cast<void>(::close(socketFd));
        return std::string();
    }

    sockaddr_in assigned{};
    socklen_t assignedLength = sizeof(assigned);
    if (::getsockname(socketFd, reinterpret_cast<sockaddr *>(&assigned),
                      &assignedLength) != 0)
    {
        static_cast<void>(::close(socketFd));
        return std::string();
    }

    const std::uint16_t selectedPort = ntohs(assigned.sin_port);
    if ((::close(socketFd) != 0) || (0U == selectedPort))
    {
        return std::string();
    }
    return std::string("tcp://127.0.0.1:") + std::to_string(selectedPort);
}

/*
 * Function Name:    steadyNowNs
 * Input:            none
 * Output:           none
 * Returns:          Current steady_clock value in nanoseconds.
 * Description:      Read the monotonic clock used for explicit budget
 *                   windows in the same domain as the shim call events.
 */
std::uint64_t steadyNowNs()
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
 * Function Name:    msToNs
 * Input:            valueMs - milliseconds to convert.
 * Output:           none
 * Returns:          Nanoseconds in unsigned 64-bit form.
 * Description:      Convert positive millisecond budgets to nanoseconds.
 */
std::uint64_t msToNs(std::uint32_t valueMs) noexcept
{
    return static_cast<std::uint64_t>(valueMs) * IBCS_BUDGET_NS_PER_MS;
}

/*
 * Function Name:    saturatingAddNs
 * Input:            baseNs - starting nanosecond timestamp;
 *                   deltaNs - non-negative increment in nanoseconds.
 * Output:           none
 * Returns:          Saturated sum without unsigned wrap.
 * Description:      Compute an explicit deadline as entry time plus budget.
 */
std::uint64_t saturatingAddNs(std::uint64_t baseNs,
                              std::uint64_t deltaNs) noexcept
{
    if (baseNs > (std::numeric_limits<std::uint64_t>::max() - deltaNs))
    {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return baseNs + deltaNs;
}

/*
 * Function Name:    beginWindow
 * Input:            budgetMs - requested M1 timeout budget.
 * Output:           none
 * Returns:          Window holding entry time and explicit deadline.
 * Description:      Record the M1 call entry timestamp and compute the
 *                   saturated deadline explicitly without product logging.
 */
IBCS_BUDGET_WINDOW_T beginWindow(std::uint32_t budgetMs)
{
    IBCS_BUDGET_WINDOW_T window = {};
    window.entryNs = steadyNowNs();
    window.finishNs = window.entryNs;
    window.budgetMs = budgetMs;
    window.deadlineNs = saturatingAddNs(window.entryNs, msToNs(budgetMs));
    return window;
}

/*
 * Function Name:    endWindow
 * Input:            none
 * Output:           window - receives the M1 call finish timestamp.
 * Returns:          none
 * Description:      Record the monotonic timestamp right after M1 returns.
 */
void endWindow(IBCS_BUDGET_WINDOW_T &window)
{
    window.finishNs = steadyNowNs();
}

/*
 * Function Name:    toBytes
 * Input:            id - four-byte identifier vector.
 * Output:           none
 * Returns:          Vector containing the same bytes.
 * Description:      Convert a fixed test identifier into a payload vector
 *                   for peer and reply comparisons.
 */
IBCS_BUDGET_BYTES_T toBytes(const IBCS_BUDGET_ID_T &id)
{
    return IBCS_BUDGET_BYTES_T(id.begin(), id.end());
}

/*
 * Function Name:    resolveSymbol
 * Input:            name - exported shim control symbol name;
 *                   out - destination function pointer.
 * Output:           out - resolved pointer on success.
 * Returns:          True when the symbol was found in the process.
 * Description:      Resolve one preloaded shim function through dlsym
 *                   without linking the shim into the test executable.
 */
template <typename Fn>
bool resolveSymbol(const char *name, Fn &out) noexcept
{
    void *const symbol = ::dlsym(RTLD_DEFAULT, name);
    if (nullptr == symbol)
    {
        return false;
    }
    static_assert(sizeof(Fn) == sizeof(void *),
                  "function pointer size mismatch");
    std::memcpy(&out, &symbol, sizeof(out));
    return true;
}

/*
 * Function Name:    resolveFaultApi
 * Input:            none
 * Output:           api - resolved control functions.
 * Returns:          True when the shim is preloaded and all symbols exist.
 * Description:      Resolve every shim control entry point used by the
 *                   budget cases; leave api empty when a symbol is missing.
 */
bool resolveFaultApi(IBCS_BUDGET_API_T &api)
{
    api = {};
    const bool resolved =
        resolveSymbol("ibcs_fault_reset", api.resetOp) &&
        resolveSymbol("ibcs_fault_arm", api.armOp) &&
        resolveSymbol("ibcs_fault_set_phase", api.setPhaseOp) &&
        resolveSymbol("ibcs_fault_current_thread", api.currentThreadOp) &&
        resolveSymbol("ibcs_fault_last_socket", api.lastSocketOp) &&
        resolveSymbol("ibcs_fault_call_count", api.callCountOp) &&
        resolveSymbol("ibcs_fault_hit_count", api.hitCountOp) &&
        resolveSymbol("ibcs_fault_last_hit", api.lastHitOp) &&
        resolveSymbol("ibcs_fault_event_count", api.eventCountOp) &&
        resolveSymbol("ibcs_fault_event_at", api.eventAtOp);
    if (!resolved)
    {
        api = {};
    }
    return resolved;
}

/*
 * Function Name:    IBCS_BUDGET_SCOPE_T
 * Input:            api - resolved shim control functions.
 * Output:           none
 * Returns:          none
 * Description:      Reset shim state before and after one test so a
 *                   failed assertion cannot leak an armed fault rule.
 */
class IBCS_BUDGET_SCOPE_T
{
public:
    explicit IBCS_BUDGET_SCOPE_T(IBCS_BUDGET_API_T &api) : apiRef(api)
    {
        apiRef.resetOp();
    }

    ~IBCS_BUDGET_SCOPE_T()
    {
        apiRef.resetOp();
    }

    IBCS_BUDGET_SCOPE_T(const IBCS_BUDGET_SCOPE_T &) = delete;
    IBCS_BUDGET_SCOPE_T &operator=(const IBCS_BUDGET_SCOPE_T &) = delete;

private:
    IBCS_BUDGET_API_T &apiRef; /* Shim control used for reset. */
};

/*
 * Function Name:    makeRule
 * Input:            symbol - intercepted symbol identifier;
 *                   phase - required operation phase;
 *                   threadId - required target thread;
 *                   sequence - required per-symbol call ordinal;
 *                   socket - target socket or nullptr for any;
 *                   errorNumber - errno returned for ERRNO mode;
 *                   mode - injection result mode;
 *                   delayMs - delay before returning the injection.
 * Output:           none
 * Returns:          Initialized one-shot fault rule.
 * Description:      Build a complete shim rule for one budget scenario.
 */
ibcstest::IBCS_FAULT_RULE_T makeRule(std::uint32_t symbol, std::uint32_t phase,
                                     std::uint64_t threadId,
                                     std::uint64_t sequence, const void *socket,
                                     std::int32_t errorNumber,
                                     std::uint32_t mode, std::uint32_t delayMs)
{
    ibcstest::IBCS_FAULT_RULE_T rule = {};
    rule.threadId = threadId;
    rule.sequence = sequence;
    rule.socket = socket;
    rule.symbol = symbol;
    rule.phase = phase;
    rule.errorNumber = errorNumber;
    rule.mode = mode;
    rule.delayMs = delayMs;
    return rule;
}

/*
 * Function Name:    collectEvents
 * Input:            api - resolved shim control functions.
 * Output:           none
 * Returns:          All retained call events in call order.
 * Description:      Copy the observe-only event log into test storage for
 *                   explicit timing and wait budget checks.
 */
std::vector<ibcstest::IBCS_FAULT_EVENT_T> collectEvents(IBCS_BUDGET_API_T &api)
{
    std::vector<ibcstest::IBCS_FAULT_EVENT_T> events;
    const std::uint64_t count = api.eventCountOp();
    events.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t index = 0U; index < count; ++index)
    {
        ibcstest::IBCS_FAULT_EVENT_T event = {};
        if (!api.eventAtOp(index, &event))
        {
            break;
        }
        events.push_back(event);
    }
    return events;
}

/*
 * Function Name:    filterEvents
 * Input:            events - logged call events;
 *                   symbol - intercepted symbol identifier to retain.
 * Output:           none
 * Returns:          Events for the requested symbol in call order.
 * Description:      Select the send, receive or poll events of one case.
 */
std::vector<ibcstest::IBCS_FAULT_EVENT_T> filterEvents(
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &events,
    std::uint32_t symbol)
{
    std::vector<ibcstest::IBCS_FAULT_EVENT_T> selected;
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : events)
    {
        if (event.symbol == symbol)
        {
            selected.push_back(event);
        }
    }
    return selected;
}

/*
 * Function Name:    expectWaitMsNear
 * Input:            actualMs - requested poll timeout from an event;
 *                   expectedMs - nominal remaining budget in milliseconds;
 *                   toleranceMs - allowed absolute difference.
 * Output:           none
 * Returns:          none
 * Description:      Check a requested wait against the expected remaining
 *                   budget within scheduling and rounding tolerance.
 */
void expectWaitMsNear(std::int64_t actualMs, std::uint32_t expectedMs,
                      std::int64_t toleranceMs)
{
    const std::int64_t expected = static_cast<std::int64_t>(expectedMs);
    EXPECT_GE(actualMs, expected - toleranceMs);
    EXPECT_LE(actualMs, expected + toleranceMs);
}

/*
 * Function Name:    expectWaitMsAtMost
 * Input:            actualMs - requested poll timeout from an event;
 *                   nominalMs - nominal remaining budget in milliseconds;
 *                   toleranceMs - allowed difference above nominal.
 * Output:           none
 * Returns:          none
 * Description:      Check a delayed-stage wait is positive and does not
 *                   revert to a fresh full budget; a late injected slice
 *                   may only shorten the remaining wait.
 */
void expectWaitMsAtMost(std::int64_t actualMs, std::uint32_t nominalMs,
                        std::int64_t toleranceMs)
{
    const std::int64_t upper =
        static_cast<std::int64_t>(nominalMs) + toleranceMs;
    EXPECT_GE(actualMs, 1);
    EXPECT_LE(actualMs, upper);
}

/*
 * Function Name:    expectPollsWithinDeadline
 * Input:            window - M1 entry deadline window;
 *                   polls - poll events recorded inside the window.
 * Output:           none
 * Returns:          none
 * Description:      Verify every requested wait is positive, fits the
 *                   remaining budget and ends at or before the original
 *                   entry deadline plus rounding slack.
 */
void expectPollsWithinDeadline(
    const IBCS_BUDGET_WINDOW_T &window,
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &polls)
{
    const std::uint64_t limitNs =
        saturatingAddNs(window.deadlineNs, IBCS_BUDGET_WAIT_SLACK_NS);
    for (const ibcstest::IBCS_FAULT_EVENT_T &poll : polls)
    {
        EXPECT_GT(poll.value, 0);
        EXPECT_LE(poll.value, static_cast<std::int64_t>(window.budgetMs));
        EXPECT_GE(poll.clockNs, window.entryNs);
        if (poll.value > 0)
        {
            const std::uint64_t waitNs =
                static_cast<std::uint64_t>(poll.value) * IBCS_BUDGET_NS_PER_MS;
            const std::uint64_t waitDeadlineNs =
                saturatingAddNs(poll.clockNs, waitNs);
            EXPECT_LE(waitDeadlineNs, limitNs);
        }
    }
}

/*
 * Function Name:    expectElapsedWindow
 * Input:            window - completed M1 call window.
 * Output:           none
 * Returns:          none
 * Description:      Check the real elapsed time was not shorter than the
 *                   budget and stayed within the upper scheduling slack.
 */
void expectElapsedWindow(const IBCS_BUDGET_WINDOW_T &window)
{
    ASSERT_GE(window.finishNs, window.entryNs);
    const std::uint64_t elapsedNs = window.finishNs - window.entryNs;
    const std::uint64_t budgetNs = msToNs(window.budgetMs);
    const std::uint64_t lowerNs = (budgetNs > IBCS_BUDGET_EARLY_SLACK_NS)
                                      ? (budgetNs - IBCS_BUDGET_EARLY_SLACK_NS)
                                      : 0U;
    EXPECT_GE(elapsedNs, lowerNs);
    EXPECT_LE(elapsedNs, budgetNs + IBCS_BUDGET_LATE_SLACK_NS);
}

/*
 * Function Name:    expectHit
 * Input:            hit - recorded shim hit;
 *                   rule - rule that was armed;
 *                   socket - expected socket handle;
 *                   hitCount - expected cumulative hit count.
 * Output:           none
 * Returns:          none
 * Description:      Verify process, thread, phase, symbol, ordinal, socket,
 *                   errno, mode and hit count recorded for one injection.
 */
void expectHit(const ibcstest::IBCS_FAULT_HIT_T &hit,
               const ibcstest::IBCS_FAULT_RULE_T &rule, const void *socket,
               std::uint64_t hitCount)
{
    EXPECT_EQ(hit.processId, static_cast<std::int64_t>(::getpid()));
    EXPECT_EQ(hit.threadId, rule.threadId);
    EXPECT_EQ(hit.phase, rule.phase);
    EXPECT_EQ(hit.symbol, rule.symbol);
    EXPECT_EQ(hit.sequence, rule.sequence);
    EXPECT_EQ(hit.socket, socket);
    EXPECT_EQ(hit.errorNumber, rule.errorNumber);
    EXPECT_EQ(hit.mode, rule.mode);
    EXPECT_EQ(hit.hitCount, hitCount);
}

/*
 * Function Name:    expectImmediateBeforeConnect
 * Input:            api - resolved shim control;
 *                   socket - request-client socket created by open.
 * Output:           none
 * Returns:          none
 * Description:      Confirm ZMQ_IMMEDIATE=1 was set on the REQ socket
 *                   before zmq_connect ran for that same socket.
 */
void expectImmediateBeforeConnect(IBCS_BUDGET_API_T &api, void *socket)
{
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    bool foundImmediate = false;
    bool foundConnect = false;
    std::uint64_t immediateIndex = 0U;
    std::uint64_t connectIndex = 0U;
    for (std::size_t index = 0U; index < events.size(); ++index)
    {
        const ibcstest::IBCS_FAULT_EVENT_T &event = events[index];
        if (event.socket != socket)
        {
            continue;
        }
        if ((!foundImmediate) &&
            (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT == event.symbol) &&
            (IBCS_BUDGET_ZMQ_IMMEDIATE_OPTION == event.value) &&
            (IBCS_BUDGET_ZMQ_IMMEDIATE_VALUE == event.detail))
        {
            foundImmediate = true;
            immediateIndex = static_cast<std::uint64_t>(index);
        }
        if ((!foundConnect) &&
            (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_CONNECT == event.symbol))
        {
            foundConnect = true;
            connectIndex = static_cast<std::uint64_t>(index);
        }
    }
    EXPECT_TRUE(foundImmediate);
    EXPECT_TRUE(foundConnect);
    if (foundImmediate && foundConnect)
    {
        EXPECT_LT(immediateIndex, connectIndex);
        EXPECT_LE(events[immediateIndex].clockNs, events[connectIndex].clockNs);
    }
}

/*
 * Function Name:    printTiming
 * Input:            label - scenario name for the evidence log;
 *                   window - completed M1 call window;
 *                   events - logged call events for the scenario.
 * Output:           none
 * Returns:          none
 * Description:      Print entry-to-return elapsed time, scheduling
 *                   deviation, every requested wait with its start offset,
 *                   and send/receive/wait event offsets and outcomes so the
 *                   M1 entry, stages and real jitter stay in test output.
 */
void printTiming(const char *label, const IBCS_BUDGET_WINDOW_T &window,
                 const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &events)
{
    const std::uint64_t elapsedNs = window.finishNs - window.entryNs;
    const std::int64_t deviationNs =
        static_cast<std::int64_t>(elapsedNs) -
        static_cast<std::int64_t>(msToNs(window.budgetMs));
    std::cout << "[budget] " << label << " budget_ms=" << window.budgetMs
              << " elapsed_us=" << (elapsedNs / 1000U)
              << " deviation_us=" << (deviationNs / 1000) << " waits=";
    bool first = true;
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : events)
    {
        if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL != event.symbol)
        {
            continue;
        }
        if (!first)
        {
            std::cout << ",";
        }
        const std::uint64_t startOffsetNs =
            (event.clockNs >= window.entryNs) ? (event.clockNs - window.entryNs)
                                              : 0U;
        std::cout << event.value << "ms@" << (startOffsetNs / 1000U) << "us";
        if (0U != event.injected)
        {
            std::cout << "*";
        }
        first = false;
    }
    std::cout << "\n[budget] " << label << " events=";
    bool firstEvent = true;
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : events)
    {
        const char *name = nullptr;
        if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND == event.symbol)
        {
            name = "send";
        }
        else if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV == event.symbol)
        {
            name = "recv";
        }
        else if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL == event.symbol)
        {
            name = "wait";
        }
        else
        {
            continue;
        }
        if (!firstEvent)
        {
            std::cout << ",";
        }
        const std::uint64_t offsetNs = (event.clockNs >= window.entryNs)
                                           ? (event.clockNs - window.entryNs)
                                           : 0U;
        std::cout << name << "@" << (offsetNs / 1000U)
                  << "us=" << event.outcome;
        if (0U != event.injected)
        {
            std::cout << "*";
        }
        if (ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL == event.symbol)
        {
            std::cout << "(" << event.value << "ms)";
        }
        firstEvent = false;
    }
    std::cout << "\n";
}

/*
 * Function Name:    hasOutcome
 * Input:            events - selected events;
 *                   outcome - expected outcome value.
 * Output:           none
 * Returns:          True when at least one event has the outcome.
 * Description:      Check whether a send attempt was accepted by libzmq.
 */
bool hasOutcome(const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &events,
                std::int32_t outcome)
{
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : events)
    {
        if (event.outcome == outcome)
        {
            return true;
        }
    }
    return false;
}

/*
 * Function Name:    parseLoopbackPort
 * Input:            uri - canonical tcp://127.0.0.1:<port> endpoint text.
 * Output:           none
 * Returns:          Port number, or zero when the text is malformed.
 * Description:      Extract the decimal port from a loopback endpoint so
 *                   the fixture can wait until the peer is listening.
 */
std::uint16_t parseLoopbackPort(const std::string &uri)
{
    const std::size_t colon = uri.rfind(':');
    if ((std::string::npos == colon) || ((colon + 1U) >= uri.size()))
    {
        return 0U;
    }
    std::uint32_t port = 0U;
    for (std::size_t index = colon + 1U; index < uri.size(); ++index)
    {
        const char digit = uri[index];
        if ((digit < '0') || (digit > '9'))
        {
            return 0U;
        }
        port = (port * IBCS_BUDGET_DECIMAL_BASE) +
               static_cast<std::uint32_t>(digit - '0');
        if (port > IBCS_BUDGET_PORT_LIMIT)
        {
            return 0U;
        }
    }
    return static_cast<std::uint16_t>(port);
}

/*
 * Function Name:    waitForListener
 * Input:            uri - canonical loopback endpoint text;
 *                   timeoutMs - finite wait budget for the peer bind.
 * Output:           none
 * Returns:          True once a TCP connect to the endpoint succeeds.
 * Description:      Probe the endpoint with a short-lived TCP connection
 *                   so tests do not race peer startup against libzmq's
 *                   reconnect interval before opening the IBCS client.
 */
bool waitForListener(const std::string &uri, std::uint32_t timeoutMs)
{
    const std::uint16_t port = parseLoopbackPort(uri);
    if (0U == port)
    {
        return false;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    const std::uint64_t deadlineNs =
        saturatingAddNs(steadyNowNs(), msToNs(timeoutMs));
    while (steadyNowNs() < deadlineNs)
    {
        const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (socketFd < 0)
        {
            return false;
        }
        const int result = ::connect(
            socketFd, reinterpret_cast<sockaddr *>(&address), sizeof(address));
        static_cast<void>(::close(socketFd));
        if (0 == result)
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

/*
 * Function Name:    openStreamRxWithIdlePeer
 * Input:            api - resolved shim control.
 * Output:           peer - running independent push peer;
 *                   receiver - opened STREAM_RX handle on success;
 *                   socket - socket created for the receiver.
 * Returns:          True when peer and receiver were prepared.
 * Description:      Start a PUSH peer that sends nothing and open a
 *                   STREAM_RX channel on the same fresh endpoint so receive
 *                   waits can be exercised without connection timing noise.
 */
bool openStreamRxWithIdlePeer(IBCS_BUDGET_API_T &api,
                              ibcstest::IBCS_PEER_PROCESS_T &peer,
                              IBCS_CHANNEL_T *&receiver, void *&socket)
{
    receiver = nullptr;
    socket = nullptr;
    for (std::uint32_t attempt = 0U; attempt < IBCS_BUDGET_PORT_ATTEMPTS;
         ++attempt)
    {
        const std::string uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            continue;
        }
        if (!peer.start(IBCS_BUDGET_PEER_PATH, "push", uri, "inject"))
        {
            continue;
        }
        if (!waitForListener(uri, IBCS_BUDGET_SETUP_MS))
        {
            peer.stop();
            continue;
        }
        const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        const IBCS_STATUS_E status = ibcsOpen(&receiver, &options);
        if (IBCS_OK == status)
        {
            socket = api.lastSocketOp();
            if (nullptr != socket)
            {
                return true;
            }
            static_cast<void>(ibcsClose(&receiver));
            return false;
        }
        peer.stop();
    }
    return false;
}

/*
 * Function Name:    stopPeerCleanly
 * Input:            peer - running independent peer process.
 * Output:           none
 * Returns:          none
 * Description:      Close peer stdin and wait for a clean exit code zero.
 */
void stopPeerCleanly(ibcstest::IBCS_PEER_PROCESS_T &peer)
{
    peer.closeInput();
    std::int32_t exitCode = -1;
    ASSERT_TRUE(peer.waitExit(exitCode, IBCS_BUDGET_PEER_MS));
    EXPECT_EQ(exitCode, 0);
}

}  // namespace

/* Offline call times out uncommitted; a later REP sees only request B. */
TEST(Budget, Offline)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);

    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    void *const clientSocket = api.lastSocketOp();
    ASSERT_NE(clientSocket, nullptr);
    expectImmediateBeforeConnect(api, clientSocket);

    /* Call A before any REP exists: send must wait and never commit. */
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
    const IBCS_INPUT_T requestView = {
        IBCS_BUDGET_ID_A.data(),
        static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rc =
        ibcsCall(client, &requestView, &replyView, IBCS_BUDGET_NORMAL_MS);
    replyLen = replyView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> eventsA =
        collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> pollsA =
        filterEvents(eventsA, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
    EXPECT_GE(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND), 1U);
    ASSERT_FALSE(pollsA.empty());
    expectWaitMsNear(pollsA.front().value, IBCS_BUDGET_NORMAL_MS,
                     IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, pollsA);
    expectElapsedWindow(window);
    ASSERT_GE(eventsA.size(), 2U);
    EXPECT_EQ(eventsA[0].symbol, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);
    EXPECT_LT(eventsA[0].outcome, 0);
    EXPECT_EQ(eventsA[1].symbol, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);
    printTiming("Offline", window, eventsA);

    /* Start REP after the timeout; new call B must be the only request. */
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_BUDGET_PEER_PATH, "rep", uri, "echo"));
    ASSERT_TRUE(waitForListener(uri, IBCS_BUDGET_SETUP_MS));
    buffer.fill(IBCS_BUDGET_SENTINEL);
    replyLen = IBCS_BUDGET_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {
        IBCS_BUDGET_ID_B.data(),
        static_cast<std::uint32_t>(IBCS_BUDGET_ID_B.size())};
    IBCS_OUTPUT_T replyView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcB =
        ibcsCall(client, &requestView2, &replyView2, IBCS_BUDGET_SETUP_MS);
    replyLen = replyView2.len;
    ASSERT_EQ(rcB, IBCS_OK);
    ASSERT_LE(replyLen, buffer.size());
    const IBCS_BUDGET_BYTES_T idB = toBytes(IBCS_BUDGET_ID_B);
    const IBCS_BUDGET_BYTES_T replyB(buffer.begin(), buffer.begin() + replyLen);
    EXPECT_EQ(replyLen, static_cast<std::uint32_t>(idB.size()));
    EXPECT_EQ(replyB, idB);

    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_BUDGET_PEER_MS));
    std::uint32_t receivedBeforeB = 0U;
    if (observation.payload != idB)
    {
        receivedBeforeB = 1U;
    }
    EXPECT_EQ(receivedBeforeB, 0U);
    EXPECT_FALSE(observation.more);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
    EXPECT_GE(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 1U);
    EXPECT_EQ(api.hitCountOp(), 0U);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    stopPeerCleanly(peer);
    ibcstest::IBCS_PEER_OBSERVATION_T extra{};
    EXPECT_FALSE(peer.readObservation(extra, IBCS_BUDGET_SHORT_READ_MS));
}

/* Positive-budget poll EINTR retries with the remaining budget only. */
TEST(Budget, Eintr)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    void *const clientSocket = api.lastSocketOp();
    ASSERT_NE(clientSocket, nullptr);

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL, ibcstest::IBCS_FAULT_PHASE_CALL,
        threadId, 1U, clientSocket, EINTR, ibcstest::IBCS_FAULT_INJECT_ERRNO,
        IBCS_BUDGET_SPLIT_DELAY_MS);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
    const IBCS_INPUT_T requestView = {
        IBCS_BUDGET_ID_A.data(),
        static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rc =
        ibcsCall(client, &requestView, &replyView, IBCS_BUDGET_NORMAL_MS);
    replyLen = replyView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, clientSocket, 1U);
    ASSERT_EQ(polls.size(), 2U);
    EXPECT_EQ(polls[0].injected, 1U);
    EXPECT_EQ(polls[0].outcome, -1);
    expectWaitMsNear(polls[0].value, IBCS_BUDGET_NORMAL_MS,
                     IBCS_BUDGET_WAIT_TOLERANCE_MS);
    EXPECT_EQ(polls[1].injected, 0U);
    expectWaitMsAtMost(polls[1].value,
                       IBCS_BUDGET_NORMAL_MS - IBCS_BUDGET_SPLIT_DELAY_MS,
                       IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
    printTiming("Eintr", window, events);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
}

/* Poll early zero returns to the same deadline instead of ending early. */
TEST(Budget, EarlyZero)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    IBCS_CHANNEL_T *receiver = nullptr;
    void *socket = nullptr;
    ASSERT_TRUE(openStreamRxWithIdlePeer(api, peer, receiver, socket));

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_RECV);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL, ibcstest::IBCS_FAULT_PHASE_RECV,
        threadId, 1U, socket, 0, ibcstest::IBCS_FAULT_INJECT_POLL_ZERO,
        IBCS_BUDGET_SPLIT_DELAY_MS);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t actualLen = IBCS_BUDGET_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    const IBCS_STATUS_E rc =
        ibcsRecv(receiver, &outputView, IBCS_BUDGET_NORMAL_MS);
    actualLen = outputView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, socket, 1U);
    ASSERT_EQ(polls.size(), 2U);
    EXPECT_EQ(polls[0].injected, 1U);
    EXPECT_EQ(polls[0].outcome, 0);
    expectWaitMsNear(polls[0].value, IBCS_BUDGET_NORMAL_MS,
                     IBCS_BUDGET_WAIT_TOLERANCE_MS);
    EXPECT_EQ(polls[1].injected, 0U);
    expectWaitMsAtMost(polls[1].value,
                       IBCS_BUDGET_NORMAL_MS - IBCS_BUDGET_SPLIT_DELAY_MS,
                       IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 1U);
    printTiming("EarlyZero", window, events);

    EXPECT_EQ(ibcsClose(&receiver), IBCS_OK);
    EXPECT_EQ(receiver, nullptr);
    stopPeerCleanly(peer);
}

/* Spurious poll readiness retries the receive under the same deadline. */
TEST(Budget, Spurious)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    IBCS_CHANNEL_T *receiver = nullptr;
    void *socket = nullptr;
    ASSERT_TRUE(openStreamRxWithIdlePeer(api, peer, receiver, socket));

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_RECV);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL, ibcstest::IBCS_FAULT_PHASE_RECV,
        threadId, 1U, socket, 0, ibcstest::IBCS_FAULT_INJECT_POLL_READY, 0U);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t actualLen = IBCS_BUDGET_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    const IBCS_STATUS_E rc =
        ibcsRecv(receiver, &outputView, IBCS_BUDGET_NORMAL_MS);
    actualLen = outputView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, socket, 1U);
    ASSERT_EQ(polls.size(), 2U);
    EXPECT_EQ(polls[0].injected, 1U);
    EXPECT_GT(polls[0].outcome, 0);
    EXPECT_EQ(polls[1].injected, 0U);
    expectWaitMsNear(polls[1].value, IBCS_BUDGET_NORMAL_MS,
                     IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 2U);
    printTiming("Spurious", window, events);

    EXPECT_EQ(ibcsClose(&receiver), IBCS_OK);
    EXPECT_EQ(receiver, nullptr);
    stopPeerCleanly(peer);
}

/* Send stage consumes 70 ms; receive may only use the remaining budget. */
TEST(Budget, Split)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_BUDGET_PEER_PATH, "rep", uri, "capture"));
    ASSERT_TRUE(waitForListener(uri, IBCS_BUDGET_SETUP_MS));
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    void *const clientSocket = api.lastSocketOp();
    ASSERT_NE(clientSocket, nullptr);

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND, ibcstest::IBCS_FAULT_PHASE_CALL,
        threadId, 1U, clientSocket, EAGAIN, ibcstest::IBCS_FAULT_INJECT_ERRNO,
        IBCS_BUDGET_SPLIT_DELAY_MS);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
    const IBCS_INPUT_T requestView = {
        IBCS_BUDGET_ID_A.data(),
        static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rc =
        ibcsCall(client, &requestView, &replyView, IBCS_BUDGET_NORMAL_MS);
    replyLen = replyView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> sends =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> recvs =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, clientSocket, 1U);
    ASSERT_EQ(polls.size(), 2U);
    EXPECT_EQ(polls[0].injected, 0U);
    expectWaitMsAtMost(polls[0].value,
                       IBCS_BUDGET_NORMAL_MS - IBCS_BUDGET_SPLIT_DELAY_MS,
                       IBCS_BUDGET_WAIT_TOLERANCE_MS);
    EXPECT_EQ(polls[1].injected, 0U);
    expectWaitMsAtMost(polls[1].value,
                       IBCS_BUDGET_NORMAL_MS - IBCS_BUDGET_SPLIT_DELAY_MS,
                       IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    ASSERT_GE(sends.size(), 2U);
    EXPECT_EQ(sends[0].injected, 1U);
    EXPECT_EQ(sends[0].outcome, -1);
    EXPECT_TRUE(
        hasOutcome(sends, static_cast<std::int32_t>(IBCS_BUDGET_ID_A.size())));
    EXPECT_GE(recvs.size(), 1U);
    printTiming("Split", window, events);

    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_BUDGET_PEER_MS));
    EXPECT_EQ(observation.payload, toBytes(IBCS_BUDGET_ID_A));
    EXPECT_FALSE(observation.more);
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    stopPeerCleanly(peer);
}

/* Send succeeds against an idle REP; receive only gets the remainder. */
TEST(Budget, SendThenNoReply)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);

    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_BUDGET_PEER_PATH, "rep", uri, "capture"));
    ASSERT_TRUE(waitForListener(uri, IBCS_BUDGET_SETUP_MS));
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_NORMAL_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
    const IBCS_INPUT_T requestView = {
        IBCS_BUDGET_ID_A.data(),
        static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rc =
        ibcsCall(client, &requestView, &replyView, IBCS_BUDGET_NORMAL_MS);
    replyLen = replyView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> sends =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> recvs =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 0U);
    EXPECT_TRUE(
        hasOutcome(sends, static_cast<std::int32_t>(IBCS_BUDGET_ID_A.size())));
    EXPECT_GE(recvs.size(), 1U);
    ASSERT_FALSE(polls.empty());
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    printTiming("SendThenNoReply", window, events);

    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_BUDGET_PEER_MS));
    EXPECT_EQ(observation.payload, toBytes(IBCS_BUDGET_ID_A));
    EXPECT_FALSE(observation.more);
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    stopPeerCleanly(peer);
}

/* Explicit zero and one millisecond budgets plus committed zero timeout. */
TEST(Budget, ZeroAndOne)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);

    /* Offline zero budget: one non-blocking send attempt, no poll. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
        ASSERT_NE(client, nullptr);
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
        IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_ZERO_MS);
        std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
        buffer.fill(IBCS_BUDGET_SENTINEL);
        const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before =
            buffer;
        std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
        const IBCS_INPUT_T requestView = {
            IBCS_BUDGET_ID_A.data(),
            static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
        IBCS_OUTPUT_T replyView = {
            buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
        const IBCS_STATUS_E rc =
            ibcsCall(client, &requestView, &replyView, IBCS_BUDGET_ZERO_MS);
        replyLen = replyView.len;
        endWindow(window);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events =
            collectEvents(api);
        ASSERT_EQ(rc, IBCS_TIMEOUT);
        EXPECT_EQ(replyLen, 0U);
        EXPECT_EQ(buffer, before);
        EXPECT_EQ(api.hitCountOp(), 0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL), 0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV),
                  0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
        EXPECT_GE(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND), 1U);
        EXPECT_LT(window.finishNs - window.entryNs,
                  IBCS_BUDGET_IMMEDIATE_MAX_NS);
        ASSERT_FALSE(events.empty());
        EXPECT_EQ(events[0].symbol, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);
        EXPECT_LT(events[0].outcome, 0);
        printTiming("ZeroOffline", window, events);
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
    }

    /* Offline one millisecond: remaining rounds up to one poll millisecond. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options2 = {IBCS_RPC_CLIENT, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options2), IBCS_OK);
        ASSERT_NE(client, nullptr);
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
        IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_ONE_MS);
        std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
        buffer.fill(IBCS_BUDGET_SENTINEL);
        const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before =
            buffer;
        std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
        const IBCS_INPUT_T requestView2 = {
            IBCS_BUDGET_ID_A.data(),
            static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
        IBCS_OUTPUT_T replyView2 = {
            buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
        const IBCS_STATUS_E rc =
            ibcsCall(client, &requestView2, &replyView2, IBCS_BUDGET_ONE_MS);
        replyLen = replyView2.len;
        endWindow(window);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events =
            collectEvents(api);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
            filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);
        ASSERT_EQ(rc, IBCS_TIMEOUT);
        EXPECT_EQ(replyLen, 0U);
        EXPECT_EQ(buffer, before);
        EXPECT_EQ(api.hitCountOp(), 0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV),
                  0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
        ASSERT_EQ(polls.size(), 1U);
        EXPECT_EQ(polls[0].injected, 0U);
        EXPECT_EQ(polls[0].value, 1);
        expectPollsWithinDeadline(window, polls);
        const std::uint64_t elapsedNs = window.finishNs - window.entryNs;
        EXPECT_GE(elapsedNs, IBCS_BUDGET_ONE_MS_MIN_NS);
        EXPECT_LT(elapsedNs, IBCS_BUDGET_IMMEDIATE_MAX_NS);
        printTiming("OneOffline", window, events);
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
    }

    /* Connected zero budget: send commits, receive times out and isolates. */
    {
        const std::string uri = allocateLoopbackEndpoint();
        ASSERT_FALSE(uri.empty());
        ibcstest::IBCS_PEER_PROCESS_T peer{};
        ASSERT_TRUE(peer.start(IBCS_BUDGET_PEER_PATH, "rep", uri, "echo"));
        IBCS_CHANNEL_T *client = nullptr;
        const IBCS_CONFIG_T options3 = {IBCS_RPC_CLIENT, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        ASSERT_EQ(ibcsOpen(&client, &options3), IBCS_OK);
        ASSERT_NE(client, nullptr);

        /* Warm up the connection before measuring the zero-budget call. */
        std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
        buffer.fill(IBCS_BUDGET_SENTINEL);
        std::uint32_t replyLen = IBCS_BUDGET_PRESET_LEN;
        const IBCS_INPUT_T requestView3 = {
            IBCS_BUDGET_ID_A.data(),
            static_cast<std::uint32_t>(IBCS_BUDGET_ID_A.size())};
        IBCS_OUTPUT_T replyView3 = {
            buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView3, &replyView3, IBCS_BUDGET_SETUP_MS),
            IBCS_OK);
        replyLen = replyView3.len;
        ibcstest::IBCS_PEER_OBSERVATION_T warmObservation{};
        ASSERT_TRUE(peer.readObservation(warmObservation, IBCS_BUDGET_PEER_MS));
        EXPECT_EQ(warmObservation.payload, toBytes(IBCS_BUDGET_ID_A));

        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
        IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_ZERO_MS);
        buffer.fill(IBCS_BUDGET_SENTINEL);
        const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before =
            buffer;
        replyLen = IBCS_BUDGET_PRESET_LEN;
        const IBCS_INPUT_T requestView4 = {
            IBCS_BUDGET_ID_B.data(),
            static_cast<std::uint32_t>(IBCS_BUDGET_ID_B.size())};
        IBCS_OUTPUT_T replyView4 = {
            buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
        const IBCS_STATUS_E rc =
            ibcsCall(client, &requestView4, &replyView4, IBCS_BUDGET_ZERO_MS);
        replyLen = replyView4.len;
        endWindow(window);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events =
            collectEvents(api);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> sends =
            filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);
        const std::vector<ibcstest::IBCS_FAULT_EVENT_T> recvs =
            filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV);
        ASSERT_EQ(rc, IBCS_TIMEOUT);
        EXPECT_EQ(replyLen, 0U);
        EXPECT_EQ(buffer, before);
        EXPECT_EQ(api.hitCountOp(), 0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL), 0U);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 0U);
        EXPECT_TRUE(hasOutcome(
            sends, static_cast<std::int32_t>(IBCS_BUDGET_ID_B.size())));
        EXPECT_EQ(recvs.size(), 1U);
        EXPECT_EQ(recvs[0].outcome, -1);
        EXPECT_LT(window.finishNs - window.entryNs,
                  IBCS_BUDGET_IMMEDIATE_MAX_NS);
        printTiming("ZeroConnected", window, events);

        /* The committed timeout discarded the old REQ; next call rebuilds. */
        buffer.fill(IBCS_BUDGET_SENTINEL);
        replyLen = IBCS_BUDGET_PRESET_LEN;
        const IBCS_INPUT_T requestView5 = {
            IBCS_BUDGET_ID_C.data(),
            static_cast<std::uint32_t>(IBCS_BUDGET_ID_C.size())};
        IBCS_OUTPUT_T replyView5 = {
            buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
        ASSERT_EQ(
            ibcsCall(client, &requestView5, &replyView5, IBCS_BUDGET_SETUP_MS),
            IBCS_OK);
        replyLen = replyView5.len;
        ASSERT_LE(replyLen, buffer.size());
        const IBCS_BUDGET_BYTES_T idC = toBytes(IBCS_BUDGET_ID_C);
        const IBCS_BUDGET_BYTES_T replyC(buffer.begin(),
                                         buffer.begin() + replyLen);
        EXPECT_EQ(replyC, idC);
        EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 1U);
        EXPECT_EQ(api.hitCountOp(), 0U);

        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
        stopPeerCleanly(peer);
    }
}

/* Long poll slice keeps the original 300 ms deadline with explicit math. */
TEST(Budget, LongSlice)
{
    IBCS_BUDGET_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_BUDGET_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    IBCS_CHANNEL_T *receiver = nullptr;
    void *socket = nullptr;
    ASSERT_TRUE(openStreamRxWithIdlePeer(api, peer, receiver, socket));

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_RECV);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL, ibcstest::IBCS_FAULT_PHASE_RECV,
        threadId, 1U, socket, 0, ibcstest::IBCS_FAULT_INJECT_POLL_ZERO,
        IBCS_BUDGET_LONG_SLICE_MS);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_BUDGET_WINDOW_T window = beginWindow(IBCS_BUDGET_LONG_MS);
    std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_BUDGET_SENTINEL);
    const std::array<std::uint8_t, IBCS_BUDGET_BUFFER_BYTES> before = buffer;
    std::uint32_t actualLen = IBCS_BUDGET_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    const IBCS_STATUS_E rc =
        ibcsRecv(receiver, &outputView, IBCS_BUDGET_LONG_MS);
    actualLen = outputView.len;
    endWindow(window);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);

    ASSERT_EQ(rc, IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, socket, 1U);
    ASSERT_EQ(polls.size(), 2U);
    EXPECT_EQ(polls[0].injected, 1U);
    EXPECT_EQ(polls[0].outcome, 0);
    expectWaitMsNear(polls[0].value, IBCS_BUDGET_LONG_MS,
                     IBCS_BUDGET_WAIT_TOLERANCE_MS);
    EXPECT_EQ(polls[1].injected, 0U);
    expectWaitMsAtMost(polls[1].value,
                       IBCS_BUDGET_LONG_MS - IBCS_BUDGET_LONG_SLICE_MS,
                       IBCS_BUDGET_WAIT_TOLERANCE_MS);
    expectPollsWithinDeadline(window, polls);
    expectElapsedWindow(window);
    printTiming("LongSlice", window, events);

    EXPECT_EQ(ibcsClose(&receiver), IBCS_OK);
    EXPECT_EQ(receiver, nullptr);
    stopPeerCleanly(peer);
}
