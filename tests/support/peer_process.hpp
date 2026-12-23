/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        peer_process.hpp
 * Author:      IBCS Team
 * Description: Test-only child process control for the independent peer.
 * History:     2026-12-23  T012  initial peer process helper.
 **********************************************************************/
#ifndef IBCS_TESTS_SUPPORT_PEER_PROCESS_HPP
#define IBCS_TESTS_SUPPORT_PEER_PROCESS_HPP

#include <sys/types.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ibcstest
{
/* One observation record reported by the independent peer. */
struct IBCS_PEER_OBSERVATION_T
{
    std::vector<std::uint8_t> payload; /* Frame bytes without envelope. */
    bool more;                         /* Peer-reported MORE flag. */
};

/*
 * Child ibcs_peer process driven through binary stdio records. Input
 * records are 4-byte big-endian length followed by payload bytes; output
 * observation records add one more flag byte after the length.
 */
class IBCS_PEER_PROCESS_T
{
public:
    /*
     * Function Name:    IBCS_PEER_PROCESS_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Initialize an unstarted peer process owner.
     */
    IBCS_PEER_PROCESS_T() noexcept;

    /*
     * Function Name:    ~IBCS_PEER_PROCESS_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close pipes and terminate a still-running child.
     */
    ~IBCS_PEER_PROCESS_T() noexcept;

    IBCS_PEER_PROCESS_T(const IBCS_PEER_PROCESS_T &) = delete;
    IBCS_PEER_PROCESS_T &operator=(const IBCS_PEER_PROCESS_T &) = delete;

    /*
     * Function Name:    start
     * Input:            executablePath - path to ibcs_peer;
     *                   role - req/rep/push/pull role argument;
     *                   endpoint - ZeroMQ endpoint argument;
     *                   mode - echo/capture/inject mode argument.
     * Output:           none
     * Returns:          True when the child process was forked and saved.
     * Description:      Create two pipes and start ibcs_peer with the role,
     *                   endpoint and mode arguments connected to stdio.
     */
    bool start(const std::string &executablePath, const std::string &role,
               const std::string &endpoint, const std::string &mode);

    /*
     * Function Name:    sendVector
     * Input:            payload - test vector bytes to supply on stdin.
     * Output:           none
     * Returns:          True when the complete record was written.
     * Description:      Write one length-prefixed test vector record to the
     *                   peer stdin pipe.
     */
    bool sendVector(const std::vector<std::uint8_t> &payload) noexcept;

    /*
     * Function Name:    closeInput
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close the peer stdin write end; later writes fail.
     */
    void closeInput() noexcept;

    /*
     * Function Name:    readObservation
     * Input:            timeoutMs - finite wait budget per record read.
     * Output:           observation - length, more flag and frame bytes.
     * Returns:          True when one complete observation was read.
     * Description:      Read one binary observation record from peer stdout
     *                   within the given wait budget.
     */
    bool readObservation(IBCS_PEER_OBSERVATION_T &observation,
                         std::uint32_t timeoutMs);

    /*
     * Function Name:    waitExit
     * Input:            timeoutMs - finite wait budget for child exit.
     * Output:           exitCode - normalized child status code.
     * Returns:          True when the child was reaped before the deadline.
     * Description:      Poll the child with a bounded deadline and record
     *                   its exit code or signal-derived code.
     */
    bool waitExit(std::int32_t &exitCode, std::uint32_t timeoutMs) noexcept;

    /*
     * Function Name:    stop
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close both pipes, terminate a still-running child
     *                   and reap it. Safe to call more than once.
     */
    void stop() noexcept;

private:
    pid_t childPid;        /* Child process identifier, -1 when none. */
    int stdinFd;           /* Pipe write end feeding peer stdin, -1 closed. */
    int stdoutFd;          /* Pipe read end receiving observations, -1. */
    bool inputClosed;      /* True once closeInput released stdinFd. */
    bool reaped;           /* True once the child status was collected. */
    std::int32_t exitCode; /* Normalized child exit status when reaped. */
};

}  // namespace ibcstest

#endif  // IBCS_TESTS_SUPPORT_PEER_PROCESS_HPP
