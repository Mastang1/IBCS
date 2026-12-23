/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        peer.cpp
 * Author:      IBCS Team
 * Description: Host dependency probe and independent cppzmq test peer.
 * History:     2026-12-23  T001  initial cppzmq PUSH/PULL probe.
 *              2026-12-23  T012  independent peer roles and stdio records.
 *              2026-12-23  T013  multipart and oversize boundary modes.
 **********************************************************************/
/*
 * Without arguments this executable runs the T001 dependency probe: it
 * sends the three-byte payload over cppzmq PUSH/PULL on local TCP.
 *
 * With arguments the executable is an independent cppzmq peer that does
 * not link IBCS:
 *   ibcs_peer ROLE ENDPOINT MODE
 * ROLE is req/rep/push/pull; rep and push bind, req and pull connect.
 * MODE is echo/capture/inject/multipart/oversize. Supported combinations:
 *   rep echo    receive frame, observe it, send identical single frame
 *   rep inject  per stdin reply vector: receive request, observe, reply
 *   rep capture receive frames and observe them without replying
 *   req echo/inject  per stdin request: send it, receive and observe reply
 *   push echo/inject send every stdin vector as one single frame
 *   pull echo/capture receive frames and observe each one
 *   multipart   stdin pairs are one two-frame message; the first frame
 *               is sent with MORE and the second frame is final. A peer
 *               sender blocks between the pair frames until the second
 *               record arrives. Supported for rep, req, push and pull.
 *   oversize    same single-frame records as inject/capture with a peer
 *               maxmsgsize of 64 MiB, above the minimum IBCS M of 38, so
 *               frames beyond the IBCS limit can be injected on the wire.
 * stdin test vectors are 4-byte big-endian length plus payload bytes.
 * stdout observations are 4-byte big-endian length, one MORE flag byte
 * and payload bytes. Only application frame bodies are recorded; libzmq
 * protocol envelopes and separator frames stay outside this format.
 */
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <vector>
#include <zmq.hpp>

namespace
{
/* Three-byte probe payload: 0x41, 0x00, 0x42. */
constexpr std::array<std::uint8_t, 3U> IBCS_PEER_PROBE_PAYLOAD{0x41U, 0x00U,
                                                               0x42U};
/* Finite wait budget for the probe in milliseconds. */
constexpr auto IBCS_PEER_PROBE_TIMEOUT_MS = std::chrono::milliseconds(5000);
/* Poll item count for the probe receive wait. */
constexpr std::uint32_t IBCS_PEER_POLL_ITEMS = 1U;
/* Single I/O thread used by the peer context. */
constexpr std::int32_t IBCS_PEER_IO_THREADS = 1;
/* Finite linger so queued frames flush before the peer exits. */
constexpr std::int32_t IBCS_PEER_LINGER_MS = 2000;
/* Finite blocking send and receive timeout for orphan protection. */
constexpr std::int32_t IBCS_PEER_TIMEOUT_MS = 30000;
/* Four-byte big-endian length prefix in stdin vector records. */
constexpr std::uint32_t IBCS_PEER_LENGTH_BYTES = 4U;
/* Five-byte observation header: length plus one MORE flag byte. */
constexpr std::uint32_t IBCS_PEER_OBS_HEADER_BYTES = 5U;
/* Sanity upper bound for one peer vector record in bytes. */
constexpr std::uint32_t IBCS_PEER_MAX_VECTOR_BYTES = 16777216U;
/* Peer inbound limit above the minimum IBCS M of 38 bytes. */
constexpr std::int64_t IBCS_PEER_MAX_MSGSIZE_BYTES = 67108864;
/* Bit shift and mask constants for big-endian length fields. */
constexpr std::uint32_t IBCS_PEER_SHIFT_24 = 24U;
constexpr std::uint32_t IBCS_PEER_SHIFT_16 = 16U;
constexpr std::uint32_t IBCS_PEER_SHIFT_8 = 8U;
constexpr std::uint32_t IBCS_PEER_BYTE_MASK = 0xFFU;
/* Observation MORE flag byte values. */
constexpr std::uint8_t IBCS_PEER_MORE_FALSE = 0U;
constexpr std::uint8_t IBCS_PEER_MORE_TRUE = 1U;
/* Idle poll item count: peer socket plus stdin control descriptor. */
constexpr std::uint32_t IBCS_PEER_IDLE_ITEMS = 2U;
/* Numeric command-line exit codes for usage and runtime failures. */
constexpr int IBCS_PEER_EXIT_OK = 0;
constexpr int IBCS_PEER_EXIT_FAIL = 1;
constexpr int IBCS_PEER_EXIT_USAGE = 2;

/* Peer socket roles selected on the command line. */
enum IBCS_PEER_ROLE_E
{
    IBCS_PEER_ROLE_REQ = 1,
    IBCS_PEER_ROLE_REP = 2,
    IBCS_PEER_ROLE_PUSH = 3,
    IBCS_PEER_ROLE_PULL = 4
};

/* Peer interaction modes selected on the command line. */
enum IBCS_PEER_MODE_E
{
    IBCS_PEER_MODE_ECHO = 1,
    IBCS_PEER_MODE_CAPTURE = 2,
    IBCS_PEER_MODE_INJECT = 3,
    IBCS_PEER_MODE_MULTIPART = 4,
    IBCS_PEER_MODE_OVERSIZE = 5
};

/* Result of reading one stdin test vector record. */
enum IBCS_PEER_READ_E
{
    IBCS_PEER_READ_OK = 0,
    IBCS_PEER_READ_EOF = 1,
    IBCS_PEER_READ_ERROR = 2
};

/* Result of waiting for an idle socket frame or stdin close. */
enum IBCS_PEER_IDLE_E
{
    IBCS_PEER_IDLE_FRAME = 1,
    IBCS_PEER_IDLE_STOP = 2,
    IBCS_PEER_IDLE_ERROR = 3
};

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
    out[0] = static_cast<std::uint8_t>((value >> IBCS_PEER_SHIFT_24) &
                                       IBCS_PEER_BYTE_MASK);
    out[1] = static_cast<std::uint8_t>((value >> IBCS_PEER_SHIFT_16) &
                                       IBCS_PEER_BYTE_MASK);
    out[2] = static_cast<std::uint8_t>((value >> IBCS_PEER_SHIFT_8) &
                                       IBCS_PEER_BYTE_MASK);
    out[3] = static_cast<std::uint8_t>(value & IBCS_PEER_BYTE_MASK);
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
    return (static_cast<std::uint32_t>(in[0]) << IBCS_PEER_SHIFT_24) |
           (static_cast<std::uint32_t>(in[1]) << IBCS_PEER_SHIFT_16) |
           (static_cast<std::uint32_t>(in[2]) << IBCS_PEER_SHIFT_8) |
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
 * Function Name:    readExact
 * Input:            fd - pipe file descriptor;
 *                   buffer - destination storage;
 *                   size - number of bytes to read.
 * Output:           buffer - received bytes on success.
 * Returns:          True when every byte was read before EOF.
 * Description:      Read exact bytes from a blocking pipe descriptor,
 *                   retrying on EINTR and partial reads.
 */
bool readExact(int fd, std::uint8_t *buffer, std::size_t size) noexcept
{
    std::size_t offset = 0U;
    while (offset < size)
    {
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
 * Function Name:    readVectorRecord
 * Input:            fd - stdin descriptor carrying test vectors.
 * Output:           payload - decoded test vector bytes.
 * Returns:          OK, clean EOF between records or record error.
 * Description:      Read one length-prefixed test vector record from
 *                   stdin and distinguish clean EOF from a broken record.
 */
IBCS_PEER_READ_E readVectorRecord(int fd, std::vector<std::uint8_t> &payload)
{
    std::uint8_t first = 0U;
    ssize_t result = 0;
    do
    {
        result = ::read(fd, &first, 1U);
    } while ((result < 0) && (EINTR == errno));
    if (0 == result)
    {
        return IBCS_PEER_READ_EOF;
    }
    if (result != 1)
    {
        return IBCS_PEER_READ_ERROR;
    }

    std::array<std::uint8_t, IBCS_PEER_LENGTH_BYTES> header = {};
    header[0] = first;
    if (!readExact(fd, header.data() + 1U, header.size() - 1U))
    {
        return IBCS_PEER_READ_ERROR;
    }
    const std::uint32_t length = decodeLength(header.data());
    if (length > IBCS_PEER_MAX_VECTOR_BYTES)
    {
        return IBCS_PEER_READ_ERROR;
    }
    payload.resize(length);
    if ((0U < length) && !readExact(fd, payload.data(), payload.size()))
    {
        return IBCS_PEER_READ_ERROR;
    }
    return IBCS_PEER_READ_OK;
}

/*
 * Function Name:    writeObservation
 * Input:            payload - observed application frame bytes;
 *                   more - peer-observed MORE flag for the frame.
 * Output:           none
 * Returns:          True when the complete record was written.
 * Description:      Write one binary observation record to stdout.
 */
bool writeObservation(const std::vector<std::uint8_t> &payload,
                      bool more) noexcept
{
    if (payload.size() > static_cast<std::size_t>(IBCS_PEER_MAX_VECTOR_BYTES))
    {
        return false;
    }
    std::array<std::uint8_t, IBCS_PEER_OBS_HEADER_BYTES> header = {};
    encodeLength(static_cast<std::uint32_t>(payload.size()), header.data());
    header[4] = more ? IBCS_PEER_MORE_TRUE : IBCS_PEER_MORE_FALSE;
    if (!writeExact(STDOUT_FILENO, header.data(), header.size()))
    {
        return false;
    }
    if (!payload.empty() &&
        !writeExact(STDOUT_FILENO, payload.data(), payload.size()))
    {
        return false;
    }
    return true;
}

/*
 * Function Name:    sendFrameWithMore
 * Input:            socket - connected peer socket;
 *                   payload - application bytes for one frame;
 *                   more - true to set the MORE flag on this frame.
 * Output:           none
 * Returns:          True when the complete frame was submitted.
 * Description:      Send one application frame with the requested MORE
 *                   flag so single and multipart messages share a path.
 */
bool sendFrameWithMore(zmq::socket_t &socket,
                       const std::vector<std::uint8_t> &payload, bool more)
{
    if (payload.size() > static_cast<std::size_t>(IBCS_PEER_MAX_VECTOR_BYTES))
    {
        return false;
    }
    const void *data = payload.empty() ? nullptr : payload.data();
    const zmq::send_flags flags =
        more ? zmq::send_flags::sndmore : zmq::send_flags::none;
    const zmq::send_result_t sent =
        socket.send(zmq::const_buffer(data, payload.size()), flags);
    return sent.has_value() && (*sent == payload.size());
}

/*
 * Function Name:    sendFrame
 * Input:            socket - connected peer socket;
 *                   payload - application bytes for one single frame.
 * Output:           none
 * Returns:          True when the complete single frame was submitted.
 * Description:      Send one single-frame message without a MORE flag.
 */
bool sendFrame(zmq::socket_t &socket, const std::vector<std::uint8_t> &payload)
{
    return sendFrameWithMore(socket, payload, false);
}

/*
 * Function Name:    receiveFrame
 * Input:            socket - connected peer socket.
 * Output:           payload - complete application frame bytes;
 *                   more - MORE flag reported on the frame.
 * Returns:          True when one complete frame was received.
 * Description:      Receive one message frame through cppzmq, which
 *                   already hides libzmq REQ/REP separator frames.
 */
bool receiveFrame(zmq::socket_t &socket, std::vector<std::uint8_t> &payload,
                  bool &more)
{
    zmq::message_t message{};
    const zmq::recv_result_t received =
        socket.recv(message, zmq::recv_flags::none);
    if (!received.has_value())
    {
        return false;
    }
    const std::size_t frameSize = message.size();
    if (frameSize > static_cast<std::size_t>(IBCS_PEER_MAX_VECTOR_BYTES))
    {
        return false;
    }
    payload.resize(frameSize);
    if (0U < frameSize)
    {
        const std::uint8_t *source = message.data<std::uint8_t>();
        std::copy_n(source, frameSize, payload.begin());
    }
    more = message.more();
    return true;
}

/*
 * Function Name:    parseRole
 * Input:            text - role token from the command line.
 * Output:           role - decoded role value on success.
 * Returns:          True for req, rep, push or pull.
 * Description:      Map command-line role token to a peer role value.
 */
bool parseRole(const std::string &text, IBCS_PEER_ROLE_E &role) noexcept
{
    if ("req" == text)
    {
        role = IBCS_PEER_ROLE_REQ;
        return true;
    }
    else if ("rep" == text)
    {
        role = IBCS_PEER_ROLE_REP;
        return true;
    }
    else if ("push" == text)
    {
        role = IBCS_PEER_ROLE_PUSH;
        return true;
    }
    else if ("pull" == text)
    {
        role = IBCS_PEER_ROLE_PULL;
        return true;
    }
    else
    {
        return false;
    }
}

/*
 * Function Name:    parseMode
 * Input:            text - mode token from the command line.
 * Output:           mode - decoded mode value on success.
 * Returns:          True for echo, capture, inject, multipart or oversize.
 * Description:      Map command-line mode token to a peer mode value.
 */
bool parseMode(const std::string &text, IBCS_PEER_MODE_E &mode) noexcept
{
    if ("echo" == text)
    {
        mode = IBCS_PEER_MODE_ECHO;
        return true;
    }
    else if ("capture" == text)
    {
        mode = IBCS_PEER_MODE_CAPTURE;
        return true;
    }
    else if ("inject" == text)
    {
        mode = IBCS_PEER_MODE_INJECT;
        return true;
    }
    else if ("multipart" == text)
    {
        mode = IBCS_PEER_MODE_MULTIPART;
        return true;
    }
    else if ("oversize" == text)
    {
        mode = IBCS_PEER_MODE_OVERSIZE;
        return true;
    }
    else
    {
        return false;
    }
}

/*
 * Function Name:    combinationSupported
 * Input:            role - parsed peer role;
 *                   mode - parsed peer mode.
 * Output:           none
 * Returns:          True when the role and mode form a valid operation.
 * Description:      Reject mode combinations that a socket direction can
 *                   never perform, such as capture on PUSH.
 */
bool combinationSupported(IBCS_PEER_ROLE_E role, IBCS_PEER_MODE_E mode) noexcept
{
    if (IBCS_PEER_ROLE_REP == role)
    {
        return true;
    }
    if (IBCS_PEER_ROLE_REQ == role)
    {
        return IBCS_PEER_MODE_CAPTURE != mode;
    }
    if (IBCS_PEER_ROLE_PUSH == role)
    {
        return IBCS_PEER_MODE_CAPTURE != mode;
    }
    if (IBCS_PEER_ROLE_PULL == role)
    {
        return IBCS_PEER_MODE_INJECT != mode;
    }
    return false;
}

/*
 * Function Name:    socketTypeOf
 * Input:            role - parsed peer role.
 * Output:           none
 * Returns:          Matching ZeroMQ socket type.
 * Description:      Map the independent peer role to a cppzmq type.
 */
zmq::socket_type socketTypeOf(IBCS_PEER_ROLE_E role) noexcept
{
    if (IBCS_PEER_ROLE_REQ == role)
    {
        return zmq::socket_type::req;
    }
    if (IBCS_PEER_ROLE_REP == role)
    {
        return zmq::socket_type::rep;
    }
    if (IBCS_PEER_ROLE_PUSH == role)
    {
        return zmq::socket_type::push;
    }
    return zmq::socket_type::pull;
}

/*
 * Function Name:    bindsEndpoint
 * Input:            role - parsed peer role.
 * Output:           none
 * Returns:          True for card-side roles that bind.
 * Description:      Select bind for rep and push, connect for req/pull.
 */
bool bindsEndpoint(IBCS_PEER_ROLE_E role) noexcept
{
    return (IBCS_PEER_ROLE_REP == role) || (IBCS_PEER_ROLE_PUSH == role);
}

/*
 * Function Name:    waitIdleEvent
 * Input:            socket - peer socket watched for incoming frames.
 * Output:           socket - consumed poll event state.
 * Returns:          FRAME when readable, STOP on stdin EOF, else ERROR.
 * Description:      Multiplex the peer socket and stdin descriptor so
 *                   capture and echo modes end when the test closes the
 *                   peer stdin pipe.
 */
IBCS_PEER_IDLE_E waitIdleEvent(zmq::socket_t &socket)
{
    std::array<zmq::pollitem_t, IBCS_PEER_IDLE_ITEMS> items = {
        zmq::pollitem_t{socket.handle(), 0, static_cast<short>(ZMQ_POLLIN), 0},
        zmq::pollitem_t{nullptr, STDIN_FILENO, static_cast<short>(ZMQ_POLLIN),
                        0}};
    for (;;)
    {
        items[0].revents = 0;
        items[1].revents = 0;
        try
        {
            const std::int32_t ready = static_cast<std::int32_t>(
                zmq::poll(items, std::chrono::milliseconds(-1)));
            if (ready <= 0)
            {
                continue;
            }
        }
        catch (const zmq::error_t &error)
        {
            if (EINTR == error.num())
            {
                continue;
            }
            return IBCS_PEER_IDLE_ERROR;
        }

        if (0 != (items[0].revents & ZMQ_POLLIN))
        {
            return IBCS_PEER_IDLE_FRAME;
        }
        const short stdinEvents = items[1].revents;
        if (0 != (stdinEvents & (ZMQ_POLLIN | ZMQ_POLLERR)))
        {
            std::uint8_t byte = 0U;
            ssize_t result = 0;
            do
            {
                result = ::read(STDIN_FILENO, &byte, 1U);
            } while ((result < 0) && (EINTR == errno));
            if (0 == result)
            {
                return IBCS_PEER_IDLE_STOP;
            }
            return IBCS_PEER_IDLE_ERROR;
        }
    }
}

/*
 * Function Name:    runRepEcho
 * Input:            socket - bound REP socket.
 * Output:           none
 * Returns:          True when ended by stdin EOF without error.
 * Description:      Receive each request, report it on stdout and send
 *                   the same application bytes back as one single frame.
 */
bool runRepEcho(zmq::socket_t &socket)
{
    for (;;)
    {
        const IBCS_PEER_IDLE_E event = waitIdleEvent(socket);
        if (IBCS_PEER_IDLE_STOP == event)
        {
            return true;
        }
        if (IBCS_PEER_IDLE_ERROR == event)
        {
            return false;
        }
        std::vector<std::uint8_t> frame;
        bool more = false;
        if (!receiveFrame(socket, frame, more))
        {
            return false;
        }
        if (!writeObservation(frame, more))
        {
            return false;
        }
        if (!sendFrame(socket, frame))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runRepCapture
 * Input:            socket - bound REP socket.
 * Output:           none
 * Returns:          True when ended by stdin EOF without error.
 * Description:      Receive and report requests without replying; the
 *                   caller observes the resulting timeout or state.
 */
bool runRepCapture(zmq::socket_t &socket)
{
    for (;;)
    {
        const IBCS_PEER_IDLE_E event = waitIdleEvent(socket);
        if (IBCS_PEER_IDLE_STOP == event)
        {
            return true;
        }
        if (IBCS_PEER_IDLE_ERROR == event)
        {
            return false;
        }
        std::vector<std::uint8_t> frame;
        bool more = false;
        if (!receiveFrame(socket, frame, more))
        {
            return false;
        }
        if (!writeObservation(frame, more))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runRepInject
 * Input:            socket - bound REP socket.
 * Output:           none
 * Returns:          True after each stdin reply vector was served.
 * Description:      Read one reply vector from stdin, receive one
 *                   request, report it and send the injected reply.
 */
bool runRepInject(zmq::socket_t &socket)
{
    std::vector<std::uint8_t> reply;
    for (;;)
    {
        const IBCS_PEER_READ_E readStatus =
            readVectorRecord(STDIN_FILENO, reply);
        if (IBCS_PEER_READ_EOF == readStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == readStatus)
        {
            return false;
        }
        std::vector<std::uint8_t> request;
        bool more = false;
        if (!receiveFrame(socket, request, more))
        {
            return false;
        }
        if (!writeObservation(request, more))
        {
            return false;
        }
        if (!sendFrame(socket, reply))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runRepMultipart
 * Input:            socket - bound REP socket.
 * Output:           none
 * Returns:          True after each stdin reply pair was served.
 * Description:      Read one reply frame pair from stdin, receive one
 *                   request, report it and send the first reply frame with
 *                   MORE then the final frame.
 */
bool runRepMultipart(zmq::socket_t &socket)
{
    for (;;)
    {
        std::vector<std::uint8_t> first;
        const IBCS_PEER_READ_E firstStatus =
            readVectorRecord(STDIN_FILENO, first);
        if (IBCS_PEER_READ_EOF == firstStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == firstStatus)
        {
            return false;
        }
        std::vector<std::uint8_t> tail;
        const IBCS_PEER_READ_E tailStatus =
            readVectorRecord(STDIN_FILENO, tail);
        if (IBCS_PEER_READ_OK != tailStatus)
        {
            return false;
        }
        std::vector<std::uint8_t> request;
        bool more = false;
        if (!receiveFrame(socket, request, more))
        {
            return false;
        }
        if (!writeObservation(request, more))
        {
            return false;
        }
        if (!sendFrameWithMore(socket, first, true))
        {
            return false;
        }
        if (!sendFrameWithMore(socket, tail, false))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runReqRoundTrip
 * Input:            socket - connecting REQ socket.
 * Output:           none
 * Returns:          True after each stdin request got a reply.
 * Description:      Send each stdin request vector as a single frame,
 *                   receive one reply and report it on stdout.
 */
bool runReqRoundTrip(zmq::socket_t &socket)
{
    std::vector<std::uint8_t> request;
    for (;;)
    {
        const IBCS_PEER_READ_E readStatus =
            readVectorRecord(STDIN_FILENO, request);
        if (IBCS_PEER_READ_EOF == readStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == readStatus)
        {
            return false;
        }
        if (!sendFrame(socket, request))
        {
            return false;
        }
        std::vector<std::uint8_t> reply;
        bool more = false;
        if (!receiveFrame(socket, reply, more))
        {
            return false;
        }
        if (!writeObservation(reply, more))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runReqMultipart
 * Input:            socket - connecting REQ socket.
 * Output:           none
 * Returns:          True after each stdin request pair got a reply.
 * Description:      Read one stdin frame pair as a two-frame request,
 *                   send the first frame with MORE before reading the
 *                   second frame, send the final frame, then observe
 *                   the reply. EOF between pairs ends cleanly.
 */
bool runReqMultipart(zmq::socket_t &socket)
{
    for (;;)
    {
        std::vector<std::uint8_t> first;
        const IBCS_PEER_READ_E firstStatus =
            readVectorRecord(STDIN_FILENO, first);
        if (IBCS_PEER_READ_EOF == firstStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == firstStatus)
        {
            return false;
        }
        if (!sendFrameWithMore(socket, first, true))
        {
            return false;
        }
        std::vector<std::uint8_t> tail;
        const IBCS_PEER_READ_E tailStatus =
            readVectorRecord(STDIN_FILENO, tail);
        if (IBCS_PEER_READ_OK != tailStatus)
        {
            return false;
        }
        if (!sendFrameWithMore(socket, tail, false))
        {
            return false;
        }
        std::vector<std::uint8_t> reply;
        bool more = false;
        if (!receiveFrame(socket, reply, more))
        {
            return false;
        }
        if (!writeObservation(reply, more))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runPushInject
 * Input:            socket - bound PUSH socket.
 * Output:           none
 * Returns:          True after every stdin vector was sent.
 * Description:      Send every stdin vector as one single frame without
 *                   any application or protocol envelope.
 */
bool runPushInject(zmq::socket_t &socket)
{
    std::vector<std::uint8_t> payload;
    for (;;)
    {
        const IBCS_PEER_READ_E readStatus =
            readVectorRecord(STDIN_FILENO, payload);
        if (IBCS_PEER_READ_EOF == readStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == readStatus)
        {
            return false;
        }
        if (!sendFrame(socket, payload))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runPushMultipart
 * Input:            socket - bound PUSH socket.
 * Output:           none
 * Returns:          True after every stdin frame pair was sent.
 * Description:      Read one stdin frame pair as one two-frame message,
 *                   send the first frame with MORE before reading the
 *                   second record, then send the final frame. EOF
 *                   between pairs ends cleanly.
 */
bool runPushMultipart(zmq::socket_t &socket)
{
    for (;;)
    {
        std::vector<std::uint8_t> first;
        const IBCS_PEER_READ_E firstStatus =
            readVectorRecord(STDIN_FILENO, first);
        if (IBCS_PEER_READ_EOF == firstStatus)
        {
            return true;
        }
        if (IBCS_PEER_READ_ERROR == firstStatus)
        {
            return false;
        }
        if (!sendFrameWithMore(socket, first, true))
        {
            return false;
        }
        std::vector<std::uint8_t> tail;
        const IBCS_PEER_READ_E tailStatus =
            readVectorRecord(STDIN_FILENO, tail);
        if (IBCS_PEER_READ_OK != tailStatus)
        {
            return false;
        }
        if (!sendFrameWithMore(socket, tail, false))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runPullCapture
 * Input:            socket - connecting PULL socket.
 * Output:           none
 * Returns:          True when ended by stdin EOF without error.
 * Description:      Receive frames from wire and report their application
 *                   bytes and MORE flag on stdout.
 */
bool runPullCapture(zmq::socket_t &socket)
{
    for (;;)
    {
        const IBCS_PEER_IDLE_E event = waitIdleEvent(socket);
        if (IBCS_PEER_IDLE_STOP == event)
        {
            return true;
        }
        if (IBCS_PEER_IDLE_ERROR == event)
        {
            return false;
        }
        std::vector<std::uint8_t> frame;
        bool more = false;
        if (!receiveFrame(socket, frame, more))
        {
            return false;
        }
        if (!writeObservation(frame, more))
        {
            return false;
        }
    }
}

/*
 * Function Name:    runPeer
 * Input:            roleText - req/rep/push/pull token;
 *                   endpoint - tcp://<IPv4>:<port> endpoint text;
 *                   modeText - echo/capture/inject/multipart/oversize.
 * Output:           none
 * Returns:          Process exit code for the finished peer operation.
 * Description:      Validate arguments, create and bind/connect one
 *                   independent cppzmq socket with a limit above the
 *                   minimum IBCS M and run the selected mode.
 */
int runPeer(const std::string &roleText, const std::string &endpoint,
            const std::string &modeText)
{
    IBCS_PEER_ROLE_E role = IBCS_PEER_ROLE_REQ;
    IBCS_PEER_MODE_E mode = IBCS_PEER_MODE_ECHO;
    if (!parseRole(roleText, role) || !parseMode(modeText, mode) ||
        !combinationSupported(role, mode) || endpoint.empty())
    {
        std::cerr << "usage: ibcs_peer ROLE ENDPOINT MODE\n";
        std::cerr << "  ROLE: req | rep | push | pull\n";
        std::cerr << "  MODE: echo | capture | inject | multipart | oversize\n";
        return IBCS_PEER_EXIT_USAGE;
    }

    zmq::context_t context(IBCS_PEER_IO_THREADS);
    zmq::socket_t socket(context, socketTypeOf(role));
    socket.set(zmq::sockopt::linger, IBCS_PEER_LINGER_MS);
    socket.set(zmq::sockopt::sndtimeo, IBCS_PEER_TIMEOUT_MS);
    socket.set(zmq::sockopt::rcvtimeo, IBCS_PEER_TIMEOUT_MS);
    socket.set(zmq::sockopt::maxmsgsize, IBCS_PEER_MAX_MSGSIZE_BYTES);
    if (bindsEndpoint(role))
    {
        socket.bind(endpoint);
    }
    else
    {
        socket.connect(endpoint);
    }

    bool ok = false;
    switch (role)
    {
        case IBCS_PEER_ROLE_REQ:
            if (IBCS_PEER_MODE_MULTIPART == mode)
            {
                ok = runReqMultipart(socket);
            }
            else
            {
                ok = runReqRoundTrip(socket);
            }
            break;
        case IBCS_PEER_ROLE_REP:
            if (IBCS_PEER_MODE_ECHO == mode)
            {
                ok = runRepEcho(socket);
            }
            else if ((IBCS_PEER_MODE_INJECT == mode) ||
                     (IBCS_PEER_MODE_OVERSIZE == mode))
            {
                ok = runRepInject(socket);
            }
            else if (IBCS_PEER_MODE_MULTIPART == mode)
            {
                ok = runRepMultipart(socket);
            }
            else
            {
                ok = runRepCapture(socket);
            }
            break;
        case IBCS_PEER_ROLE_PUSH:
            if (IBCS_PEER_MODE_MULTIPART == mode)
            {
                ok = runPushMultipart(socket);
            }
            else
            {
                ok = runPushInject(socket);
            }
            break;
        case IBCS_PEER_ROLE_PULL:
            ok = runPullCapture(socket);
            break;
        default:
            ok = false;
            break;
    }
    socket.close();
    return ok ? IBCS_PEER_EXIT_OK : IBCS_PEER_EXIT_FAIL;
}

/*
 * Function Name:    runProbe
 * Input:            none
 * Output:           none
 * Returns:          Zero when the probe succeeded, nonzero otherwise.
 * Description:      Send the fixed 41 00 42 payload over cppzmq
 *                   PUSH/PULL on a local loopback endpoint and verify it.
 */
int runProbe()
{
    try
    {
        /* Build both sockets on one local context and bind the receiver. */
        zmq::context_t context(IBCS_PEER_IO_THREADS);
        zmq::socket_t pull(context, zmq::socket_type::pull);
        zmq::socket_t push(context, zmq::socket_type::push);
        pull.set(zmq::sockopt::linger, 0);
        push.set(zmq::sockopt::linger, 0);

        pull.bind("tcp://127.0.0.1:*");
        const std::string endpoint = pull.get(zmq::sockopt::last_endpoint);
        push.connect(endpoint);

        /* Send the fixed payload without waiting on the send side. */
        const auto sent = push.send(zmq::buffer(IBCS_PEER_PROBE_PAYLOAD),
                                    zmq::send_flags::none);
        if (!sent.has_value() || *sent != IBCS_PEER_PROBE_PAYLOAD.size())
        {
            std::cerr << "[peer.cpp] probe failed: send not complete\n";
            return IBCS_PEER_EXIT_FAIL;
        }

        /* Wait for the payload to become readable within the budget. */
        std::array<zmq::pollitem_t, IBCS_PEER_POLL_ITEMS> items{
            {zmq::pollitem_t{pull.handle(), 0, ZMQ_POLLIN, 0}}};
        const std::int32_t ready = static_cast<std::int32_t>(
            zmq::poll(items, IBCS_PEER_PROBE_TIMEOUT_MS));
        if (0 == ready)
        {
            std::cerr << "[peer.cpp] probe failed: timeout waiting\n";
            return IBCS_PEER_EXIT_FAIL;
        }

        /* Receive one complete frame and verify its length and bytes. */
        zmq::message_t received{};
        const auto got = pull.recv(received, zmq::recv_flags::none);
        if (!got.has_value() || *got != IBCS_PEER_PROBE_PAYLOAD.size() ||
            received.size() != IBCS_PEER_PROBE_PAYLOAD.size())
        {
            std::cerr << "[peer.cpp] probe failed: received " << received.size()
                      << " bytes\n";
            return IBCS_PEER_EXIT_FAIL;
        }
        const std::uint8_t *bytes = received.data<std::uint8_t>();
        if (IBCS_PEER_PROBE_PAYLOAD[0] != bytes[0] ||
            IBCS_PEER_PROBE_PAYLOAD[1] != bytes[1] ||
            IBCS_PEER_PROBE_PAYLOAD[2] != bytes[2])
        {
            std::cerr << "[peer.cpp] probe failed: payload mismatch\n";
            return IBCS_PEER_EXIT_FAIL;
        }
        std::cout << "[peer.cpp] probe ok: 41 00 42 via " << endpoint << "\n";
        return IBCS_PEER_EXIT_OK;
    }
    catch (const zmq::error_t &error)
    {
        std::cerr << "[peer.cpp] probe failed: zmq error " << error.num()
                  << ": " << error.what() << "\n";
        return IBCS_PEER_EXIT_FAIL;
    }
}

}  // namespace

int main(int argc, char **argv)
{
    try
    {
        if (1 == argc)
        {
            return runProbe();
        }
        if (4 == argc)
        {
            return runPeer(argv[1], argv[2], argv[3]);
        }
        std::cerr << "usage: ibcs_peer ROLE ENDPOINT MODE\n";
        std::cerr << "  ROLE: req | rep | push | pull\n";
        std::cerr << "  MODE: echo | capture | inject | multipart | oversize\n";
        return IBCS_PEER_EXIT_USAGE;
    }
    catch (const zmq::error_t &error)
    {
        std::cerr << "[peer.cpp] zmq error " << error.num() << ": "
                  << error.what() << "\n";
        return IBCS_PEER_EXIT_FAIL;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[peer.cpp] error: " << error.what() << "\n";
        return IBCS_PEER_EXIT_FAIL;
    }
    catch (...)
    {
        std::cerr << "[peer.cpp] unknown failure\n";
        return IBCS_PEER_EXIT_FAIL;
    }
}
