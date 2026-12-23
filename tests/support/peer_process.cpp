/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        peer_process.cpp
 * Author:      IBCS Team
 * Description: Test-only child process control for the independent peer.
 * History:     2026-12-23  T012  initial peer process helper.
 **********************************************************************/
#include "peer_process.hpp"

#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>

namespace
{
/* Maximum vector length accepted by the peer stdio record protocol. */
constexpr std::uint32_t IBCS_PEER_PROCESS_MAX_VECTOR_BYTES = 16777216U;
/* Four-byte big-endian length prefix in stdin test vector records. */
constexpr std::uint32_t IBCS_PEER_PROCESS_LENGTH_BYTES = 4U;
/* Five-byte observation header: length plus one MORE flag byte. */
constexpr std::uint32_t IBCS_PEER_PROCESS_OBS_HEADER_BYTES = 5U;
/* Bit shift constants used by big-endian length encoding and decoding. */
constexpr std::uint32_t IBCS_PEER_PROCESS_SHIFT_24 = 24U;
constexpr std::uint32_t IBCS_PEER_PROCESS_SHIFT_16 = 16U;
constexpr std::uint32_t IBCS_PEER_PROCESS_SHIFT_8 = 8U;
constexpr std::uint32_t IBCS_PEER_PROCESS_BYTE_MASK = 0xFFU;
/* Normalized exit code offset when the child terminates by signal. */
constexpr std::int32_t IBCS_PEER_PROCESS_SIGNAL_BASE = 128;

/*
 * Function Name:    encodeLength
 * Input:            value - unsigned length to encode;
 *                   out - four-byte destination header.
 * Output:           out - big-endian length bytes.
 * Returns:          none
 * Description:      Write a 32-bit length in network byte order.
 */
void encodeLength(std::uint32_t value, std::uint8_t *out) noexcept
{
    out[0] = static_cast<std::uint8_t>((value >> IBCS_PEER_PROCESS_SHIFT_24) &
                                       IBCS_PEER_PROCESS_BYTE_MASK);
    out[1] = static_cast<std::uint8_t>((value >> IBCS_PEER_PROCESS_SHIFT_16) &
                                       IBCS_PEER_PROCESS_BYTE_MASK);
    out[2] = static_cast<std::uint8_t>((value >> IBCS_PEER_PROCESS_SHIFT_8) &
                                       IBCS_PEER_PROCESS_BYTE_MASK);
    out[3] = static_cast<std::uint8_t>(value & IBCS_PEER_PROCESS_BYTE_MASK);
}

/*
 * Function Name:    decodeLength
 * Input:            in - four-byte big-endian length header.
 * Output:           none
 * Returns:          Decoded unsigned length.
 * Description:      Read a 32-bit length in network byte order.
 */
std::uint32_t decodeLength(const std::uint8_t *in) noexcept
{
    return (static_cast<std::uint32_t>(in[0]) << IBCS_PEER_PROCESS_SHIFT_24) |
           (static_cast<std::uint32_t>(in[1]) << IBCS_PEER_PROCESS_SHIFT_16) |
           (static_cast<std::uint32_t>(in[2]) << IBCS_PEER_PROCESS_SHIFT_8) |
           static_cast<std::uint32_t>(in[3]);
}

/*
 * Function Name:    writeExact
 * Input:            fd - pipe file descriptor;
 *                   buffer - bytes to write;
 *                   size - number of bytes to write.
 * Output:           none
 * Returns:          True when every byte was written.
 * Description:      Write all bytes to a pipe, retrying on EINTR and
 *                   partial writes.
 */
bool writeExact(int fd, const std::uint8_t *buffer, std::size_t size) noexcept
{
    std::size_t offset = 0U;
    while (offset < size)
    {
        const ssize_t written = ::write(fd, buffer + offset, size - offset);
        if (written > 0)
        {
            offset += static_cast<std::size_t>(written);
            continue;
        }
        if ((written < 0) && (EINTR == errno))
        {
            continue;
        }
        return false;
    }
    return true;
}

/*
 * Function Name:    readExactTimeout
 * Input:            fd - pipe file descriptor;
 *                   buffer - destination storage;
 *                   size - number of bytes to read;
 *                   timeoutMs - finite wait budget for the whole read.
 * Output:           buffer - received bytes on success.
 * Returns:          True when every byte was read before the deadline.
 * Description:      Poll the pipe with a bounded deadline and read exact
 *                   bytes, retrying on EINTR and partial reads.
 */
bool readExactTimeout(int fd, std::uint8_t *buffer, std::size_t size,
                      std::uint32_t timeoutMs) noexcept
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::size_t offset = 0U;
    while (offset < size)
    {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline)
        {
            return false;
        }
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline -
                                                                  now)
                .count();
        const int waitMs = (remaining <= 0) ? 1 : static_cast<int>(remaining);
        pollfd item = {};
        item.fd = fd;
        item.events = POLLIN;
        const int ready = ::poll(&item, 1U, waitMs);
        if (ready < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }
            return false;
        }
        if (0 == ready)
        {
            return false;
        }
        if (0 == (item.revents & (POLLIN | POLLHUP | POLLERR)))
        {
            continue;
        }
        const ssize_t got = ::read(fd, buffer + offset, size - offset);
        if (got > 0)
        {
            offset += static_cast<std::size_t>(got);
            continue;
        }
        if ((got < 0) && (EINTR == errno))
        {
            continue;
        }
        return false;
    }
    return true;
}

/*
 * Function Name:    normalizeStatus
 * Input:            status - waitpid status value.
 * Output:           none
 * Returns:          Exit code, signal offset code or -1.
 * Description:      Convert a waitpid status into a small signed code.
 */
std::int32_t normalizeStatus(int status) noexcept
{
    if (WIFEXITED(status))
    {
        return static_cast<std::int32_t>(WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status))
    {
        return IBCS_PEER_PROCESS_SIGNAL_BASE +
               static_cast<std::int32_t>(WTERMSIG(status));
    }
    return -1;
}

/*
 * Function Name:    ignoreSigpipe
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Ignore SIGPIPE so writes to a closed peer pipe report
 *                   an error instead of terminating the test process.
 */
void ignoreSigpipe() noexcept
{
    struct sigaction action = {};
    action.sa_handler = SIG_IGN;
    static_cast<void>(::sigemptyset(&action.sa_mask));
    action.sa_flags = 0;
    static_cast<void>(::sigaction(SIGPIPE, &action, nullptr));
}

}  // namespace

namespace ibcstest
{
/*
 * Function Name:    IBCS_PEER_PROCESS_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Initialize an unstarted peer process owner.
 */
IBCS_PEER_PROCESS_T::IBCS_PEER_PROCESS_T() noexcept
    : childPid(-1),
      stdinFd(-1),
      stdoutFd(-1),
      inputClosed(true),
      reaped(false),
      exitCode(-1)
{}

/*
 * Function Name:    ~IBCS_PEER_PROCESS_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close pipes and terminate a still-running child.
 */
IBCS_PEER_PROCESS_T::~IBCS_PEER_PROCESS_T() noexcept
{
    stop();
}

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
bool IBCS_PEER_PROCESS_T::start(const std::string &executablePath,
                                const std::string &role,
                                const std::string &endpoint,
                                const std::string &mode)
{
    stop();
    if (executablePath.empty() || role.empty() || endpoint.empty() ||
        mode.empty())
    {
        return false;
    }

    ignoreSigpipe();

    int inputPipe[2] = {-1, -1};
    int outputPipe[2] = {-1, -1};
    if (0 != ::pipe(inputPipe))
    {
        return false;
    }
    if (0 != ::pipe(outputPipe))
    {
        static_cast<void>(::close(inputPipe[0]));
        static_cast<void>(::close(inputPipe[1]));
        return false;
    }

    std::string program = executablePath;
    std::string roleArg = role;
    std::string endpointArg = endpoint;
    std::string modeArg = mode;
    std::array<char *, 5U> argv = {&program[0], &roleArg[0], &endpointArg[0],
                                   &modeArg[0], nullptr};
    const pid_t pid = ::fork();
    if (pid < 0)
    {
        static_cast<void>(::close(inputPipe[0]));
        static_cast<void>(::close(inputPipe[1]));
        static_cast<void>(::close(outputPipe[0]));
        static_cast<void>(::close(outputPipe[1]));
        return false;
    }
    if (0 == pid)
    {
        /* Child: connect stdio to the pipes and run the peer executable. */
        if (::dup2(inputPipe[0], STDIN_FILENO) < 0)
        {
            ::_exit(126);
        }
        if (::dup2(outputPipe[1], STDOUT_FILENO) < 0)
        {
            ::_exit(126);
        }
        if (inputPipe[0] != STDIN_FILENO)
        {
            static_cast<void>(::close(inputPipe[0]));
        }
        if (inputPipe[1] != STDIN_FILENO)
        {
            static_cast<void>(::close(inputPipe[1]));
        }
        if (outputPipe[0] != STDOUT_FILENO)
        {
            static_cast<void>(::close(outputPipe[0]));
        }
        if (outputPipe[1] != STDOUT_FILENO)
        {
            static_cast<void>(::close(outputPipe[1]));
        }
        ::execvp(program.c_str(), argv.data());
        ::_exit(127);
    }

    /* Parent: keep only the write end of stdin and read end of stdout. */
    static_cast<void>(::close(inputPipe[0]));
    static_cast<void>(::close(outputPipe[1]));
    childPid = pid;
    stdinFd = inputPipe[1];
    stdoutFd = outputPipe[0];
    inputClosed = false;
    reaped = false;
    exitCode = -1;
    return true;
}

/*
 * Function Name:    sendVector
 * Input:            payload - test vector bytes to supply on stdin.
 * Output:           none
 * Returns:          True when the complete record was written.
 * Description:      Write one length-prefixed test vector record to the
 *                   peer stdin pipe.
 */
bool IBCS_PEER_PROCESS_T::sendVector(
    const std::vector<std::uint8_t> &payload) noexcept
{
    if (inputClosed || (stdinFd < 0) ||
        (payload.size() >
         static_cast<std::size_t>(IBCS_PEER_PROCESS_MAX_VECTOR_BYTES)))
    {
        return false;
    }
    std::array<std::uint8_t, IBCS_PEER_PROCESS_LENGTH_BYTES> header = {};
    encodeLength(static_cast<std::uint32_t>(payload.size()), header.data());
    if (!writeExact(stdinFd, header.data(), header.size()))
    {
        return false;
    }
    if (!payload.empty() &&
        !writeExact(stdinFd, payload.data(), payload.size()))
    {
        return false;
    }
    return true;
}

/*
 * Function Name:    closeInput
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close the peer stdin write end; later writes fail.
 */
void IBCS_PEER_PROCESS_T::closeInput() noexcept
{
    if ((!inputClosed) && (stdinFd >= 0))
    {
        static_cast<void>(::close(stdinFd));
    }
    stdinFd = -1;
    inputClosed = true;
}

/*
 * Function Name:    readObservation
 * Input:            timeoutMs - finite wait budget per record read.
 * Output:           observation - length, more flag and frame bytes.
 * Returns:          True when one complete observation was read.
 * Description:      Read one binary observation record from peer stdout
 *                   within the given wait budget.
 */
bool IBCS_PEER_PROCESS_T::readObservation(IBCS_PEER_OBSERVATION_T &observation,
                                          std::uint32_t timeoutMs)
{
    observation.payload.clear();
    observation.more = false;
    if (stdoutFd < 0)
    {
        return false;
    }

    std::array<std::uint8_t, IBCS_PEER_PROCESS_OBS_HEADER_BYTES> header = {};
    if (!readExactTimeout(stdoutFd, header.data(), header.size(), timeoutMs))
    {
        return false;
    }
    const std::uint32_t length = decodeLength(header.data());
    if (length > IBCS_PEER_PROCESS_MAX_VECTOR_BYTES)
    {
        return false;
    }
    std::vector<std::uint8_t> payload(length);
    if ((0U < length) &&
        !readExactTimeout(stdoutFd, payload.data(), payload.size(), timeoutMs))
    {
        return false;
    }
    observation.more = (0U != header[4]);
    observation.payload = payload;
    return true;
}

/*
 * Function Name:    waitExit
 * Input:            timeoutMs - finite wait budget for child exit.
 * Output:           exitCode - normalized child status code.
 * Returns:          True when the child was reaped before the deadline.
 * Description:      Poll the child with a bounded deadline and record
 *                   its exit code or signal-derived code.
 */
bool IBCS_PEER_PROCESS_T::waitExit(std::int32_t &exitCodeOut,
                                   std::uint32_t timeoutMs) noexcept
{
    if (reaped)
    {
        exitCodeOut = exitCode;
        return true;
    }
    if (childPid <= 0)
    {
        return false;
    }

    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;)
    {
        int status = 0;
        const pid_t result = ::waitpid(childPid, &status, WNOHANG);
        if (result == childPid)
        {
            exitCode = normalizeStatus(status);
            exitCodeOut = exitCode;
            childPid = -1;
            reaped = true;
            return true;
        }
        if (result < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }
            return false;
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

/*
 * Function Name:    stop
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close both pipes, terminate a still-running child
 *                   and reap it. Safe to call more than once.
 */
void IBCS_PEER_PROCESS_T::stop() noexcept
{
    if ((!inputClosed) && (stdinFd >= 0))
    {
        static_cast<void>(::close(stdinFd));
    }
    stdinFd = -1;
    inputClosed = true;
    if (stdoutFd >= 0)
    {
        static_cast<void>(::close(stdoutFd));
    }
    stdoutFd = -1;

    if ((childPid > 0) && (!reaped))
    {
        static_cast<void>(::kill(childPid, SIGTERM));
        int status = 0;
        bool collected = false;
        for (;;)
        {
            const pid_t result = ::waitpid(childPid, &status, 0);
            if (result == childPid)
            {
                collected = true;
                break;
            }
            if (result < 0 && (EINTR == errno))
            {
                continue;
            }
            break;
        }
        if (collected)
        {
            exitCode = normalizeStatus(status);
        }
        reaped = true;
    }
    childPid = -1;
}

}  // namespace ibcstest
