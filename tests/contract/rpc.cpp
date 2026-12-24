/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        rpc.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public RPC request/reply behavior.
 * History:     2026-12-23  T009  initial RPC contract tests.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * request/reply round trips, server reply phases, reply capacity errors,
 * committed-timeout rebuild and unconnected client timeouts.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_RPC_PORT_ATTEMPTS = 16U;
/* Finite budget for local loopback request/reply tests. */
constexpr std::uint32_t IBCS_RPC_TIMEOUT_MS = 2000U;
/* Short positive budget for a committed request awaiting its reply. */
constexpr std::uint32_t IBCS_RPC_REPLY_WAIT_MS = 100U;
/* Short positive budget for an unconnected request client. */
constexpr std::uint32_t IBCS_RPC_UNCONNECTED_MS = 20U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_RPC_SENTINEL = 0xA5U;

/*
 * Function Name:    allocateLoopbackEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical tcp://127.0.0.1:<port> text, or an empty
 *                   string when no ephemeral loopback port was obtained.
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
 * Input:            role - role to open on a new loopback endpoint;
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
    for (std::uint32_t attempt = 0U; attempt < IBCS_RPC_PORT_ATTEMPTS;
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
 * Function Name:    isAllSentinel
 * Input:            buffer - output storage to inspect.
 * Output:           none
 * Returns:          True when every byte still holds the sentinel value.
 * Description:      Check that a failed call left its output unchanged.
 */
template <std::size_t N>
bool isAllSentinel(const std::array<std::uint8_t, N> &buffer)
{
    return std::all_of(buffer.begin(), buffer.end(), [](std::uint8_t value) {
        return IBCS_RPC_SENTINEL == value;
    });
}

/*
 * Shared readiness and release state between one server thread and the
 * client thread. No fixed sleep orders their operations.
 */
struct IBCS_RPC_SYNC_T
{
    std::mutex mutex;                   /* Guards the fields below. */
    std::condition_variable cond;       /* Wakes the peer thread. */
    bool openDone = false;              /* True after server open result. */
    IBCS_STATUS_E openStatus = IBCS_IO; /* Server channel open result. */
    std::string uri;                    /* Endpoint bound by the server. */
    bool releaseLateReply = false;      /* Releases a held late reply. */
    bool clientDone = false;            /* Releases server close. */

    /*
     * Function Name:    reportOpen
     * Input:            status - server channel open result;
     *                   endpoint - endpoint bound by the server.
     * Output:           openStatus, uri and openDone updated.
     * Returns:          none
     * Description:      Publish the server open result and wake waiters.
     */
    void reportOpen(IBCS_STATUS_E status, const std::string &endpoint)
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            openStatus = status;
            uri = endpoint;
            openDone = true;
        }
        cond.notify_all();
    }

    /*
     * Function Name:    waitOpen
     * Input:            none
     * Output:           endpoint - endpoint text bound by the server.
     * Returns:          The server channel open result.
     * Description:      Wait until the server thread reported its open
     *                   result and copy the bound endpoint.
     */
    IBCS_STATUS_E waitOpen(std::string &endpoint)
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock, [this]() { return openDone; });
        endpoint = uri;
        return openStatus;
    }

    /*
     * Function Name:    signalLateReply
     * Input:            none
     * Output:           releaseLateReply set to true.
     * Returns:          none
     * Description:      Allow the server to send a late reply after the
     *                   client already timed out on its request.
     */
    void signalLateReply()
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            releaseLateReply = true;
        }
        cond.notify_all();
    }

    /*
     * Function Name:    waitLateReply
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Block until the client signals that the late reply
     *                   may be sent.
     */
    void waitLateReply()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock, [this]() { return releaseLateReply; });
    }

    /*
     * Function Name:    signalClientDone
     * Input:            none
     * Output:           clientDone set to true.
     * Returns:          none
     * Description:      Tell the server that the client finished its last
     *                   call and the server may close its handle.
     */
    void signalClientDone()
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            clientDone = true;
        }
        cond.notify_all();
    }

    /*
     * Function Name:    waitClientDone
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Block until the client finished its calls so the
     *                   final reply is not racing with server close.
     */
    void waitClientDone()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock, [this]() { return clientDone; });
    }
};

/* Recorded outcomes of the short-request server thread. */
struct IBCS_RPC_SHORT_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;            /* Server channel open. */
    IBCS_STATUS_E firstRecvStatus = IBCS_IO;       /* First request recv. */
    std::uint32_t firstLen = 0U;                   /* First required length. */
    std::array<std::uint8_t, 3U> firstBytes = {};  /* Buffer after TOO_SMALL. */
    IBCS_STATUS_E repeatRecvStatus = IBCS_IO;      /* Repeated recv result. */
    std::uint32_t repeatLen = 0U;                  /* Length after repeat. */
    std::array<std::uint8_t, 3U> repeatBytes = {}; /* Buffer after repeat. */
    IBCS_STATUS_E refusalSendStatus = IBCS_IO;     /* Generic refusal send. */
    IBCS_STATUS_E secondRecvStatus = IBCS_IO;      /* Second request recv. */
    std::uint32_t secondLen = 0U;                  /* Second request length. */
    std::array<std::uint8_t, 8U> secondBytes = {}; /* Second buffer bytes. */
    IBCS_STATUS_E replySendStatus = IBCS_IO;       /* Normal reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;           /* Server channel close. */
};

/*
 * Function Name:    shortRequestServer
 * Input:            sync - open synchronizer shared with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle, receive a 4-byte request
 *                   with a 3-byte buffer, reject a repeated receive
 *                   locally, send one generic refusal, then serve the
 *                   next request with a normal reply.
 */
void shortRequestServer(IBCS_RPC_SYNC_T &sync, IBCS_RPC_SHORT_RESULT_T &result)
{
    IBCS_CHANNEL_T *rep = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, rep, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    std::uint8_t buf[3U];
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    std::uint32_t actualLen = 999U;
    IBCS_OUTPUT_T outputView = {buf, 3U, actualLen};
    result.firstRecvStatus = ibcsRecv(rep, &outputView, ms);
    actualLen = outputView.len;
    result.firstLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.firstBytes.begin());

    /* Repeated receive while awaiting a reply must fail locally. */
    actualLen = 999U;
    IBCS_OUTPUT_T outputView2 = {buf, 3U, actualLen};
    result.repeatRecvStatus = ibcsRecv(rep, &outputView2, 0U);
    actualLen = outputView2.len;
    result.repeatLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.repeatBytes.begin());

    const std::uint8_t refusal[] = {0x7FU};
    const IBCS_INPUT_T inputView = {
        refusal, static_cast<std::uint32_t>(sizeof(refusal))};
    result.refusalSendStatus = ibcsSend(rep, &inputView, ms);

    std::uint8_t nextBuf[8U];
    std::fill(std::begin(nextBuf), std::end(nextBuf), IBCS_RPC_SENTINEL);
    actualLen = 0U;
    IBCS_OUTPUT_T outputView3 = {
        nextBuf, static_cast<std::uint32_t>(sizeof(nextBuf)), actualLen};
    result.secondRecvStatus = ibcsRecv(rep, &outputView3, ms);
    actualLen = outputView3.len;
    result.secondLen = actualLen;
    std::copy(std::begin(nextBuf), std::end(nextBuf),
              result.secondBytes.begin());

    const std::uint8_t normalReply[] = {0x42U, 0x00U, 0x43U, 0x44U};
    const IBCS_INPUT_T inputView2 = {
        normalReply, static_cast<std::uint32_t>(sizeof(normalReply))};
    result.replySendStatus = ibcsSend(rep, &inputView2, ms);
    sync.waitClientDone();
    result.closeStatus = ibcsClose(&rep);
}

/* Recorded outcomes of the server-phase thread. */
struct IBCS_RPC_PHASE_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;            /* Server channel open. */
    IBCS_STATUS_E earlySendStatus = IBCS_IO;       /* Send before recv. */
    IBCS_STATUS_E firstRecvStatus = IBCS_IO;       /* First request recv. */
    std::uint32_t firstLen = 0U;                   /* First request length. */
    std::array<std::uint8_t, 8U> firstBytes = {};  /* First request bytes. */
    IBCS_STATUS_E invalidArgStatus = IBCS_IO;      /* Null data with len. */
    IBCS_STATUS_E limitStatus = IBCS_IO;           /* Oversized reply. */
    IBCS_STATUS_E replySendStatus = IBCS_IO;       /* Legal reply send. */
    IBCS_STATUS_E repeatedSendStatus = IBCS_IO;    /* Send before recv. */
    IBCS_STATUS_E secondRecvStatus = IBCS_IO;      /* Second request recv. */
    std::uint32_t secondLen = 0U;                  /* Second request size. */
    std::array<std::uint8_t, 8U> secondBytes = {}; /* Second request bytes. */
    IBCS_STATUS_E secondReplyStatus = IBCS_IO;     /* Second reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;           /* Server channel close. */
};

/*
 * Function Name:    serverPhaseServer
 * Input:            sync - open synchronizer shared with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle and exercise send before
 *                   receive, invalid and oversized replies while awaiting
 *                   a reply, the legal alternate reply, and another
 *                   request after returning to awaiting receive.
 */
void serverPhaseServer(IBCS_RPC_SYNC_T &sync, IBCS_RPC_PHASE_RESULT_T &result)
{
    IBCS_CHANNEL_T *rep = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, rep, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t earlyReply[] = {0x01U, 0x02U};
    const IBCS_INPUT_T inputView = {
        earlyReply, static_cast<std::uint32_t>(sizeof(earlyReply))};
    result.earlySendStatus = ibcsSend(rep, &inputView, ms);

    std::uint8_t buf[8U];
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                actualLen};
    result.firstRecvStatus = ibcsRecv(rep, &outputView, ms);
    actualLen = outputView.len;
    result.firstLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.firstBytes.begin());

    /* Invalid and oversized replies keep the awaiting-reply phase. */
    const IBCS_INPUT_T inputView2 = {nullptr, 1U};
    result.invalidArgStatus = ibcsSend(rep, &inputView2, ms);
    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    std::vector<std::uint8_t> overLimitBuffer(overLimit, 0U);
    const IBCS_INPUT_T inputView3 = {overLimitBuffer.data(), overLimit};
    result.limitStatus = ibcsSend(rep, &inputView3, ms);

    const std::uint8_t reply[] = {0x7EU, 0x00U};
    const IBCS_INPUT_T inputView4 = {reply,
                                     static_cast<std::uint32_t>(sizeof(reply))};
    result.replySendStatus = ibcsSend(rep, &inputView4, ms);

    /* A second send before the next request is rejected locally. */
    const IBCS_INPUT_T inputView5 = {reply,
                                     static_cast<std::uint32_t>(sizeof(reply))};
    result.repeatedSendStatus = ibcsSend(rep, &inputView5, ms);

    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    actualLen = 0U;
    IBCS_OUTPUT_T outputView2 = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                 actualLen};
    result.secondRecvStatus = ibcsRecv(rep, &outputView2, ms);
    actualLen = outputView2.len;
    result.secondLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.secondBytes.begin());

    const std::uint8_t reply2[] = {0x41U, 0x00U, 0x42U};
    const IBCS_INPUT_T inputView6 = {
        reply2, static_cast<std::uint32_t>(sizeof(reply2))};
    result.secondReplyStatus = ibcsSend(rep, &inputView6, ms);
    sync.waitClientDone();
    result.closeStatus = ibcsClose(&rep);
}

/* Recorded outcomes of the reply-capacity server thread. */
struct IBCS_RPC_TOO_SMALL_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;            /* Server channel open. */
    IBCS_STATUS_E firstRecvStatus = IBCS_IO;       /* First request recv. */
    std::uint32_t firstLen = 0U;                   /* First request length. */
    std::array<std::uint8_t, 8U> firstBytes = {};  /* First request bytes. */
    IBCS_STATUS_E firstReplyStatus = IBCS_IO;      /* First reply send. */
    IBCS_STATUS_E secondRecvStatus = IBCS_IO;      /* Second request recv. */
    std::uint32_t secondLen = 0U;                  /* Second request size. */
    std::array<std::uint8_t, 8U> secondBytes = {}; /* Second request bytes. */
    IBCS_STATUS_E secondReplyStatus = IBCS_IO;     /* Second reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;           /* Server channel close. */
};

/*
 * Function Name:    replyTooSmallServer
 * Input:            sync - open synchronizer shared with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle, answer the first request
 *                   with a 5-byte reply, then receive the next request
 *                   and answer it with a 3-byte reply.
 */
void replyTooSmallServer(IBCS_RPC_SYNC_T &sync,
                         IBCS_RPC_TOO_SMALL_RESULT_T &result)
{
    IBCS_CHANNEL_T *rep = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, rep, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    std::uint8_t buf[8U];
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                actualLen};
    result.firstRecvStatus = ibcsRecv(rep, &outputView, ms);
    actualLen = outputView.len;
    result.firstLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.firstBytes.begin());

    const std::uint8_t firstReply[] = {0x10U, 0x00U, 0x20U, 0x30U, 0x40U};
    const IBCS_INPUT_T inputView = {
        firstReply, static_cast<std::uint32_t>(sizeof(firstReply))};
    result.firstReplyStatus = ibcsSend(rep, &inputView, ms);

    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    actualLen = 0U;
    IBCS_OUTPUT_T outputView2 = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                 actualLen};
    result.secondRecvStatus = ibcsRecv(rep, &outputView2, ms);
    actualLen = outputView2.len;
    result.secondLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.secondBytes.begin());

    const std::uint8_t secondReply[] = {0x51U, 0x00U, 0x52U};
    const IBCS_INPUT_T inputView2 = {
        secondReply, static_cast<std::uint32_t>(sizeof(secondReply))};
    result.secondReplyStatus = ibcsSend(rep, &inputView2, ms);
    sync.waitClientDone();
    result.closeStatus = ibcsClose(&rep);
}

/* Recorded outcomes of the unconnected-server thread. */
struct IBCS_RPC_UNCONNECTED_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;          /* Server channel open. */
    IBCS_STATUS_E recvStatus = IBCS_IO;          /* First non-empty read. */
    std::uint32_t recvLen = 0U;                  /* Request length. */
    std::array<std::uint8_t, 8U> recvBytes = {}; /* Request bytes. */
    IBCS_STATUS_E replyStatus = IBCS_IO;         /* Reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;         /* Server channel close. */
};

/*
 * Function Name:    unconnectedServer
 * Input:            uri - loopback endpoint text to bind;
 *                   sync - open synchronizer shared with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle on the given endpoint,
 *                   receive the first request that actually arrives and
 *                   answer it with a 4-byte reply.
 */
void unconnectedServer(const std::string &uri, IBCS_RPC_SYNC_T &sync,
                       IBCS_RPC_UNCONNECTED_RESULT_T &result)
{
    IBCS_CHANNEL_T *rep = nullptr;
    const IBCS_CONFIG_T options = {IBCS_RPC_SERVER, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    result.openStatus = ibcsOpen(&rep, &options);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    std::uint8_t buf[8U];
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                actualLen};
    result.recvStatus = ibcsRecv(rep, &outputView, ms);
    actualLen = outputView.len;
    result.recvLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.recvBytes.begin());

    const std::uint8_t reply[] = {0x61U, 0x00U, 0x62U, 0x63U};
    const IBCS_INPUT_T inputView = {reply,
                                    static_cast<std::uint32_t>(sizeof(reply))};
    result.replyStatus = ibcsSend(rep, &inputView, ms);
    sync.waitClientDone();
    result.closeStatus = ibcsClose(&rep);
}

/* Recorded outcomes of the committed-timeout server thread. */
struct IBCS_RPC_TIMEOUT_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;            /* Server channel open. */
    IBCS_STATUS_E warmupRecvStatus = IBCS_IO;      /* Warmup recv result. */
    std::uint32_t warmupLen = 0U;                  /* Warmup request size. */
    std::array<std::uint8_t, 8U> warmupBytes = {}; /* Warmup bytes. */
    IBCS_STATUS_E warmupReplyStatus = IBCS_IO;     /* Warmup reply result. */
    IBCS_STATUS_E firstRecvStatus = IBCS_IO;       /* Timed out request. */
    std::uint32_t firstLen = 0U;                   /* Timed out size. */
    std::array<std::uint8_t, 8U> firstBytes = {};  /* Timed out bytes. */
    IBCS_STATUS_E lateReplyStatus = IBCS_IO;       /* Late reply result. */
    IBCS_STATUS_E secondRecvStatus = IBCS_IO;      /* Rebuilt request recv. */
    std::uint32_t secondLen = 0U;                  /* Rebuilt size. */
    std::array<std::uint8_t, 8U> secondBytes = {}; /* Rebuilt bytes. */
    IBCS_STATUS_E secondReplyStatus = IBCS_IO;     /* Rebuilt reply. */
    IBCS_STATUS_E closeStatus = IBCS_IO;           /* Server channel close. */
};

/*
 * Function Name:    timeoutServer
 * Input:            sync - open and late-reply synchronizer.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle, answer one warmup call,
 *                   receive the timed-out request and hold its reply
 *                   until the client signals, send that late reply, then
 *                   receive and answer the rebuilt client's next request.
 */
void timeoutServer(IBCS_RPC_SYNC_T &sync, IBCS_RPC_TIMEOUT_RESULT_T &result)
{
    IBCS_CHANNEL_T *rep = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, rep, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    std::uint8_t buf[8U];
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    std::uint32_t actualLen = 0U;
    IBCS_OUTPUT_T outputView = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                actualLen};
    result.warmupRecvStatus = ibcsRecv(rep, &outputView, ms);
    actualLen = outputView.len;
    result.warmupLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.warmupBytes.begin());
    const std::uint8_t pong[] = {0x50U, 0x4FU, 0x4EU, 0x47U};
    const IBCS_INPUT_T inputView = {pong,
                                    static_cast<std::uint32_t>(sizeof(pong))};
    result.warmupReplyStatus = ibcsSend(rep, &inputView, ms);

    /* Receive the request whose reply is withheld until the client stops. */
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    actualLen = 0U;
    IBCS_OUTPUT_T outputView2 = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                 actualLen};
    result.firstRecvStatus = ibcsRecv(rep, &outputView2, ms);
    actualLen = outputView2.len;
    result.firstLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.firstBytes.begin());
    sync.waitLateReply();
    const std::uint8_t lateReply[] = {0x4CU, 0x41U, 0x54U, 0x45U};
    const IBCS_INPUT_T inputView2 = {
        lateReply, static_cast<std::uint32_t>(sizeof(lateReply))};
    result.lateReplyStatus = ibcsSend(rep, &inputView2, ms);

    /* Only the rebuilt client's new request may arrive next. */
    std::fill(std::begin(buf), std::end(buf), IBCS_RPC_SENTINEL);
    actualLen = 0U;
    IBCS_OUTPUT_T outputView3 = {buf, static_cast<std::uint32_t>(sizeof(buf)),
                                 actualLen};
    result.secondRecvStatus = ibcsRecv(rep, &outputView3, ms);
    actualLen = outputView3.len;
    result.secondLen = actualLen;
    std::copy(std::begin(buf), std::end(buf), result.secondBytes.begin());
    const std::uint8_t replyB[] = {0x42U, 0x00U, 0x4FU, 0x4BU};
    const IBCS_INPUT_T inputView3 = {
        replyB, static_cast<std::uint32_t>(sizeof(replyB))};
    result.secondReplyStatus = ibcsSend(rep, &inputView3, ms);
    sync.waitClientDone();
    result.closeStatus = ibcsClose(&rep);
}

/*
 * Function Name:    openClientThread
 * Input:            sync - open synchronizer of the running server thread.
 * Output:           client - opened RPC_CLIENT handle on success.
 * Returns:          Server open status, or the client open status when the
 *                   server opened successfully.
 * Description:      Wait for the server open result, then open a client
 *                   handle on the endpoint bound by the server.
 */
IBCS_STATUS_E openClientAfterServer(IBCS_RPC_SYNC_T &sync,
                                    IBCS_CHANNEL_T *&client)
{
    std::string uri;
    const IBCS_STATUS_E serverOpen = sync.waitOpen(uri);
    if (IBCS_OK != serverOpen)
    {
        return serverOpen;
    }
    const IBCS_CONFIG_T options = {IBCS_RPC_CLIENT, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    return ibcsOpen(&client, &options);
}
}  // namespace

/* Short server buffer still awaits a reply and serves the next request. */
TEST(Rpc, ShortRequest)
{
    IBCS_RPC_SYNC_T sync{};
    IBCS_RPC_SHORT_RESULT_T result{};
    std::thread server(
        [&sync, &result]() { shortRequestServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterServer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsClose(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request[] = {0x11U, 0x00U, 0x22U, 0x33U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 777U;
    const IBCS_INPUT_T requestView = {
        request, static_cast<std::uint32_t>(sizeof(request))};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 1U);
    EXPECT_EQ(reply[0], 0x7FU);
    for (std::size_t i = 1U; i < reply.size(); ++i)
    {
        EXPECT_EQ(reply[i], IBCS_RPC_SENTINEL);
    }

    const std::uint8_t request2[] = {0x05U, 0x00U, 0x06U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x43U);
    EXPECT_EQ(reply[3], 0x44U);
    for (std::size_t i = 4U; i < reply.size(); ++i)
    {
        EXPECT_EQ(reply[i], IBCS_RPC_SENTINEL);
    }

    sync.signalClientDone();
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.firstRecvStatus, IBCS_TOO_SMALL);
    EXPECT_EQ(result.firstLen, 4U);
    EXPECT_TRUE(isAllSentinel(result.firstBytes));
    EXPECT_EQ(result.repeatRecvStatus, IBCS_STATE);
    EXPECT_EQ(result.repeatLen, 0U);
    EXPECT_TRUE(isAllSentinel(result.repeatBytes));
    EXPECT_EQ(result.refusalSendStatus, IBCS_OK);
    EXPECT_EQ(result.secondRecvStatus, IBCS_OK);
    EXPECT_EQ(result.secondLen, 3U);
    EXPECT_EQ(result.secondBytes[0], 0x05U);
    EXPECT_EQ(result.secondBytes[1], 0x00U);
    EXPECT_EQ(result.secondBytes[2], 0x06U);
    EXPECT_EQ(result.secondBytes[3], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.replySendStatus, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}

/* Basic call entry guards reject bad pointers and clear the length slot. */
TEST(Rpc, EntryGuards)
{
    IBCS_CHANNEL_T *client = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, client, uri), IBCS_OK);
    ASSERT_NE(client, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U};
    std::array<std::uint8_t, 4U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 55U;

    const IBCS_INPUT_T requestView = {request, 2U};
    EXPECT_EQ(ibcsCall(client, &requestView, nullptr, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = 55U;
    const IBCS_INPUT_T requestView2 = {request, 2U};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(nullptr, &requestView2, &replyView, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 0U);
    replyLen = 55U;
    const IBCS_INPUT_T requestView3 = {nullptr, 2U};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView2, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    replyLen = 55U;
    const IBCS_INPUT_T requestView4 = {request, 2U};
    IBCS_OUTPUT_T replyView3 = {nullptr, 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView4, &replyView3, IBCS_RPC_TIMEOUT_MS),
              IBCS_INVALID);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
}

/* Server phases reject wrong order locally and keep awaiting reply. */
TEST(Rpc, ServerPhase)
{
    IBCS_RPC_SYNC_T sync{};
    IBCS_RPC_PHASE_RESULT_T result{};
    std::thread server([&sync, &result]() { serverPhaseServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterServer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsClose(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request[] = {0x01U, 0x00U, 0x02U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 555U;
    const IBCS_INPUT_T requestView = {
        request, static_cast<std::uint32_t>(sizeof(request))};
    IBCS_OUTPUT_T replyView = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 2U);
    EXPECT_EQ(reply[0], 0x7EU);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], IBCS_RPC_SENTINEL);

    const std::uint8_t request2[] = {0x03U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 444U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 3U);
    EXPECT_EQ(reply[0], 0x41U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x42U);
    EXPECT_EQ(reply[3], IBCS_RPC_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.earlySendStatus, IBCS_STATE);
    EXPECT_EQ(result.firstRecvStatus, IBCS_OK);
    EXPECT_EQ(result.firstLen, 3U);
    EXPECT_EQ(result.firstBytes[0], 0x01U);
    EXPECT_EQ(result.firstBytes[1], 0x00U);
    EXPECT_EQ(result.firstBytes[2], 0x02U);
    EXPECT_EQ(result.firstBytes[3], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.invalidArgStatus, IBCS_INVALID);
    EXPECT_EQ(result.limitStatus, IBCS_LIMIT);
    EXPECT_EQ(result.replySendStatus, IBCS_OK);
    EXPECT_EQ(result.repeatedSendStatus, IBCS_STATE);
    EXPECT_EQ(result.secondRecvStatus, IBCS_OK);
    EXPECT_EQ(result.secondLen, 1U);
    EXPECT_EQ(result.secondBytes[0], 0x03U);
    EXPECT_EQ(result.secondBytes[1], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.secondReplyStatus, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}

/* A one-byte-short client reply buffer cannot re-fetch the consumed reply. */
TEST(Rpc, ReplyTooSmall)
{
    IBCS_RPC_SYNC_T sync{};
    IBCS_RPC_TOO_SMALL_RESULT_T result{};
    std::thread server(
        [&sync, &result]() { replyTooSmallServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterServer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsClose(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t request1[] = {0x01U, 0x00U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 777U;
    const IBCS_INPUT_T requestView = {
        request1, static_cast<std::uint32_t>(sizeof(request1))};
    IBCS_OUTPUT_T replyView = {reply.data(), 4U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_TOO_SMALL);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 5U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* The next new request yields its own reply, not the consumed one. */
    const std::uint8_t request2[] = {0x02U, 0x00U, 0x03U};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView2 = {
        request2, static_cast<std::uint32_t>(sizeof(request2))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 3U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView2, &replyView2, ms), IBCS_OK);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 3U);
    EXPECT_EQ(reply[0], 0x51U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x52U);
    EXPECT_EQ(reply[3], IBCS_RPC_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.firstRecvStatus, IBCS_OK);
    EXPECT_EQ(result.firstLen, 2U);
    EXPECT_EQ(result.firstBytes[0], 0x01U);
    EXPECT_EQ(result.firstBytes[1], 0x00U);
    EXPECT_EQ(result.firstBytes[2], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.firstReplyStatus, IBCS_OK);
    EXPECT_EQ(result.secondRecvStatus, IBCS_OK);
    EXPECT_EQ(result.secondLen, 3U);
    EXPECT_EQ(result.secondBytes[0], 0x02U);
    EXPECT_EQ(result.secondBytes[1], 0x00U);
    EXPECT_EQ(result.secondBytes[2], 0x03U);
    EXPECT_EQ(result.secondBytes[3], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.secondReplyStatus, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}

/* Unconnected call timeouts keep no request and a later peer gets only new. */
TEST(Rpc, UnconnectedTimeout)
{
    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    const std::uint8_t requestB[] = {0x0CU, 0x00U, 0x0DU, 0x0EU};
    IBCS_STATUS_E clientOpen = IBCS_IO;
    IBCS_STATUS_E firstStatus = IBCS_IO;
    std::uint32_t firstLen = 999U;
    std::array<std::uint8_t, 8U> firstReply = {};
    IBCS_STATUS_E secondStatus = IBCS_IO;
    std::uint32_t secondLen = 999U;
    std::array<std::uint8_t, 8U> secondReply = {};
    IBCS_STATUS_E callStatus = IBCS_IO;
    std::uint32_t replyLen = 999U;
    std::array<std::uint8_t, 8U> callReply = {};
    IBCS_RPC_UNCONNECTED_RESULT_T serverResult{};
    bool ran = false;

    for (std::uint32_t attempt = 0U; attempt < IBCS_RPC_PORT_ATTEMPTS;
         ++attempt)
    {
        IBCS_CHANNEL_T *client = nullptr;
        std::string uri;
        clientOpen = openFresh(IBCS_RPC_CLIENT, client, uri);
        if (IBCS_OK != clientOpen)
        {
            break;
        }

        firstReply.fill(IBCS_RPC_SENTINEL);
        firstLen = 999U;
        const IBCS_INPUT_T requestView = {
            requestA, static_cast<std::uint32_t>(sizeof(requestA))};
        IBCS_OUTPUT_T replyView = {firstReply.data(), 8U, firstLen};
        firstStatus = ibcsCall(client, &requestView, &replyView, 0U);
        firstLen = replyView.len;
        secondReply.fill(IBCS_RPC_SENTINEL);
        secondLen = 999U;
        const IBCS_INPUT_T requestView2 = {
            requestA, static_cast<std::uint32_t>(sizeof(requestA))};
        IBCS_OUTPUT_T replyView2 = {secondReply.data(), 8U, secondLen};
        secondStatus = ibcsCall(client, &requestView2, &replyView2,
                                IBCS_RPC_UNCONNECTED_MS);
        secondLen = replyView2.len;

        IBCS_RPC_SYNC_T sync{};
        serverResult = IBCS_RPC_UNCONNECTED_RESULT_T{};
        std::thread server([&uri, &sync, &serverResult]() {
            unconnectedServer(uri, sync, serverResult);
        });
        const IBCS_STATUS_E serverOpen = sync.waitOpen(uri);
        if (IBCS_OK != serverOpen)
        {
            static_cast<void>(ibcsClose(&client));
            server.join();
            if (IBCS_IO == serverOpen)
            {
                continue;
            }
            clientOpen = serverOpen;
            break;
        }

        callReply.fill(IBCS_RPC_SENTINEL);
        replyLen = 999U;
        const IBCS_INPUT_T requestView3 = {
            requestB, static_cast<std::uint32_t>(sizeof(requestB))};
        IBCS_OUTPUT_T replyView3 = {callReply.data(), 8U, replyLen};
        callStatus =
            ibcsCall(client, &requestView3, &replyView3, IBCS_RPC_TIMEOUT_MS);
        replyLen = replyView3.len;
        sync.signalClientDone();
        EXPECT_EQ(ibcsClose(&client), IBCS_OK);
        EXPECT_EQ(client, nullptr);
        server.join();
        ran = true;
        break;
    }

    ASSERT_TRUE(ran);
    EXPECT_EQ(clientOpen, IBCS_OK);
    EXPECT_EQ(firstStatus, IBCS_TIMEOUT);
    EXPECT_EQ(firstLen, 0U);
    EXPECT_TRUE(isAllSentinel(firstReply));
    EXPECT_EQ(secondStatus, IBCS_TIMEOUT);
    EXPECT_EQ(secondLen, 0U);
    EXPECT_TRUE(isAllSentinel(secondReply));
    EXPECT_EQ(callStatus, IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(callReply[0], 0x61U);
    EXPECT_EQ(callReply[1], 0x00U);
    EXPECT_EQ(callReply[2], 0x62U);
    EXPECT_EQ(callReply[3], 0x63U);
    EXPECT_EQ(callReply[4], IBCS_RPC_SENTINEL);
    EXPECT_EQ(serverResult.openStatus, IBCS_OK);
    EXPECT_EQ(serverResult.recvStatus, IBCS_OK);
    EXPECT_EQ(serverResult.recvLen, 4U);
    EXPECT_EQ(serverResult.recvBytes[0], 0x0CU);
    EXPECT_EQ(serverResult.recvBytes[1], 0x00U);
    EXPECT_EQ(serverResult.recvBytes[2], 0x0DU);
    EXPECT_EQ(serverResult.recvBytes[3], 0x0EU);
    EXPECT_EQ(serverResult.recvBytes[4], IBCS_RPC_SENTINEL);
    EXPECT_EQ(serverResult.replyStatus, IBCS_OK);
    EXPECT_EQ(serverResult.closeStatus, IBCS_OK);
}

/* A committed timeout discards the old REQ and next call rebuilds it. */
TEST(Rpc, TimeoutRebuild)
{
    IBCS_RPC_SYNC_T sync{};
    IBCS_RPC_TIMEOUT_RESULT_T result{};
    std::thread server([&sync, &result]() { timeoutServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterServer(sync, client);
    if (IBCS_OK != openStatus)
    {
        sync.signalLateReply();
        sync.signalClientDone();
        if (nullptr != client)
        {
            static_cast<void>(ibcsClose(&client));
        }
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    const std::uint32_t ms = IBCS_RPC_TIMEOUT_MS;
    const std::uint8_t ping[] = {0x50U, 0x49U, 0x4EU, 0x47U};
    std::array<std::uint8_t, 8U> reply;
    reply.fill(IBCS_RPC_SENTINEL);
    std::uint32_t replyLen = 123U;
    const IBCS_INPUT_T requestView = {ping,
                                      static_cast<std::uint32_t>(sizeof(ping))};
    IBCS_OUTPUT_T replyView = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView, &replyView, ms), IBCS_OK);
    replyLen = replyView.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x50U);
    EXPECT_EQ(reply[1], 0x4FU);
    EXPECT_EQ(reply[2], 0x4EU);
    EXPECT_EQ(reply[3], 0x47U);
    EXPECT_EQ(reply[4], IBCS_RPC_SENTINEL);

    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 777U;
    const IBCS_INPUT_T requestView2 = {
        requestA, static_cast<std::uint32_t>(sizeof(requestA))};
    IBCS_OUTPUT_T replyView2 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(
        ibcsCall(client, &requestView2, &replyView2, IBCS_RPC_REPLY_WAIT_MS),
        IBCS_TIMEOUT);
    replyLen = replyView2.len;
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Release the held late reply before the next call rebuilds. */
    sync.signalLateReply();

    const std::uint8_t requestB[] = {0x0BU, 0x00U, 0x0CU, 0x0DU};
    reply.fill(IBCS_RPC_SENTINEL);
    replyLen = 666U;
    const IBCS_INPUT_T requestView3 = {
        requestB, static_cast<std::uint32_t>(sizeof(requestB))};
    IBCS_OUTPUT_T replyView3 = {reply.data(), 8U, replyLen};
    EXPECT_EQ(ibcsCall(client, &requestView3, &replyView3, ms), IBCS_OK);
    replyLen = replyView3.len;
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x4FU);
    EXPECT_EQ(reply[3], 0x4BU);
    EXPECT_EQ(reply[4], IBCS_RPC_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.warmupRecvStatus, IBCS_OK);
    EXPECT_EQ(result.warmupLen, 4U);
    EXPECT_EQ(result.warmupBytes[0], 0x50U);
    EXPECT_EQ(result.warmupBytes[1], 0x49U);
    EXPECT_EQ(result.warmupBytes[2], 0x4EU);
    EXPECT_EQ(result.warmupBytes[3], 0x47U);
    EXPECT_EQ(result.warmupBytes[4], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.warmupReplyStatus, IBCS_OK);
    EXPECT_EQ(result.firstRecvStatus, IBCS_OK);
    EXPECT_EQ(result.firstLen, 3U);
    EXPECT_EQ(result.firstBytes[0], 0x0AU);
    EXPECT_EQ(result.firstBytes[1], 0x00U);
    EXPECT_EQ(result.firstBytes[2], 0x0BU);
    EXPECT_EQ(result.firstBytes[3], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.lateReplyStatus, IBCS_OK);
    EXPECT_EQ(result.secondRecvStatus, IBCS_OK);
    EXPECT_EQ(result.secondLen, 4U);
    EXPECT_EQ(result.secondBytes[0], 0x0BU);
    EXPECT_EQ(result.secondBytes[1], 0x00U);
    EXPECT_EQ(result.secondBytes[2], 0x0CU);
    EXPECT_EQ(result.secondBytes[3], 0x0DU);
    EXPECT_EQ(result.secondBytes[4], IBCS_RPC_SENTINEL);
    EXPECT_EQ(result.secondReplyStatus, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}
