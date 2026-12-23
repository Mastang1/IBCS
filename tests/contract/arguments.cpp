/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        arguments.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public argument and postcondition matrix.
 * History:     2026-12-23  T010  initial argument and postcondition matrix.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * M1 pointer, length-slot and handle guards, M2 role and phase guards across
 * all four roles, local M+1 rejection with valid buffers, zero/equal/short
 * receive capacity handling, length-slot clearing and phase preservation
 * after rejected operations.
 */
#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"

namespace
{
/* Bounded attempts when a fresh port races with another local binder. */
constexpr std::uint32_t IBCS_ARG_PORT_ATTEMPTS = 16U;
/* Finite loopback budget for legal request and reply transfers. */
constexpr std::uint32_t IBCS_ARG_TIMEOUT_MS = 2000U;
/* Short budget for a committed request awaiting a withheld reply. */
constexpr std::uint32_t IBCS_ARG_REPLY_WAIT_MS = 100U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_ARG_SENTINEL = 0xA5U;
/* Pre-set length value that every error path must clear to zero. */
constexpr std::uint32_t IBCS_ARG_PRESET_LEN = 99U;
/* Output storage large enough for every small matrix payload. */
constexpr std::uint32_t IBCS_ARG_BUFFER_BYTES = 8U;
/* Length of the five-byte capacity matrix payloads. */
constexpr std::uint32_t IBCS_ARG_PAYLOAD_BYTES = 5U;
/* Five-byte request payload used by the RPC capacity matrix cases. */
constexpr std::uint8_t IBCS_ARG_REQUEST_PATTERN[IBCS_ARG_PAYLOAD_BYTES] = {
    0x41U, 0x00U, 0xFFU, 0x42U, 0x10U};
/* Five-byte reply payload used by the RPC capacity matrix cases. */
constexpr std::uint8_t IBCS_ARG_REPLY_PATTERN[IBCS_ARG_PAYLOAD_BYTES] = {
    0x51U, 0x00U, 0x52U, 0x53U, 0x20U};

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
 * Returns:          Result of the last ibcsOpenChannel attempt.
 * Description:      Allocate fresh loopback ports and retry only on
 *                   IBCS_IO, covering bind races with a bounded count.
 */
IBCS_STATUS_E openFresh(IBCS_ROLE_E role, IBCS_CHANNEL_T *&channel,
                        std::string &uri)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_ARG_PORT_ATTEMPTS;
         ++attempt)
    {
        uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            status = IBCS_IO;
            continue;
        }
        status = ibcsOpenChannel(&channel, role, uri.c_str());
        if ((IBCS_OK == status) || (IBCS_IO != status))
        {
            return status;
        }
    }
    return status;
}

/*
 * Function Name:    openPair
 * Input:            none
 * Output:           tx - opened STREAM_TX handle on success;
 *                   rx - opened STREAM_RX handle on success;
 *                   uri - endpoint text selected by the helper.
 * Returns:          Result of the last open attempt.
 * Description:      Open a bound STREAM_TX handle on a fresh loopback
 *                   endpoint, then connect a STREAM_RX handle to it.
 */
IBCS_STATUS_E openPair(IBCS_CHANNEL_T *&tx, IBCS_CHANNEL_T *&rx,
                       std::string &uri)
{
    IBCS_STATUS_E status = openFresh(IBCS_STREAM_TX, tx, uri);
    if (IBCS_OK != status)
    {
        return status;
    }
    rx = nullptr;
    status = ibcsOpenChannel(&rx, IBCS_STREAM_RX, uri.c_str());
    if (IBCS_OK != status)
    {
        static_cast<void>(ibcsCloseChannel(&tx));
        return status;
    }
    return IBCS_OK;
}

/*
 * Function Name:    isAllSentinel
 * Input:            buffer - output storage to inspect.
 * Output:           none
 * Returns:          True when every byte still holds the sentinel value.
 * Description:      Check that a failed or small-capacity receive left
 *                   its output storage unchanged.
 */
template <std::size_t N>
bool isAllSentinel(const std::array<std::uint8_t, N> &buffer)
{
    return std::all_of(buffer.begin(), buffer.end(), [](std::uint8_t value) {
        return IBCS_ARG_SENTINEL == value;
    });
}

/*
 * Shared readiness and release state between one peer thread and the
 * caller thread. No fixed sleep orders their operations.
 */
struct IBCS_ARG_SYNC_T
{
    std::mutex mutex;                   /* Guards the fields below. */
    std::condition_variable cond;       /* Wakes the peer thread. */
    bool openDone = false;              /* True after peer open result. */
    IBCS_STATUS_E openStatus = IBCS_IO; /* Peer channel open result. */
    std::string uri;                    /* Endpoint bound by the peer. */
    bool releaseLateReply = false;      /* Releases a held late reply. */
    bool clientDone = false;            /* Releases peer close. */

    /*
     * Function Name:    reportOpen
     * Input:            status - peer channel open result;
     *                   endpoint - endpoint bound by the peer.
     * Output:           openStatus, uri and openDone updated.
     * Returns:          none
     * Description:      Publish the peer open result and wake waiters.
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
     * Output:           endpoint - endpoint text bound by the peer.
     * Returns:          The peer channel open result.
     * Description:      Wait until the peer thread reported its open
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
     * Description:      Allow the peer to send a late reply after the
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
     * Description:      Tell the peer that the client finished its last
     *                   call and the peer may close its handle.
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
     *                   final reply is not racing with peer close.
     */
    void waitClientDone()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock, [this]() { return clientDone; });
    }
};

/*
 * Function Name:    openClientAfterPeer
 * Input:            sync - open synchronizer of the running peer thread.
 * Output:           client - opened RPC_CLIENT handle on success.
 * Returns:          Peer open status, or the client open status when the
 *                   peer opened successfully.
 * Description:      Wait for the peer open result, then open a client
 *                   handle on the endpoint bound by the peer.
 */
IBCS_STATUS_E openClientAfterPeer(IBCS_ARG_SYNC_T &sync,
                                  IBCS_CHANNEL_T *&client)
{
    std::string uri;
    const IBCS_STATUS_E peerOpen = sync.waitOpen(uri);
    if (IBCS_OK != peerOpen)
    {
        return peerOpen;
    }
    return ibcsOpenChannel(&client, IBCS_RPC_CLIENT, uri.c_str());
}

/* One role row of the illegal-operation guard matrix. */
struct IBCS_ARG_ROLE_CASE_T
{
    IBCS_ROLE_E role; /* Opened role under test. */
    bool callAllowed; /* True when call is legal in the initial phase. */
    bool sendAllowed; /* True when send is legal in the initial phase. */
    bool recvAllowed; /* True when recv is legal in the initial phase. */
};

/* Recorded status, length slot and buffer of one matrix operation. */
struct IBCS_ARG_PROBE_RESULT_T
{
    IBCS_STATUS_E status = IBCS_IO; /* Returned status code. */
    std::uint32_t length = 0U;      /* Length slot after the operation. */
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> bytes = {}; /* Buffer. */
};

/* Recorded outcomes of the RPC server sequence thread. */
struct IBCS_ARG_SEQUENCE_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;        /* Server open result. */
    IBCS_ARG_PROBE_RESULT_T awaitCall = {};    /* Call before recv. */
    IBCS_STATUS_E awaitSend = IBCS_IO;         /* Send before recv. */
    IBCS_ARG_PROBE_RESULT_T awaitBadRecv = {}; /* Null data recv. */
    IBCS_ARG_PROBE_RESULT_T firstRecv = {};    /* First request recv. */
    IBCS_ARG_PROBE_RESULT_T replyCall = {};    /* Call awaiting reply. */
    IBCS_ARG_PROBE_RESULT_T repeatRecv = {};   /* Repeat recv awaiting. */
    IBCS_ARG_PROBE_RESULT_T zeroRecv = {};     /* Zero-cap repeat recv. */
    IBCS_STATUS_E badSend = IBCS_IO;           /* Null data reply send. */
    IBCS_STATUS_E overSend = IBCS_IO;          /* M+1 reply send. */
    IBCS_STATUS_E firstReply = IBCS_IO;        /* Legal reply send. */
    IBCS_STATUS_E afterReplySend = IBCS_IO;    /* Send after reply. */
    IBCS_ARG_PROBE_RESULT_T secondRecv = {};   /* Second request recv. */
    IBCS_STATUS_E secondReply = IBCS_IO;       /* Second reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;       /* Server close result. */
};

/*
 * Function Name:    sequenceServer
 * Input:            sync - open and release synchronizer with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle and exercise illegal
 *                   operations before receive, while awaiting a reply and
 *                   after a reply, then serve two legal requests.
 */
void sequenceServer(IBCS_ARG_SYNC_T &sync, IBCS_ARG_SEQUENCE_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, server, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    const std::uint8_t requestBytes[] = {0x01U, 0x00U, 0x02U};
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};

    /* Awaiting receive: call and send are illegal, bad recv stays local. */
    result.awaitCall.bytes.fill(IBCS_ARG_SENTINEL);
    result.awaitCall.length = IBCS_ARG_PRESET_LEN;
    result.awaitCall.status =
        ibcsCallChannel(server, requestBytes, 3U, result.awaitCall.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.awaitCall.length, 0U);
    result.awaitSend = ibcsSendMessage(server, payload, 4U, 0U);
    result.awaitBadRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.awaitBadRecv.length = IBCS_ARG_PRESET_LEN;
    result.awaitBadRecv.status =
        ibcsRecvMessage(server, nullptr, 1U, &result.awaitBadRecv.length, 0U);

    result.firstRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.firstRecv.length = IBCS_ARG_PRESET_LEN;
    result.firstRecv.status =
        ibcsRecvMessage(server, result.firstRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.firstRecv.length, ms);

    /* Awaiting reply: call, repeat recv and zero-cap recv are illegal. */
    result.replyCall.bytes.fill(IBCS_ARG_SENTINEL);
    result.replyCall.length = IBCS_ARG_PRESET_LEN;
    result.replyCall.status =
        ibcsCallChannel(server, requestBytes, 3U, result.replyCall.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.replyCall.length, 0U);
    result.repeatRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.repeatRecv.length = IBCS_ARG_PRESET_LEN;
    result.repeatRecv.status =
        ibcsRecvMessage(server, result.repeatRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.repeatRecv.length, 0U);
    result.zeroRecv.length = IBCS_ARG_PRESET_LEN;
    result.zeroRecv.status =
        ibcsRecvMessage(server, nullptr, 0U, &result.zeroRecv.length, 0U);

    /* Invalid and oversized replies keep awaiting a reply. */
    result.badSend = ibcsSendMessage(server, nullptr, 1U, 0U);
    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    std::vector<std::uint8_t> overLimitBuffer(overLimit, IBCS_ARG_SENTINEL);
    result.overSend =
        ibcsSendMessage(server, overLimitBuffer.data(), overLimit, 0U);

    const std::uint8_t firstReplyBytes[] = {0x52U, 0x00U, 0x51U, 0x53U};
    result.firstReply = ibcsSendMessage(server, firstReplyBytes, 4U, ms);
    result.afterReplySend = ibcsSendMessage(server, firstReplyBytes, 4U, 0U);

    result.secondRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.secondRecv.length = IBCS_ARG_PRESET_LEN;
    result.secondRecv.status =
        ibcsRecvMessage(server, result.secondRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.secondRecv.length, ms);
    const std::uint8_t secondReplyBytes[] = {0x41U};
    result.secondReply = ibcsSendMessage(server, secondReplyBytes, 1U, ms);

    sync.waitClientDone();
    result.closeStatus = ibcsCloseChannel(&server);
}

/* Recorded outcomes of the limit server thread. */
struct IBCS_ARG_LIMIT_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;     /* Server open result. */
    IBCS_ARG_PROBE_RESULT_T earlyCall = {}; /* Call before recv. */
    IBCS_STATUS_E earlySend = IBCS_IO;      /* Send before recv. */
    IBCS_ARG_PROBE_RESULT_T firstRecv = {}; /* Legal request recv. */
    IBCS_STATUS_E overReply = IBCS_IO;      /* M+1 reply awaiting. */
    IBCS_STATUS_E replyStatus = IBCS_IO;    /* Legal reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;    /* Server close result. */
};

/*
 * Function Name:    limitServer
 * Input:            overLimitBuffer - valid M+1 byte request buffer;
 *                   overLimit - byte length equal to M+1;
 *                   sync - open and release synchronizer with the client.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle, reject illegal and
 *                   oversized operations locally, then receive the client
 *                   legal request and send an oversized and a legal reply.
 */
void limitServer(const std::vector<std::uint8_t> &overLimitBuffer,
                 std::uint32_t overLimit, IBCS_ARG_SYNC_T &sync,
                 IBCS_ARG_LIMIT_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, server, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;

    /* Wrong role or phase errors precede the local length limit. */
    result.earlyCall.bytes.fill(IBCS_ARG_SENTINEL);
    result.earlyCall.length = IBCS_ARG_PRESET_LEN;
    result.earlyCall.status =
        ibcsCallChannel(server, overLimitBuffer.data(), overLimit,
                        result.earlyCall.bytes.data(), IBCS_ARG_BUFFER_BYTES,
                        &result.earlyCall.length, 0U);
    result.earlySend =
        ibcsSendMessage(server, overLimitBuffer.data(), overLimit, 0U);

    result.firstRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.firstRecv.length = IBCS_ARG_PRESET_LEN;
    result.firstRecv.status =
        ibcsRecvMessage(server, result.firstRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.firstRecv.length, ms);

    /* A legal reply phase rejects M+1 locally without changing phase. */
    result.overReply =
        ibcsSendMessage(server, overLimitBuffer.data(), overLimit, 0U);
    const std::uint8_t replyBytes[] = {0x61U, 0x00U, 0x62U, 0x63U};
    result.replyStatus = ibcsSendMessage(server, replyBytes, 4U, ms);

    sync.waitClientDone();
    result.closeStatus = ibcsCloseChannel(&server);
}

/* One row of the request and reply capacity matrix. */
struct IBCS_ARG_CAPACITY_CASE_T
{
    std::uint32_t requestLen; /* Request payload length in bytes. */
    std::uint32_t serverCap;  /* Server receive capacity in bytes. */
    std::uint32_t replyLen;   /* Reply payload length in bytes. */
    std::uint32_t clientCap;  /* Client reply capacity in bytes. */
};

/* One row of the stream receive capacity matrix. */
struct IBCS_ARG_STREAM_CAP_T
{
    std::uint32_t payloadLen; /* Message payload length in bytes. */
    std::uint32_t cap;        /* Receiver capacity in bytes. */
};

/* Recorded outcomes of one RPC capacity case. */
struct IBCS_ARG_CAPACITY_SLOT_T
{
    IBCS_STATUS_E recvStatus = IBCS_IO; /* Server recv status. */
    std::uint32_t recvLen = 0U;         /* Length after recv. */
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> recvBytes = {}; /* Data. */
    IBCS_STATUS_E sendStatus = IBCS_IO; /* Server reply send status. */
};

/* Recorded outcomes of the RPC capacity server thread. */
struct IBCS_ARG_CAPACITY_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;          /* Server open result. */
    std::vector<IBCS_ARG_CAPACITY_SLOT_T> slots; /* Per-case outcomes. */
    IBCS_STATUS_E closeStatus = IBCS_IO;         /* Server close result. */
};

/*
 * Function Name:    capacityServer
 * Input:            cases - request and reply capacity matrix rows;
 *                   sync - open and release synchronizer with the client.
 * Output:           result - recorded per-case server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle and serve each matrix case
 *                   by receiving one request with the row capacity and
 *                   sending the row reply payload.
 */
void capacityServer(const std::vector<IBCS_ARG_CAPACITY_CASE_T> &cases,
                    IBCS_ARG_SYNC_T &sync, IBCS_ARG_CAPACITY_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, server, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    result.slots.reserve(cases.size());
    for (const IBCS_ARG_CAPACITY_CASE_T &entry : cases)
    {
        IBCS_ARG_CAPACITY_SLOT_T slot{};
        slot.recvBytes.fill(IBCS_ARG_SENTINEL);
        std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
        void *receiveData = nullptr;
        if (0U < entry.serverCap)
        {
            receiveData = slot.recvBytes.data();
        }
        slot.recvStatus = ibcsRecvMessage(server, receiveData, entry.serverCap,
                                          &actualLen, ms);
        slot.recvLen = actualLen;

        const void *replyData = nullptr;
        if (0U < entry.replyLen)
        {
            replyData = IBCS_ARG_REPLY_PATTERN;
        }
        slot.sendStatus =
            ibcsSendMessage(server, replyData, entry.replyLen, ms);
        result.slots.push_back(slot);
    }

    sync.waitClientDone();
    result.closeStatus = ibcsCloseChannel(&server);
}

/* Recorded outcomes of the rebuild server thread. */
struct IBCS_ARG_REBUILD_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;      /* Server open result. */
    IBCS_ARG_PROBE_RESULT_T warmupRecv = {}; /* Warmup request recv. */
    IBCS_STATUS_E warmupReply = IBCS_IO;     /* Warmup reply send. */
    IBCS_ARG_PROBE_RESULT_T firstRecv = {};  /* Timed-out request recv. */
    IBCS_STATUS_E lateReply = IBCS_IO;       /* Late reply send. */
    IBCS_ARG_PROBE_RESULT_T secondRecv = {}; /* Rebuilt request recv. */
    IBCS_STATUS_E secondReply = IBCS_IO;     /* Rebuilt reply send. */
    IBCS_STATUS_E closeStatus = IBCS_IO;     /* Server close result. */
};

/*
 * Function Name:    rebuildServer
 * Input:            sync - open, late-reply and release synchronizer.
 * Output:           result - recorded server outcomes.
 * Returns:          none
 * Description:      Open an RPC_SERVER handle, answer one warmup call,
 *                   receive the call whose reply is withheld until the
 *                   client reports errors, send the late reply, then
 *                   answer the rebuilt client next request.
 */
void rebuildServer(IBCS_ARG_SYNC_T &sync, IBCS_ARG_REBUILD_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    result.openStatus = openFresh(IBCS_RPC_SERVER, server, uri);
    sync.reportOpen(result.openStatus, uri);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }

    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    result.warmupRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.warmupRecv.length = IBCS_ARG_PRESET_LEN;
    result.warmupRecv.status =
        ibcsRecvMessage(server, result.warmupRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.warmupRecv.length, ms);
    const std::uint8_t pong[] = {0x50U, 0x4FU, 0x4EU, 0x47U};
    result.warmupReply = ibcsSendMessage(server, pong, 4U, ms);

    result.firstRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.firstRecv.length = IBCS_ARG_PRESET_LEN;
    result.firstRecv.status =
        ibcsRecvMessage(server, result.firstRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.firstRecv.length, ms);
    sync.waitLateReply();
    const std::uint8_t lateReply[] = {0x4CU, 0x41U, 0x54U, 0x45U};
    result.lateReply = ibcsSendMessage(server, lateReply, 4U, ms);

    result.secondRecv.bytes.fill(IBCS_ARG_SENTINEL);
    result.secondRecv.length = IBCS_ARG_PRESET_LEN;
    result.secondRecv.status =
        ibcsRecvMessage(server, result.secondRecv.bytes.data(),
                        IBCS_ARG_BUFFER_BYTES, &result.secondRecv.length, ms);
    const std::uint8_t replyB[] = {0x42U, 0x00U, 0x4FU, 0x4BU};
    result.secondReply = ibcsSendMessage(server, replyB, 4U, ms);

    sync.waitClientDone();
    result.closeStatus = ibcsCloseChannel(&server);
}
}  // namespace

/* Illegal operations leave length slots zero and buffers untouched. */
TEST(Arguments, Guard)
{
    /*
     * Seed case: a stream sender handle rejects receive with a pre-set
     * length slot and a sentinel-filled buffer, and clears the slot.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);

    std::array<std::uint8_t, 4U> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(tx, buffer.data(), 4U, &actualLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_EQ(buffer[0], 0xA5U);
    EXPECT_TRUE(isAllSentinel(buffer));
    EXPECT_EQ(ibcsCloseChannel(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /* Four-role matrix of illegal operations and legal follow-up. */
    const IBCS_ARG_ROLE_CASE_T cases[] = {{IBCS_RPC_CLIENT, true, false, false},
                                          {IBCS_RPC_SERVER, false, false, true},
                                          {IBCS_STREAM_TX, false, true, false},
                                          {IBCS_STREAM_RX, false, false, true}};
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    for (const IBCS_ARG_ROLE_CASE_T &entry : cases)
    {
        IBCS_CHANNEL_T *channel = nullptr;
        std::string endpoint;
        const IBCS_STATUS_E openStatus =
            openFresh(entry.role, channel, endpoint);
        EXPECT_EQ(openStatus, IBCS_OK);
        if (IBCS_OK != openStatus)
        {
            continue;
        }
        ASSERT_NE(channel, nullptr);

        /* Call is legal only for the RPC client. */
        if (!entry.callAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
            reply.fill(IBCS_ARG_SENTINEL);
            std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
            EXPECT_EQ(
                ibcsCallChannel(channel, payload, payloadSize, reply.data(),
                                IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
                IBCS_STATE);
            EXPECT_EQ(replyLen, 0U);
            EXPECT_TRUE(isAllSentinel(reply));
        }
        /* Send is legal only for the stream sender role. */
        if (!entry.sendAllowed)
        {
            EXPECT_EQ(ibcsSendMessage(channel, payload, payloadSize, 0U),
                      IBCS_STATE);
        }
        /* Recv is legal only for the stream receiver role. */
        if (!entry.recvAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> receive;
            receive.fill(IBCS_ARG_SENTINEL);
            std::uint32_t received = IBCS_ARG_PRESET_LEN;
            EXPECT_EQ(ibcsRecvMessage(channel, receive.data(),
                                      IBCS_ARG_BUFFER_BYTES, &received, 0U),
                      IBCS_STATE);
            EXPECT_EQ(received, 0U);
            EXPECT_TRUE(isAllSentinel(receive));
        }

        /*
         * After every rejection the legal operation still reaches the
         * transport and times out on an idle or unconnected channel,
         * proving that the handle kept its initial phase.
         */
        if (entry.callAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
            reply.fill(IBCS_ARG_SENTINEL);
            std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
            EXPECT_EQ(
                ibcsCallChannel(channel, payload, payloadSize, reply.data(),
                                IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
                IBCS_TIMEOUT);
            EXPECT_EQ(replyLen, 0U);
            EXPECT_TRUE(isAllSentinel(reply));
        }
        if (entry.sendAllowed)
        {
            EXPECT_EQ(ibcsSendMessage(channel, payload, payloadSize, 0U),
                      IBCS_TIMEOUT);
        }
        if (entry.recvAllowed)
        {
            std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> receive;
            receive.fill(IBCS_ARG_SENTINEL);
            std::uint32_t received = IBCS_ARG_PRESET_LEN;
            EXPECT_EQ(ibcsRecvMessage(channel, receive.data(),
                                      IBCS_ARG_BUFFER_BYTES, &received, 0U),
                      IBCS_TIMEOUT);
            EXPECT_EQ(received, 0U);
            EXPECT_TRUE(isAllSentinel(receive));
        }
        EXPECT_EQ(ibcsCloseChannel(&channel), IBCS_OK);
        EXPECT_EQ(channel, nullptr);
    }
}

/* M1 handles, length slots, null data and zero-size null rules. */
TEST(Arguments, ParameterGuards)
{
    /* Open one handle per role on separate fresh endpoints. */
    IBCS_CHANNEL_T *client = nullptr;
    IBCS_CHANNEL_T *server = nullptr;
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, client, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_EQ(openFresh(IBCS_STREAM_RX, rx, uri), IBCS_OK);
    ASSERT_NE(client, nullptr);
    ASSERT_NE(server, nullptr);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U};
    const std::uint32_t requestSize =
        static_cast<std::uint32_t>(sizeof(request));
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;

    /* Null handle: entries reject and non-null length slots clear. */
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    /* The call entry clears its length slot before the handle check. */
    EXPECT_EQ(ibcsCallChannel(nullptr, request, requestSize, buffer.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(nullptr, nullptr, 0U, nullptr, 0U, &replyLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(ibcsSendMessage(nullptr, request, requestSize, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsSendMessage(nullptr, nullptr, 0U, 0U), IBCS_INVALID);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    /* The recv entry clears its length slot before the handle check. */
    EXPECT_EQ(ibcsRecvMessage(nullptr, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(nullptr, nullptr, 0U, &actualLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(actualLen, 0U);

    /*
     * Required length slots reject with INVALID and leave both the call
     * reply storage and the receive storage unchanged.
     */
    buffer.fill(IBCS_ARG_SENTINEL);
    EXPECT_EQ(ibcsCallChannel(client, request, requestSize, buffer.data(),
                              IBCS_ARG_BUFFER_BYTES, nullptr, 0U),
              IBCS_INVALID);
    EXPECT_TRUE(isAllSentinel(buffer));
    EXPECT_EQ(ibcsCallChannel(client, nullptr, 0U, nullptr, 0U, nullptr, 0U),
              IBCS_INVALID);
    EXPECT_EQ(
        ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES, nullptr, 0U),
        IBCS_INVALID);
    EXPECT_TRUE(isAllSentinel(buffer));
    EXPECT_EQ(ibcsRecvMessage(rx, nullptr, 0U, nullptr, 0U), IBCS_INVALID);
    EXPECT_EQ(ibcsRecvMessage(server, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              nullptr, 0U),
              IBCS_INVALID);
    EXPECT_TRUE(isAllSentinel(buffer));

    /*
     * Non-zero length with a null data pointer is INVALID per operation:
     * request, reply, send payload and receive buffers are each covered.
     */
    buffer.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, nullptr, 1U, buffer.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, request, requestSize, nullptr,
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(ibcsSendMessage(tx, nullptr, 1U, 0U), IBCS_INVALID);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, nullptr, 1U, &actualLen, 0U), IBCS_INVALID);
    EXPECT_EQ(actualLen, 0U);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(server, nullptr, 1U, &actualLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(actualLen, 0U);

    /*
     * Zero length and zero capacity allow null pointers and reach M2:
     * the unconnected or idle channel then reports TIMEOUT with a zero
     * length slot, rather than INVALID from the M1 guards.
     */
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, nullptr, 0U, nullptr, 0U, &replyLen, 0U),
              IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, request, requestSize, nullptr, 0U,
                              &replyLen, 0U),
              IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_EQ(ibcsSendMessage(tx, nullptr, 0U, 0U), IBCS_TIMEOUT);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, nullptr, 0U, &actualLen, 0U), IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(server, nullptr, 0U, &actualLen, 0U),
              IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);

    /* Every handle closes cleanly after the local rejections. */
    EXPECT_EQ(ibcsCloseChannel(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
}

/* Illegal sequences keep phases and legal operations still work. */
TEST(Arguments, RoleSequences)
{
    IBCS_ARG_SYNC_T sync{};
    IBCS_ARG_SEQUENCE_RESULT_T result{};
    std::thread server([&sync, &result]() { sequenceServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterPeer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsCloseChannel(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;

    /* Client rejects send and receive before its first legal call. */
    EXPECT_EQ(ibcsSendMessage(client, payload, 4U, 0U), IBCS_STATE);
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(client, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));

    /* First legal call proves the server state machine survived its probes. */
    const std::uint8_t requestA[] = {0x01U, 0x00U, 0x02U};
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, requestA, 3U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, ms),
              IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x52U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x51U);
    EXPECT_EQ(reply[3], 0x53U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    /* The client is ready again; rejected operations stay local. */
    EXPECT_EQ(ibcsSendMessage(client, payload, 4U, 0U), IBCS_STATE);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(client, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));

    /* A second legal call proves the phase returned to ready and stayed. */
    const std::uint8_t requestB[] = {0x03U, 0x04U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, requestB, 2U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, ms),
              IBCS_OK);
    EXPECT_EQ(replyLen, 1U);
    EXPECT_EQ(reply[0], 0x41U);
    EXPECT_EQ(reply[1], IBCS_ARG_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsCloseChannel(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    /* Server probes failed locally and both legal exchanges completed. */
    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.awaitCall.status, IBCS_STATE);
    EXPECT_EQ(result.awaitCall.length, 0U);
    EXPECT_TRUE(isAllSentinel(result.awaitCall.bytes));
    EXPECT_EQ(result.awaitSend, IBCS_STATE);
    EXPECT_EQ(result.awaitBadRecv.status, IBCS_INVALID);
    EXPECT_EQ(result.awaitBadRecv.length, 0U);
    EXPECT_TRUE(isAllSentinel(result.awaitBadRecv.bytes));
    EXPECT_EQ(result.firstRecv.status, IBCS_OK);
    EXPECT_EQ(result.firstRecv.length, 3U);
    EXPECT_EQ(result.firstRecv.bytes[0], 0x01U);
    EXPECT_EQ(result.firstRecv.bytes[1], 0x00U);
    EXPECT_EQ(result.firstRecv.bytes[2], 0x02U);
    EXPECT_EQ(result.firstRecv.bytes[3], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.replyCall.status, IBCS_STATE);
    EXPECT_EQ(result.replyCall.length, 0U);
    EXPECT_TRUE(isAllSentinel(result.replyCall.bytes));
    EXPECT_EQ(result.repeatRecv.status, IBCS_STATE);
    EXPECT_EQ(result.repeatRecv.length, 0U);
    EXPECT_TRUE(isAllSentinel(result.repeatRecv.bytes));
    EXPECT_EQ(result.zeroRecv.status, IBCS_STATE);
    EXPECT_EQ(result.zeroRecv.length, 0U);
    EXPECT_EQ(result.badSend, IBCS_INVALID);
    EXPECT_EQ(result.overSend, IBCS_LIMIT);
    EXPECT_EQ(result.firstReply, IBCS_OK);
    EXPECT_EQ(result.afterReplySend, IBCS_STATE);
    EXPECT_EQ(result.secondRecv.status, IBCS_OK);
    EXPECT_EQ(result.secondRecv.length, 2U);
    EXPECT_EQ(result.secondRecv.bytes[0], 0x03U);
    EXPECT_EQ(result.secondRecv.bytes[1], 0x04U);
    EXPECT_EQ(result.secondRecv.bytes[2], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.secondReply, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);

    /*
     * Stream roles reject wrong operations locally and still transfer the
     * next legal payload on both directions of the paired handles.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string streamUri;
    ASSERT_EQ(openPair(tx, rx, streamUri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t request[] = {0x01U, 0x02U, 0x03U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(tx, request, 3U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(tx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(rx, request, 3U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    EXPECT_EQ(ibcsSendMessage(rx, payload, 4U, 0U), IBCS_STATE);

    /* Rejected sends submitted nothing; both roles remain usable. */
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    EXPECT_EQ(ibcsSendMessage(tx, payload, 4U, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, ms),
              IBCS_OK);
    EXPECT_EQ(actualLen, 4U);
    EXPECT_EQ(buffer[0], 0x41U);
    EXPECT_EQ(buffer[1], 0x00U);
    EXPECT_EQ(buffer[2], 0xFFU);
    EXPECT_EQ(buffer[3], 0x42U);
    EXPECT_EQ(buffer[4], IBCS_ARG_SENTINEL);

    /* Repeated legal operations still work after the rejected calls. */
    const std::uint8_t secondPayload[] = {0x10U, 0x20U};
    EXPECT_EQ(ibcsSendMessage(tx, secondPayload, 2U, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, ms),
              IBCS_OK);
    EXPECT_EQ(actualLen, 2U);
    EXPECT_EQ(buffer[0], 0x10U);
    EXPECT_EQ(buffer[1], 0x20U);
    EXPECT_EQ(buffer[2], IBCS_ARG_SENTINEL);

    EXPECT_EQ(ibcsCloseChannel(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);
}

/* M+1 inputs are rejected locally with valid buffers across roles. */
TEST(Arguments, Limit)
{
    /*
     * Use a valid M+1 byte buffer so the local limit rejection never relies
     * on an undersized read or a freed pointer.
     */
    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    const std::vector<std::uint8_t> overLimitBuffer(overLimit,
                                                    IBCS_ARG_SENTINEL);
    ASSERT_EQ(overLimitBuffer.size(), overLimit);
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;

    /*
     * Stream pair: sender rejects M+1 locally with zero budget, while the
     * receiver direction and call rejections take precedence over M+1.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    EXPECT_EQ(ibcsSendMessage(tx, overLimitBuffer.data(), overLimit, 0U),
              IBCS_LIMIT);
    EXPECT_EQ(ibcsSendMessage(rx, overLimitBuffer.data(), overLimit, 0U),
              IBCS_STATE);
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(
        ibcsCallChannel(tx, overLimitBuffer.data(), overLimit, reply.data(),
                        IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
        IBCS_STATE);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(
        ibcsCallChannel(rx, overLimitBuffer.data(), overLimit, reply.data(),
                        IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
        IBCS_STATE);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Rejected M+1 sends submitted nothing ahead of the legal payload. */
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_TIMEOUT);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    EXPECT_EQ(ibcsSendMessage(tx, payload, 4U, ms), IBCS_OK);
    buffer.fill(IBCS_ARG_SENTINEL);
    actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(rx, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, ms),
              IBCS_OK);
    EXPECT_EQ(actualLen, 4U);
    EXPECT_EQ(buffer[0], 0x41U);
    EXPECT_EQ(buffer[4], IBCS_ARG_SENTINEL);
    EXPECT_EQ(ibcsCloseChannel(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /*
     * RPC pair: a client M+1 call is local with zero budget, and the
     * server rejects an M+1 reply while awaiting a reply but still sends
     * its legal reply. The server receives only the legal client request.
     */
    IBCS_ARG_SYNC_T sync{};
    IBCS_ARG_LIMIT_RESULT_T result{};
    std::thread server([&overLimitBuffer, overLimit, &sync, &result]() {
        limitServer(overLimitBuffer, overLimit, sync, result);
    });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterPeer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsCloseChannel(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(
        ibcsCallChannel(client, overLimitBuffer.data(), overLimit, reply.data(),
                        IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
        IBCS_LIMIT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));
    EXPECT_EQ(ibcsSendMessage(client, overLimitBuffer.data(), overLimit, 0U),
              IBCS_STATE);

    const std::uint8_t request[] = {0x05U, 0x00U, 0x06U};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, request, 3U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, ms),
              IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x61U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x62U);
    EXPECT_EQ(reply[3], 0x63U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsCloseChannel(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    /* The server saw only the legal request and sent its legal reply. */
    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.earlyCall.status, IBCS_STATE);
    EXPECT_EQ(result.earlyCall.length, 0U);
    EXPECT_TRUE(isAllSentinel(result.earlyCall.bytes));
    EXPECT_EQ(result.earlySend, IBCS_STATE);
    EXPECT_EQ(result.firstRecv.status, IBCS_OK);
    EXPECT_EQ(result.firstRecv.length, 3U);
    EXPECT_EQ(result.firstRecv.bytes[0], 0x05U);
    EXPECT_EQ(result.firstRecv.bytes[1], 0x00U);
    EXPECT_EQ(result.firstRecv.bytes[2], 0x06U);
    EXPECT_EQ(result.firstRecv.bytes[3], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.overReply, IBCS_LIMIT);
    EXPECT_EQ(result.replyStatus, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}

/* Zero, equal, one-short and larger capacities consume whole frames. */
TEST(Arguments, Capacity)
{
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;

    /*
     * Stream receive capacity matrix: capacities cover zero, one short,
     * equal and larger than the payload, for five-byte and empty frames.
     */
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint8_t streamPayload[IBCS_ARG_PAYLOAD_BYTES] = {
        0x10U, 0x00U, 0x20U, 0x30U, 0x40U};
    const IBCS_ARG_STREAM_CAP_T streamCases[] = {{5U, 0U}, {5U, 4U}, {5U, 5U},
                                                 {5U, 8U}, {0U, 0U}, {0U, 4U}};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    for (const IBCS_ARG_STREAM_CAP_T &entry : streamCases)
    {
        const void *sendData = nullptr;
        if (0U < entry.payloadLen)
        {
            sendData = streamPayload;
        }
        EXPECT_EQ(ibcsSendMessage(tx, sendData, entry.payloadLen, ms), IBCS_OK);

        buffer.fill(IBCS_ARG_SENTINEL);
        std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
        void *receiveData = nullptr;
        if (0U < entry.cap)
        {
            receiveData = buffer.data();
        }
        const bool fits = (entry.payloadLen <= entry.cap);
        EXPECT_EQ(ibcsRecvMessage(rx, receiveData, entry.cap, &actualLen, ms),
                  fits ? IBCS_OK : IBCS_TOO_SMALL);
        EXPECT_EQ(actualLen, entry.payloadLen);
        if (fits)
        {
            for (std::uint32_t i = 0U; i < entry.payloadLen; ++i)
            {
                EXPECT_EQ(buffer[i], streamPayload[i]);
            }
            for (std::size_t i = entry.payloadLen; i < buffer.size(); ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_SENTINEL);
            }
        }
        else
        {
            EXPECT_TRUE(isAllSentinel(buffer));
        }

        /* The whole frame was consumed; no residue reaches the next read. */
        actualLen = IBCS_ARG_PRESET_LEN;
        EXPECT_EQ(ibcsRecvMessage(rx, nullptr, 0U, &actualLen, 0U),
                  IBCS_TIMEOUT);
        EXPECT_EQ(actualLen, 0U);
    }
    EXPECT_EQ(ibcsCloseChannel(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsCloseChannel(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);

    /*
     * RPC request and reply capacity matrix in one paired exchange: each
     * row varies both receive capacities and expects OK when the payload
     * fits, otherwise TOO_SMALL with the whole frame consumed.
     */
    const std::vector<IBCS_ARG_CAPACITY_CASE_T> cases = {
        {5U, 0U, 5U, 0U}, {5U, 4U, 5U, 4U}, {5U, 5U, 5U, 5U},
        {5U, 8U, 5U, 8U}, {0U, 0U, 0U, 0U}, {0U, 4U, 0U, 4U}};
    IBCS_ARG_SYNC_T sync{};
    IBCS_ARG_CAPACITY_RESULT_T result{};
    std::thread server(
        [&cases, &sync, &result]() { capacityServer(cases, sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterPeer(sync, client);
    if (IBCS_OK != openStatus)
    {
        if (nullptr != client)
        {
            static_cast<void>(ibcsCloseChannel(&client));
        }
        sync.signalClientDone();
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    /* Client side checks reply status, length and output storage. */
    for (const IBCS_ARG_CAPACITY_CASE_T &entry : cases)
    {
        const void *requestData = nullptr;
        if (0U < entry.requestLen)
        {
            requestData = IBCS_ARG_REQUEST_PATTERN;
        }
        buffer.fill(IBCS_ARG_SENTINEL);
        std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
        void *replyData = nullptr;
        if (0U < entry.clientCap)
        {
            replyData = buffer.data();
        }
        const bool replyFits = (entry.replyLen <= entry.clientCap);
        EXPECT_EQ(ibcsCallChannel(client, requestData, entry.requestLen,
                                  replyData, entry.clientCap, &replyLen, ms),
                  replyFits ? IBCS_OK : IBCS_TOO_SMALL);
        EXPECT_EQ(replyLen, entry.replyLen);
        if (replyFits)
        {
            for (std::uint32_t i = 0U; i < entry.replyLen; ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_REPLY_PATTERN[i]);
            }
            for (std::size_t i = entry.replyLen; i < buffer.size(); ++i)
            {
                EXPECT_EQ(buffer[i], IBCS_ARG_SENTINEL);
            }
        }
        else
        {
            EXPECT_TRUE(isAllSentinel(buffer));
        }
    }
    sync.signalClientDone();
    EXPECT_EQ(ibcsCloseChannel(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    /* Server side observed the same request lengths and buffer rules. */
    EXPECT_EQ(result.openStatus, IBCS_OK);
    ASSERT_EQ(result.slots.size(), cases.size());
    for (std::size_t i = 0U; i < cases.size(); ++i)
    {
        const IBCS_ARG_CAPACITY_CASE_T &entry = cases[i];
        const IBCS_ARG_CAPACITY_SLOT_T &slot = result.slots[i];
        const bool requestFits = (entry.requestLen <= entry.serverCap);
        EXPECT_EQ(slot.recvStatus, requestFits ? IBCS_OK : IBCS_TOO_SMALL);
        EXPECT_EQ(slot.recvLen, entry.requestLen);
        if (requestFits)
        {
            for (std::uint32_t j = 0U; j < entry.requestLen; ++j)
            {
                EXPECT_EQ(slot.recvBytes[j], IBCS_ARG_REQUEST_PATTERN[j]);
            }
            for (std::size_t j = entry.requestLen; j < slot.recvBytes.size();
                 ++j)
            {
                EXPECT_EQ(slot.recvBytes[j], IBCS_ARG_SENTINEL);
            }
        }
        else
        {
            EXPECT_TRUE(isAllSentinel(slot.recvBytes));
        }
        EXPECT_EQ(slot.sendStatus, IBCS_OK);
    }
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}

/* Errors on a needs-rebuild client keep phase and later call rebuilds. */
TEST(Arguments, RebuildPhase)
{
    IBCS_ARG_SYNC_T sync{};
    IBCS_ARG_REBUILD_RESULT_T result{};
    std::thread server([&sync, &result]() { rebuildServer(sync, result); });
    IBCS_CHANNEL_T *client = nullptr;
    const IBCS_STATUS_E openStatus = openClientAfterPeer(sync, client);
    if (IBCS_OK != openStatus)
    {
        sync.signalLateReply();
        sync.signalClientDone();
        if (nullptr != client)
        {
            static_cast<void>(ibcsCloseChannel(&client));
        }
        server.join();
        ASSERT_EQ(openStatus, IBCS_OK);
        return;
    }

    /* Warmup proves the paired channel is connected before the timeout. */
    const std::uint32_t ms = IBCS_ARG_TIMEOUT_MS;
    const std::uint8_t ping[] = {0x50U, 0x49U, 0x4EU, 0x47U};
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> reply;
    reply.fill(IBCS_ARG_SENTINEL);
    std::uint32_t replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, ping, 4U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, ms),
              IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x50U);
    EXPECT_EQ(reply[1], 0x4FU);
    EXPECT_EQ(reply[2], 0x4EU);
    EXPECT_EQ(reply[3], 0x47U);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    /* Withhold the reply so the committed call reaches TIMEOUT. */
    const std::uint8_t requestA[] = {0x0AU, 0x00U, 0x0BU};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, requestA, 3U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen,
                              IBCS_ARG_REPLY_WAIT_MS),
              IBCS_TIMEOUT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* The handle needs rebuild: illegal calls clear slots, limit holds. */
    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    EXPECT_EQ(ibcsSendMessage(client, payload, 4U, 0U), IBCS_STATE);
    std::array<std::uint8_t, IBCS_ARG_BUFFER_BYTES> buffer;
    buffer.fill(IBCS_ARG_SENTINEL);
    std::uint32_t actualLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsRecvMessage(client, buffer.data(), IBCS_ARG_BUFFER_BYTES,
                              &actualLen, 0U),
              IBCS_STATE);
    EXPECT_EQ(actualLen, 0U);
    EXPECT_TRUE(isAllSentinel(buffer));
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, nullptr, 1U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
              IBCS_INVALID);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    const std::vector<std::uint8_t> overLimitBuffer(overLimit,
                                                    IBCS_ARG_SENTINEL);
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(
        ibcsCallChannel(client, overLimitBuffer.data(), overLimit, reply.data(),
                        IBCS_ARG_BUFFER_BYTES, &replyLen, 0U),
        IBCS_LIMIT);
    EXPECT_EQ(replyLen, 0U);
    EXPECT_TRUE(isAllSentinel(reply));

    /* Release the late reply before the next call rebuilds the REQ socket. */
    sync.signalLateReply();
    const std::uint8_t requestB[] = {0x0BU, 0x00U, 0x0CU, 0x0DU};
    reply.fill(IBCS_ARG_SENTINEL);
    replyLen = IBCS_ARG_PRESET_LEN;
    EXPECT_EQ(ibcsCallChannel(client, requestB, 4U, reply.data(),
                              IBCS_ARG_BUFFER_BYTES, &replyLen, ms),
              IBCS_OK);
    EXPECT_EQ(replyLen, 4U);
    EXPECT_EQ(reply[0], 0x42U);
    EXPECT_EQ(reply[1], 0x00U);
    EXPECT_EQ(reply[2], 0x4FU);
    EXPECT_EQ(reply[3], 0x4BU);
    EXPECT_EQ(reply[4], IBCS_ARG_SENTINEL);

    sync.signalClientDone();
    EXPECT_EQ(ibcsCloseChannel(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);
    server.join();

    /* Server saw only A, its late reply and the rebuilt client request B. */
    EXPECT_EQ(result.openStatus, IBCS_OK);
    EXPECT_EQ(result.warmupRecv.status, IBCS_OK);
    EXPECT_EQ(result.warmupRecv.length, 4U);
    EXPECT_EQ(result.warmupRecv.bytes[0], 0x50U);
    EXPECT_EQ(result.warmupRecv.bytes[1], 0x49U);
    EXPECT_EQ(result.warmupRecv.bytes[2], 0x4EU);
    EXPECT_EQ(result.warmupRecv.bytes[3], 0x47U);
    EXPECT_EQ(result.warmupRecv.bytes[4], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.warmupReply, IBCS_OK);
    EXPECT_EQ(result.firstRecv.status, IBCS_OK);
    EXPECT_EQ(result.firstRecv.length, 3U);
    EXPECT_EQ(result.firstRecv.bytes[0], 0x0AU);
    EXPECT_EQ(result.firstRecv.bytes[1], 0x00U);
    EXPECT_EQ(result.firstRecv.bytes[2], 0x0BU);
    EXPECT_EQ(result.firstRecv.bytes[3], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.lateReply, IBCS_OK);
    EXPECT_EQ(result.secondRecv.status, IBCS_OK);
    EXPECT_EQ(result.secondRecv.length, 4U);
    EXPECT_EQ(result.secondRecv.bytes[0], 0x0BU);
    EXPECT_EQ(result.secondRecv.bytes[1], 0x00U);
    EXPECT_EQ(result.secondRecv.bytes[2], 0x0CU);
    EXPECT_EQ(result.secondRecv.bytes[3], 0x0DU);
    EXPECT_EQ(result.secondRecv.bytes[4], IBCS_ARG_SENTINEL);
    EXPECT_EQ(result.secondReply, IBCS_OK);
    EXPECT_EQ(result.closeStatus, IBCS_OK);
}
