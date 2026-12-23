/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        delay_peer.hpp
 * Author:      IBCS Team
 * Description: Test-only dual-connection ZMTP timing fixture interface.
 * History:     2026-12-23  T016  initial delayed request and reply fixture.
 *              2026-12-23  T020  reply hook and fixed-port listener reuse.
 **********************************************************************/
#ifndef IBCS_TESTS_SUPPORT_DELAY_PEER_HPP
#define IBCS_TESTS_SUPPORT_DELAY_PEER_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ibcstest
{
/* Opaque fixture state owned by one test instance. */
struct IBCS_DELAY_PEER_STATE_T;

/* Optional business reply builder invoked when a request is executed. */
using IBCS_DELAY_PEER_REPLY_FN_T = std::vector<std::uint8_t> (*)(
    void *context, const std::vector<std::uint8_t> &request, bool executing);

/* Fixture modes for dual TCP connection fault experiments. */
enum IBCS_DELAY_PEER_MODE_E : std::uint32_t
{
    IBCS_DELAY_PEER_HOLD_REQUEST = 1U, /* Buffer A before executing it. */
    IBCS_DELAY_PEER_HOLD_REPLY = 2U    /* Execute A and delay its reply. */
};

/* Recorded fixture event kinds used for association assertions. */
enum IBCS_DELAY_PEER_EVENT_KIND_E : std::uint32_t
{
    IBCS_DELAY_PEER_EVENT_HANDSHAKE = 1U,     /* ZMTP handshake completed. */
    IBCS_DELAY_PEER_EVENT_REQUEST = 2U,       /* Complete request delivered. */
    IBCS_DELAY_PEER_EVENT_EXECUTE = 3U,       /* Request processed by server. */
    IBCS_DELAY_PEER_EVENT_REPLY = 4U,         /* Reply write attempted. */
    IBCS_DELAY_PEER_EVENT_OLD_CLOSED = 5U,    /* Old connection closed. */
    IBCS_DELAY_PEER_EVENT_AWAIT_RECEIVE = 6U, /* Awaits next request. */
    IBCS_DELAY_PEER_EVENT_BUFFERED = 7U       /* Request bytes held. */
};

/* One recorded fixture event with connection index and payload. */
struct IBCS_DELAY_PEER_EVENT_T
{
    std::uint32_t kind;       /* IBCS_DELAY_PEER_EVENT_KIND_E value. */
    std::uint32_t connection; /* One-based accepted connection index. */
    std::int32_t outcome;     /* Zero on success, -1 when a write failed. */
    std::vector<std::uint8_t> payload; /* Request or reply bytes. */
};

/* Snapshot of fixture state for test assertions. */
struct IBCS_DELAY_PEER_REPORT_T
{
    std::uint32_t executionsA; /* Processed requests on connection one. */
    std::uint32_t connections; /* Accepted TCP connections. */
    bool oldConnectionClosed;  /* Peer closed connection one. */
    bool firstReplyAttempted;  /* First reply write attempted. */
    bool firstReplyWriteOk;    /* First reply write succeeded. */
    bool awaitingReceive;      /* First reply returned to receive state. */
    std::vector<IBCS_DELAY_PEER_EVENT_T> events; /* Recorded events. */
};

/*
 * Test-only dual-connection ZMTP peer fixture for S03/S06 timing runs.
 * It accepts raw TCP connections, performs the ZMTP 3.1 NULL handshake as
 * a REP peer, and gates the first request or reply. It links no IBCS code
 * and exists only for fault experiments, not direct-connection evidence.
 */
class IBCS_DELAY_PEER_T
{
public:
    /*
     * Function Name:    IBCS_DELAY_PEER_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Initialize an unstarted timing fixture owner.
     */
    IBCS_DELAY_PEER_T() noexcept;

    /*
     * Function Name:    ~IBCS_DELAY_PEER_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Stop the listener and join every worker thread.
     */
    ~IBCS_DELAY_PEER_T() noexcept;

    IBCS_DELAY_PEER_T(const IBCS_DELAY_PEER_T &) = delete;
    IBCS_DELAY_PEER_T &operator=(const IBCS_DELAY_PEER_T &) = delete;

    /*
     * Function Name:    start
     * Input:            mode - hold-request or hold-reply fixture mode.
     * Output:           endpoint - tcp://127.0.0.1:<port> listener text.
     * Returns:          True when the listener and accept thread started.
     * Description:      Bind a loopback TCP listener and start accepting
     *                   dual connections for the selected fixture mode.
     */
    bool start(std::uint32_t mode, std::string &endpoint) noexcept;

    /*
     * Function Name:    startOnPort
     * Input:            mode - hold-request or hold-reply fixture mode;
     *                   port - loopback TCP port to bind;
     * Output:           endpoint - tcp://127.0.0.1:<port> listener text.
     * Returns:          True when the listener and accept thread started.
     * Description:      Bind one requested loopback TCP port and start
     *                   accepting dual connections for the selected mode.
     */
    bool startOnPort(std::uint32_t mode, std::uint16_t port,
                     std::string &endpoint) noexcept;

    /*
     * Function Name:    setReplyHandler
     * Input:            handler - reply builder or nullptr for echo;
     *                   context - caller context passed to the builder.
     * Output:           none
     * Returns:          none
     * Description:      Install or clear the reply builder used for every
     *                   parsed request; the default echoes the request.
     */
    void setReplyHandler(IBCS_DELAY_PEER_REPLY_FN_T handler,
                         void *context) noexcept;

    /*
     * Function Name:    stop
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Request shutdown, close the listener and reap all
     *                   connection threads with bounded poll slices.
     */
    void stop() noexcept;

    /*
     * Function Name:    setAutoReply
     * Input:            enabled - true to echo later connection requests.
     * Output:           none
     * Returns:          none
     * Description:      Choose whether non-held connections echo requests.
     */
    void setAutoReply(bool enabled) noexcept;

    /*
     * Function Name:    releaseHeldRequest
     * Input:            none
     * Output:           none
     * Returns:          True when the buffered request was released.
     * Description:      Release the first request in hold-request mode once.
     */
    bool releaseHeldRequest() noexcept;

    /*
     * Function Name:    releaseFirstReply
     * Input:            none
     * Output:           none
     * Returns:          True when the held reply was released after close.
     * Description:      Release the first reply in hold-reply mode once the
     *                   old peer connection was observed closed.
     */
    bool releaseFirstReply() noexcept;

    /*
     * Function Name:    waitReadyConnection
     * Input:            connection - one-based connection index;
     *                   timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once that connection completed handshake.
     * Description:      Wait for one accepted connection to finish ZMTP
     *                   greeting and READY exchange.
     */
    bool waitReadyConnection(std::uint32_t connection, std::uint32_t timeoutMs);

    /*
     * Function Name:    waitBufferedFirst
     * Input:            timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once the first request was buffered.
     * Description:      Wait for the held first request to be parsed.
     */
    bool waitBufferedFirst(std::uint32_t timeoutMs);

    /*
     * Function Name:    waitRequests
     * Input:            count - minimum parsed request count;
     *                   timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once at least count requests were parsed.
     * Description:      Wait for parsed requests across all connections.
     */
    bool waitRequests(std::uint32_t count, std::uint32_t timeoutMs);

    /*
     * Function Name:    waitReplies
     * Input:            count - minimum attempted reply count;
     *                   timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once at least count replies were attempted.
     * Description:      Wait for recorded reply attempts across all links.
     */
    bool waitReplies(std::uint32_t count, std::uint32_t timeoutMs);

    /*
     * Function Name:    waitExecutionsA
     * Input:            count - minimum first-connection execution count;
     *                   timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once at least count first requests executed.
     * Description:      Wait for first-connection request executions.
     */
    bool waitExecutionsA(std::uint32_t count, std::uint32_t timeoutMs);

    /*
     * Function Name:    waitOldConnectionClosed
     * Input:            timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once connection one saw peer closure.
     * Description:      Wait for the old request connection to close.
     */
    bool waitOldConnectionClosed(std::uint32_t timeoutMs);

    /*
     * Function Name:    waitFirstReplySent
     * Input:            timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once the held first reply was attempted.
     * Description:      Wait for the delayed first reply write attempt.
     */
    bool waitFirstReplySent(std::uint32_t timeoutMs);

    /*
     * Function Name:    waitAwaitingReceive
     * Input:            timeoutMs - finite wait budget in milliseconds.
     * Output:           none
     * Returns:          True once the server returned to awaiting receive.
     * Description:      Wait for the delayed reply to finish its attempt.
     */
    bool waitAwaitingReceive(std::uint32_t timeoutMs);

    /*
     * Function Name:    report
     * Input:            none
     * Output:           out - snapshot of counters, flags and events.
     * Returns:          none
     * Description:      Copy a consistent fixture report for assertions.
     */
    void report(IBCS_DELAY_PEER_REPORT_T &out) const;

private:
    /*
     * Function Name:    startInternal
     * Input:            mode - hold-request or hold-reply fixture mode;
     *                   port - loopback TCP port or zero for ephemeral;
     *                   endpoint - receives listener endpoint text.
     * Output:           endpoint - canonical listener endpoint text.
     * Returns:          True when listener and accept thread started.
     * Description:      Shared start path for ephemeral and fixed ports.
     */
    bool startInternal(std::uint32_t mode, std::uint16_t port,
                       std::string &endpoint) noexcept;

    std::unique_ptr<IBCS_DELAY_PEER_STATE_T> pState; /* Fixture state. */
};

}  // namespace ibcstest

#endif  // IBCS_TESTS_SUPPORT_DELAY_PEER_HPP
