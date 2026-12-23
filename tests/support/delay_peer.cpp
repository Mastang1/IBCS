/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        delay_peer.cpp
 * Author:      IBCS Team
 * Description: Test-only dual-connection ZMTP timing fixture.
 * History:     2026-12-23  T016  delayed request and reply fixture.
 *              2026-12-23  T020  reply hook and fixed-port listener reuse.
 **********************************************************************/
#include "delay_peer.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace ibcstest
{
/* Complete fixture state shared by the accept and worker threads. */
struct IBCS_DELAY_PEER_STATE_T
{
    mutable std::mutex mutex;         /* Protects mutable fields. */
    std::condition_variable changed;  /* Signals state transitions. */
    std::atomic<bool> stopping;       /* True once stop is requested. */
    std::uint32_t mode;               /* Selected fixture mode. */
    bool autoReply;                   /* Echo replies on later links. */
    bool started;                     /* True while listener runs. */
    bool releaseRequest;              /* Release held first request. */
    bool releaseReply;                /* Release held first reply. */
    bool bufferedFirst;               /* First request buffered. */
    bool oldConnectionClosed;         /* Connection one peer closed. */
    bool firstReplyAttempted;         /* First reply write issued. */
    bool firstReplyWriteOk;           /* First reply write result. */
    bool awaitingReceive;             /* First reply returned phase. */
    std::uint32_t executionsA;        /* First-connection executions. */
    std::uint32_t connections;        /* Accepted TCP connections. */
    std::uint32_t requestCount;       /* Parsed request count. */
    std::uint32_t replyCount;         /* Attempted reply count. */
    std::vector<bool> handshakeReady; /* Per-connection ready flags. */
    std::vector<IBCS_DELAY_PEER_EVENT_T> events; /* Ordered event log. */
    IBCS_DELAY_PEER_REPLY_FN_T replyFn;          /* Optional reply builder. */
    void *replyContext;               /* Caller context for replyFn. */
    std::thread acceptThread;         /* Listener poll and accept. */
    std::vector<std::thread> workers; /* Per-connection workers. */

    /*
     * Function Name:    IBCS_DELAY_PEER_STATE_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Initialize the fixture state with stopped flags
     *                   and empty counters before any thread starts.
     */
    IBCS_DELAY_PEER_STATE_T()
        : mutex(),
          changed(),
          stopping(false),
          mode(0U),
          autoReply(true),
          started(false),
          releaseRequest(false),
          releaseReply(false),
          bufferedFirst(false),
          oldConnectionClosed(false),
          firstReplyAttempted(false),
          firstReplyWriteOk(false),
          awaitingReceive(false),
          executionsA(0U),
          connections(0U),
          requestCount(0U),
          replyCount(0U),
          handshakeReady(),
          events(),
          replyFn(nullptr),
          replyContext(nullptr),
          acceptThread(),
          workers()
    {}
};
}  // namespace ibcstest

namespace
{
/* Poll slice bounding shutdown and close detection latency. */
constexpr std::uint32_t IBCS_DELAY_PEER_IO_SLICE_MS = 20U;
/* Upper bound for fixture gates so a failed test exits eventually. */
constexpr std::uint32_t IBCS_DELAY_PEER_GATE_WAIT_MS = 30000U;
/* Maximum accepted frame body length in bytes. */
constexpr std::uint32_t IBCS_DELAY_PEER_MAX_VECTOR_BYTES = 16777216U;
/* Fixed ZMTP greeting length, READY frame length and READY prefix length. */
constexpr std::uint32_t IBCS_DELAY_PEER_GREETING_BYTES = 64U;
constexpr std::uint32_t IBCS_DELAY_PEER_READY_FRAME_BYTES = 27U;
constexpr std::uint32_t IBCS_DELAY_PEER_READY_PREFIX_BYTES = 6U;
/* Frame header sizes for short and long ZMTP frames. */
constexpr std::uint32_t IBCS_DELAY_PEER_SHORT_FRAME_MAX = 255U;
constexpr std::uint32_t IBCS_DELAY_PEER_LONG_SIZE_BYTES = 8U;
constexpr std::uint32_t IBCS_DELAY_PEER_LONG_HEADER_BYTES = 9U;
constexpr std::uint32_t IBCS_DELAY_PEER_LAST_BYTE_INDEX = 7U;
constexpr std::uint32_t IBCS_DELAY_PEER_BITS_PER_BYTE = 8U;
constexpr std::uint32_t IBCS_DELAY_PEER_BYTE_MASK = 0xFFU;
/* Listener backlog for the two expected request connections. */
constexpr std::int32_t IBCS_DELAY_PEER_LISTEN_BACKLOG = 8;
/* ZMTP frame flag bits. */
constexpr std::uint8_t IBCS_DELAY_PEER_FLAG_MORE = 0x01U;
constexpr std::uint8_t IBCS_DELAY_PEER_FLAG_LONG = 0x02U;
constexpr std::uint8_t IBCS_DELAY_PEER_FLAG_COMMAND = 0x04U;
constexpr std::uint8_t IBCS_DELAY_PEER_FLAG_MASK = 0x07U;
/* ZMTP greeting byte values. */
constexpr std::uint8_t IBCS_DELAY_PEER_GREETING_START = 0xFFU;
constexpr std::uint8_t IBCS_DELAY_PEER_GREETING_END = 0x7FU;
constexpr std::uint8_t IBCS_DELAY_PEER_ROUTING_PADDING = 0x01U;
constexpr std::uint8_t IBCS_DELAY_PEER_ZMTP_MAJOR = 0x03U;
constexpr std::uint8_t IBCS_DELAY_PEER_ZMTP_MINOR = 0x01U;
/* NULL mechanism bytes placed in the greeting at offset 12. */
constexpr std::array<std::uint8_t, 4U> IBCS_DELAY_PEER_MECHANISM = {
    static_cast<std::uint8_t>('N'), static_cast<std::uint8_t>('U'),
    static_cast<std::uint8_t>('L'), static_cast<std::uint8_t>('L')};
/* READY command prefix: length 5 followed by READY. */
constexpr std::array<std::uint8_t, IBCS_DELAY_PEER_READY_PREFIX_BYTES>
    IBCS_DELAY_PEER_READY_PREFIX = {0x05U,
                                    static_cast<std::uint8_t>('R'),
                                    static_cast<std::uint8_t>('E'),
                                    static_cast<std::uint8_t>('A'),
                                    static_cast<std::uint8_t>('D'),
                                    static_cast<std::uint8_t>('Y')};
/* REP READY command frame with Socket-Type=REP. */
constexpr std::array<std::uint8_t, IBCS_DELAY_PEER_READY_FRAME_BYTES>
    IBCS_DELAY_PEER_READY_FRAME = {0x04U,
                                   0x19U,
                                   0x05U,
                                   static_cast<std::uint8_t>('R'),
                                   static_cast<std::uint8_t>('E'),
                                   static_cast<std::uint8_t>('A'),
                                   static_cast<std::uint8_t>('D'),
                                   static_cast<std::uint8_t>('Y'),
                                   0x0BU,
                                   static_cast<std::uint8_t>('S'),
                                   static_cast<std::uint8_t>('o'),
                                   static_cast<std::uint8_t>('c'),
                                   static_cast<std::uint8_t>('k'),
                                   static_cast<std::uint8_t>('e'),
                                   static_cast<std::uint8_t>('t'),
                                   static_cast<std::uint8_t>('-'),
                                   static_cast<std::uint8_t>('T'),
                                   static_cast<std::uint8_t>('y'),
                                   static_cast<std::uint8_t>('p'),
                                   static_cast<std::uint8_t>('e'),
                                   0x00U,
                                   0x00U,
                                   0x00U,
                                   0x03U,
                                   static_cast<std::uint8_t>('R'),
                                   static_cast<std::uint8_t>('E'),
                                   static_cast<std::uint8_t>('P')};

/* One parsed ZMTP frame with flags and complete body bytes. */
struct IBCS_DELAY_PEER_FRAME_T
{
    std::uint8_t flags;             /* ZMTP flags byte. */
    std::vector<std::uint8_t> body; /* Complete frame body. */
};

/*
 * Function Name:    waitForDescriptor
 * Input:            fd - non-blocking socket descriptor;
 *                   events - poll event mask to wait for;
 *                   stopping - fixture shutdown flag.
 * Output:           none
 * Returns:          True when poll reports readiness or an error event.
 * Description:      Poll one descriptor in bounded slices while watching
 *                   the shutdown flag so worker threads always exit.
 */
bool waitForDescriptor(int fd, short events,
                       const std::atomic<bool> &stopping) noexcept
{
    for (;;)
    {
        if (stopping.load(std::memory_order_acquire))
        {
            return false;
        }
        pollfd item = {};
        item.fd = fd;
        item.events = events;
        item.revents = 0;
        const int ready = ::poll(
            &item, 1, static_cast<std::int32_t>(IBCS_DELAY_PEER_IO_SLICE_MS));
        if (ready > 0)
        {
            if (0 != (item.revents & events))
            {
                return true;
            }
            if (0 != (item.revents & (POLLERR | POLLHUP | POLLNVAL)))
            {
                return true;
            }
            continue;
        }
        if (ready < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }
            return false;
        }
    }
}

/*
 * Function Name:    sendAll
 * Input:            fd - non-blocking socket descriptor;
 *                   data - bytes to send;
 *                   length - number of bytes to send;
 *                   stopping - fixture shutdown flag.
 * Output:           none
 * Returns:          True when every byte was sent.
 * Description:      Send all bytes without raising SIGPIPE, waiting for
 *                   writability only while shutdown has not started.
 */
bool sendAll(int fd, const std::uint8_t *data, std::size_t length,
             const std::atomic<bool> &stopping) noexcept
{
    std::size_t offset = 0U;
    while (offset < length)
    {
        const ssize_t sent =
            ::send(fd, data + offset, length - offset, MSG_NOSIGNAL);
        if (sent > 0)
        {
            offset += static_cast<std::size_t>(sent);
            continue;
        }
        if ((sent < 0) && (EINTR == errno))
        {
            continue;
        }
        if ((sent < 0) && ((EAGAIN == errno) || (EWOULDBLOCK == errno)))
        {
            if (!waitForDescriptor(fd, static_cast<short>(POLLOUT), stopping))
            {
                return false;
            }
            continue;
        }
        return false;
    }
    return true;
}

/*
 * Function Name:    readExact
 * Input:            fd - non-blocking socket descriptor;
 *                   data - destination storage;
 *                   length - number of bytes to read;
 *                   stopping - fixture shutdown flag.
 * Output:           data - filled bytes on success.
 * Returns:          True when every byte was read before EOF or stop.
 * Description:      Read exact bytes from a non-blocking socket, waiting
 *                   for readability only while shutdown has not started.
 */
bool readExact(int fd, std::uint8_t *data, std::size_t length,
               const std::atomic<bool> &stopping) noexcept
{
    std::size_t offset = 0U;
    while (offset < length)
    {
        const ssize_t got =
            ::recv(fd, data + offset, length - offset, MSG_DONTWAIT);
        if (got > 0)
        {
            offset += static_cast<std::size_t>(got);
            continue;
        }
        if (0 == got)
        {
            return false;
        }
        if (EINTR == errno)
        {
            continue;
        }
        if ((EAGAIN == errno) || (EWOULDBLOCK == errno))
        {
            if (!waitForDescriptor(fd, static_cast<short>(POLLIN), stopping))
            {
                return false;
            }
            continue;
        }
        return false;
    }
    return true;
}

/*
 * Function Name:    setNonBlocking
 * Input:            fd - accepted socket descriptor.
 * Output:           none
 * Returns:          True when O_NONBLOCK was applied.
 * Description:      Make an accepted socket non-blocking for poll-driven
 *                   bounded reads and writes.
 */
bool setNonBlocking(int fd) noexcept
{
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0)
    {
        return false;
    }
    return (::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0);
}

/*
 * Function Name:    allocateListener
 * Input:            requestedPort - loopback port to bind or zero.
 * Output:           endpoint - canonical loopback endpoint text;
 *                   listenerFd - bound non-blocking listener or -1.
 * Returns:          True when a loopback listener was prepared.
 * Description:      Allocate an ephemeral or requested loopback TCP port,
 *                   bind and listen, then format tcp://127.0.0.1:<port>.
 */
bool allocateListener(std::uint16_t requestedPort, std::string &endpoint,
                      int &listenerFd) noexcept
{
    endpoint.clear();
    listenerFd = -1;
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        return false;
    }
    const int enable = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable)) !=
        0)
    {
        static_cast<void>(::close(fd));
        return false;
    }
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(requestedPort);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) !=
        0)
    {
        static_cast<void>(::close(fd));
        return false;
    }
    if (::listen(fd, IBCS_DELAY_PEER_LISTEN_BACKLOG) != 0)
    {
        static_cast<void>(::close(fd));
        return false;
    }
    sockaddr_in assigned = {};
    socklen_t assignedLength = sizeof(assigned);
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&assigned),
                      &assignedLength) != 0)
    {
        static_cast<void>(::close(fd));
        return false;
    }
    const std::uint16_t port = ntohs(assigned.sin_port);
    if ((0U == port) || ((0U != requestedPort) && (port != requestedPort)) ||
        !setNonBlocking(fd))
    {
        static_cast<void>(::close(fd));
        return false;
    }
    endpoint = std::string("tcp://127.0.0.1:") + std::to_string(port);
    listenerFd = fd;
    return true;
}

/*
 * Function Name:    encodeGreeting
 * Input:            none
 * Output:           greeting - 64-byte ZMTP 3.1 NULL greeting.
 * Returns:          none
 * Description:      Fill the deterministic server greeting matching the
 *                   fixed libzmq v4.3.5 NULL mechanism layout.
 */
void encodeGreeting(
    std::array<std::uint8_t, IBCS_DELAY_PEER_GREETING_BYTES> &greeting) noexcept
{
    greeting.fill(0U);
    greeting[0] = IBCS_DELAY_PEER_GREETING_START;
    greeting[8] = IBCS_DELAY_PEER_ROUTING_PADDING;
    greeting[9] = IBCS_DELAY_PEER_GREETING_END;
    greeting[10] = IBCS_DELAY_PEER_ZMTP_MAJOR;
    greeting[11] = IBCS_DELAY_PEER_ZMTP_MINOR;
    for (std::size_t index = 0U; index < IBCS_DELAY_PEER_MECHANISM.size();
         ++index)
    {
        greeting[12U + index] = IBCS_DELAY_PEER_MECHANISM[index];
    }
}

/*
 * Function Name:    readFrame
 * Input:            fd - non-blocking socket descriptor;
 *                   stopping - fixture shutdown flag.
 * Output:           frame - flags and complete body bytes.
 * Returns:          True when one complete ZMTP frame was read.
 * Description:      Decode one short or long ZMTP frame with a bounded
 *                   body size and reject reserved flag bits.
 */
bool readFrame(int fd, const std::atomic<bool> &stopping,
               IBCS_DELAY_PEER_FRAME_T &frame)
{
    frame.flags = 0U;
    frame.body.clear();
    std::uint8_t flags = 0U;
    if (!readExact(fd, &flags, 1U, stopping))
    {
        return false;
    }
    if (0U != (flags & static_cast<std::uint8_t>(~IBCS_DELAY_PEER_FLAG_MASK)))
    {
        return false;
    }
    std::uint64_t size = 0U;
    if (0U != (flags & IBCS_DELAY_PEER_FLAG_LONG))
    {
        std::array<std::uint8_t, IBCS_DELAY_PEER_LONG_SIZE_BYTES> sizeBytes =
            {};
        if (!readExact(fd, sizeBytes.data(), sizeBytes.size(), stopping))
        {
            return false;
        }
        for (std::size_t index = 0U; index < sizeBytes.size(); ++index)
        {
            size = (size << IBCS_DELAY_PEER_BITS_PER_BYTE) |
                   static_cast<std::uint64_t>(sizeBytes[index]);
        }
    }
    else
    {
        std::uint8_t sizeByte = 0U;
        if (!readExact(fd, &sizeByte, 1U, stopping))
        {
            return false;
        }
        size = static_cast<std::uint64_t>(sizeByte);
    }
    if (size > static_cast<std::uint64_t>(IBCS_DELAY_PEER_MAX_VECTOR_BYTES))
    {
        return false;
    }
    frame.flags = flags;
    frame.body.resize(static_cast<std::size_t>(size));
    if ((0U < frame.body.size()) &&
        !readExact(fd, frame.body.data(), frame.body.size(), stopping))
    {
        return false;
    }
    return true;
}

/*
 * Function Name:    performHandshake
 * Input:            fd - accepted non-blocking socket;
 *                   stopping - fixture shutdown flag.
 * Output:           none
 * Returns:          True when ZMTP greeting and READY exchange finished.
 * Description:      Send the server greeting and READY command frame, then
 *                   read the client greeting and READY command frame.
 */
bool performHandshake(int fd, const std::atomic<bool> &stopping)
{
    std::array<std::uint8_t, IBCS_DELAY_PEER_GREETING_BYTES> greeting = {};
    encodeGreeting(greeting);
    if (!sendAll(fd, greeting.data(), greeting.size(), stopping))
    {
        return false;
    }
    std::array<std::uint8_t, IBCS_DELAY_PEER_GREETING_BYTES> peerGreeting = {};
    if (!readExact(fd, peerGreeting.data(), peerGreeting.size(), stopping))
    {
        return false;
    }
    if (!sendAll(fd, IBCS_DELAY_PEER_READY_FRAME.data(),
                 IBCS_DELAY_PEER_READY_FRAME.size(), stopping))
    {
        return false;
    }
    IBCS_DELAY_PEER_FRAME_T frame = {};
    if (!readFrame(fd, stopping, frame))
    {
        return false;
    }
    if (0U == (frame.flags & IBCS_DELAY_PEER_FLAG_COMMAND))
    {
        return false;
    }
    if (frame.body.size() < IBCS_DELAY_PEER_READY_PREFIX_BYTES)
    {
        return false;
    }
    return (0 == std::memcmp(frame.body.data(),
                             IBCS_DELAY_PEER_READY_PREFIX.data(),
                             IBCS_DELAY_PEER_READY_PREFIX_BYTES));
}

/*
 * Function Name:    readRequest
 * Input:            fd - non-blocking socket descriptor;
 *                   stopping - fixture shutdown flag.
 * Output:           payload - body bytes of the complete single-frame
 *                   request after its empty delimiter.
 * Returns:          True when one complete request message was parsed.
 * Description:      Read ZMTP frames until a frame without MORE, keeping
 *                   the last non-delimiter frame as the application body.
 */
bool readRequest(int fd, const std::atomic<bool> &stopping,
                 std::vector<std::uint8_t> &payload)
{
    IBCS_DELAY_PEER_FRAME_T last = {};
    for (;;)
    {
        IBCS_DELAY_PEER_FRAME_T frame = {};
        if (!readFrame(fd, stopping, frame))
        {
            return false;
        }
        if (0U != (frame.flags & IBCS_DELAY_PEER_FLAG_COMMAND))
        {
            return false;
        }
        last = std::move(frame);
        if (0U == (last.flags & IBCS_DELAY_PEER_FLAG_MORE))
        {
            payload = std::move(last.body);
            return true;
        }
    }
}

/*
 * Function Name:    writeReply
 * Input:            fd - non-blocking socket descriptor;
 *                   payload - single-frame application reply bytes;
 *                   stopping - fixture shutdown flag.
 * Output:           none
 * Returns:          True when delimiter and body frames were sent.
 * Description:      Send an empty delimiter frame with MORE followed by
 *                   the application body frame as a REP reply.
 */
bool writeReply(int fd, const std::vector<std::uint8_t> &payload,
                const std::atomic<bool> &stopping) noexcept
{
    const std::array<std::uint8_t, 2U> delimiter = {0x01U, 0x00U};
    if (!sendAll(fd, delimiter.data(), delimiter.size(), stopping))
    {
        return false;
    }
    if (payload.size() <= IBCS_DELAY_PEER_SHORT_FRAME_MAX)
    {
        std::array<std::uint8_t, 2U> header = {};
        header[0] = 0x00U;
        header[1] = static_cast<std::uint8_t>(payload.size());
        if (!sendAll(fd, header.data(), header.size(), stopping))
        {
            return false;
        }
    }
    else
    {
        std::array<std::uint8_t, IBCS_DELAY_PEER_LONG_HEADER_BYTES> header = {};
        header[0] = IBCS_DELAY_PEER_FLAG_LONG;
        const std::uint64_t size = static_cast<std::uint64_t>(payload.size());
        for (std::size_t index = 0U; index < IBCS_DELAY_PEER_LONG_SIZE_BYTES;
             ++index)
        {
            const std::uint64_t shift =
                (IBCS_DELAY_PEER_LAST_BYTE_INDEX - index) *
                IBCS_DELAY_PEER_BITS_PER_BYTE;
            header[1U + index] = static_cast<std::uint8_t>(
                (size >> shift) & IBCS_DELAY_PEER_BYTE_MASK);
        }
        if (!sendAll(fd, header.data(), header.size(), stopping))
        {
            return false;
        }
    }
    if (!payload.empty() &&
        !sendAll(fd, payload.data(), payload.size(), stopping))
    {
        return false;
    }
    return true;
}

/*
 * Function Name:    appendEvent
 * Input:            state - locked fixture state;
 *                   kind - event kind value;
 *                   connection - one-based connection index;
 *                   outcome - zero on success or -1 on write failure;
 *                   payload - request or reply bytes.
 * Output:           state - event appended.
 * Returns:          none
 * Description:      Append one ordered event record while the caller holds
 *                   the fixture mutex.
 */
void appendEvent(ibcstest::IBCS_DELAY_PEER_STATE_T &state, std::uint32_t kind,
                 std::uint32_t connection, std::int32_t outcome,
                 const std::vector<std::uint8_t> &payload)
{
    ibcstest::IBCS_DELAY_PEER_EVENT_T event = {};
    event.kind = kind;
    event.connection = connection;
    event.outcome = outcome;
    event.payload = payload;
    state.events.push_back(event);
}

/*
 * Function Name:    appendReply
 * Input:            state - locked fixture state;
 *                   connection - one-based connection index;
 *                   payload - reply bytes;
 *                   writeOk - true when the write completed.
 * Output:           state - reply event and reply count updated.
 * Returns:          none
 * Description:      Record one reply write attempt and increment the
 *                   attempted reply total.
 */
void appendReply(ibcstest::IBCS_DELAY_PEER_STATE_T &state,
                 std::uint32_t connection,
                 const std::vector<std::uint8_t> &payload, bool writeOk)
{
    appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_REPLY, connection,
                writeOk ? 0 : -1, payload);
    ++state.replyCount;
}

/*
 * Function Name:    buildReply
 * Input:            state - fixture state holding the optional handler;
 *                   request - complete parsed request payload bytes;
 *                   executing - true when called at execution time.
 * Output:           none
 * Returns:          Reply payload from the hook or the request echo.
 * Description:      Invoke the configured reply builder outside the
 *                   fixture lock and fall back to echo when none is set
 *                   or the handler throws.
 */
std::vector<std::uint8_t> buildReply(ibcstest::IBCS_DELAY_PEER_STATE_T &state,
                                     const std::vector<std::uint8_t> &request,
                                     bool executing) noexcept
{
    ibcstest::IBCS_DELAY_PEER_REPLY_FN_T handler = nullptr;
    void *context = nullptr;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        handler = state.replyFn;
        context = state.replyContext;
    }
    if (nullptr == handler)
    {
        return request;
    }
    try
    {
        return handler(context, request, executing);
    }
    catch (...)
    {
        return std::vector<std::uint8_t>();
    }
}

/*
 * Function Name:    handleHoldRequest
 * Input:            state - fixture state reference;
 *                   fd - connection one socket;
 *                   connection - one-based connection index.
 * Output:           none
 * Returns:          none
 * Description:      Buffer the first request without executing it until
 *                   releaseHeldRequest, then execute it and try the late
 *                   reply on the retained old connection.
 */
void handleHoldRequest(ibcstest::IBCS_DELAY_PEER_STATE_T &state, int fd,
                       std::uint32_t connection)
{
    std::vector<std::uint8_t> payload;
    if (!readRequest(fd, state.stopping, payload))
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_BUFFERED, connection,
                    0, payload);
        state.bufferedFirst = true;
        state.changed.notify_all();
    }
    {
        std::unique_lock<std::mutex> lock(state.mutex);
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_DELAY_PEER_GATE_WAIT_MS);
        static_cast<void>(state.changed.wait_until(lock, deadline, [&state]() {
            return state.releaseRequest ||
                   state.stopping.load(std::memory_order_acquire);
        }));
        if (!state.releaseRequest ||
            state.stopping.load(std::memory_order_acquire))
        {
            return;
        }
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST, connection,
                    0, payload);
        ++state.requestCount;
        ++state.executionsA;
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_EXECUTE, connection,
                    0, payload);
        state.changed.notify_all();
    }
    const std::vector<std::uint8_t> replyPayload =
        buildReply(state, payload, true);
    const bool writeOk = writeReply(fd, replyPayload, state.stopping);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        appendReply(state, connection, replyPayload, writeOk);
        state.changed.notify_all();
    }
}

/*
 * Function Name:    handleHoldReply
 * Input:            state - fixture state reference;
 *                   fd - connection one socket;
 *                   connection - one-based connection index.
 * Output:           none
 * Returns:          none
 * Description:      Execute the first request, wait for the old client
 *                   connection to close, then release the delayed reply
 *                   and mark the server as awaiting the next request.
 */
void handleHoldReply(ibcstest::IBCS_DELAY_PEER_STATE_T &state, int fd,
                     std::uint32_t connection)
{
    std::vector<std::uint8_t> payload;
    if (!readRequest(fd, state.stopping, payload))
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST, connection,
                    0, payload);
        ++state.requestCount;
        ++state.executionsA;
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_EXECUTE, connection,
                    0, payload);
        state.changed.notify_all();
    }
    const std::vector<std::uint8_t> replyPayload =
        buildReply(state, payload, true);
    bool closed = false;
    while (!state.stopping.load(std::memory_order_acquire))
    {
        pollfd item = {};
        item.fd = fd;
        item.events = static_cast<short>(POLLIN);
        item.revents = 0;
        const int ready = ::poll(
            &item, 1, static_cast<std::int32_t>(IBCS_DELAY_PEER_IO_SLICE_MS));
        if (ready < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }
            return;
        }
        if (0 == ready)
        {
            continue;
        }
        std::uint8_t probe = 0U;
        const ssize_t got = ::recv(fd, &probe, 1U, MSG_DONTWAIT);
        if (0 == got)
        {
            closed = true;
            break;
        }
        if (got < 0)
        {
            if ((EINTR == errno) || (EAGAIN == errno) || (EWOULDBLOCK == errno))
            {
                continue;
            }
            closed = true;
            break;
        }
        return;
    }
    if (!closed)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.oldConnectionClosed = true;
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_OLD_CLOSED,
                    connection, 0, std::vector<std::uint8_t>());
        state.changed.notify_all();
    }
    {
        std::unique_lock<std::mutex> lock(state.mutex);
        const auto deadline =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(IBCS_DELAY_PEER_GATE_WAIT_MS);
        static_cast<void>(state.changed.wait_until(lock, deadline, [&state]() {
            return state.releaseReply ||
                   state.stopping.load(std::memory_order_acquire);
        }));
        if (!state.releaseReply ||
            state.stopping.load(std::memory_order_acquire))
        {
            return;
        }
    }
    const bool writeOk = writeReply(fd, replyPayload, state.stopping);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        appendReply(state, connection, replyPayload, writeOk);
        state.firstReplyAttempted = true;
        state.firstReplyWriteOk = writeOk;
        state.awaitingReceive = true;
        appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_AWAIT_RECEIVE,
                    connection, 0, std::vector<std::uint8_t>());
        state.changed.notify_all();
    }
}

/*
 * Function Name:    handleAutoConnection
 * Input:            state - fixture state reference;
 *                   fd - accepted connection socket;
 *                   connection - one-based connection index.
 * Output:           none
 * Returns:          none
 * Description:      Parse requests on later connections and echo each
 *                   reply when auto-reply is enabled; otherwise retain the
 *                   request so a caller timeout remains observable.
 */
void handleAutoConnection(ibcstest::IBCS_DELAY_PEER_STATE_T &state, int fd,
                          std::uint32_t connection)
{
    for (;;)
    {
        std::vector<std::uint8_t> payload;
        if (!readRequest(fd, state.stopping, payload))
        {
            return;
        }
        bool autoReply = false;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_REQUEST,
                        connection, 0, payload);
            ++state.requestCount;
            autoReply = state.autoReply;
            state.changed.notify_all();
        }
        if (autoReply)
        {
            const std::vector<std::uint8_t> replyPayload =
                buildReply(state, payload, true);
            const bool writeOk = writeReply(fd, replyPayload, state.stopping);
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                appendReply(state, connection, replyPayload, writeOk);
                state.changed.notify_all();
            }
        }
        if (state.stopping.load(std::memory_order_acquire))
        {
            return;
        }
    }
}

/*
 * Function Name:    handleConnection
 * Input:            state - fixture state reference;
 *                   fd - accepted non-blocking socket;
 *                   connection - one-based connection index.
 * Output:           none
 * Returns:          none
 * Description:      Perform the ZMTP handshake, record readiness and run
 *                   the mode-specific handler before closing the socket.
 */
void handleConnection(ibcstest::IBCS_DELAY_PEER_STATE_T &state, int fd,
                      std::uint32_t connection) noexcept
{
    try
    {
        bool handshakeOk = false;
        try
        {
            handshakeOk = performHandshake(fd, state.stopping);
        }
        catch (...)
        {
            handshakeOk = false;
        }
        if (handshakeOk)
        {
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                const std::size_t required =
                    static_cast<std::size_t>(connection);
                if (state.handshakeReady.size() < required)
                {
                    state.handshakeReady.resize(required, false);
                }
                state.handshakeReady[required - 1U] = true;
                appendEvent(state, ibcstest::IBCS_DELAY_PEER_EVENT_HANDSHAKE,
                            connection, 0, std::vector<std::uint8_t>());
                state.changed.notify_all();
            }
            if ((1U == connection) &&
                (ibcstest::IBCS_DELAY_PEER_HOLD_REQUEST == state.mode))
            {
                handleHoldRequest(state, fd, connection);
            }
            else if ((1U == connection) &&
                     (ibcstest::IBCS_DELAY_PEER_HOLD_REPLY == state.mode))
            {
                handleHoldReply(state, fd, connection);
            }
            else
            {
                handleAutoConnection(state, fd, connection);
            }
        }
    }
    catch (...)
    {
        /* Fixture worker failures end this connection only. */
    }
    static_cast<void>(::close(fd));
}

/*
 * Function Name:    acceptLoop
 * Input:            state - fixture state reference;
 *                   listenerFd - bound non-blocking listener socket.
 * Output:           none
 * Returns:          none
 * Description:      Poll the listener in bounded slices, accept incoming
 *                   request connections and spawn one worker each until
 *                   shutdown is requested, then close the listener.
 */
void acceptLoop(ibcstest::IBCS_DELAY_PEER_STATE_T &state, int listenerFd)
{
    while (!state.stopping.load(std::memory_order_acquire))
    {
        pollfd item = {};
        item.fd = listenerFd;
        item.events = static_cast<short>(POLLIN);
        item.revents = 0;
        const int ready = ::poll(
            &item, 1, static_cast<std::int32_t>(IBCS_DELAY_PEER_IO_SLICE_MS));
        if (ready < 0)
        {
            if (EINTR == errno)
            {
                continue;
            }
            break;
        }
        if ((ready == 0) || (0 == (item.revents & POLLIN)))
        {
            continue;
        }
        const int clientFd = ::accept(listenerFd, nullptr, nullptr);
        if (clientFd < 0)
        {
            if ((EINTR == errno) || (EAGAIN == errno) || (EWOULDBLOCK == errno))
            {
                continue;
            }
            break;
        }
        if (!setNonBlocking(clientFd))
        {
            static_cast<void>(::close(clientFd));
            continue;
        }
        std::uint32_t connection = 0U;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            ++state.connections;
            connection = state.connections;
            const std::size_t required = static_cast<std::size_t>(connection);
            if (state.handshakeReady.size() < required)
            {
                state.handshakeReady.resize(required, false);
            }
        }
        try
        {
            std::thread worker([&state, clientFd, connection]() {
                handleConnection(state, clientFd, connection);
            });
            state.workers.push_back(std::move(worker));
        }
        catch (...)
        {
            static_cast<void>(::close(clientFd));
        }
        state.changed.notify_all();
    }
    static_cast<void>(::close(listenerFd));
}

/*
 * Function Name:    waitForState
 * Input:            state - fixture state reference;
 *                   predicate - condition evaluated under the state lock;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True when predicate became true before the deadline.
 * Description:      Wait on the fixture condition variable using a finite
 *                   monotonic deadline for deterministic test steps.
 */
template <typename Predicate>
bool waitForState(ibcstest::IBCS_DELAY_PEER_STATE_T &state, Predicate predicate,
                  std::uint32_t timeoutMs)
{
    std::unique_lock<std::mutex> lock(state.mutex);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    return state.changed.wait_until(lock, deadline, predicate);
}

}  // namespace

namespace ibcstest
{
/*
 * Function Name:    resetState
 * Input:            state - fixture state to reset before a new start.
 * Output:           state - counters flags and event log cleared.
 * Returns:          none
 * Description:      Reset all run-scoped fixture fields while no worker
 *                   thread is active.
 */
static void resetState(IBCS_DELAY_PEER_STATE_T &state) noexcept
{
    state.releaseRequest = false;
    state.releaseReply = false;
    state.bufferedFirst = false;
    state.oldConnectionClosed = false;
    state.firstReplyAttempted = false;
    state.firstReplyWriteOk = false;
    state.awaitingReceive = false;
    state.executionsA = 0U;
    state.connections = 0U;
    state.requestCount = 0U;
    state.replyCount = 0U;
    state.handshakeReady.clear();
    state.events.clear();
    state.workers.clear();
}

/*
 * Function Name:    stopState
 * Input:            state - running fixture state to stop.
 * Output:           none
 * Returns:          none
 * Description:      Signal shutdown, wake gates, join the accept thread
 *                   and then reap every connection worker.
 */
static void stopState(IBCS_DELAY_PEER_STATE_T &state) noexcept
{
    state.stopping.store(true, std::memory_order_release);
    state.changed.notify_all();
    if (state.acceptThread.joinable())
    {
        state.acceptThread.join();
    }
    std::vector<std::thread> workers;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        workers.swap(state.workers);
    }
    for (std::thread &worker : workers)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }
    std::lock_guard<std::mutex> lock(state.mutex);
    state.started = false;
}

/*
 * Function Name:    IBCS_DELAY_PEER_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Allocate fixture state without starting any thread.
 */
IBCS_DELAY_PEER_T::IBCS_DELAY_PEER_T() noexcept : pState()
{
    try
    {
        pState.reset(new IBCS_DELAY_PEER_STATE_T());
    }
    catch (...)
    {
        pState.reset();
    }
}

/*
 * Function Name:    ~IBCS_DELAY_PEER_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Stop and reap the fixture before releasing state.
 */
IBCS_DELAY_PEER_T::~IBCS_DELAY_PEER_T() noexcept
{
    stop();
}

/*
 * Function Name:    start
 * Input:            mode - hold-request or hold-reply mode value.
 * Output:           endpoint - canonical loopback endpoint text.
 * Returns:          True when the listener and accept thread started.
 * Description:      Bind a fresh loopback listener, reset run state and
 *                   start the accept thread for dual TCP connections.
 */
bool IBCS_DELAY_PEER_T::start(std::uint32_t mode,
                              std::string &endpoint) noexcept
{
    return startInternal(mode, 0U, endpoint);
}

/*
 * Function Name:    startOnPort
 * Input:            mode - hold-request or hold-reply mode value;
 *                   port - loopback TCP port to bind.
 * Output:           endpoint - canonical loopback endpoint text.
 * Returns:          True when the listener and accept thread started.
 * Description:      Bind the requested loopback port, reset run state and
 *                   start the accept thread for dual TCP connections.
 */
bool IBCS_DELAY_PEER_T::startOnPort(std::uint32_t mode, std::uint16_t port,
                                    std::string &endpoint) noexcept
{
    if (0U == port)
    {
        endpoint.clear();
        return false;
    }
    return startInternal(mode, port, endpoint);
}

/*
 * Function Name:    startInternal
 * Input:            mode - hold-request or hold-reply mode value;
 *                   port - loopback TCP port or zero for ephemeral;
 *                   endpoint - receives canonical listener endpoint text.
 * Output:           endpoint - canonical loopback endpoint text.
 * Returns:          True when listener and accept thread started.
 * Description:      Shared start path for ephemeral and fixed ports.
 */
bool IBCS_DELAY_PEER_T::startInternal(std::uint32_t mode, std::uint16_t port,
                                      std::string &endpoint) noexcept
{
    endpoint.clear();
    if (!pState)
    {
        return false;
    }
    if ((IBCS_DELAY_PEER_HOLD_REQUEST != mode) &&
        (IBCS_DELAY_PEER_HOLD_REPLY != mode))
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.started)
        {
            return false;
        }
    }
    std::string localEndpoint;
    int listenerFd = -1;
    if (!allocateListener(port, localEndpoint, listenerFd))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        resetState(state);
        state.mode = mode;
        state.autoReply = true;
        state.started = true;
    }
    state.stopping.store(false, std::memory_order_release);
    try
    {
        state.acceptThread = std::thread([&state, listenerFd]() {
            try
            {
                acceptLoop(state, listenerFd);
            }
            catch (...)
            {
                static_cast<void>(::close(listenerFd));
            }
        });
    }
    catch (...)
    {
        static_cast<void>(::close(listenerFd));
        std::lock_guard<std::mutex> lock(state.mutex);
        state.started = false;
        return false;
    }
    endpoint = localEndpoint;
    return true;
}

/*
 * Function Name:    setReplyHandler
 * Input:            handler - reply builder or nullptr for echo;
 *                   context - caller context passed to the builder.
 * Output:           none
 * Returns:          none
 * Description:      Install or clear the reply builder used for every
 *                   parsed request; the default echoes the request.
 */
void IBCS_DELAY_PEER_T::setReplyHandler(IBCS_DELAY_PEER_REPLY_FN_T handler,
                                        void *context) noexcept
{
    if (!pState)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(pState->mutex);
    pState->replyFn = handler;
    pState->replyContext = context;
}

/*
 * Function Name:    stop
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Stop a running fixture; safe to call more than once.
 */
void IBCS_DELAY_PEER_T::stop() noexcept
{
    if (!pState)
    {
        return;
    }
    stopState(*pState);
}

/*
 * Function Name:    setAutoReply
 * Input:            enabled - true to echo later connection requests.
 * Output:           none
 * Returns:          none
 * Description:      Select whether connections after the first echo each
 *                   parsed request or retain it without replying.
 */
void IBCS_DELAY_PEER_T::setAutoReply(bool enabled) noexcept
{
    if (!pState)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(pState->mutex);
    pState->autoReply = enabled;
}

/*
 * Function Name:    releaseHeldRequest
 * Input:            none
 * Output:           none
 * Returns:          True when the held request release flag was set.
 * Description:      Release the buffered first request once for execution.
 */
bool IBCS_DELAY_PEER_T::releaseHeldRequest() noexcept
{
    if (!pState)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(pState->mutex);
    if ((IBCS_DELAY_PEER_HOLD_REQUEST != pState->mode) ||
        pState->stopping.load(std::memory_order_acquire) ||
        !pState->bufferedFirst || pState->releaseRequest)
    {
        return false;
    }
    pState->releaseRequest = true;
    pState->changed.notify_all();
    return true;
}

/*
 * Function Name:    releaseFirstReply
 * Input:            none
 * Output:           none
 * Returns:          True when the held reply release flag was set.
 * Description:      Release the held first reply once the old connection
 *                   has been observed closed.
 */
bool IBCS_DELAY_PEER_T::releaseFirstReply() noexcept
{
    if (!pState)
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(pState->mutex);
    if ((IBCS_DELAY_PEER_HOLD_REPLY != pState->mode) ||
        pState->stopping.load(std::memory_order_acquire) ||
        !pState->oldConnectionClosed || pState->firstReplyAttempted ||
        pState->releaseReply)
    {
        return false;
    }
    pState->releaseReply = true;
    pState->changed.notify_all();
    return true;
}

/*
 * Function Name:    waitReadyConnection
 * Input:            connection - one-based connection index;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once that connection completed handshake.
 * Description:      Wait for a recorded handshake on one connection.
 */
bool IBCS_DELAY_PEER_T::waitReadyConnection(std::uint32_t connection,
                                            std::uint32_t timeoutMs)
{
    if (!pState || (0U == connection))
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state,
        [&state, connection]() {
            const std::size_t index = static_cast<std::size_t>(connection - 1U);
            return (index < state.handshakeReady.size()) &&
                   state.handshakeReady[index];
        },
        timeoutMs);
}

/*
 * Function Name:    waitBufferedFirst
 * Input:            timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once the first request was buffered.
 * Description:      Wait for the held request to be parsed.
 */
bool IBCS_DELAY_PEER_T::waitBufferedFirst(std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state]() { return state.bufferedFirst; }, timeoutMs);
}

/*
 * Function Name:    waitRequests
 * Input:            count - minimum parsed request count;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once at least count requests were parsed.
 * Description:      Wait for the parsed request total to reach count.
 */
bool IBCS_DELAY_PEER_T::waitRequests(std::uint32_t count,
                                     std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state, count]() { return state.requestCount >= count; },
        timeoutMs);
}

/*
 * Function Name:    waitReplies
 * Input:            count - minimum attempted reply count;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once at least count replies were attempted.
 * Description:      Wait for the recorded reply total to reach count.
 */
bool IBCS_DELAY_PEER_T::waitReplies(std::uint32_t count,
                                    std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state, count]() { return state.replyCount >= count; },
        timeoutMs);
}

/*
 * Function Name:    waitExecutionsA
 * Input:            count - minimum execution count;
 *                   timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once at least count first requests executed.
 * Description:      Wait for the first-connection execution total.
 */
bool IBCS_DELAY_PEER_T::waitExecutionsA(std::uint32_t count,
                                        std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state, count]() { return state.executionsA >= count; },
        timeoutMs);
}

/*
 * Function Name:    waitOldConnectionClosed
 * Input:            timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once connection one saw peer closure.
 * Description:      Wait for the old request connection close event.
 */
bool IBCS_DELAY_PEER_T::waitOldConnectionClosed(std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state]() { return state.oldConnectionClosed; }, timeoutMs);
}

/*
 * Function Name:    waitFirstReplySent
 * Input:            timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once the held first reply was attempted.
 * Description:      Wait for the delayed first reply write attempt.
 */
bool IBCS_DELAY_PEER_T::waitFirstReplySent(std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state]() { return state.firstReplyAttempted; }, timeoutMs);
}

/*
 * Function Name:    waitAwaitingReceive
 * Input:            timeoutMs - finite wait budget in milliseconds.
 * Output:           none
 * Returns:          True once the server returned to awaiting receive.
 * Description:      Wait for the delayed first reply completion state.
 */
bool IBCS_DELAY_PEER_T::waitAwaitingReceive(std::uint32_t timeoutMs)
{
    if (!pState)
    {
        return false;
    }
    IBCS_DELAY_PEER_STATE_T &state = *pState;
    return waitForState(
        state, [&state]() { return state.awaitingReceive; }, timeoutMs);
}

/*
 * Function Name:    report
 * Input:            none
 * Output:           out - consistent snapshot of fixture state.
 * Returns:          none
 * Description:      Copy counters, flags and ordered events for test
 *                   association and ordering assertions.
 */
void IBCS_DELAY_PEER_T::report(IBCS_DELAY_PEER_REPORT_T &out) const
{
    out = {};
    if (!pState)
    {
        return;
    }
    const IBCS_DELAY_PEER_STATE_T &state = *pState;
    std::lock_guard<std::mutex> lock(state.mutex);
    out.executionsA = state.executionsA;
    out.connections = state.connections;
    out.oldConnectionClosed = state.oldConnectionClosed;
    out.firstReplyAttempted = state.firstReplyAttempted;
    out.firstReplyWriteOk = state.firstReplyWriteOk;
    out.awaitingReceive = state.awaitingReceive;
    out.events = state.events;
}

}  // namespace ibcstest
