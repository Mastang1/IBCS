/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        fault.cpp
 * Author:      IBCS Team
 * Description: Integration tests for close and allocation faults.
 * History:     2026-12-23  T014  close, open, selector and REP send faults.
 **********************************************************************/
/*
 * Tests run in a WSL test process launched with LD_PRELOAD of the test-only
 * ibcs_fault_shim library. The IBCS side consumes only the public C header
 * and shared library; the independent cppzmq peer provides live endpoints.
 * A fault rule selects one call by symbol, thread, phase, per-symbol call
 * ordinal and socket, so other calls reach the real library unchanged.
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
#include <cstddef>
#include <cstdint>
#include <cstring>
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
/* Finite wait budget for legal loopback transfers and process exit. */
constexpr std::uint32_t IBCS_FAULT_TIMEOUT_MS = 5000U;
/* Bounded attempts when a fresh loopback port races with another binder. */
constexpr std::uint32_t IBCS_FAULT_PORT_ATTEMPTS = 16U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_FAULT_SENTINEL = 0xA5U;
/* Buffer size and preset length for receive fault checks. */
constexpr std::uint32_t IBCS_FAULT_BUFFER_BYTES = 8U;
constexpr std::uint32_t IBCS_FAULT_PRESET_LEN = 99U;
/* Request and reply vectors used by the pending REP reply case. */
constexpr std::uint32_t IBCS_FAULT_REQUEST_BYTES = 4U;
constexpr std::uint8_t IBCS_FAULT_REQUEST[IBCS_FAULT_REQUEST_BYTES] = {
    0x41U, 0x00U, 0xFFU, 0x42U};
constexpr std::uint32_t IBCS_FAULT_REPLY_BYTES = 4U;
constexpr std::uint8_t IBCS_FAULT_REPLY[IBCS_FAULT_REPLY_BYTES] = {
    0x51U, 0x00U, 0x52U, 0x53U};
/* ZMQ_LINGER option value in the fixed libzmq v4.3.5 dependency. */
constexpr std::int32_t IBCS_FAULT_ZMQ_LINGER_OPTION = 17;
/* Normal close LINGER value from detailed design section 8.3. */
constexpr std::int32_t IBCS_FAULT_NORMAL_LINGER_MS = 1000;
/* Path of the independently built cppzmq peer executable. */
constexpr char IBCS_FAULT_PEER_PATH[] = IBCS_PEER_PATH;

/* Function pointers resolved from the preloaded fault shim at runtime. */
struct IBCS_FAULT_API_T
{
    void (*resetOp)();                                  /* Clear all state. */
    void (*disarmOp)();                                 /* Clear the rule. */
    bool (*armOp)(const ibcstest::IBCS_FAULT_RULE_T *); /* Arm a rule. */
    void (*setPhaseOp)(std::uint32_t);                  /* Set phase. */
    std::uint64_t (*currentThreadOp)();                 /* Thread id. */
    void *(*lastSocketOp)();                            /* Last socket. */
    std::uint64_t (*callCountOp)(std::uint32_t);        /* Symbol calls. */
    std::uint64_t (*hitCountOp)();                      /* Injected hits. */
    bool (*lastHitOp)(ibcstest::IBCS_FAULT_HIT_T *);    /* Last record. */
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
 * Function Name:    openFresh
 * Input:            role - bind-side role to open on a fresh endpoint;
 *                   channel - empty slot receiving the handle on success.
 * Output:           uri - endpoint text selected by the helper;
 *                   channel - new handle only when the open succeeds.
 * Returns:          Result of the last ibcsOpen attempt.
 * Description:      Allocate fresh loopback ports and retry only on
 *                   IBCS_IO, covering bind races with a bounded count.
 */
IBCS_STATUS_E openFresh(IBCS_ROLE_E role, IBCS_CHANNEL_T *&channel,
                        std::string &uri)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_FAULT_PORT_ATTEMPTS;
         ++attempt)
    {
        uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            status = IBCS_IO;
            continue;
        }
        const IBCS_CONFIG_T options = {role, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        status = ibcsOpen(&channel, &options);
        if ((IBCS_OK == status) || (IBCS_IO != status))
        {
            return status;
        }
    }
    return status;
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
 * Description:      Resolve every shim control entry point; leave api
 *                   empty on failure so tests report a missing preload.
 */
bool resolveFaultApi(IBCS_FAULT_API_T &api)
{
    api = {};
    const bool resolved =
        resolveSymbol("ibcs_fault_reset", api.resetOp) &&
        resolveSymbol("ibcs_fault_disarm", api.disarmOp) &&
        resolveSymbol("ibcs_fault_arm", api.armOp) &&
        resolveSymbol("ibcs_fault_set_phase", api.setPhaseOp) &&
        resolveSymbol("ibcs_fault_current_thread", api.currentThreadOp) &&
        resolveSymbol("ibcs_fault_last_socket", api.lastSocketOp) &&
        resolveSymbol("ibcs_fault_call_count", api.callCountOp) &&
        resolveSymbol("ibcs_fault_hit_count", api.hitCountOp) &&
        resolveSymbol("ibcs_fault_last_hit", api.lastHitOp);
    if (!resolved)
    {
        api = {};
    }
    return resolved;
}

/*
 * Function Name:    IBCS_FAULT_SCOPE_T
 * Input:            api - resolved shim control functions.
 * Output:           none
 * Returns:          none
 * Description:      Reset shim state before and after one test so a
 *                   failed assertion cannot leak an armed fault rule.
 */
class IBCS_FAULT_SCOPE_T
{
public:
    explicit IBCS_FAULT_SCOPE_T(IBCS_FAULT_API_T &api) : apiRef(api)
    {
        apiRef.resetOp();
    }

    ~IBCS_FAULT_SCOPE_T()
    {
        apiRef.resetOp();
    }

    IBCS_FAULT_SCOPE_T(const IBCS_FAULT_SCOPE_T &) = delete;
    IBCS_FAULT_SCOPE_T &operator=(const IBCS_FAULT_SCOPE_T &) = delete;

private:
    IBCS_FAULT_API_T &apiRef; /* Shim control used for reset. */
};

/*
 * Function Name:    makeRule
 * Input:            symbol - intercepted symbol identifier;
 *                   phase - required operation phase;
 *                   threadId - required target thread;
 *                   sequence - required per-symbol call ordinal;
 *                   socket - target socket or nullptr for any;
 *                   errorNumber - errno value returned on a hit.
 * Output:           none
 * Returns:          Initialized one-shot fault rule.
 * Description:      Build a complete shim rule for one scenario.
 */
ibcstest::IBCS_FAULT_RULE_T makeRule(std::uint32_t symbol, std::uint32_t phase,
                                     std::uint64_t threadId,
                                     std::uint64_t sequence, const void *socket,
                                     std::int32_t errorNumber)
{
    ibcstest::IBCS_FAULT_RULE_T rule = {};
    rule.threadId = threadId;
    rule.sequence = sequence;
    rule.socket = socket;
    rule.symbol = symbol;
    rule.phase = phase;
    rule.errorNumber = errorNumber;
    return rule;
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
 *                   errno and hit count recorded for one injected fault.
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
    EXPECT_EQ(hit.hitCount, hitCount);
}

/*
 * Function Name:    openBindChannel
 * Input:            api - shim control used to read the new socket handle.
 * Output:           channel - opened channel handle;
 *                   uri - fresh loopback endpoint;
 *                   socket - last socket created on this thread.
 * Returns:          True when a healthy bind-side channel was opened.
 * Description:      Open a STREAM_TX channel on a fresh endpoint and
 *                   capture its socket handle for rule selection.
 */
bool openBindChannel(IBCS_CHANNEL_T *&channel, std::string &uri, void *&socket,
                     IBCS_FAULT_API_T &api)
{
    channel = nullptr;
    uri.clear();
    socket = nullptr;
    const IBCS_STATUS_E status = openFresh(IBCS_STREAM_TX, channel, uri);
    if ((IBCS_OK != status) || (nullptr == channel))
    {
        return false;
    }
    socket = api.lastSocketOp();
    return (nullptr != socket);
}

/*
 * Function Name:    expectObservation
 * Input:            peer - running independent peer process;
 *                   expected - expected observed payload bytes.
 * Output:           none
 * Returns:          none
 * Description:      Read one peer observation and verify payload and MORE.
 */
void expectObservation(ibcstest::IBCS_PEER_PROCESS_T &peer,
                       const std::vector<std::uint8_t> &expected)
{
    ibcstest::IBCS_PEER_OBSERVATION_T observation{};
    ASSERT_TRUE(peer.readObservation(observation, IBCS_FAULT_TIMEOUT_MS));
    EXPECT_EQ(observation.payload, expected);
    EXPECT_FALSE(observation.more);
}

/*
 * Function Name:    expectOpenFault
 * Input:            api - shim control;
 *                   threadId - current thread identifier;
 *                   errorNumber - errno injected on zmq_socket;
 *                   expectedStatus - expected open status.
 * Output:           none
 * Returns:          none
 * Description:      Open a channel with a first zmq_socket fault and check
 *                   the status, empty output slot, hit count and record.
 */
void expectOpenFault(IBCS_FAULT_API_T &api, std::uint64_t threadId,
                     std::int32_t errorNumber, IBCS_STATUS_E expectedStatus)
{
    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_OPEN);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SOCKET, ibcstest::IBCS_FAULT_PHASE_OPEN,
        threadId, 1U, nullptr, errorNumber);
    ASSERT_TRUE(api.armOp(&rule));

    IBCS_CHANNEL_T *channel = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E status = ibcsOpen(&channel, &options);
    const bool slotEmpty = (nullptr == channel);
    const std::uint64_t hits = api.hitCountOp();
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    const bool haveHit = api.lastHitOp(&hit);
    if (!slotEmpty)
    {
        static_cast<void>(ibcsClose(&channel));
    }

    EXPECT_EQ(status, expectedStatus);
    EXPECT_TRUE(slotEmpty);
    EXPECT_EQ(hits, 1U);
    EXPECT_TRUE(haveHit);
    if (haveHit)
    {
        expectHit(hit, rule, nullptr, 1U);
    }
}

/*
 * Function Name:    expectRecvFault
 * Input:            api - shim control;
 *                   threadId - current thread identifier;
 *                   errorNumber - errno injected on zmq_msg_recv;
 *                   expectedStatus - expected receive status.
 * Output:           none
 * Returns:          none
 * Description:      Receive with a first zmq_msg_recv fault and verify
 *                   status, cleared length, unchanged buffer, hit record,
 *                   preserved first error and close-only cleanup.
 */
void expectRecvFault(IBCS_FAULT_API_T &api, std::uint64_t threadId,
                     std::int32_t errorNumber, IBCS_STATUS_E expectedStatus)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_NE(server, nullptr);
    void *const serverSocket = api.lastSocketOp();
    ASSERT_NE(serverSocket, nullptr);

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_RECV);
    const ibcstest::IBCS_FAULT_RULE_T rule =
        makeRule(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV,
                 ibcstest::IBCS_FAULT_PHASE_RECV, threadId, 1U, serverSocket,
                 errorNumber);
    ASSERT_TRUE(api.armOp(&rule));

    std::array<std::uint8_t, IBCS_FAULT_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_FAULT_SENTINEL);
    const std::array<std::uint8_t, IBCS_FAULT_BUFFER_BYTES> before = buffer;
    std::uint32_t actualLen = IBCS_FAULT_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    const IBCS_STATUS_E recvStatus = ibcsRecv(server, &outputView, 0U);
    actualLen = outputView.len;
    const std::uint64_t hits = api.hitCountOp();
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    const bool haveHit = api.lastHitOp(&hit);

    EXPECT_EQ(recvStatus, expectedStatus);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer, before);
    EXPECT_EQ(hits, 1U);
    EXPECT_TRUE(haveHit);
    if (haveHit)
    {
        expectHit(hit, rule, serverSocket, 1U);
    }
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_MSG_RECV), 1U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT), 0U);

    /* The failed receive invalidates the server: only close remains. */
    const IBCS_INPUT_T inputView = {IBCS_FAULT_REPLY, IBCS_FAULT_REPLY_BYTES};
    EXPECT_EQ(ibcsSend(server, &inputView, 0U), IBCS_STATE);
    IBCS_OUTPUT_T outputView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(server, &outputView2, 0U), IBCS_STATE);
    actualLen = outputView2.len;
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    const IBCS_STATUS_E closeStatus = ibcsClose(&server);
    EXPECT_EQ(closeStatus, IBCS_OK);
    EXPECT_EQ(server, nullptr);
    EXPECT_EQ(recvStatus, expectedStatus);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT), 0U);
    EXPECT_EQ(api.hitCountOp(), 1U);
}

}  // namespace

/* Normal close LINGER failure returns IO, clears the slot and hits once. */
TEST(Fault, Close)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    /* Open one healthy bind-side channel on a fresh loopback endpoint. */
    IBCS_CHANNEL_T *channel = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    void *const targetSocket = api.lastSocketOp();
    ASSERT_NE(targetSocket, nullptr);

    /* Reset counters and fail only the normal close LINGER set once. */
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
        ibcstest::IBCS_FAULT_PHASE_CLOSE, threadId, 1U, targetSocket, EINVAL);
    ASSERT_TRUE(api.armOp(&rule));

    const IBCS_STATUS_E closeStatus = ibcsClose(&channel);
    const std::uint64_t hits = api.hitCountOp();
    EXPECT_EQ(closeStatus, IBCS_IO);
    EXPECT_EQ(channel, nullptr);
    EXPECT_EQ(hits, 1U);

    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, targetSocket, 1U);
    EXPECT_EQ(hit.optionNumber, IBCS_FAULT_ZMQ_LINGER_OPTION);
    EXPECT_EQ(hit.optionValue, IBCS_FAULT_NORMAL_LINGER_MS);

    /* The one-shot rule is consumed; another normal close still works. */
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_IDLE);
    IBCS_CHANNEL_T *second = nullptr;
    std::string secondUri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, second, secondUri), IBCS_OK);
    ASSERT_NE(second, nullptr);
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    EXPECT_EQ(ibcsClose(&second), IBCS_OK);
    EXPECT_EQ(second, nullptr);
    EXPECT_EQ(api.hitCountOp(), 1U);

    /* Closing the already empty slot is OK; guard against double close. */
    if (nullptr == channel)
    {
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
    }
}

/* First zmq_socket ENOMEM maps NOMEM and other errors map IO with no slot. */
TEST(Fault, OpenSocket)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    expectOpenFault(api, threadId, ENOMEM, IBCS_NOMEM);
    expectOpenFault(api, threadId, EFAULT, IBCS_IO);

    /* A healthy open still succeeds after allocation failures. */
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_IDLE);
    IBCS_CHANNEL_T *channel = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, channel, uri), IBCS_OK);
    ASSERT_NE(channel, nullptr);
    EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
    EXPECT_EQ(channel, nullptr);
}

/* First zmq_msg_recv ENOMEM maps NOMEM and other errors map IO. */
TEST(Fault, RecvFault)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    expectRecvFault(api, threadId, ENOMEM, IBCS_NOMEM);
    expectRecvFault(api, threadId, EFAULT, IBCS_IO);
}

/* An independent CTRL channel keeps working after another close fails. */
TEST(Fault, CtrlSurvives)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();
    const std::vector<std::uint8_t> request(
        IBCS_FAULT_REQUEST, IBCS_FAULT_REQUEST + IBCS_FAULT_REQUEST_BYTES);

    const std::string uri = allocateLoopbackEndpoint();
    ASSERT_FALSE(uri.empty());
    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_FAULT_PEER_PATH, "rep", uri, "echo"));

    IBCS_CHANNEL_T *ctrl = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&ctrl, &options), IBCS_OK);
    ASSERT_NE(ctrl, nullptr);

    /* First CTRL call confirms the independent peer path is healthy. */
    std::array<std::uint8_t, IBCS_FAULT_BUFFER_BYTES> reply;
    reply.fill(IBCS_FAULT_SENTINEL);
    std::uint32_t replyLen = IBCS_FAULT_PRESET_LEN;
    const IBCS_INPUT_T requestView = {
        request.data(), static_cast<std::uint32_t>(request.size())};
    IBCS_OUTPUT_T replyView = {
        reply.data(), static_cast<std::uint32_t>(reply.size()), replyLen};
    ASSERT_EQ(ibcsCall(ctrl, &requestView, &replyView, IBCS_FAULT_TIMEOUT_MS),
              IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, static_cast<std::uint32_t>(request.size()));
    EXPECT_TRUE(std::equal(request.begin(), request.end(), reply.begin()));
    expectObservation(peer, request);

    /* Open a separate result channel and fail only its normal close. */
    IBCS_CHANNEL_T *result = nullptr;
    std::string resultUri;
    void *resultSocket = nullptr;
    ASSERT_TRUE(openBindChannel(result, resultUri, resultSocket, api));

    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
        ibcstest::IBCS_FAULT_PHASE_CLOSE, threadId, 1U, resultSocket, EINVAL);
    ASSERT_TRUE(api.armOp(&rule));

    const IBCS_STATUS_E closeStatus = ibcsClose(&result);
    const std::uint64_t hits = api.hitCountOp();
    EXPECT_EQ(closeStatus, IBCS_IO);
    EXPECT_EQ(result, nullptr);
    EXPECT_EQ(hits, 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, resultSocket, 1U);

    /* The independent CTRL channel still gets its own reply. */
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CALL);
    reply.fill(IBCS_FAULT_SENTINEL);
    replyLen = IBCS_FAULT_PRESET_LEN;
    const IBCS_INPUT_T requestView2 = {
        request.data(), static_cast<std::uint32_t>(request.size())};
    IBCS_OUTPUT_T replyView2 = {
        reply.data(), static_cast<std::uint32_t>(reply.size()), replyLen};
    EXPECT_EQ(ibcsCall(ctrl, &requestView2, &replyView2, IBCS_FAULT_TIMEOUT_MS),
              IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, static_cast<std::uint32_t>(request.size()));
    EXPECT_TRUE(std::equal(request.begin(), request.end(), reply.begin()));
    EXPECT_EQ(reply[request.size()], IBCS_FAULT_SENTINEL);
    EXPECT_EQ(api.hitCountOp(), 1U);
    expectObservation(peer, request);

    /* Reopening and closing the result channel normally still works. */
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_IDLE);
    result = nullptr;
    std::string reopenedUri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, result, reopenedUri), IBCS_OK);
    ASSERT_NE(result, nullptr);
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    EXPECT_EQ(ibcsClose(&result), IBCS_OK);
    EXPECT_EQ(result, nullptr);
    if (nullptr == result)
    {
        EXPECT_EQ(ibcsClose(&result), IBCS_OK);
    }
    EXPECT_EQ(api.hitCountOp(), 1U);

    EXPECT_EQ(ibcsClose(&ctrl), IBCS_OK);
    EXPECT_EQ(ctrl, nullptr);
    peer.closeInput();
    std::int32_t exitCode = -1;
    EXPECT_TRUE(peer.waitExit(exitCode, IBCS_FAULT_TIMEOUT_MS));
    EXPECT_EQ(exitCode, 0);
}

/* Non-matching symbol, thread, phase, sequence or socket must not fire. */
TEST(Fault, Selectors)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();

    std::uint64_t otherThreadId = 0U;
    std::thread probeThread(
        [&api, &otherThreadId]() { otherThreadId = api.currentThreadOp(); });
    probeThread.join();
    ASSERT_NE(otherThreadId, 0U);
    ASSERT_NE(otherThreadId, threadId);

    std::uint32_t dummyValue = 0U;
    const void *const wrongSocket = &dummyValue;

    /* Wrong phase: the close call happens in CLOSE, not OPEN. */
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        void *socket = nullptr;
        ASSERT_TRUE(openBindChannel(channel, uri, socket, api));
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
        const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
            ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
            ibcstest::IBCS_FAULT_PHASE_OPEN, threadId, 1U, socket, EINVAL);
        ASSERT_TRUE(api.armOp(&rule));
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
        EXPECT_EQ(api.hitCountOp(), 0U);
        api.resetOp();
    }

    /* Wrong thread: the close call happens on the main test thread. */
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        void *socket = nullptr;
        ASSERT_TRUE(openBindChannel(channel, uri, socket, api));
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
        const ibcstest::IBCS_FAULT_RULE_T rule =
            makeRule(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
                     ibcstest::IBCS_FAULT_PHASE_CLOSE, otherThreadId, 1U,
                     socket, EINVAL);
        ASSERT_TRUE(api.armOp(&rule));
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
        EXPECT_EQ(api.hitCountOp(), 0U);
        api.resetOp();
    }

    /* Wrong socket: the rule names an unrelated pointer. */
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        void *socket = nullptr;
        ASSERT_TRUE(openBindChannel(channel, uri, socket, api));
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
        const ibcstest::IBCS_FAULT_RULE_T rule =
            makeRule(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
                     ibcstest::IBCS_FAULT_PHASE_CLOSE, threadId, 1U,
                     wrongSocket, EINVAL);
        ASSERT_TRUE(api.armOp(&rule));
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
        EXPECT_EQ(api.hitCountOp(), 0U);
        api.resetOp();
    }

    /* Wrong sequence: only the first setsockopt call occurs on close. */
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        void *socket = nullptr;
        ASSERT_TRUE(openBindChannel(channel, uri, socket, api));
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
        const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
            ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT,
            ibcstest::IBCS_FAULT_PHASE_CLOSE, threadId, 2U, socket, EINVAL);
        ASSERT_TRUE(api.armOp(&rule));
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
        EXPECT_EQ(api.hitCountOp(), 0U);
        api.resetOp();
    }

    /* Wrong symbol: close uses setsockopt rather than zmq_send. */
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string uri;
        void *socket = nullptr;
        ASSERT_TRUE(openBindChannel(channel, uri, socket, api));
        api.resetOp();
        api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
        const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
            ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND,
            ibcstest::IBCS_FAULT_PHASE_CLOSE, threadId, 1U, socket, EINVAL);
        ASSERT_TRUE(api.armOp(&rule));
        EXPECT_EQ(ibcsClose(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
        EXPECT_EQ(api.hitCountOp(), 0U);
        api.resetOp();
    }
}

/* Pending REP reply gets one EAGAIN: zero-budget TIMEOUT then only close. */
TEST(Fault, ReplSend)
{
    IBCS_FAULT_API_T api = {};
    ASSERT_TRUE(resolveFaultApi(api))
        << "run with LD_PRELOAD of ibcs_fault_shim";
    IBCS_FAULT_SCOPE_T scope(api);
    const std::uint64_t threadId = api.currentThreadOp();
    const std::vector<std::uint8_t> request(
        IBCS_FAULT_REQUEST, IBCS_FAULT_REQUEST + IBCS_FAULT_REQUEST_BYTES);
    const std::vector<std::uint8_t> reply(
        IBCS_FAULT_REPLY, IBCS_FAULT_REPLY + IBCS_FAULT_REPLY_BYTES);

    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_NE(server, nullptr);
    void *const serverSocket = api.lastSocketOp();
    ASSERT_NE(serverSocket, nullptr);

    ibcstest::IBCS_PEER_PROCESS_T peer{};
    ASSERT_TRUE(peer.start(IBCS_FAULT_PEER_PATH, "req", uri, "inject"));
    ASSERT_TRUE(peer.sendVector(request));

    std::array<std::uint8_t, IBCS_FAULT_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_FAULT_SENTINEL);
    std::uint32_t actualLen = IBCS_FAULT_PRESET_LEN;
    IBCS_OUTPUT_T outputView = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    ASSERT_EQ(ibcsRecv(server, &outputView, IBCS_FAULT_TIMEOUT_MS), IBCS_OK);
    actualLen = outputView.len;
    EXPECT_EQ(actualLen, static_cast<std::uint32_t>(request.size()));
    EXPECT_TRUE(std::equal(request.begin(), request.end(), buffer.begin()));
    EXPECT_EQ(buffer[request.size()], IBCS_FAULT_SENTINEL);

    /* Refill the receive storage so the post-failure check is exact. */
    buffer.fill(IBCS_FAULT_SENTINEL);
    const std::array<std::uint8_t, IBCS_FAULT_BUFFER_BYTES> before = buffer;

    /* Reset counters, then fail the first pending reply send once. */
    api.resetOp();
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_SEND);
    const ibcstest::IBCS_FAULT_RULE_T rule = makeRule(
        ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND, ibcstest::IBCS_FAULT_PHASE_SEND,
        threadId, 1U, serverSocket, EAGAIN);
    ASSERT_TRUE(api.armOp(&rule));

    const IBCS_INPUT_T inputView = {reply.data(),
                                    static_cast<std::uint32_t>(reply.size())};
    const IBCS_STATUS_E sendStatus = ibcsSend(server, &inputView, 0U);
    const std::uint64_t hits = api.hitCountOp();
    EXPECT_EQ(sendStatus, IBCS_TIMEOUT);
    EXPECT_EQ(hits, 1U);
    ibcstest::IBCS_FAULT_HIT_T hit = {};
    ASSERT_TRUE(api.lastHitOp(&hit));
    expectHit(hit, rule, serverSocket, 1U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SEND), 1U);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT), 0U);

    /* A timed-out reply send invalidates the REP: only close remains. */
    actualLen = IBCS_FAULT_PRESET_LEN;
    const IBCS_INPUT_T inputView2 = {reply.data(),
                                     static_cast<std::uint32_t>(reply.size())};
    EXPECT_EQ(ibcsSend(server, &inputView2, 0U), IBCS_STATE);
    IBCS_OUTPUT_T outputView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), actualLen};
    EXPECT_EQ(ibcsRecv(server, &outputView2, 0U), IBCS_STATE);
    actualLen = outputView2.len;
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer, before);

    /* Close keeps the earlier TIMEOUT and does not set LINGER again. */
    api.setPhaseOp(ibcstest::IBCS_FAULT_PHASE_CLOSE);
    const IBCS_STATUS_E closeStatus = ibcsClose(&server);
    EXPECT_EQ(closeStatus, IBCS_OK);
    EXPECT_EQ(server, nullptr);
    EXPECT_EQ(sendStatus, IBCS_TIMEOUT);
    EXPECT_EQ(api.callCountOp(ibcstest::IBCS_FAULT_SYMBOL_ZMQ_SETSOCKOPT), 0U);
    EXPECT_EQ(api.hitCountOp(), 1U);

    peer.stop();
}
