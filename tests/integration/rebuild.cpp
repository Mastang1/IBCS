/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rebuild.cpp
 * Author:      IBCS Team
 * Description: Integration tests for late requests, old replies and rebuild.
 * History:     2026-12-23  T016  dual-connection timing fixture tests.
 **********************************************************************/
/*
 * Tests run in a WSL test process launched with LD_PRELOAD of the test-only
 * ibcs_fault_shim library. The IBCS side consumes only the public C header
 * and shared library. The raw TCP timing fixture models dual connections
 * for S03/S06 fault experiments and is not direct-connection evidence.
 * Rebuild fault and budget checks use the independent cppzmq peer or the
 * same timing fixture, while shim rules select one rebuild socket call.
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
#include "support/delay_peer.hpp"
#include "support/fault_shim.hpp"
#include "support/peer_process.hpp"

#ifndef IBCS_PEER_PATH
#error "IBCS_PEER_PATH must point to the ibcs_peer executable"
#endif

namespace
{
/* Budget for the first A request that must time out after commit. */
constexpr std::uint32_t IBCS_REBUILD_A_TIMEOUT_MS = 200U;
/* Generous budget for B queries and fixture handshake steps. */
constexpr std::uint32_t IBCS_REBUILD_B_TIMEOUT_MS = 2000U;
/* Finite wait budgets for fixture state, peer observations and exit. */
constexpr std::uint32_t IBCS_REBUILD_SETUP_MS = 2000U;
constexpr std::uint32_t IBCS_REBUILD_PEER_MS = 2000U;
constexpr std::uint32_t IBCS_REBUILD_SHORT_READ_MS = 100U;
/* Budget and injected rebuild delay for the single-budget check. */
constexpr std::uint32_t IBCS_REBUILD_BUDGET_MS = 500U;
constexpr std::uint32_t IBCS_REBUILD_DELAY_MS = 200U;
/* Tolerance for millisecond rounding and scheduling above remaining wait. */
constexpr std::uint32_t IBCS_REBUILD_WAIT_TOLERANCE_MS = 60U;
/* Slack for explicit wait-deadline arithmetic in milliseconds. */
constexpr std::uint64_t IBCS_REBUILD_WAIT_SLACK_NS = 50000000ULL;
/* Scheduling slack for real elapsed time around the shared budget. */
constexpr std::uint64_t IBCS_REBUILD_EARLY_SLACK_NS = 50000000ULL;
constexpr std::uint64_t IBCS_REBUILD_LATE_SLACK_NS = 200000000ULL;
/* Nanoseconds per millisecond for explicit clock arithmetic. */
constexpr std::uint64_t IBCS_REBUILD_NS_PER_MS = 1000000ULL;
/* Receive storage size, preset length and sentinel byte. */
constexpr std::uint32_t IBCS_REBUILD_BUFFER_BYTES = 8U;
constexpr std::uint32_t IBCS_REBUILD_PRESET_LEN = 99U;
constexpr std::uint8_t IBCS_REBUILD_SENTINEL = 0xA5U;
/* Bounded port allocation attempts and decimal parsing constants. */
constexpr std::uint32_t IBCS_REBUILD_PORT_ATTEMPTS = 16U;
constexpr std::uint32_t IBCS_REBUILD_PORT_LIMIT = 65535U;
constexpr std::uint32_t IBCS_REBUILD_DECIMAL_BASE = 10U;
/* Path of the independently built cppzmq peer executable. */
constexpr char IBCS_REBUILD_PEER_PATH[] = IBCS_PEER_PATH;

/* Four-byte identifiers containing embedded zero bytes. */
using IBCS_REBUILD_ID_T = std::array<std::uint8_t, 4U>;
/* Observed or expected payload bytes. */
using IBCS_REBUILD_BYTES_T = std::vector<std::uint8_t>;

/* Request A (START) and request B (QUERY) identifiers. */
constexpr IBCS_REBUILD_ID_T IBCS_REBUILD_ID_A{0xA1U, 0x00U, 0x11U, 0xA2U};
constexpr IBCS_REBUILD_ID_T IBCS_REBUILD_ID_B{0xB1U, 0x00U, 0x22U, 0xB2U};

/* Function pointers resolved from the preloaded fault shim at runtime. */
struct IBCS_REBUILD_API_T
{
    void (*resetOp)() = nullptr; /* Clear state. */
    bool (*armOp)(const ibcstest::IBCS_FAULT_RULE_T *) = nullptr;
    void (*setPhaseOp)(std::uint32_t) = nullptr;           /* Set phase. */
    std::uint64_t (*currentThreadOp)() = nullptr;          /* Thread id. */
    std::uint64_t (*callCountOp)(std::uint32_t) = nullptr; /* Calls. */
    std::uint64_t (*hitCountOp)() = nullptr;               /* Hits. */
    bool (*lastHitOp)(ibcstest::IBCS_FAULT_HIT_T *) = nullptr;
    std::uint64_t (*eventCountOp)() = nullptr; /* Events. */
    bool (*eventAtOp)(std::uint64_t, ibcstest::IBCS_FAULT_EVENT_T *) = nullptr;
};

/* M1 entry window with explicit monotonic deadline arithmetic. */
struct IBCS_REBUILD_WINDOW_T
{
    std::uint64_t entryNs;    /* Monotonic time before the M1 call. */
    std::uint64_t finishNs;   /* Monotonic time after the M1 call. */
    std::uint64_t deadlineNs; /* Saturated entry plus requested budget. */
    std::uint32_t budgetMs;   /* Requested budget in milliseconds. */
};

/* Application-side driver retaining unresolved A across an idle query. */
struct IBCS_REBUILD_DRIVER_T
{
    bool pendingA;          /* True while A has no confirmed outcome. */
    bool aPendingAfterIdle; /* Sampled after query B returned idle. */

    /*
     * Function Name:    IBCS_REBUILD_DRIVER_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Start with no unresolved operation pending.
     */
    IBCS_REBUILD_DRIVER_T() : pendingA(false), aPendingAfterIdle(false)
    {}

    /*
     * Function Name:    recordStartA
     * Input:            none
     * Output:           pendingA set true.
     * Returns:          none
     * Description:      Mark the START A operation as pending submission.
     */
    void recordStartA() noexcept
    {
        pendingA = true;
    }

    /*
     * Function Name:    recordTimeoutA
     * Input:            none
     * Output:           pendingA kept true.
     * Returns:          none
     * Description:      Keep A pending after local timeout because the
     *                   remote outcome remains unknown.
     */
    void recordTimeoutA() noexcept
    {
        pendingA = true;
    }

    /*
     * Function Name:    recordIdleQueryB
     * Input:            none
     * Output:           aPendingAfterIdle sampled from pendingA.
     * Returns:          none
     * Description:      An idle QUERY sample never clears unresolved A per
     *                   S03 DQ-1; retain the pending flag unchanged.
     */
    void recordIdleQueryB() noexcept
    {
        aPendingAfterIdle = pendingA;
    }
};

/*
 * Function Name:    toBytes
 * Input:            id - four-byte identifier vector.
 * Output:           none
 * Returns:          Vector containing the same bytes.
 * Description:      Convert a fixed test identifier for comparisons.
 */
IBCS_REBUILD_BYTES_T toBytes(const IBCS_REBUILD_ID_T &id)
{
    return IBCS_REBUILD_BYTES_T(id.begin(), id.end());
}

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical tcp://127.0.0.1:<port> text or empty text.
 * Description:      Ask the OS for a loopback TCP port, release it and
 *                   format the endpoint for independent peer tests.
 */
std::string allocateLoopbackEndpoint()
{
    const int socketFd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0)
    {
        return std::string();
    }
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (::bind(socketFd, reinterpret_cast<sockaddr *>(&address),
               sizeof(address)) != 0)
    {
        static_cast<void>(::close(socketFd));
        return std::string();
    }
    sockaddr_in assigned = {};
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
    return std::string("tcp://127.0.0.1:") +
           std::to_string(static_cast<std::uint32_t>(selectedPort));
}

/*
 * Function Name:    steadyNowNs
 * Input:            none
 * Output:           none
 * Returns:          Current steady_clock value in nanoseconds.
 * Description:      Read the monotonic clock used for explicit budget
 *                   windows in the same domain as shim call events.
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
 * Description:      Convert a millisecond budget to nanoseconds.
 */
std::uint64_t msToNs(std::uint32_t valueMs) noexcept
{
    return static_cast<std::uint64_t>(valueMs) * IBCS_REBUILD_NS_PER_MS;
}

/*
 * Function Name:    saturatingAddNs
 * Input:            baseNs - starting nanosecond timestamp;
 *                   deltaNs - non-negative increment in nanoseconds.
 * Output:           none
 * Returns:          Saturated sum without unsigned wrap.
 * Description:      Compute an explicit deadline without overflow.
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
 * Description:      Record the M1 call entry time and compute its deadline.
 */
IBCS_REBUILD_WINDOW_T beginWindow(std::uint32_t budgetMs)
{
    IBCS_REBUILD_WINDOW_T window = {};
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
 * Description:      Record the monotonic timestamp after M1 returns.
 */
void endWindow(IBCS_REBUILD_WINDOW_T &window)
{
    window.finishNs = steadyNowNs();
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
 * Output:           api - resolved shim control functions.
 * Returns:          True when the shim is preloaded and complete.
 * Description:      Resolve every shim control entry used by rebuild
 *                   fault and budget cases.
 */
bool resolveFaultApi(IBCS_REBUILD_API_T &api)
{
    api = {};
    const bool resolved =
        resolveSymbol("ibcs_fault_reset", api.resetOp) &&
        resolveSymbol("ibcs_fault_arm", api.armOp) &&
        resolveSymbol("ibcs_fault_set_phase", api.setPhaseOp) &&
        resolveSymbol("ibcs_fault_current_thread", api.currentThreadOp) &&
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
 * Function Name:    IBCS_REBUILD_SCOPE_T
 * Input:            api - resolved shim control functions.
 * Output:           none
 * Returns:          none
 * Description:      Reset shim state before and after one test so a failed
 *                   assertion cannot leak an armed rule.
 */
class IBCS_REBUILD_SCOPE_T
{
public:
    explicit IBCS_REBUILD_SCOPE_T(IBCS_REBUILD_API_T &api) : apiRef(api)
    {
        apiRef.resetOp();
    }

    ~IBCS_REBUILD_SCOPE_T()
    {
        apiRef.resetOp();
    }

    IBCS_REBUILD_SCOPE_T(const IBCS_REBUILD_SCOPE_T &) = delete;
    IBCS_REBUILD_SCOPE_T &operator=(const IBCS_REBUILD_SCOPE_T &) = delete;

private:
    IBCS_REBUILD_API_T &apiRef; /* Shim control used for reset. */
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
 *                   delayMs - delay before result or real call.
 * Output:           none
 * Returns:          Initialized one-shot fault rule.
 * Description:      Build a complete shim rule for one rebuild scenario.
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
 * Description:      Copy the observe-only event log for timing and
 *                   budget checks.
 */
std::vector<ibcstest::IBCS_FAULT_EVENT_T> collectEvents(IBCS_REBUILD_API_T &api)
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
 * Description:      Select one intercepted symbol from the call log.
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
 * Function Name:    expectHit
 * Input:            hit - recorded shim hit;
 *                   rule - rule that was armed;
 *                   socket - expected socket handle;
 *                   hitCount - expected cumulative hit count.
 * Output:           none
 * Returns:          none
 * Description:      Verify process, thread, phase, symbol, ordinal, socket,
 *                   errno, mode and hit count for one injection.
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
 * Function Name:    parseLoopbackPort
 * Input:            uri - canonical tcp://127.0.0.1:<port> endpoint text.
 * Output:           none
 * Returns:          Port number, or zero when the text is malformed.
 * Description:      Extract the decimal port from a loopback endpoint.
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
        port = (port * IBCS_REBUILD_DECIMAL_BASE) +
               static_cast<std::uint32_t>(digit - '0');
        if (port > IBCS_REBUILD_PORT_LIMIT)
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
 *                   so tests do not race peer startup.
 */
bool waitForListener(const std::string &uri, std::uint32_t timeoutMs)
{
    const std::uint16_t port = parseLoopbackPort(uri);
    if (0U == port)
    {
        return false;
    }
    sockaddr_in address = {};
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
 * Function Name:    countRequests
 * Input:            report - fixture report snapshot;
 *                   payload - payload bytes to match.
 * Output:           none
 * Returns:          Number of parsed requests with that payload.
 * Description:      Count request events across all connections.
 */
std::size_t countRequests(const ibcstest::IBCS_DELAY_PEER_REPORT_T &report,
                          const IBCS_REBUILD_BYTES_T &payload)
{
    std::size_t count = 0U;
    for (const ibcstest::IBCS_DELAY_PEER_EVENT_T &event : report.events)
    {
        if ((ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST == event.kind) &&
            (event.payload == payload))
        {
            ++count;
        }
    }
    return count;
}

/*
 * Function Name:    countConnectionRequests
 * Input:            report - fixture report snapshot;
 *                   connection - one-based connection index;
 *                   payload - payload bytes to match.
 * Output:           none
 * Returns:          Number of those requests on that connection.
 * Description:      Count request events for one connection and payload.
 */
std::size_t countConnectionRequests(
    const ibcstest::IBCS_DELAY_PEER_REPORT_T &report, std::uint32_t connection,
    const IBCS_REBUILD_BYTES_T &payload)
{
    std::size_t count = 0U;
    for (const ibcstest::IBCS_DELAY_PEER_EVENT_T &event : report.events)
    {
        if ((ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST == event.kind) &&
            (event.connection == connection) && (event.payload == payload))
        {
            ++count;
        }
    }
    return count;
}

/*
 * Function Name:    countReplies
 * Input:            report - fixture report snapshot;
 *                   connection - one-based connection index;
 *                   payload - reply bytes to match.
 * Output:           none
 * Returns:          Number of attempted replies with that payload.
 * Description:      Count reply events on one connection and payload.
 */
std::size_t countReplies(const ibcstest::IBCS_DELAY_PEER_REPORT_T &report,
                         std::uint32_t connection,
                         const IBCS_REBUILD_BYTES_T &payload)
{
    std::size_t count = 0U;
    for (const ibcstest::IBCS_DELAY_PEER_EVENT_T &event : report.events)
    {
        if ((ibcstest::IBCS_DELAY_PEER_EVENT_REPLY == event.kind) &&
            (event.connection == connection) && (event.payload == payload))
        {
            ++count;
        }
    }
    return count;
}

/*
 * Function Name:    findEventIndex
 * Input:            report - fixture report snapshot;
 *                   kind - event kind value;
 *                   connection - one-based connection index;
 *                   payload - optional payload pointer to match.
 * Output:           none
 * Returns:          Zero-based event index or report.events.size().
 * Description:      Locate one fixture event for ordering assertions.
 */
std::size_t findEventIndex(const ibcstest::IBCS_DELAY_PEER_REPORT_T &report,
                           std::uint32_t kind, std::uint32_t connection,
                           const IBCS_REBUILD_BYTES_T *payload)
{
    for (std::size_t index = 0U; index < report.events.size(); ++index)
    {
        const ibcstest::IBCS_DELAY_PEER_EVENT_T &event = report.events[index];
        if ((event.kind == kind) && (event.connection == connection) &&
            ((nullptr == payload) || (event.payload == *payload)))
        {
            return index;
        }
    }
    return report.events.size();
}

/*
 * Function Name:    countBuffered
 * Input:            report - fixture report snapshot;
 *                   payload - buffered request bytes to match.
 * Output:           none
 * Returns:          Number of buffered request events for that payload.
 * Description:      Count request bytes retained by the fixture proxy
 *                   before delivery to the simulated server.
 */
std::size_t countBuffered(const ibcstest::IBCS_DELAY_PEER_REPORT_T &report,
                          const IBCS_REBUILD_BYTES_T &payload)
{
    std::size_t count = 0U;
    for (const ibcstest::IBCS_DELAY_PEER_EVENT_T &event : report.events)
    {
        if ((ibcstest::IBCS_DELAY_PEER_EVENT_BUFFERED == event.kind) &&
            (event.payload == payload))
        {
            ++count;
        }
    }
    return count;
}

/*
 * Function Name:    printFixtureEvents
 * Input:            label - scenario name for the evidence log;
 *                   report - fixture report snapshot.
 * Output:           none
 * Returns:          none
 * Description:      Print the ordered fixture event trace so submission,
 *                   buffering, arrival, execution, reply and rebuild order
 *                   remain visible in test output.
 */
void printFixtureEvents(const char *label,
                        const ibcstest::IBCS_DELAY_PEER_REPORT_T &report)
{
    std::cout << "[rebuild] " << label << " events=";
    bool first = true;
    for (const ibcstest::IBCS_DELAY_PEER_EVENT_T &event : report.events)
    {
        if (!first)
        {
            std::cout << ",";
        }
        const char *name = "?";
        if (ibcstest::IBCS_DELAY_PEER_EVENT_HANDSHAKE == event.kind)
        {
            name = "handshake";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST == event.kind)
        {
            name = "request";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_EXECUTE == event.kind)
        {
            name = "execute";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_REPLY == event.kind)
        {
            name = "reply";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_OLD_CLOSED == event.kind)
        {
            name = "oldClosed";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_AWAIT_RECEIVE == event.kind)
        {
            name = "awaitReceive";
        }
        else if (ibcstest::IBCS_DELAY_PEER_EVENT_BUFFERED == event.kind)
        {
            name = "buffered";
        }
        std::cout << name << "@" << event.connection << "[" << event.outcome
                  << "," << event.payload.size() << "]";
        first = false;
    }
    std::cout << "\n";
}

/*
 * Function Name:    expectWaitWithinDeadline
 * Input:            window - M1 entry deadline window;
 *                   polls - poll events recorded inside the window.
 * Output:           none
 * Returns:          none
 * Description:      Verify every requested wait is positive, limited by
 *                   the remaining budget, and ends before the entry
 *                   deadline plus explicit arithmetic slack.
 */
void expectWaitWithinDeadline(
    const IBCS_REBUILD_WINDOW_T &window,
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &polls)
{
    const std::uint64_t limitNs =
        saturatingAddNs(window.deadlineNs, IBCS_REBUILD_WAIT_SLACK_NS);
    const std::uint32_t remainingNominalMs =
        IBCS_REBUILD_BUDGET_MS - IBCS_REBUILD_DELAY_MS;
    for (const ibcstest::IBCS_FAULT_EVENT_T &poll : polls)
    {
        EXPECT_GT(poll.value, 0);
        EXPECT_LE(poll.value,
                  static_cast<std::int64_t>(remainingNominalMs +
                                            IBCS_REBUILD_WAIT_TOLERANCE_MS));
        EXPECT_GE(poll.clockNs, window.entryNs);
        if (poll.value > 0)
        {
            const std::uint64_t waitNs =
                static_cast<std::uint64_t>(poll.value) * IBCS_REBUILD_NS_PER_MS;
            const std::uint64_t waitDeadlineNs =
                saturatingAddNs(poll.clockNs, waitNs);
            EXPECT_LE(waitDeadlineNs, limitNs);
        }
    }
}

/*
 * Function Name:    runRebuildFaultCase
 * Input:            api - resolved shim control functions;
 *                   threadId - test thread identifier for rule matching;
 *                   errorNumber - errno injected on rebuild zmq_socket;
 *                   expectedStatus - expected call status.
 * Output:           none
 * Returns:          none
 * Description:      Commit A against a capture peer, inject one rebuild
 *                   zmq_socket failure for B, and verify the mapped status,
 *                   no B submission, retained pending flag and close-only
 *                   cleanup without any A replay.
 */
void runRebuildFaultCase(IBCS_REBUILD_API_T &api, std::uint64_t threadId,
                         std::int32_t errorNumber, IBCS_STATUS_E expectedStatus)
{
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_REBUILD_PEER_PATH, "rep", uri, "capture"));
    ASSERT_TRUE(waitForListener(uri, IBCS_REBUILD_SETUP_MS));

    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);

    const IBCS_REBUILD_BYTES_T idA = toBytes(IBCS_REBUILD_ID_A);
    const IBCS_REBUILD_BYTES_T idB = toBytes(IBCS_REBUILD_ID_B);
    IBCS_REBUILD_DRIVER_T driver{};
    driver.recordStartA();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_REBUILD_SENTINEL);
    const std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView = {idA.data(),
                                      static_cast<std::uint32_t>(idA.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcA =
        ibcsCall(client, &requestView, &replyView, IBCS_REBUILD_A_TIMEOUT_MS);
    replyLen = replyView.len;
    driver.recordTimeoutA();
    ASSERT_EQ(rcA, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_TRUE(driver.pendingA);

    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_REBUILD_PEER_MS));
    EXPECT_EQ(observation.payload, idA);
    EXPECT_FALSE(observation.more);

    /* Arm exactly the rebuild zmq_socket on this thread. */
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    const ibcstest::IBCS_FAULT_RULE_T rule =
        makeRule(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET,
                 ibcstest::IBCS_FAULT_PHASE_CALL, threadId, 1U, nullptr,
                 errorNumber, ibcstest::IBCS_FAULT_INJECT_ERRNO, 0U);
    ASSERT_TRUE(api.armOp(&rule));

    buffer.fill(IBCS_REBUILD_SENTINEL);
    replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {idB.data(),
                                       static_cast<std::uint32_t>(idB.size())};
    IBCS_OUTPUT_T replyView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcB =
        ibcsCall(client, &requestView2, &replyView2, IBCS_REBUILD_B_TIMEOUT_MS);
    replyLen = replyView2.len;
    EXPECT_EQ(rcB, expectedStatus);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_TRUE(driver.pendingA);

    const std::uint64_t hits = api.hitCountOp();
    EXPECT_EQ(hits, 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    const bool haveHit = api.lastHitOp(&hit);
    EXPECT_TRUE(haveHit);
    if (haveHit)
    {
        expectHit(hit, rule, nullptr, 1U);
    }
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 1U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_CONNECT), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND), 0U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 0U);

    /* Only close remains after the failed rebuild; no new socket attempt. */
    buffer.fill(IBCS_REBUILD_SENTINEL);
    replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView3 = {idB.data(),
                                       static_cast<std::uint32_t>(idB.size())};
    IBCS_OUTPUT_T replyView3 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    EXPECT_EQ(
        ibcsCall(client, &requestView3, &replyView3, IBCS_REBUILD_B_TIMEOUT_MS),
        IBCS_STATE);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 1U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND), 0U);
    EXPECT_EQ(api.hitCountOp(), 1U);

    /* Peer observed only A once and never B; no automatic replay of A. */
    ibcstest::IBCS_PEER_OBSERVATION_T extra{};
    EXPECT_FALSE(peer.readObservation(extra, IBCS_REBUILD_SHORT_READ_MS));

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.closeInput();
    std::int32_t exitCode = -1;
    ASSERT_TRUE(peer.waitExit(exitCode, IBCS_REBUILD_PEER_MS));
    EXPECT_EQ(exitCode, 0);
}

/*
 * Function Name:    printBudgetTiming
 * Input:            window - completed M1 call window;
 *                   events - logged shim call events.
 * Output:           none
 * Returns:          none
 * Description:      Print budget, elapsed and wait offsets for evidence
 *                   while asserting the shared deadline explicitly.
 */
void printBudgetTiming(const IBCS_REBUILD_WINDOW_T &window,
                       const std::vector<ibcstest::IBCS_FAULT_EVENT_T> &events)
{
    const std::uint64_t elapsedNs = window.finishNs - window.entryNs;
    std::cout << "[rebuild] Budget budget_ms=" << window.budgetMs
              << " elapsed_us=" << (elapsedNs / 1000U) << " waits=";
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
        const std::uint64_t offsetNs = (event.clockNs >= window.entryNs)
                                           ? (event.clockNs - window.entryNs)
                                           : 0U;
        std::cout << event.value << "ms@" << (offsetNs / 1000U) << "us";
        if (0U != event.injected)
        {
            std::cout << "*";
        }
        first = false;
    }
    std::cout << "\n";
}

}  // namespace

/* Delayed A request arrives only after query B already returned idle. */
TEST(Rebuild, LateA)
{
    IBCS_REBUILD_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_REBUILD_SCOPE_T scope(api);
    const IBCS_REBUILD_BYTES_T idA = toBytes(IBCS_REBUILD_ID_A);
    const IBCS_REBUILD_BYTES_T idB = toBytes(IBCS_REBUILD_ID_B);

    ibcstest::IBCS_DELAY_PEER_T peer{};
    std::string uri;
    ASSERT_TRUE(peer.start(ibcstest::IBCS_DELAY_PEER_HOLD_REQUEST, uri));
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    ASSERT_TRUE(peer.waitReadyConnection(1U, IBCS_REBUILD_SETUP_MS));

    IBCS_REBUILD_DRIVER_T driver{};
    driver.recordStartA();
    std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_REBUILD_SENTINEL);
    const std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView = {idA.data(),
                                      static_cast<std::uint32_t>(idA.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcA =
        ibcsCall(client, &requestView, &replyView, IBCS_REBUILD_A_TIMEOUT_MS);
    replyLen = replyView.len;
    driver.recordTimeoutA();
    ASSERT_EQ(rcA, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    ASSERT_TRUE(peer.waitBufferedFirst(IBCS_REBUILD_SETUP_MS));
    {
        ibcstest::IBCS_DELAY_PEER_REPORT_T pendingReport{};
        peer.report(pendingReport);
        EXPECT_EQ(pendingReport.executionsA, 0U);
        EXPECT_EQ(countBuffered(pendingReport, idA), 1U);
        EXPECT_EQ(countRequests(pendingReport, idA), 0U);
        EXPECT_TRUE(driver.pendingA);
    }

    /* Query B after A timeout rebuilds a new REQ and returns idle. */
    buffer.fill(IBCS_REBUILD_SENTINEL);
    replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {idB.data(),
                                       static_cast<std::uint32_t>(idB.size())};
    IBCS_OUTPUT_T replyView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcB =
        ibcsCall(client, &requestView2, &replyView2, IBCS_REBUILD_B_TIMEOUT_MS);
    replyLen = replyView2.len;
    ASSERT_EQ(rcB, IBCS_OK);
    ASSERT_EQ(replyLen, static_cast<std::uint32_t>(idB.size()));
    ASSERT_EQ(buffer[replyLen], IBCS_REBUILD_SENTINEL);
    IBCS_REBUILD_BYTES_T replyB(buffer.begin(), buffer.begin() + replyLen);
    driver.recordIdleQueryB();
    const bool aPendingAfterIdle = driver.aPendingAfterIdle;
    /* Required assertions: reply_b==id_b, executions_a==1, pending kept. */
    EXPECT_EQ(replyB, idB);
    EXPECT_TRUE(aPendingAfterIdle);
    EXPECT_TRUE(driver.pendingA);
    ASSERT_TRUE(peer.waitReplies(1U, IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitRequests(1U, IBCS_REBUILD_SETUP_MS));
    {
        ibcstest::IBCS_DELAY_PEER_REPORT_T idleReport{};
        peer.report(idleReport);
        EXPECT_EQ(idleReport.connections, 2U);
        EXPECT_EQ(idleReport.executionsA, 0U);
        EXPECT_EQ(countRequests(idleReport, idA), 0U);
        EXPECT_EQ(countRequests(idleReport, idB), 1U);
    }

    /* Release the buffered START A only after B returned idle. */
    ASSERT_TRUE(peer.releaseHeldRequest());
    ASSERT_TRUE(peer.waitExecutionsA(1U, IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitReplies(2U, IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitRequests(2U, IBCS_REBUILD_SETUP_MS));
    ibcstest::IBCS_DELAY_PEER_REPORT_T report{};
    peer.report(report);
    const std::uint32_t executionsA = report.executionsA;
    EXPECT_EQ(executionsA, 1U);
    EXPECT_EQ(replyB, idB);
    EXPECT_TRUE(aPendingAfterIdle);
    EXPECT_TRUE(driver.pendingA);
    EXPECT_EQ(countBuffered(report, idA), 1U);
    EXPECT_EQ(countRequests(report, idA), 1U);
    EXPECT_EQ(countRequests(report, idB), 1U);
    EXPECT_EQ(countConnectionRequests(report, 1U, idA), 1U);
    EXPECT_EQ(countConnectionRequests(report, 2U, idB), 1U);
    EXPECT_EQ(countReplies(report, 1U, idA), 1U);
    EXPECT_EQ(countReplies(report, 2U, idB), 1U);
    EXPECT_EQ(countReplies(report, 2U, idA), 0U);

    const std::size_t bufferedIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_BUFFERED, 1U, &idA);
    const std::size_t requestBIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST, 2U, &idB);
    const std::size_t replyBIndex =
        findEventIndex(report, ibcstest::IBCS_DELAY_PEER_EVENT_REPLY, 2U, &idB);
    const std::size_t requestAIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST, 1U, &idA);
    const std::size_t executeAIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_EXECUTE, 1U, &idA);
    const std::size_t replyAIndex =
        findEventIndex(report, ibcstest::IBCS_DELAY_PEER_EVENT_REPLY, 1U, &idA);
    ASSERT_LT(bufferedIndex, report.events.size());
    ASSERT_LT(requestBIndex, report.events.size());
    ASSERT_LT(replyBIndex, report.events.size());
    ASSERT_LT(requestAIndex, report.events.size());
    ASSERT_LT(executeAIndex, report.events.size());
    ASSERT_LT(replyAIndex, report.events.size());
    EXPECT_LT(bufferedIndex, requestBIndex);
    EXPECT_LT(requestBIndex, replyBIndex);
    EXPECT_LT(replyBIndex, requestAIndex);
    EXPECT_LT(requestAIndex, executeAIndex);
    EXPECT_LT(executeAIndex, replyAIndex);
    printFixtureEvents("LateA", report);

    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 2U);
    EXPECT_EQ(api.hitCountOp(), 0U);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.stop();
}

/* REP received A, old connection closed, then reply and returned to receive. */
TEST(Rebuild, LateReply)
{
    IBCS_REBUILD_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_REBUILD_SCOPE_T scope(api);
    const IBCS_REBUILD_BYTES_T idA = toBytes(IBCS_REBUILD_ID_A);
    const IBCS_REBUILD_BYTES_T idB = toBytes(IBCS_REBUILD_ID_B);

    ibcstest::IBCS_DELAY_PEER_T peer{};
    std::string uri;
    ASSERT_TRUE(peer.start(ibcstest::IBCS_DELAY_PEER_HOLD_REPLY, uri));
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    ASSERT_TRUE(peer.waitReadyConnection(1U, IBCS_REBUILD_SETUP_MS));

    IBCS_REBUILD_DRIVER_T driver{};
    driver.recordStartA();
    std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_REBUILD_SENTINEL);
    const std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> before = buffer;
    std::uint32_t replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView = {idA.data(),
                                      static_cast<std::uint32_t>(idA.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcA =
        ibcsCall(client, &requestView, &replyView, IBCS_REBUILD_A_TIMEOUT_MS);
    replyLen = replyView.len;
    driver.recordTimeoutA();
    ASSERT_EQ(rcA, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    ASSERT_TRUE(peer.waitExecutionsA(1U, IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitOldConnectionClosed(IBCS_REBUILD_SETUP_MS));
    {
        ibcstest::IBCS_DELAY_PEER_REPORT_T closedReport{};
        peer.report(closedReport);
        EXPECT_EQ(closedReport.executionsA, 1U);
        EXPECT_TRUE(closedReport.oldConnectionClosed);
        EXPECT_FALSE(closedReport.firstReplyAttempted);
        EXPECT_FALSE(closedReport.awaitingReceive);
    }

    /* Old connection closed; release the reply and return to receive. */
    ASSERT_TRUE(peer.releaseFirstReply());
    ASSERT_TRUE(peer.waitFirstReplySent(IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitAwaitingReceive(IBCS_REBUILD_SETUP_MS));

    /* Query B on the rebuilt REQ must receive only B's reply. */
    buffer.fill(IBCS_REBUILD_SENTINEL);
    replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {idB.data(),
                                       static_cast<std::uint32_t>(idB.size())};
    IBCS_OUTPUT_T replyView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcB =
        ibcsCall(client, &requestView2, &replyView2, IBCS_REBUILD_B_TIMEOUT_MS);
    replyLen = replyView2.len;
    ASSERT_EQ(rcB, IBCS_OK);
    ASSERT_EQ(replyLen, static_cast<std::uint32_t>(idB.size()));
    IBCS_REBUILD_BYTES_T replyB(buffer.begin(), buffer.begin() + replyLen);
    ASSERT_TRUE(peer.waitRequests(2U, IBCS_REBUILD_SETUP_MS));
    ASSERT_TRUE(peer.waitReplies(2U, IBCS_REBUILD_SETUP_MS));

    ibcstest::IBCS_DELAY_PEER_REPORT_T report{};
    peer.report(report);
    const std::uint32_t executionsA = report.executionsA;
    EXPECT_EQ(replyB, idB);
    EXPECT_EQ(executionsA, 1U);
    EXPECT_TRUE(report.awaitingReceive);
    EXPECT_EQ(countRequests(report, idA), 1U);
    EXPECT_EQ(countRequests(report, idB), 1U);
    EXPECT_EQ(countConnectionRequests(report, 1U, idA), 1U);
    EXPECT_EQ(countConnectionRequests(report, 2U, idB), 1U);
    EXPECT_EQ(countReplies(report, 1U, idA), 1U);
    EXPECT_EQ(countReplies(report, 2U, idB), 1U);
    EXPECT_EQ(countReplies(report, 2U, idA), 0U);

    const std::size_t executeIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_EXECUTE, 1U, &idA);
    const std::size_t closedIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_OLD_CLOSED, 1U, nullptr);
    const std::size_t replyIndex =
        findEventIndex(report, ibcstest::IBCS_DELAY_PEER_EVENT_REPLY, 1U, &idA);
    const std::size_t receiveIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_AWAIT_RECEIVE, 1U, nullptr);
    const std::size_t requestBIndex = findEventIndex(
        report, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST, 2U, &idB);
    const std::size_t replyBIndex =
        findEventIndex(report, ibcstest::IBCS_DELAY_PEER_EVENT_REPLY, 2U, &idB);
    ASSERT_LT(executeIndex, report.events.size());
    ASSERT_LT(closedIndex, report.events.size());
    ASSERT_LT(replyIndex, report.events.size());
    ASSERT_LT(receiveIndex, report.events.size());
    ASSERT_LT(requestBIndex, report.events.size());
    ASSERT_LT(replyBIndex, report.events.size());
    EXPECT_LT(executeIndex, closedIndex);
    EXPECT_LT(closedIndex, replyIndex);
    EXPECT_LT(replyIndex, receiveIndex);
    EXPECT_LT(receiveIndex, requestBIndex);
    EXPECT_LT(requestBIndex, replyBIndex);
    printFixtureEvents("LateReply", report);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 2U);
    EXPECT_EQ(api.hitCountOp(), 0U);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.stop();
}

/* Rebuild zmq_socket ENOMEM or EFAULT maps NOMEM/IO with no B commit. */
TEST(Rebuild, Fault)
{
    IBCS_REBUILD_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_REBUILD_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();
    ASSERT_NE(threadId, 0U);

    runRebuildFaultCase(api, threadId, ENOMEM, IBCS_NOMEM);
    runRebuildFaultCase(api, threadId, EFAULT, IBCS_IO);
}

/* Rebuild delay is charged to query B's single shared entry budget. */
TEST(Rebuild, Budget)
{
    IBCS_REBUILD_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_REBUILD_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();
    ASSERT_NE(threadId, 0U);
    const IBCS_REBUILD_BYTES_T idA = toBytes(IBCS_REBUILD_ID_A);
    const IBCS_REBUILD_BYTES_T idB = toBytes(IBCS_REBUILD_ID_B);

    ibcstest::IBCS_DELAY_PEER_T peer{};
    std::string uri;
    ASSERT_TRUE(peer.start(ibcstest::IBCS_DELAY_PEER_HOLD_REQUEST, uri));
    ASSERT_FALSE(uri.empty());
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&client, &options), IBCS_OK);
    ASSERT_NE(client, nullptr);
    ASSERT_TRUE(peer.waitReadyConnection(1U, IBCS_REBUILD_SETUP_MS));

    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_REBUILD_SENTINEL);
    std::uint32_t replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_INPUT_T requestView = {idA.data(),
                                      static_cast<std::uint32_t>(idA.size())};
    IBCS_OUTPUT_T replyView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    ASSERT_EQ(
        ibcsCall(client, &requestView, &replyView, IBCS_REBUILD_A_TIMEOUT_MS),
        IBCS_TIMEOUT);
    replyLen = replyView.len;
    ASSERT_TRUE(peer.waitBufferedFirst(IBCS_REBUILD_SETUP_MS));

    /* Later connections retain B without a reply. */
    peer.setAutoReply(false);
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    const ibcstest::IBCS_FAULT_RULE_T rule =
        makeRule(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET,
                 ibcstest::IBCS_FAULT_PHASE_CALL, threadId, 1U, nullptr, 0,
                 ibcstest::IBCS_FAULT_INJECT_DELAY, IBCS_REBUILD_DELAY_MS);
    ASSERT_TRUE(api.armOp(&rule));

    buffer.fill(IBCS_REBUILD_SENTINEL);
    const std::array<std::uint8_t, IBCS_REBUILD_BUFFER_BYTES> before = buffer;
    replyLen = IBCS_REBUILD_PRESET_LEN;
    const IBCS_REBUILD_WINDOW_T window = beginWindow(IBCS_REBUILD_BUDGET_MS);
    const IBCS_INPUT_T requestView2 = {idB.data(),
                                       static_cast<std::uint32_t>(idB.size())};
    IBCS_OUTPUT_T replyView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), replyLen};
    const IBCS_STATUS_E rcB =
        ibcsCall(client, &requestView2, &replyView2, IBCS_REBUILD_BUDGET_MS);
    replyLen = replyView2.len;
    IBCS_REBUILD_WINDOW_T finished = window;
    endWindow(finished);

    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> events = collectEvents(api);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> polls =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_POLL);
    const std::vector<ibcstest::IBCS_FAULT_EVENT_T> sends =
        filterEvents(events, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND);

    ASSERT_EQ(rcB, IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(api.hitCountOp(), 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    EXPECT_EQ(hit.threadId, threadId);
    EXPECT_EQ(hit.phase, ibcstest::IBCS_FAULT_PHASE_CALL);
    EXPECT_EQ(hit.symbol, ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET);
    EXPECT_EQ(hit.sequence, 1U);
    EXPECT_EQ(hit.mode, ibcstest::IBCS_FAULT_INJECT_DELAY);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET), 1U);
    bool sawSocketDelay = false;
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : events)
    {
        if ((ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET == event.symbol) &&
            (1U == event.injected) && (0 == event.outcome))
        {
            sawSocketDelay = true;
        }
    }
    EXPECT_TRUE(sawSocketDelay);
    bool committed = false;
    for (const ibcstest::IBCS_FAULT_EVENT_T &event : sends)
    {
        if (event.outcome == static_cast<std::int32_t>(idB.size()))
        {
            committed = true;
        }
    }
    EXPECT_TRUE(committed);
    ASSERT_FALSE(polls.empty());
    expectWaitWithinDeadline(finished, polls);
    const std::uint64_t elapsedNs = finished.finishNs - finished.entryNs;
    EXPECT_GE(elapsedNs,
              msToNs(IBCS_REBUILD_BUDGET_MS) - IBCS_REBUILD_EARLY_SLACK_NS);
    EXPECT_LE(elapsedNs,
              msToNs(IBCS_REBUILD_BUDGET_MS) + IBCS_REBUILD_LATE_SLACK_NS);
    printBudgetTiming(finished, events);

    ASSERT_TRUE(peer.waitRequests(1U, IBCS_REBUILD_SETUP_MS));
    ibcstest::IBCS_DELAY_PEER_REPORT_T report{};
    peer.report(report);
    EXPECT_EQ(report.executionsA, 0U);
    EXPECT_EQ(countBuffered(report, idA), 1U);
    EXPECT_EQ(countRequests(report, idA), 0U);
    EXPECT_EQ(countRequests(report, idB), 1U);
    printFixtureEvents("Budget", report);

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    peer.stop();
}
