/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        concurrency.cpp
 * Author:      IBCS Team
 * Description: Integration tests for concurrent channels and reopen.
 * History:     2026-12-23  T017  CTRL/JOB/RESULT isolation and reopen.
 *              2026-12-24  T401  concurrent RPC workers.
 **********************************************************************/
/*
 * Tests run in a WSL process and consume only the public C header, the
 * shared ibcs library and the test-only loopback endpoint helper. Six
 * dedicated threads own one handle each: the control, job and result
 * client/receiver handles on the application side, and the control,
 * job and result sender handles on the simulated algorithm side. The
 * two RPC callbacks run on separate library workers. Real
 * loopback TCP carries distinct channel markers. The job call is held
 * while the result receiver closes and reopens its own handle and the
 * result sender rebinds its own listening handle with bounded retries;
 * the control thread keeps querying throughout and records replies,
 * channel identities and latencies. No fixed sleep orders any step.
 */
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"
#include "support/ports.hpp"

namespace
{
/* Endpoint text buffer size including the NUL terminator. */
constexpr std::uint32_t IBCS_CONCURRENCY_ENDPOINT_CAPACITY = 32U;
/* Bounded fresh-port attempts for initial binding opens. */
constexpr std::uint32_t IBCS_CONCURRENCY_PORT_ATTEMPTS = 16U;
/* Finite wait budgets for setup and orchestration barriers. */
constexpr std::uint32_t IBCS_CONCURRENCY_SETUP_MS = 5000U;
constexpr std::uint32_t IBCS_CONCURRENCY_WAIT_MS = 5000U;
/* Per-call budgets for control queries, job calls and stream frames. */
constexpr std::uint32_t IBCS_CONCURRENCY_QUERY_TIMEOUT_MS = 2000U;
constexpr std::uint32_t IBCS_CONCURRENCY_JOB_TIMEOUT_MS = 4000U;
constexpr std::uint32_t IBCS_CONCURRENCY_SEND_TIMEOUT_MS = 2000U;
constexpr std::uint32_t IBCS_CONCURRENCY_RECV_TIMEOUT_MS = 2000U;
/* Upper bound for holding the job request before release. */
constexpr std::uint32_t IBCS_CONCURRENCY_JOB_HOLD_MAX_MS = 10000U;
/* Upper bound for result finish and final server stop waits. */
constexpr std::uint32_t IBCS_CONCURRENCY_FINISH_MAX_MS = 10000U;
/* Bounded same-address and fresh-address rebind attempts. */
constexpr std::uint32_t IBCS_CONCURRENCY_REBIND_ATTEMPTS = 40U;
constexpr std::uint32_t IBCS_CONCURRENCY_SAME_ADDRESS_ATTEMPTS = 20U;
constexpr std::uint32_t IBCS_CONCURRENCY_REBIND_BACKOFF_MS = 2U;
/* Result batches and frames per batch verified across every reopen. */
constexpr std::uint32_t IBCS_CONCURRENCY_ROUNDS = 3U;
constexpr std::uint32_t IBCS_CONCURRENCY_BATCH_FRAMES = 3U;
/* Control queries completed while the result channel is closed. */
constexpr std::uint32_t IBCS_CONCURRENCY_CLOSED_QUERIES_PER_ROUND = 2U;
/* Upper bound on control queries before the test stops the loop. */
constexpr std::uint32_t IBCS_CONCURRENCY_MAX_CTRL_QUERIES = 60000U;
/* Fixed message sizes for the test-only business protocol. */
constexpr std::uint32_t IBCS_CONCURRENCY_CTRL_REQUEST_BYTES = 5U;
constexpr std::uint32_t IBCS_CONCURRENCY_JOB_REQUEST_BYTES = 8U;
constexpr std::uint32_t IBCS_CONCURRENCY_REPLY_BYTES = 16U;
constexpr std::uint32_t IBCS_CONCURRENCY_RESULT_BYTES = 16U;
constexpr std::uint32_t IBCS_CONCURRENCY_BUFFER_BYTES = 64U;
/* Command opcodes used only by the test business protocol. */
constexpr std::uint8_t IBCS_CONCURRENCY_OP_QUERY = 0x51U;
constexpr std::uint8_t IBCS_CONCURRENCY_OP_STOP = 0x53U;

/* Four-byte channel marker tokens. */
using IBCS_CONCURRENCY_TOKEN_T = std::array<std::uint8_t, 4U>;
/* Variable-length test payload bytes. */
using IBCS_CONCURRENCY_BYTES_T = std::vector<std::uint8_t>;

/* Algorithm instance identifier reported on every channel. */
constexpr IBCS_CONCURRENCY_TOKEN_T IBCS_CONCURRENCY_INSTANCE = {0x49U, 0x4EU,
                                                                0x53U, 0x54U};
/* Result frame marker "RSLT". */
constexpr IBCS_CONCURRENCY_TOKEN_T IBCS_CONCURRENCY_RESULT_MARKER = {
    0x52U, 0x53U, 0x4CU, 0x54U};
/* Control reply marker "CTRL". */
constexpr IBCS_CONCURRENCY_TOKEN_T IBCS_CONCURRENCY_CTRL_MARKER = {
    0x43U, 0x54U, 0x52U, 0x4CU};
/* Job request marker "JOBR". */
constexpr IBCS_CONCURRENCY_TOKEN_T IBCS_CONCURRENCY_JOB_REQUEST_MARKER = {
    0x4AU, 0x4FU, 0x42U, 0x52U};
/* Job reply marker "JOK!". */
constexpr IBCS_CONCURRENCY_TOKEN_T IBCS_CONCURRENCY_JOB_REPLY_MARKER = {
    0x4AU, 0x4FU, 0x4BU, 0x21U};

/* Ownership and thread identity record for one owned channel handle. */
struct IBCS_CONCURRENCY_HANDLE_LOG_T
{
    std::thread::id openThread{};   /* Thread that first opened the handle. */
    std::thread::id useThread{};    /* Thread of the most recent operation. */
    std::thread::id reopenThread{}; /* Thread that performed the last reopen. */
    std::thread::id closeThread{};  /* Thread that performed the last close. */
    bool ownerViolation = false;    /* True on any non-owner operation. */
    std::uint32_t openCount = 0U;   /* Successful open count. */
    std::uint32_t closeCount = 0U;  /* Effective close count. */
};

/* One recorded control query exchange. */
struct IBCS_CONCURRENCY_CTRL_QUERY_T
{
    std::uint32_t sequence = 0U;              /* Query ordinal. */
    IBCS_CONCURRENCY_TOKEN_T token = {};      /* Sent query token. */
    IBCS_CONCURRENCY_TOKEN_T replyToken = {}; /* Parsed reply token. */
    IBCS_CONCURRENCY_TOKEN_T instance = {};   /* Algorithm instance. */
    IBCS_STATUS_E status = IBCS_IO;           /* Call status. */
    std::uint32_t replyLen = 0U;              /* Reported reply length. */
    std::uint64_t elapsedUs = 0U;             /* Query elapsed microseconds. */
    bool jobBlockedDuring = false;            /* Job held across the call. */
    bool resultClosedDuring = false;          /* Result closed across call. */
    bool running = false;                     /* Algorithm running flag. */
    std::uint16_t stops = 0U;                 /* Algorithm stop counter. */
};

/* Result of the simulated algorithm control server thread. */
struct IBCS_CONCURRENCY_CTRL_SERVER_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    std::thread::id worker{}; /* Library callback thread identity. */
    bool protocolError = false;
    std::uint32_t queriesHandled = 0U;
    std::uint32_t stopsHandled = 0U;
};

/* Result of the application control client thread. */
struct IBCS_CONCURRENCY_CTRL_CLIENT_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    std::vector<IBCS_CONCURRENCY_CTRL_QUERY_T> queries;
};

/* Result of the simulated algorithm job server thread. */
struct IBCS_CONCURRENCY_JOB_SERVER_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    std::thread::id worker{}; /* Library callback thread identity. */
    bool received = false;
    bool protocolError = false;
    std::uint64_t blockUs = 0U;
};

/* Result of the application job client thread. */
struct IBCS_CONCURRENCY_JOB_CLIENT_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E callStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    IBCS_CONCURRENCY_TOKEN_T token = {};
    IBCS_CONCURRENCY_TOKEN_T replyToken = {};
    IBCS_CONCURRENCY_TOKEN_T instance = {};
    std::uint32_t replyLen = 0U;
    std::uint64_t elapsedUs = 0U;
    bool running = false;
    bool replyParsed = false;
};

/* One batch of result frames sent by the result sender thread. */
struct IBCS_CONCURRENCY_SENT_BATCH_T
{
    std::uint32_t batch = 0U;
    std::uint32_t generation = 0U;
    std::vector<IBCS_STATUS_E> statuses;
    std::uint64_t elapsedUs = 0U;
};

/* One listening endpoint rebind record on the result sender side. */
struct IBCS_CONCURRENCY_REBIND_T
{
    std::uint32_t round = 0U;
    std::string oldUri;
    std::string newUri;
    bool addressChanged = false;
    std::uint32_t attempts = 0U;
    std::uint32_t ioCount = 0U;
    std::uint64_t closeUs = 0U;
    std::uint64_t rebindUs = 0U;
    std::uint32_t generation = 0U;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    IBCS_STATUS_E openStatus = IBCS_IO;
};

/* Result of the simulated algorithm result sender thread. */
struct IBCS_CONCURRENCY_RESULT_SENDER_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_OK;
    std::vector<IBCS_CONCURRENCY_SENT_BATCH_T> batches;
    std::vector<IBCS_CONCURRENCY_REBIND_T> rebinds;
    bool sendFailed = false;
    bool rebindFailed = false;
};

/* One batch of result frames received by the result receiver thread. */
struct IBCS_CONCURRENCY_RECEIVED_BATCH_T
{
    std::uint32_t batch = 0U;
    std::vector<IBCS_CONCURRENCY_BYTES_T> frames;
    std::vector<IBCS_STATUS_E> statuses;
    std::vector<std::uint32_t> lengths;
    std::uint64_t elapsedUs = 0U;
};

/* One receiver close and reopen record. */
struct IBCS_CONCURRENCY_REOPEN_T
{
    std::uint32_t round = 0U;
    std::string uri;
    std::uint32_t generation = 0U;
    IBCS_STATUS_E closeStatus = IBCS_IO;
    IBCS_STATUS_E openStatus = IBCS_IO;
    std::uint32_t attempts = 0U;
    std::uint32_t ioCount = 0U;
    std::uint64_t closeUs = 0U;
    std::uint64_t reopenUs = 0U;
};

/* Result of the application result receiver thread. */
struct IBCS_CONCURRENCY_RESULT_RECEIVER_RESULT_T
{
    IBCS_CONCURRENCY_HANDLE_LOG_T handle;
    IBCS_STATUS_E openStatus = IBCS_IO;
    IBCS_STATUS_E closeStatus = IBCS_OK;
    std::vector<IBCS_CONCURRENCY_RECEIVED_BATCH_T> batches;
    std::vector<IBCS_CONCURRENCY_REOPEN_T> reopens;
    bool recvFailed = false;
    bool reopenFailed = false;
};

/* Shared synchronization state between all six fixture threads. */
struct IBCS_CONCURRENCY_STATE_T
{
    std::mutex mutex;
    std::condition_variable changed;
    bool ctrlServerOpened = false;
    IBCS_STATUS_E ctrlServerStatus = IBCS_IO;
    std::string ctrlUri;
    bool jobServerOpened = false;
    IBCS_STATUS_E jobServerStatus = IBCS_IO;
    std::string jobUri;
    bool resultSenderOpened = false;
    IBCS_STATUS_E resultSenderStatus = IBCS_IO;
    std::string resultUri;
    bool ctrlClientOpened = false;
    IBCS_STATUS_E ctrlClientStatus = IBCS_IO;
    bool jobClientOpened = false;
    IBCS_STATUS_E jobClientStatus = IBCS_IO;
    bool resultReceiverOpened = false;
    IBCS_STATUS_E resultReceiverStatus = IBCS_IO;
    bool jobStart = false;
    bool jobBlocked = false;
    bool releaseJob = false;
    bool jobDone = false;
    bool ctrlStart = false;
    bool ctrlStop = false;
    bool ctrlDone = false;
    bool resultStart = false;
    bool resultFinish = false;
    bool resultSenderDone = false;
    bool resultReceiverDone = false;
    bool stopServers = false;
    bool abort = false;
    bool error = false;
    std::uint32_t stopCount = 0U;
    bool running = true;
    std::uint32_t resultExitCount = 0U;
    std::uint32_t receiverClosedCount = 0U;
    bool resultChannelClosed = false;
    std::uint32_t allowSenderRebindCount = 0U;
    std::uint32_t senderReboundCount = 0U;
    std::uint32_t receiverReopenedCount = 0U;
    std::uint32_t receiverBatchCount = 0U;
    std::uint32_t ctrlDuringClosedCount = 0U;
    std::string currentResultUri;
    std::uint32_t resultGeneration = 0U;
};

/* Current monotonic time in microseconds. */
std::uint64_t nowUs() noexcept
{
    const std::chrono::microseconds elapsed =
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch());
    const std::int64_t count = elapsed.count();
    if (count <= 0)
    {
        return 0U;
    }
    return static_cast<std::uint64_t>(count);
}

/*
 * Function Name:    sleepBackoff
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Bounded wait between explicit IO rebind attempts.
 */
void sleepBackoff() noexcept
{
    std::this_thread::sleep_for(std::chrono::milliseconds(
        static_cast<std::int64_t>(IBCS_CONCURRENCY_REBIND_BACKOFF_MS)));
}

/*
 * Function Name:    threadNumber
 * Input:            id - thread identifier to format.
 * Output:           none
 * Returns:          Stable numeric value for evidence logging.
 * Description:      Hash a standard thread id into a displayable number.
 */
std::uint64_t threadNumber(const std::thread::id &id) noexcept
{
    return static_cast<std::uint64_t>(std::hash<std::thread::id>{}(id));
}

/*
 * Function Name:    formatToken
 * Input:            token - four-byte marker token.
 * Output:           none
 * Returns:          Eight uppercase hexadecimal digits.
 * Description:      Format a token for readable evidence logs.
 */
std::string formatToken(const IBCS_CONCURRENCY_TOKEN_T &token)
{
    const char digits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(8U);
    for (std::uint8_t value : token)
    {
        text.push_back(digits[(value >> 4U) & 0x0FU]);
        text.push_back(digits[value & 0x0FU]);
    }
    return text;
}

/*
 * Function Name:    formatBytes
 * Input:            bytes - byte sequence to format.
 * Output:           none
 * Returns:          Uppercase hexadecimal text of the byte sequence.
 * Description:      Format frame bytes for diagnostic evidence logs.
 */
std::string formatBytes(const IBCS_CONCURRENCY_BYTES_T &bytes)
{
    const char digits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(bytes.size() * 2U);
    for (std::uint8_t value : bytes)
    {
        text.push_back(digits[(value >> 4U) & 0x0FU]);
        text.push_back(digits[value & 0x0FU]);
    }
    return text;
}

/*
 * Function Name:    makeCtrlToken
 * Input:            sequence - query ordinal.
 * Output:           none
 * Returns:          Control channel marker token.
 * Description:      Build a control token distinct from job and result.
 */
IBCS_CONCURRENCY_TOKEN_T makeCtrlToken(std::uint32_t sequence) noexcept
{
    return IBCS_CONCURRENCY_TOKEN_T{
        0x43U, 0x54U, static_cast<std::uint8_t>((sequence >> 8U) & 0xFFU),
        static_cast<std::uint8_t>(sequence & 0xFFU)};
}

/*
 * Function Name:    makeJobToken
 * Input:            none
 * Output:           none
 * Returns:          Fixed job channel marker token.
 * Description:      Build the job marker distinct from other channels.
 */
IBCS_CONCURRENCY_TOKEN_T makeJobToken() noexcept
{
    return IBCS_CONCURRENCY_TOKEN_T{0x4AU, 0x4FU, 0x42U, 0x01U};
}

/*
 * Function Name:    makeResultToken
 * Input:            batch - batch ordinal;
 *                   sequence - frame ordinal within the batch.
 * Output:           none
 * Returns:          Result channel marker token.
 * Description:      Build a result token encoding batch and frame order.
 */
IBCS_CONCURRENCY_TOKEN_T makeResultToken(std::uint32_t batch,
                                         std::uint32_t sequence) noexcept
{
    return IBCS_CONCURRENCY_TOKEN_T{
        0x52U, 0x53U, static_cast<std::uint8_t>(batch & 0xFFU),
        static_cast<std::uint8_t>(sequence & 0xFFU)};
}

/*
 * Function Name:    makeCtrlRequest
 * Input:            opcode - QUERY or STOP command;
 *                   token - query marker token.
 * Output:           none
 * Returns:          Five-byte control request payload.
 * Description:      Encode one control request with opcode and token.
 */
std::array<std::uint8_t, IBCS_CONCURRENCY_CTRL_REQUEST_BYTES> makeCtrlRequest(
    std::uint8_t opcode, const IBCS_CONCURRENCY_TOKEN_T &token) noexcept
{
    std::array<std::uint8_t, IBCS_CONCURRENCY_CTRL_REQUEST_BYTES> request = {};
    request[0] = opcode;
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        request[1U + index] = token[index];
    }
    return request;
}

/*
 * Function Name:    makeCtrlReply
 * Input:            opcode - echoed command;
 *                   token - echoed query token;
 *                   running - algorithm running flag;
 *                   stops - total STOP commands observed.
 * Output:           none
 * Returns:          Sixteen-byte control reply payload.
 * Description:      Encode one control reply with marker, token, instance,
 *                   running state and stop count.
 */
std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> makeCtrlReply(
    std::uint8_t opcode, const IBCS_CONCURRENCY_TOKEN_T &token, bool running,
    std::uint16_t stops) noexcept
{
    std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> reply = {};
    for (std::size_t index = 0U; index < IBCS_CONCURRENCY_CTRL_MARKER.size();
         ++index)
    {
        reply[index] = IBCS_CONCURRENCY_CTRL_MARKER[index];
    }
    reply[4] = opcode;
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        reply[5U + index] = token[index];
        reply[9U + index] = IBCS_CONCURRENCY_INSTANCE[index];
    }
    reply[13] = running ? 1U : 0U;
    reply[14] = static_cast<std::uint8_t>((stops >> 8U) & 0xFFU);
    reply[15] = static_cast<std::uint8_t>(stops & 0xFFU);
    return reply;
}

/*
 * Function Name:    makeJobRequest
 * Input:            token - job marker token.
 * Output:           none
 * Returns:          Eight-byte job request payload.
 * Description:      Encode one job request with marker and token.
 */
std::array<std::uint8_t, IBCS_CONCURRENCY_JOB_REQUEST_BYTES> makeJobRequest(
    const IBCS_CONCURRENCY_TOKEN_T &token) noexcept
{
    std::array<std::uint8_t, IBCS_CONCURRENCY_JOB_REQUEST_BYTES> request = {};
    for (std::size_t index = 0U;
         index < IBCS_CONCURRENCY_JOB_REQUEST_MARKER.size(); ++index)
    {
        request[index] = IBCS_CONCURRENCY_JOB_REQUEST_MARKER[index];
    }
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        request[4U + index] = token[index];
    }
    return request;
}

/*
 * Function Name:    makeJobReply
 * Input:            token - echoed job token;
 *                   running - algorithm running flag.
 * Output:           none
 * Returns:          Sixteen-byte job reply payload.
 * Description:      Encode one job reply with marker, token, instance and
 *                   running state.
 */
std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> makeJobReply(
    const IBCS_CONCURRENCY_TOKEN_T &token, bool running) noexcept
{
    std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> reply = {};
    for (std::size_t index = 0U;
         index < IBCS_CONCURRENCY_JOB_REPLY_MARKER.size(); ++index)
    {
        reply[index] = IBCS_CONCURRENCY_JOB_REPLY_MARKER[index];
    }
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        reply[4U + index] = token[index];
        reply[8U + index] = IBCS_CONCURRENCY_INSTANCE[index];
    }
    reply[12] = running ? 1U : 0U;
    return reply;
}

/*
 * Function Name:    makeResultFrame
 * Input:            batch - batch ordinal;
 *                   sequence - frame ordinal;
 *                   generation - sender channel open generation.
 * Output:           none
 * Returns:          Sixteen-byte result frame payload.
 * Description:      Encode a result frame with marker, batch, sequence,
 *                   generation, token and algorithm instance.
 */
std::array<std::uint8_t, IBCS_CONCURRENCY_RESULT_BYTES> makeResultFrame(
    std::uint32_t batch, std::uint32_t sequence,
    std::uint32_t generation) noexcept
{
    std::array<std::uint8_t, IBCS_CONCURRENCY_RESULT_BYTES> frame = {};
    for (std::size_t index = 0U; index < IBCS_CONCURRENCY_RESULT_MARKER.size();
         ++index)
    {
        frame[index] = IBCS_CONCURRENCY_RESULT_MARKER[index];
    }
    frame[4] = static_cast<std::uint8_t>(batch & 0xFFU);
    frame[5] = static_cast<std::uint8_t>(sequence & 0xFFU);
    frame[6] = static_cast<std::uint8_t>((generation >> 8U) & 0xFFU);
    frame[7] = static_cast<std::uint8_t>(generation & 0xFFU);
    const IBCS_CONCURRENCY_TOKEN_T token = makeResultToken(batch, sequence);
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        frame[8U + index] = token[index];
        frame[12U + index] = IBCS_CONCURRENCY_INSTANCE[index];
    }
    return frame;
}

/*
 * Function Name:    parseCtrlReply
 * Input:            data - reply bytes;
 *                   length - reply length;
 *                   out - decoded fields.
 * Output:           opcode - echoed opcode;
 *                   token - reply token;
 *                   instance - algorithm instance;
 *                   running - running flag;
 *                   stops - stop count.
 * Returns:          True when the reply layout is valid.
 * Description:      Validate and decode one control reply payload.
 */
bool parseCtrlReply(const std::uint8_t *data, std::uint32_t length,
                    std::uint8_t &opcode, IBCS_CONCURRENCY_TOKEN_T &token,
                    IBCS_CONCURRENCY_TOKEN_T &instance, bool &running,
                    std::uint16_t &stops) noexcept
{
    if ((nullptr == data) || (IBCS_CONCURRENCY_REPLY_BYTES != length))
    {
        return false;
    }
    for (std::size_t index = 0U; index < IBCS_CONCURRENCY_CTRL_MARKER.size();
         ++index)
    {
        if (data[index] != IBCS_CONCURRENCY_CTRL_MARKER[index])
        {
            return false;
        }
    }
    opcode = data[4];
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        token[index] = data[5U + index];
        instance[index] = data[9U + index];
    }
    running = (0U != data[13]);
    stops = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(data[14]) << 8U) |
        static_cast<std::uint16_t>(data[15]));
    return true;
}

/*
 * Function Name:    parseJobReply
 * Input:            data - reply bytes;
 *                   length - reply length;
 *                   out - decoded fields.
 * Output:           token - echoed job token;
 *                   instance - algorithm instance;
 *                   running - running flag.
 * Returns:          True when the reply layout is valid.
 * Description:      Validate and decode one job reply payload.
 */
bool parseJobReply(const std::uint8_t *data, std::uint32_t length,
                   IBCS_CONCURRENCY_TOKEN_T &token,
                   IBCS_CONCURRENCY_TOKEN_T &instance, bool &running) noexcept
{
    if ((nullptr == data) || (IBCS_CONCURRENCY_REPLY_BYTES != length))
    {
        return false;
    }
    for (std::size_t index = 0U;
         index < IBCS_CONCURRENCY_JOB_REPLY_MARKER.size(); ++index)
    {
        if (data[index] != IBCS_CONCURRENCY_JOB_REPLY_MARKER[index])
        {
            return false;
        }
    }
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        token[index] = data[4U + index];
        instance[index] = data[8U + index];
    }
    running = (0U != data[12]);
    return true;
}

/*
 * Function Name:    parseResultFrame
 * Input:            frame - received result frame bytes.
 * Output:           batch - decoded batch ordinal;
 *                   sequence - decoded sequence ordinal;
 *                   generation - decoded sender generation;
 *                   token - decoded result token;
 *                   instance - decoded instance identifier.
 * Returns:          True when the frame layout is valid.
 * Description:      Validate and decode one result frame payload.
 */
bool parseResultFrame(const IBCS_CONCURRENCY_BYTES_T &frame,
                      std::uint32_t &batch, std::uint32_t &sequence,
                      std::uint32_t &generation,
                      IBCS_CONCURRENCY_TOKEN_T &token,
                      IBCS_CONCURRENCY_TOKEN_T &instance) noexcept
{
    if (IBCS_CONCURRENCY_RESULT_BYTES != frame.size())
    {
        return false;
    }
    for (std::size_t index = 0U; index < IBCS_CONCURRENCY_RESULT_MARKER.size();
         ++index)
    {
        if (frame[index] != IBCS_CONCURRENCY_RESULT_MARKER[index])
        {
            return false;
        }
    }
    batch = static_cast<std::uint32_t>(frame[4]);
    sequence = static_cast<std::uint32_t>(frame[5]);
    generation = (static_cast<std::uint32_t>(frame[6]) << 8U) |
                 static_cast<std::uint32_t>(frame[7]);
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        token[index] = frame[8U + index];
        instance[index] = frame[12U + index];
    }
    return true;
}

/*
 * Function Name:    allocateEndpoint
 * Input:            none
 * Output:           none
 * Returns:          Canonical loopback endpoint text, or empty on failure.
 * Description:      Ask the test port helper for a fresh OS-assigned
 *                   loopback TCP endpoint.
 */
std::string allocateEndpoint()
{
    char text[IBCS_CONCURRENCY_ENDPOINT_CAPACITY] = {};
    std::uint16_t port = 0U;
    if (!ibcstest::allocateEndpointText(
            text, IBCS_CONCURRENCY_ENDPOINT_CAPACITY, port))
    {
        return std::string();
    }
    return std::string(text);
}

/*
 * Function Name:    markHandleOpen
 * Input:            reopened - true for a rebind reopen;
 *                   log - owning thread handle log.
 * Output:           log - recorded owner and open count.
 * Returns:          none
 * Description:      Record which thread opened a handle and flag any
 *                   reopen from a different thread.
 */
void markHandleOpen(IBCS_CONCURRENCY_HANDLE_LOG_T &log, bool reopened) noexcept
{
    const std::thread::id current = std::this_thread::get_id();
    if (0U == log.openCount)
    {
        log.openThread = current;
        log.useThread = current;
    }
    else if (current != log.openThread)
    {
        log.ownerViolation = true;
    }
    if (reopened)
    {
        log.reopenThread = current;
        if (current != log.openThread)
        {
            log.ownerViolation = true;
        }
    }
    ++log.openCount;
}

/*
 * Function Name:    markHandleUse
 * Input:            log - owning thread handle log.
 * Output:           log - use thread and violation flag updated.
 * Returns:          none
 * Description:      Record the thread performing an operation and flag
 *                   use by a non-owner thread.
 */
void markHandleUse(IBCS_CONCURRENCY_HANDLE_LOG_T &log) noexcept
{
    const std::thread::id current = std::this_thread::get_id();
    log.useThread = current;
    if ((0U == log.openCount) || (current != log.openThread))
    {
        log.ownerViolation = true;
    }
}

/*
 * Function Name:    closeOwned
 * Input:            slot - address of the owned handle pointer;
 *                   log - owning thread handle log.
 * Output:           slot - reset to NULL by close.
 * Returns:          Result of ibcsClose.
 * Description:      Record the closing thread and detect any attempt to
 *                   destroy the handle from a non-owner thread.
 */
IBCS_STATUS_E closeOwned(IBCS_CHANNEL_T **slot,
                         IBCS_CONCURRENCY_HANDLE_LOG_T &log) noexcept
{
    if (nullptr == slot)
    {
        log.ownerViolation = true;
        return IBCS_INVALID;
    }
    const std::thread::id current = std::this_thread::get_id();
    const bool hadHandle = (nullptr != *slot);
    log.useThread = current;
    if (hadHandle)
    {
        log.closeThread = current;
        if ((0U == log.openCount) || (current != log.openThread))
        {
            log.ownerViolation = true;
        }
    }
    const IBCS_STATUS_E status = ibcsClose(slot);
    if (hadHandle)
    {
        ++log.closeCount;
    }
    return status;
}

/*
 * Function Name:    openBindFresh
 * Input:            role - binding channel role;
 *                   handle - handle slot owned by this thread;
 *                   log - owning thread handle log.
 * Output:           uri - selected endpoint on success;
 *                   handle - opened handle on success;
 *                   log - owner recorded on success.
 * Returns:          Open result, or last IO after bounded port retries.
 * Description:      Select fresh loopback ports and open a binding role,
 *                   retrying only on IO bind races with a bounded count.
 */
IBCS_STATUS_E openBindFresh(IBCS_ROLE_E role, std::string &uri,
                            IBCS_CHANNEL_T *&handle,
                            IBCS_CONCURRENCY_HANDLE_LOG_T &log)
{
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_CONCURRENCY_PORT_ATTEMPTS;
         ++attempt)
    {
        const std::string candidate = allocateEndpoint();
        if (candidate.empty())
        {
            status = IBCS_IO;
            continue;
        }
        handle = nullptr;
        const IBCS_CONFIG_T options = {role, candidate.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        status = ibcsOpen(&handle, &options);
        if (IBCS_OK == status)
        {
            uri = candidate;
            markHandleOpen(log, false);
            return IBCS_OK;
        }
        if (IBCS_IO != status)
        {
            break;
        }
    }
    return status;
}

/*
 * Function Name:    openConnectRetry
 * Input:            role - connecting channel role;
 *                   uri - endpoint text to connect;
 *                   reopened - true for a result receiver reopen;
 *                   handle - handle slot owned by this thread;
 *                   log - owning thread handle log.
 * Output:           handle - opened handle on success;
 *                   log - owner recorded on success;
 *                   attempts - attempted open count;
 *                   ioCount - explicit IO count;
 *                   elapsedUs - total open duration.
 * Returns:          Open result.
 * Description:      Open a connecting role with bounded retries on
 *                   explicit IO, recording attempts and elapsed time.
 */
IBCS_STATUS_E openConnectRetry(IBCS_ROLE_E role, const std::string &uri,
                               bool reopened, IBCS_CHANNEL_T *&handle,
                               IBCS_CONCURRENCY_HANDLE_LOG_T &log,
                               std::uint32_t &attempts, std::uint32_t &ioCount,
                               std::uint64_t &elapsedUs)
{
    const std::uint64_t startUs = nowUs();
    attempts = 0U;
    ioCount = 0U;
    IBCS_STATUS_E status = IBCS_IO;
    for (std::uint32_t attempt = 0U; attempt < IBCS_CONCURRENCY_REBIND_ATTEMPTS;
         ++attempt)
    {
        attempts = attempt + 1U;
        IBCS_CHANNEL_T *candidate = nullptr;
        const IBCS_CONFIG_T options = {role, uri.c_str(),
                                       IBCS_QUEUE_POLICY_DEFAULT, 0U};
        status = ibcsOpen(&candidate, &options);
        if (IBCS_OK == status)
        {
            handle = candidate;
            markHandleOpen(log, reopened);
            break;
        }
        if (IBCS_IO == status)
        {
            ++ioCount;
            if ((attempt + 1U) < IBCS_CONCURRENCY_REBIND_ATTEMPTS)
            {
                sleepBackoff();
            }
            continue;
        }
        break;
    }
    elapsedUs = nowUs() - startUs;
    return status;
}

/*
 * Function Name:    sendResultBatch
 * Input:            handle - owned result sender handle;
 *                   batch - batch ordinal;
 *                   generation - sender channel generation;
 *                   log - owning thread handle log.
 * Output:           record - batch statuses and elapsed time.
 * Returns:          True when every frame was submitted.
 * Description:      Send one batch of marked result frames using the
 *                   bounded stream send budget of the owning thread.
 */
bool sendResultBatch(IBCS_CHANNEL_T *handle, std::uint32_t batch,
                     std::uint32_t generation,
                     IBCS_CONCURRENCY_HANDLE_LOG_T &log,
                     IBCS_CONCURRENCY_SENT_BATCH_T &record)
{
    record.batch = batch;
    record.generation = generation;
    record.statuses.clear();
    const std::uint64_t startUs = nowUs();
    bool ok = true;
    for (std::uint32_t sequence = 0U; sequence < IBCS_CONCURRENCY_BATCH_FRAMES;
         ++sequence)
    {
        const std::array<std::uint8_t, IBCS_CONCURRENCY_RESULT_BYTES> frame =
            makeResultFrame(batch, sequence, generation);
        markHandleUse(log);
        const IBCS_INPUT_T inputView = {
            frame.data(), static_cast<std::uint32_t>(frame.size())};
        const IBCS_STATUS_E status =
            ibcsSend(handle, &inputView, IBCS_CONCURRENCY_SEND_TIMEOUT_MS);
        record.statuses.push_back(status);
        if (IBCS_OK != status)
        {
            ok = false;
            break;
        }
    }
    record.elapsedUs = nowUs() - startUs;
    return ok;
}

/*
 * Function Name:    signalFailure
 * Input:            state - shared fixture state.
 * Output:           error and abort flags set and waiters woken.
 * Returns:          none
 * Description:      Stop every fixture thread quickly after a failure so
 *                   cleanup can join without waiting for full budgets.
 */
void signalFailure(IBCS_CONCURRENCY_STATE_T &state) noexcept
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.error = true;
        state.abort = true;
    }
    state.changed.notify_all();
}

/*
 * Function Name:    stoppingRequested
 * Input:            state - shared fixture state.
 * Output:           none
 * Returns:          True when servers or workers must exit.
 * Description:      Read the shared stop, abort and error flags safely.
 */
bool stoppingRequested(IBCS_CONCURRENCY_STATE_T &state)
{
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.stopServers || state.abort || state.error;
}

/*
 * Function Name:    waitThread
 * Input:            state - shared fixture state;
 *                   predicate - condition evaluated under state.mutex;
 *                   timeoutMs - finite wait budget.
 * Output:           none
 * Returns:          True when predicate held before stop or timeout.
 * Description:      Wait on the fixture condition variable with a finite
 *                   deadline; wake on error, abort or server stop. A timeout
 *                   records a failure so cleanup can proceed.
 */
template <typename Predicate>
bool waitThread(IBCS_CONCURRENCY_STATE_T &state, Predicate predicate,
                std::uint32_t timeoutMs)
{
    std::unique_lock<std::mutex> lock(state.mutex);
    const bool woke = state.changed.wait_until(
        lock,
        std::chrono::steady_clock::now() +
            std::chrono::milliseconds(static_cast<std::int64_t>(timeoutMs)),
        [&state, &predicate]() {
            return predicate() || state.error || state.abort ||
                   state.stopServers;
        });
    if (!woke)
    {
        state.error = true;
        state.abort = true;
        lock.unlock();
        state.changed.notify_all();
        return false;
    }
    return predicate() && !state.error && !state.abort && !state.stopServers;
}

/*
 * Function Name:    waitMain
 * Input:            state - shared fixture state;
 *                   predicate - orchestration condition under state.mutex;
 *                   timeoutMs - finite wait budget.
 * Output:           none
 * Returns:          True when predicate held without error or abort.
 * Description:      Wait for one deterministic orchestration barrier with
 *                   a finite deadline and propagate timeouts as failures.
 */
template <typename Predicate>
bool waitMain(IBCS_CONCURRENCY_STATE_T &state, Predicate predicate,
              std::uint32_t timeoutMs)
{
    std::unique_lock<std::mutex> lock(state.mutex);
    const bool woke = state.changed.wait_until(
        lock,
        std::chrono::steady_clock::now() +
            std::chrono::milliseconds(static_cast<std::int64_t>(timeoutMs)),
        [&state, &predicate]() {
            return predicate() || state.error || state.abort;
        });
    if (!woke)
    {
        state.error = true;
        state.abort = true;
        lock.unlock();
        state.changed.notify_all();
        return false;
    }
    return predicate() && !state.error && !state.abort;
}

/* The server owner retains this context through worker join. */
template <typename Result>
struct IBCS_CONCURRENCY_SERVICE_T
{
    IBCS_CONCURRENCY_STATE_T &state; /* Shared barriers and algorithm. */
    Result &result;                  /* One writer per callback log. */
};

/*
 * Function Name:    answerCtrl
 * Input:            frame - complete CTRL frame; userData - fixture state.
 * Output:           output - reply carrying the original request token.
 * Returns:          OK for a legal exchange or the test protocol error.
 * Description:      Run the simulated CTRL operation on its library worker.
 */
IBCS_STATUS_E answerCtrl(const IBCS_INPUT_T *frame, IBCS_OUTPUT_T *output,
                         void *userData)
{
    if ((nullptr == userData) || (nullptr == frame) ||
        (nullptr == frame->data) || (nullptr == output) ||
        (nullptr == output->data) ||
        (output->capacity < IBCS_CONCURRENCY_REPLY_BYTES))
    {
        return IBCS_INVALID;
    }
    auto &service = *static_cast<
        IBCS_CONCURRENCY_SERVICE_T<IBCS_CONCURRENCY_CTRL_SERVER_RESULT_T> *>(
        userData);
    auto &state = service.state;
    auto &result = service.result;
    const auto *request = static_cast<const std::uint8_t *>(frame->data);
    const auto requestLen = frame->len;
    const auto worker = std::this_thread::get_id();
    if ((std::thread::id{} != result.worker) && (worker != result.worker))
    {
        signalFailure(state);
        return IBCS_STATE;
    }
    result.worker = worker;
    if (requestLen < IBCS_CONCURRENCY_CTRL_REQUEST_BYTES)
    {
        result.protocolError = true;
        signalFailure(state);
        return IBCS_PROTOCOL;
    }
    const std::uint8_t opcode = request[0];
    IBCS_CONCURRENCY_TOKEN_T token = {};
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        token[index] = request[1U + index];
    }
    bool running = false;
    std::uint32_t stops = 0U;
    if (IBCS_CONCURRENCY_OP_QUERY == opcode)
    {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            running = state.running;
            stops = state.stopCount;
        }
        ++result.queriesHandled;
    }
    else if (IBCS_CONCURRENCY_OP_STOP == opcode)
    {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            ++state.stopCount;
            state.running = false;
            running = state.running;
            stops = state.stopCount;
        }
        ++result.stopsHandled;
    }
    else
    {
        result.protocolError = true;
        signalFailure(state);
        return IBCS_PROTOCOL;
    }
    const std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> reply =
        makeCtrlReply(opcode, token, running,
                      static_cast<std::uint16_t>(stops));

    /* The library sends once after this callback returns. */
    std::memcpy(output->data, reply.data(), reply.size());
    output->len = static_cast<std::uint32_t>(reply.size());
    return IBCS_OK;
}

/*
 * Function Name:    runCtrlServer
 * Input:            state - shared fixture barriers.
 * Output:           result - owner and callback records.
 * Returns:          none
 * Description:      Register the handler before publishing readiness.
 *                   Only this thread uses the server handle.
 */
void runCtrlServer(IBCS_CONCURRENCY_STATE_T &state,
                   IBCS_CONCURRENCY_CTRL_SERVER_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    IBCS_CONCURRENCY_SERVICE_T<IBCS_CONCURRENCY_CTRL_SERVER_RESULT_T> service{
        state, result};
    result.openStatus =
        openBindFresh(IBCS_RPC_SERVER, uri, server, result.handle);
    if (IBCS_OK == result.openStatus)
    {
        markHandleUse(result.handle);
        result.openStatus = ibcsSetRequestHandler(server, answerCtrl, &service);
    }
    if (IBCS_OK == result.openStatus)
    {
        result.openStatus = ibcsStartServer(server);
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.ctrlUri = uri;
        state.ctrlServerStatus = result.openStatus;
        state.ctrlServerOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
    }
    else
    {
        static_cast<void>(waitThread(
            state, [&state]() { return state.stopServers; },
            IBCS_CONCURRENCY_FINISH_MAX_MS));
    }
    if (nullptr != server)
    {
        result.closeStatus = closeOwned(&server, result.handle);
    }
}

/*
 * Function Name:    runCtrlClient
 * Input:            state - shared fixture state;
 *                   result - recorded client outcomes.
 * Output:           result - open, query records and close status.
 * Returns:          none
 * Description:      Own the application control client handle and query
 *                   continuously after the start barrier while recording
 *                   reply markers, latency and closed-window snapshots.
 */
void runCtrlClient(IBCS_CONCURRENCY_STATE_T &state,
                   IBCS_CONCURRENCY_CTRL_CLIENT_RESULT_T &result)
{
    if (!waitThread(
            state, [&state]() { return state.ctrlServerOpened; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        return;
    }
    std::string uri;
    IBCS_STATUS_E serverStatus = IBCS_IO;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        uri = state.ctrlUri;
        serverStatus = state.ctrlServerStatus;
    }
    if (IBCS_OK != serverStatus)
    {
        result.openStatus = serverStatus;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.ctrlClientStatus = result.openStatus;
            state.ctrlClientOpened = true;
        }
        state.changed.notify_all();
        signalFailure(state);
        return;
    }

    IBCS_CHANNEL_T *client = nullptr;
    std::uint32_t attempts = 0U;
    std::uint32_t ioCount = 0U;
    std::uint64_t openUs = 0U;
    result.openStatus =
        openConnectRetry(IBCS_RPC_CLIENT, uri, false, client, result.handle,
                         attempts, ioCount, openUs);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.ctrlClientStatus = result.openStatus;
        state.ctrlClientOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
        return;
    }

    if (!waitThread(
            state, [&state]() { return state.ctrlStart; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        result.closeStatus = closeOwned(&client, result.handle);
        return;
    }

    std::uint32_t sequence = 0U;
    while (sequence < IBCS_CONCURRENCY_MAX_CTRL_QUERIES)
    {
        bool stop = false;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            stop = state.ctrlStop || state.abort || state.error ||
                   state.stopServers;
        }
        if (stop)
        {
            break;
        }
        const IBCS_CONCURRENCY_TOKEN_T token = makeCtrlToken(sequence);
        const std::array<std::uint8_t, IBCS_CONCURRENCY_CTRL_REQUEST_BYTES>
            request = makeCtrlRequest(IBCS_CONCURRENCY_OP_QUERY, token);
        std::array<std::uint8_t, IBCS_CONCURRENCY_BUFFER_BYTES> reply = {};
        std::uint32_t replyLen = 0U;
        bool jobBefore = false;
        bool closedBefore = false;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            jobBefore = state.jobBlocked;
            closedBefore = state.resultChannelClosed;
        }
        markHandleUse(result.handle);
        const std::uint64_t startUs = nowUs();
        const IBCS_INPUT_T requestView = {
            request.data(), static_cast<std::uint32_t>(request.size())};
        IBCS_OUTPUT_T replyView = {
            reply.data(), static_cast<std::uint32_t>(reply.size()), replyLen};
        const IBCS_STATUS_E status =
            ibcsCall(client, &requestView, &replyView,
                     IBCS_CONCURRENCY_QUERY_TIMEOUT_MS);
        replyLen = replyView.len;
        const std::uint64_t finishUs = nowUs();
        bool jobAfter = false;
        bool closedAfter = false;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            jobAfter = state.jobBlocked;
            closedAfter = state.resultChannelClosed;
        }

        IBCS_CONCURRENCY_CTRL_QUERY_T query;
        query.sequence = sequence;
        query.token = token;
        query.status = status;
        query.replyLen = replyLen;
        query.elapsedUs = finishUs - startUs;
        query.jobBlockedDuring = jobBefore && jobAfter;
        query.resultClosedDuring = closedBefore && closedAfter;
        if (IBCS_OK == status)
        {
            std::uint8_t opcode = 0U;
            query.replyToken = {};
            query.instance = {};
            query.running = false;
            query.stops = 0U;
            static_cast<void>(parseCtrlReply(reply.data(), replyLen, opcode,
                                             query.replyToken, query.instance,
                                             query.running, query.stops));
        }
        result.queries.push_back(query);
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            if (query.jobBlockedDuring && query.resultClosedDuring)
            {
                ++state.ctrlDuringClosedCount;
            }
        }
        state.changed.notify_all();
        ++sequence;
    }
    result.closeStatus = closeOwned(&client, result.handle);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.ctrlDone = true;
    }
    state.changed.notify_all();
}

/*
 * Function Name:    answerJob
 * Input:            frame - complete JOB frame; userData - fixture state.
 * Output:           output - reply carrying the original request token.
 * Returns:          OK for a legal exchange or the test protocol error.
 * Description:      Run the simulated JOB operation on its library worker.
 */
IBCS_STATUS_E answerJob(const IBCS_INPUT_T *frame, IBCS_OUTPUT_T *output,
                        void *userData)
{
    if ((nullptr == userData) || (nullptr == frame) ||
        (nullptr == frame->data) || (nullptr == output) ||
        (nullptr == output->data) ||
        (output->capacity < IBCS_CONCURRENCY_REPLY_BYTES))
    {
        return IBCS_INVALID;
    }
    auto &service = *static_cast<
        IBCS_CONCURRENCY_SERVICE_T<IBCS_CONCURRENCY_JOB_SERVER_RESULT_T> *>(
        userData);
    auto &state = service.state;
    auto &result = service.result;
    const auto *request = static_cast<const std::uint8_t *>(frame->data);
    const auto requestLen = frame->len;
    const auto worker = std::this_thread::get_id();
    if ((std::thread::id{} != result.worker) && (worker != result.worker))
    {
        signalFailure(state);
        return IBCS_STATE;
    }
    result.worker = worker;
    if (requestLen < IBCS_CONCURRENCY_JOB_REQUEST_BYTES)
    {
        result.protocolError = true;
        signalFailure(state);
        return IBCS_PROTOCOL;
    }
    for (std::size_t index = 0U;
         index < IBCS_CONCURRENCY_JOB_REQUEST_MARKER.size(); ++index)
    {
        if (request[index] != IBCS_CONCURRENCY_JOB_REQUEST_MARKER[index])
        {
            result.protocolError = true;
            signalFailure(state);
            return IBCS_PROTOCOL;
        }
    }
    IBCS_CONCURRENCY_TOKEN_T token = {};
    for (std::size_t index = 0U; index < token.size(); ++index)
    {
        token[index] =
            request[IBCS_CONCURRENCY_JOB_REQUEST_MARKER.size() + index];
    }
    result.received = true;
    const std::uint64_t blockStartUs = nowUs();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.jobBlocked = true;
    }
    state.changed.notify_all();
    const bool released = waitThread(
        state, [&state]() { return state.releaseJob; },
        IBCS_CONCURRENCY_JOB_HOLD_MAX_MS);
    result.blockUs = nowUs() - blockStartUs;
    if (!released)
    {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.jobBlocked = false;
        }
        state.changed.notify_all();
        return IBCS_TIMEOUT;
    }
    bool running = false;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        running = state.running;
    }
    const std::array<std::uint8_t, IBCS_CONCURRENCY_REPLY_BYTES> reply =
        makeJobReply(token, running);

    /* The library sends once after this callback returns. */
    std::memcpy(output->data, reply.data(), reply.size());
    output->len = static_cast<std::uint32_t>(reply.size());
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.jobBlocked = false;
    }
    state.changed.notify_all();
    return IBCS_OK;
}

/*
 * Function Name:    runJobServer
 * Input:            state - shared fixture barriers.
 * Output:           result - owner and callback records.
 * Returns:          none
 * Description:      Register the handler before publishing readiness.
 *                   Only this thread uses the server handle.
 */
void runJobServer(IBCS_CONCURRENCY_STATE_T &state,
                  IBCS_CONCURRENCY_JOB_SERVER_RESULT_T &result)
{
    IBCS_CHANNEL_T *server = nullptr;
    std::string uri;
    IBCS_CONCURRENCY_SERVICE_T<IBCS_CONCURRENCY_JOB_SERVER_RESULT_T> service{
        state, result};
    result.openStatus =
        openBindFresh(IBCS_RPC_SERVER, uri, server, result.handle);
    if (IBCS_OK == result.openStatus)
    {
        markHandleUse(result.handle);
        result.openStatus = ibcsSetRequestHandler(server, answerJob, &service);
    }
    if (IBCS_OK == result.openStatus)
    {
        result.openStatus = ibcsStartServer(server);
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.jobUri = uri;
        state.jobServerStatus = result.openStatus;
        state.jobServerOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
    }
    else
    {
        static_cast<void>(waitThread(
            state, [&state]() { return state.stopServers; },
            IBCS_CONCURRENCY_FINISH_MAX_MS));
    }
    if (nullptr != server)
    {
        result.closeStatus = closeOwned(&server, result.handle);
    }
}

/*
 * Function Name:    runJobClient
 * Input:            state - shared fixture state;
 *                   result - recorded job client outcomes.
 * Output:           result - open, call, reply and close records.
 * Returns:          none
 * Description:      Own the application job client handle, issue one job
 *                   request that stays blocked until the server is
 *                   released, and close on the owning thread.
 */
void runJobClient(IBCS_CONCURRENCY_STATE_T &state,
                  IBCS_CONCURRENCY_JOB_CLIENT_RESULT_T &result)
{
    if (!waitThread(
            state, [&state]() { return state.jobServerOpened; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        return;
    }
    std::string uri;
    IBCS_STATUS_E serverStatus = IBCS_IO;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        uri = state.jobUri;
        serverStatus = state.jobServerStatus;
    }
    if (IBCS_OK != serverStatus)
    {
        result.openStatus = serverStatus;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.jobClientStatus = result.openStatus;
            state.jobClientOpened = true;
        }
        state.changed.notify_all();
        signalFailure(state);
        return;
    }

    IBCS_CHANNEL_T *client = nullptr;
    std::uint32_t attempts = 0U;
    std::uint32_t ioCount = 0U;
    std::uint64_t openUs = 0U;
    result.openStatus =
        openConnectRetry(IBCS_RPC_CLIENT, uri, false, client, result.handle,
                         attempts, ioCount, openUs);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.jobClientStatus = result.openStatus;
        state.jobClientOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
        return;
    }

    if (waitThread(
            state, [&state]() { return state.jobStart; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        const IBCS_CONCURRENCY_TOKEN_T token = makeJobToken();
        const std::array<std::uint8_t, IBCS_CONCURRENCY_JOB_REQUEST_BYTES>
            request = makeJobRequest(token);
        std::array<std::uint8_t, IBCS_CONCURRENCY_BUFFER_BYTES> reply = {};
        std::uint32_t replyLen = 0U;
        markHandleUse(result.handle);
        const std::uint64_t startUs = nowUs();
        const IBCS_INPUT_T requestView = {
            request.data(), static_cast<std::uint32_t>(request.size())};
        IBCS_OUTPUT_T replyView = {
            reply.data(), static_cast<std::uint32_t>(reply.size()), replyLen};
        result.callStatus = ibcsCall(client, &requestView, &replyView,
                                     IBCS_CONCURRENCY_JOB_TIMEOUT_MS);
        replyLen = replyView.len;
        result.elapsedUs = nowUs() - startUs;
        result.token = token;
        result.replyLen = replyLen;
        if (IBCS_OK == result.callStatus)
        {
            result.replyParsed =
                parseJobReply(reply.data(), replyLen, result.replyToken,
                              result.instance, result.running);
        }
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.jobDone = true;
        }
        state.changed.notify_all();
    }
    result.closeStatus = closeOwned(&client, result.handle);
}

/*
 * Function Name:    runResultSender
 * Input:            state - shared fixture state;
 *                   result - recorded result sender outcomes.
 * Output:           result - open, batches, rebinds and close records.
 * Returns:          none
 * Description:      Own the simulated algorithm result sender handle,
 *                   send round batches, close and rebind its listening
 *                   endpoint with bounded retries, then close on owner.
 */
void runResultSender(IBCS_CONCURRENCY_STATE_T &state,
                     IBCS_CONCURRENCY_RESULT_SENDER_RESULT_T &result)
{
    IBCS_CHANNEL_T *sender = nullptr;
    std::string uri;
    result.openStatus =
        openBindFresh(IBCS_STREAM_TX, uri, sender, result.handle);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.resultSenderStatus = result.openStatus;
        state.resultUri = uri;
        state.currentResultUri = uri;
        state.resultGeneration = (IBCS_OK == result.openStatus) ? 1U : 0U;
        state.resultSenderOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
        return;
    }
    if (!waitThread(
            state, [&state]() { return state.resultStart; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        result.closeStatus = closeOwned(&sender, result.handle);
        return;
    }

    IBCS_CONCURRENCY_SENT_BATCH_T firstBatch;
    const bool firstSent =
        sendResultBatch(sender, 0U, 1U, result.handle, firstBatch);
    result.batches.push_back(firstBatch);
    if (!firstSent)
    {
        result.sendFailed = true;
        signalFailure(state);
    }

    for (std::uint32_t round = 0U;
         (!result.sendFailed) && (round + 1U < IBCS_CONCURRENCY_ROUNDS);
         ++round)
    {
        if (!waitThread(
                state,
                [&state, round]() {
                    return (state.receiverClosedCount > round) &&
                           (state.allowSenderRebindCount > round);
                },
                IBCS_CONCURRENCY_WAIT_MS))
        {
            break;
        }
        if (stoppingRequested(state))
        {
            break;
        }
        IBCS_CONCURRENCY_REBIND_T rebind;
        rebind.round = round;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            rebind.oldUri = state.currentResultUri;
        }
        const std::uint64_t closeStartUs = nowUs();
        rebind.closeStatus = closeOwned(&sender, result.handle);
        result.closeStatus = rebind.closeStatus;
        rebind.closeUs = nowUs() - closeStartUs;
        std::string candidate = rebind.oldUri;
        std::string freshUri;
        for (std::uint32_t attempt = 0U;
             attempt < IBCS_CONCURRENCY_REBIND_ATTEMPTS; ++attempt)
        {
            rebind.attempts = attempt + 1U;
            if ((attempt >= IBCS_CONCURRENCY_SAME_ADDRESS_ATTEMPTS) &&
                freshUri.empty())
            {
                freshUri = allocateEndpoint();
            }
            if ((attempt >= IBCS_CONCURRENCY_SAME_ADDRESS_ATTEMPTS) &&
                (!freshUri.empty()))
            {
                candidate = freshUri;
            }
            IBCS_CHANNEL_T *candidateHandle = nullptr;
            const IBCS_CONFIG_T options = {IBCS_STREAM_TX, candidate.c_str(),
                                           IBCS_QUEUE_POLICY_DEFAULT, 0U};
            const IBCS_STATUS_E openStatus =
                ibcsOpen(&candidateHandle, &options);
            rebind.openStatus = openStatus;
            if (IBCS_OK == openStatus)
            {
                sender = candidateHandle;
                markHandleOpen(result.handle, true);
                rebind.newUri = candidate;
                rebind.addressChanged = (candidate != rebind.oldUri);
                break;
            }
            if (IBCS_IO == openStatus)
            {
                ++rebind.ioCount;
                if ((attempt + 1U) < IBCS_CONCURRENCY_REBIND_ATTEMPTS)
                {
                    sleepBackoff();
                }
                continue;
            }
            break;
        }
        rebind.rebindUs = nowUs() - closeStartUs;
        if (IBCS_OK != rebind.openStatus)
        {
            rebind.generation = 0U;
            result.rebinds.push_back(rebind);
            result.rebindFailed = true;
            signalFailure(state);
            break;
        }
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.currentResultUri = rebind.newUri;
            state.resultGeneration = state.resultGeneration + 1U;
            rebind.generation = state.resultGeneration;
            state.senderReboundCount = round + 1U;
        }
        state.changed.notify_all();
        result.rebinds.push_back(rebind);
        if (!waitThread(
                state,
                [&state, round]() {
                    return state.receiverReopenedCount > round;
                },
                IBCS_CONCURRENCY_WAIT_MS))
        {
            break;
        }
        if (stoppingRequested(state))
        {
            break;
        }
        IBCS_CONCURRENCY_SENT_BATCH_T nextBatch;
        const bool nextSent = sendResultBatch(
            sender, round + 1U, rebind.generation, result.handle, nextBatch);
        result.batches.push_back(nextBatch);
        if (!nextSent)
        {
            result.sendFailed = true;
            signalFailure(state);
        }
    }

    if (!stoppingRequested(state))
    {
        static_cast<void>(waitThread(
            state, [&state]() { return state.resultFinish; },
            IBCS_CONCURRENCY_FINISH_MAX_MS));
    }
    if (nullptr != sender)
    {
        result.closeStatus = closeOwned(&sender, result.handle);
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.resultSenderDone = true;
    }
    state.changed.notify_all();
}

/*
 * Function Name:    runResultReceiver
 * Input:            state - shared fixture state;
 *                   result - recorded result receiver outcomes.
 * Output:           result - open, batches, reopens and close records.
 * Returns:          none
 * Description:      Own the application result receiver handle, receive
 *                   marked batches, close and reopen on the owner thread
 *                   after the local exit flag, and close on the owning
 *                   thread after the finish barrier.
 */
void runResultReceiver(IBCS_CONCURRENCY_STATE_T &state,
                       IBCS_CONCURRENCY_RESULT_RECEIVER_RESULT_T &result)
{
    if (!waitThread(
            state, [&state]() { return state.resultSenderOpened; },
            IBCS_CONCURRENCY_WAIT_MS))
    {
        return;
    }
    std::string uri;
    IBCS_STATUS_E senderStatus = IBCS_IO;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        uri = state.resultUri;
        senderStatus = state.resultSenderStatus;
    }
    if (IBCS_OK != senderStatus)
    {
        result.openStatus = senderStatus;
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.resultReceiverStatus = result.openStatus;
            state.resultReceiverOpened = true;
        }
        state.changed.notify_all();
        signalFailure(state);
        return;
    }

    IBCS_CHANNEL_T *receiver = nullptr;
    std::uint32_t attempts = 0U;
    std::uint32_t ioCount = 0U;
    std::uint64_t openUs = 0U;
    result.openStatus =
        openConnectRetry(IBCS_STREAM_RX, uri, false, receiver, result.handle,
                         attempts, ioCount, openUs);
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.resultReceiverStatus = result.openStatus;
        state.resultReceiverOpened = true;
    }
    state.changed.notify_all();
    if (IBCS_OK != result.openStatus)
    {
        signalFailure(state);
        return;
    }

    std::array<std::uint8_t, IBCS_CONCURRENCY_BUFFER_BYTES> buffer = {};
    for (std::uint32_t round = 0U; round < IBCS_CONCURRENCY_ROUNDS; ++round)
    {
        IBCS_CONCURRENCY_RECEIVED_BATCH_T batch;
        batch.batch = round;
        const std::uint64_t batchStartUs = nowUs();
        bool batchOk = true;
        for (std::uint32_t sequence = 0U;
             sequence < IBCS_CONCURRENCY_BATCH_FRAMES; ++sequence)
        {
            buffer.fill(0U);
            std::uint32_t actualLen = 0U;
            markHandleUse(result.handle);
            IBCS_OUTPUT_T outputView = {
                buffer.data(), static_cast<std::uint32_t>(buffer.size()),
                actualLen};
            const IBCS_STATUS_E status = ibcsRecv(
                receiver, &outputView, IBCS_CONCURRENCY_RECV_TIMEOUT_MS);
            actualLen = outputView.len;
            batch.statuses.push_back(status);
            batch.lengths.push_back(actualLen);
            if (IBCS_OK != status)
            {
                batchOk = false;
                break;
            }
            batch.frames.push_back(IBCS_CONCURRENCY_BYTES_T(
                buffer.begin(),
                buffer.begin() + static_cast<std::ptrdiff_t>(actualLen)));
        }
        batch.elapsedUs = nowUs() - batchStartUs;
        result.batches.push_back(batch);
        if (!batchOk)
        {
            result.recvFailed = true;
            signalFailure(state);
            break;
        }
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.receiverBatchCount = round + 1U;
        }
        state.changed.notify_all();
        if (round + 1U < IBCS_CONCURRENCY_ROUNDS)
        {
            if (!waitThread(
                    state,
                    [&state, round]() { return state.resultExitCount > round; },
                    IBCS_CONCURRENCY_WAIT_MS))
            {
                break;
            }
            if (stoppingRequested(state))
            {
                break;
            }
            IBCS_CONCURRENCY_REOPEN_T reopen;
            reopen.round = round;
            const std::uint64_t closeStartUs = nowUs();
            reopen.closeStatus = closeOwned(&receiver, result.handle);
            result.closeStatus = reopen.closeStatus;
            reopen.closeUs = nowUs() - closeStartUs;
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                state.resultChannelClosed = true;
                state.receiverClosedCount = round + 1U;
            }
            state.changed.notify_all();
            if (!waitThread(
                    state,
                    [&state, round]() {
                        return state.senderReboundCount > round;
                    },
                    IBCS_CONCURRENCY_WAIT_MS))
            {
                break;
            }
            if (stoppingRequested(state))
            {
                break;
            }
            std::string target;
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                target = state.currentResultUri;
                reopen.generation = state.resultGeneration;
            }
            reopen.uri = target;
            reopen.openStatus = openConnectRetry(
                IBCS_STREAM_RX, target, true, receiver, result.handle,
                reopen.attempts, reopen.ioCount, reopen.reopenUs);
            result.reopens.push_back(reopen);
            if (IBCS_OK != reopen.openStatus)
            {
                result.reopenFailed = true;
                signalFailure(state);
                break;
            }
            {
                std::lock_guard<std::mutex> lock(state.mutex);
                state.resultChannelClosed = false;
                state.receiverReopenedCount = round + 1U;
            }
            state.changed.notify_all();
        }
        else
        {
            if (!waitThread(
                    state, [&state]() { return state.resultFinish; },
                    IBCS_CONCURRENCY_FINISH_MAX_MS))
            {
                break;
            }
        }
    }
    if (nullptr != receiver)
    {
        result.closeStatus = closeOwned(&receiver, result.handle);
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.resultReceiverDone = true;
    }
    state.changed.notify_all();
}

/*
 * Function Name:    orchestrate
 * Input:            state - shared fixture state.
 * Output:           state - barriers set for deterministic switch order.
 * Returns:          True when every orchestration step completed.
 * Description:      Drive the open, job hold, result close/reopen rounds
 *                   and finish barriers in a fixed order while control
 *                   queries overlap the closed windows.
 */
bool orchestrate(IBCS_CONCURRENCY_STATE_T &state)
{
    if (!waitMain(
            state,
            [&state]() {
                return state.ctrlServerOpened && state.jobServerOpened &&
                       state.resultSenderOpened;
            },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if ((IBCS_OK != state.ctrlServerStatus) ||
            (IBCS_OK != state.jobServerStatus) ||
            (IBCS_OK != state.resultSenderStatus))
        {
            return false;
        }
    }
    if (!waitMain(
            state,
            [&state]() {
                return state.ctrlClientOpened && state.jobClientOpened &&
                       state.resultReceiverOpened;
            },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if ((IBCS_OK != state.ctrlClientStatus) ||
            (IBCS_OK != state.jobClientStatus) ||
            (IBCS_OK != state.resultReceiverStatus))
        {
            return false;
        }
        state.jobStart = true;
    }
    state.changed.notify_all();
    if (!waitMain(
            state, [&state]() { return state.jobBlocked; },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.ctrlStart = true;
        state.resultStart = true;
    }
    state.changed.notify_all();
    if (!waitMain(
            state, [&state]() { return state.receiverBatchCount > 0U; },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }

    for (std::uint32_t round = 0U; round + 1U < IBCS_CONCURRENCY_ROUNDS;
         ++round)
    {
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.resultExitCount = round + 1U;
        }
        state.changed.notify_all();
        if (!waitMain(
                state,
                [&state, round]() {
                    return (state.receiverClosedCount > round) &&
                           state.resultChannelClosed;
                },
                IBCS_CONCURRENCY_SETUP_MS))
        {
            return false;
        }
        if (!waitMain(
                state,
                [&state, round]() {
                    return state.resultChannelClosed &&
                           (state.ctrlDuringClosedCount >=
                            ((round + 1U) *
                             IBCS_CONCURRENCY_CLOSED_QUERIES_PER_ROUND));
                },
                IBCS_CONCURRENCY_SETUP_MS))
        {
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(state.mutex);
            state.allowSenderRebindCount = round + 1U;
        }
        state.changed.notify_all();
        if (!waitMain(
                state,
                [&state, round]() {
                    return (state.senderReboundCount > round) &&
                           (state.receiverReopenedCount > round);
                },
                IBCS_CONCURRENCY_SETUP_MS))
        {
            return false;
        }
        if (!waitMain(
                state,
                [&state, round]() {
                    return state.receiverBatchCount > (round + 1U);
                },
                IBCS_CONCURRENCY_SETUP_MS))
        {
            return false;
        }
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.releaseJob = true;
    }
    state.changed.notify_all();
    if (!waitMain(
            state, [&state]() { return state.jobDone; },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.ctrlStop = true;
    }
    state.changed.notify_all();
    if (!waitMain(
            state, [&state]() { return state.ctrlDone; },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.resultFinish = true;
    }
    state.changed.notify_all();
    if (!waitMain(
            state,
            [&state]() {
                return state.resultSenderDone && state.resultReceiverDone;
            },
            IBCS_CONCURRENCY_SETUP_MS))
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.stopServers = true;
    }
    state.changed.notify_all();
    return true;
}

/*
 * Function Name:    releaseAllBarriers
 * Input:            state - shared fixture state.
 * Output:           state - every barrier and stop flag set.
 * Returns:          none
 * Description:      Wake and finish every fixture thread for cleanup after
 *                   normal completion or an earlier orchestration failure.
 */
void releaseAllBarriers(IBCS_CONCURRENCY_STATE_T &state) noexcept
{
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        state.jobStart = true;
        state.releaseJob = true;
        state.ctrlStart = true;
        state.ctrlStop = true;
        state.resultStart = true;
        state.resultExitCount = IBCS_CONCURRENCY_ROUNDS;
        state.allowSenderRebindCount = IBCS_CONCURRENCY_ROUNDS;
        state.resultFinish = true;
        state.stopServers = true;
        state.abort = true;
    }
    state.changed.notify_all();
}

/*
 * Function Name:    expectOwnership
 * Input:            log - handle ownership log;
 *                   expectedOpens - expected successful open count;
 *                   label - readable handle label.
 * Output:           none
 * Returns:          none
 * Description:      Assert one handle was opened, used and closed only by
 *                   its single owner thread and never reopened elsewhere.
 */
void expectOwnership(const IBCS_CONCURRENCY_HANDLE_LOG_T &log,
                     std::uint32_t expectedOpens, const char *label)
{
    EXPECT_FALSE(log.ownerViolation) << label;
    EXPECT_EQ(log.openCount, expectedOpens) << label;
    EXPECT_EQ(log.closeCount, expectedOpens) << label;
    EXPECT_EQ(log.openThread, log.closeThread) << label;
    EXPECT_EQ(log.useThread, log.openThread) << label;
    if (expectedOpens > 1U)
    {
        EXPECT_EQ(log.reopenThread, log.openThread) << label;
    }
}

}  // namespace

/* Concurrent CTRL/JOB/RESULT isolation with result close and reopen. */
TEST(Concurrency, Reopen)
{
    IBCS_CONCURRENCY_STATE_T state;
    IBCS_CONCURRENCY_CTRL_SERVER_RESULT_T ctrlServerResult;
    IBCS_CONCURRENCY_CTRL_CLIENT_RESULT_T ctrlClientResult;
    IBCS_CONCURRENCY_JOB_SERVER_RESULT_T jobServerResult;
    IBCS_CONCURRENCY_JOB_CLIENT_RESULT_T jobClientResult;
    IBCS_CONCURRENCY_RESULT_SENDER_RESULT_T resultSenderResult;
    IBCS_CONCURRENCY_RESULT_RECEIVER_RESULT_T resultReceiverResult;

    std::thread ctrlServerThread([&state, &ctrlServerResult]() {
        runCtrlServer(state, ctrlServerResult);
    });
    std::thread jobServerThread(
        [&state, &jobServerResult]() { runJobServer(state, jobServerResult); });
    std::thread resultSenderThread([&state, &resultSenderResult]() {
        runResultSender(state, resultSenderResult);
    });
    std::thread ctrlClientThread([&state, &ctrlClientResult]() {
        runCtrlClient(state, ctrlClientResult);
    });
    std::thread jobClientThread(
        [&state, &jobClientResult]() { runJobClient(state, jobClientResult); });
    std::thread resultReceiverThread([&state, &resultReceiverResult]() {
        runResultReceiver(state, resultReceiverResult);
    });

    const bool sequenced = orchestrate(state);
    releaseAllBarriers(state);

    ctrlServerThread.join();
    jobServerThread.join();
    resultSenderThread.join();
    ctrlClientThread.join();
    jobClientThread.join();
    resultReceiverThread.join();

    bool stateError = false;
    bool stateRunning = false;
    std::uint32_t stateStops = 0U;
    std::string ctrlUri;
    std::string jobUri;
    std::string resultUri;
    std::string currentResultUri;
    std::uint32_t resultGeneration = 0U;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        stateError = state.error;
        stateRunning = state.running;
        stateStops = state.stopCount;
        ctrlUri = state.ctrlUri;
        jobUri = state.jobUri;
        resultUri = state.resultUri;
        currentResultUri = state.currentResultUri;
        resultGeneration = state.resultGeneration;
    }

    /* Required concurrency markers and no implicit algorithm stop. */
    IBCS_CONCURRENCY_TOKEN_T ctrl_token = {};
    IBCS_CONCURRENCY_TOKEN_T ctrl_reply = {};
    IBCS_CONCURRENCY_TOKEN_T result_token = {};
    std::uint32_t implicit_stops = stateStops;
    bool selectedCtrl = false;
    std::uint32_t closedWindowQueries = 0U;
    for (const IBCS_CONCURRENCY_CTRL_QUERY_T &query : ctrlClientResult.queries)
    {
        EXPECT_EQ(query.status, IBCS_OK) << "sequence " << query.sequence;
        EXPECT_EQ(query.replyLen, IBCS_CONCURRENCY_REPLY_BYTES)
            << "sequence " << query.sequence;
        EXPECT_EQ(query.replyToken, query.token)
            << "sequence " << query.sequence;
        EXPECT_EQ(query.instance, IBCS_CONCURRENCY_INSTANCE)
            << "sequence " << query.sequence;
        EXPECT_TRUE(query.running) << "sequence " << query.sequence;
        EXPECT_EQ(query.stops, 0U) << "sequence " << query.sequence;
        if (query.jobBlockedDuring && query.resultClosedDuring)
        {
            ++closedWindowQueries;
            if (!selectedCtrl)
            {
                ctrl_token = query.token;
                ctrl_reply = query.replyToken;
                selectedCtrl = true;
            }
        }
    }
    EXPECT_TRUE(selectedCtrl);
    EXPECT_GE(closedWindowQueries, ((IBCS_CONCURRENCY_ROUNDS - 1U) *
                                    IBCS_CONCURRENCY_CLOSED_QUERIES_PER_ROUND));
    if (!selectedCtrl && (!ctrlClientResult.queries.empty()))
    {
        ctrl_token = ctrlClientResult.queries.front().token;
        ctrl_reply = ctrlClientResult.queries.front().replyToken;
    }

    for (const IBCS_CONCURRENCY_RECEIVED_BATCH_T &batch :
         resultReceiverResult.batches)
    {
        if (batch.frames.empty())
        {
            continue;
        }
        std::uint32_t frameBatch = 0U;
        std::uint32_t frameSequence = 0U;
        std::uint32_t frameGeneration = 0U;
        IBCS_CONCURRENCY_TOKEN_T frameToken = {};
        IBCS_CONCURRENCY_TOKEN_T frameInstance = {};
        if (parseResultFrame(batch.frames.front(), frameBatch, frameSequence,
                             frameGeneration, frameToken, frameInstance))
        {
            result_token = frameToken;
        }
    }
    if (result_token == IBCS_CONCURRENCY_TOKEN_T{})
    {
        result_token = makeResultToken(IBCS_CONCURRENCY_ROUNDS - 1U, 0U);
    }

    EXPECT_FALSE(stateError);
    EXPECT_TRUE(sequenced);
    EXPECT_TRUE(stateRunning);
    EXPECT_EQ(ctrlServerResult.openStatus, IBCS_OK);
    EXPECT_EQ(ctrlServerResult.closeStatus, IBCS_OK);
    EXPECT_NE(ctrlServerResult.worker, std::thread::id{});
    EXPECT_FALSE(ctrlServerResult.protocolError);
    EXPECT_EQ(ctrlServerResult.stopsHandled, 0U);
    EXPECT_EQ(ctrlServerResult.queriesHandled,
              static_cast<std::uint32_t>(ctrlClientResult.queries.size()));

    EXPECT_EQ(ctrlClientResult.openStatus, IBCS_OK);
    EXPECT_EQ(ctrlClientResult.closeStatus, IBCS_OK);
    EXPECT_FALSE(ctrlClientResult.queries.empty());

    EXPECT_EQ(jobServerResult.openStatus, IBCS_OK);
    EXPECT_EQ(jobServerResult.closeStatus, IBCS_OK);
    EXPECT_NE(jobServerResult.worker, std::thread::id{});
    EXPECT_FALSE(jobServerResult.protocolError);
    EXPECT_TRUE(jobServerResult.received);
    EXPECT_GT(jobServerResult.blockUs, 0U);

    EXPECT_EQ(jobClientResult.openStatus, IBCS_OK);
    EXPECT_EQ(jobClientResult.callStatus, IBCS_OK);
    EXPECT_EQ(jobClientResult.closeStatus, IBCS_OK);
    EXPECT_EQ(jobClientResult.replyLen, IBCS_CONCURRENCY_REPLY_BYTES);
    EXPECT_EQ(jobClientResult.replyToken, jobClientResult.token);
    EXPECT_EQ(jobClientResult.instance, IBCS_CONCURRENCY_INSTANCE);
    EXPECT_TRUE(jobClientResult.replyParsed);
    EXPECT_TRUE(jobClientResult.running);
    EXPECT_GT(jobClientResult.elapsedUs, 0U);

    EXPECT_EQ(resultSenderResult.openStatus, IBCS_OK);
    EXPECT_EQ(resultSenderResult.closeStatus, IBCS_OK);
    EXPECT_FALSE(resultSenderResult.sendFailed);
    EXPECT_FALSE(resultSenderResult.rebindFailed);
    EXPECT_EQ(resultSenderResult.batches.size(), IBCS_CONCURRENCY_ROUNDS);
    for (std::size_t index = 0U; index < resultSenderResult.batches.size();
         ++index)
    {
        const IBCS_CONCURRENCY_SENT_BATCH_T &batch =
            resultSenderResult.batches[index];
        EXPECT_EQ(batch.batch, static_cast<std::uint32_t>(index));
        EXPECT_EQ(batch.generation, static_cast<std::uint32_t>(index) + 1U);
        EXPECT_EQ(batch.statuses.size(), IBCS_CONCURRENCY_BATCH_FRAMES);
        for (IBCS_STATUS_E status : batch.statuses)
        {
            EXPECT_EQ(status, IBCS_OK);
        }
    }
    EXPECT_EQ(resultSenderResult.rebinds.size(), IBCS_CONCURRENCY_ROUNDS - 1U);
    for (std::size_t index = 0U; index < resultSenderResult.rebinds.size();
         ++index)
    {
        const IBCS_CONCURRENCY_REBIND_T &rebind =
            resultSenderResult.rebinds[index];
        EXPECT_EQ(rebind.round, static_cast<std::uint32_t>(index));
        EXPECT_EQ(rebind.closeStatus, IBCS_OK);
        EXPECT_EQ(rebind.openStatus, IBCS_OK);
        EXPECT_GE(rebind.attempts, 1U);
        EXPECT_LT(rebind.ioCount, rebind.attempts);
        EXPECT_FALSE(rebind.oldUri.empty());
        EXPECT_FALSE(rebind.newUri.empty());
        const std::uint16_t oldPort =
            ibcstest::parseLoopbackPort(rebind.oldUri.c_str());
        const std::uint16_t newPort =
            ibcstest::parseLoopbackPort(rebind.newUri.c_str());
        EXPECT_NE(oldPort, 0U);
        EXPECT_NE(newPort, 0U);
        EXPECT_EQ(rebind.addressChanged, oldPort != newPort);
        EXPECT_EQ(rebind.generation, static_cast<std::uint32_t>(index) + 2U);
        EXPECT_GE(rebind.rebindUs, rebind.closeUs);
    }

    EXPECT_EQ(resultReceiverResult.openStatus, IBCS_OK);
    EXPECT_EQ(resultReceiverResult.closeStatus, IBCS_OK);
    EXPECT_FALSE(resultReceiverResult.recvFailed);
    EXPECT_FALSE(resultReceiverResult.reopenFailed);
    EXPECT_EQ(resultReceiverResult.batches.size(), IBCS_CONCURRENCY_ROUNDS);
    for (std::size_t index = 0U; index < resultReceiverResult.batches.size();
         ++index)
    {
        const IBCS_CONCURRENCY_RECEIVED_BATCH_T &batch =
            resultReceiverResult.batches[index];
        EXPECT_EQ(batch.batch, static_cast<std::uint32_t>(index));
        EXPECT_EQ(batch.frames.size(), IBCS_CONCURRENCY_BATCH_FRAMES);
        EXPECT_EQ(batch.statuses.size(), IBCS_CONCURRENCY_BATCH_FRAMES);
        for (IBCS_STATUS_E status : batch.statuses)
        {
            EXPECT_EQ(status, IBCS_OK);
        }
        for (std::size_t frameIndex = 0U; frameIndex < batch.frames.size();
             ++frameIndex)
        {
            std::uint32_t frameBatch = 0U;
            std::uint32_t frameSequence = 0U;
            std::uint32_t frameGeneration = 0U;
            IBCS_CONCURRENCY_TOKEN_T frameToken = {};
            IBCS_CONCURRENCY_TOKEN_T frameInstance = {};
            const bool parsed = parseResultFrame(
                batch.frames[frameIndex], frameBatch, frameSequence,
                frameGeneration, frameToken, frameInstance);
            EXPECT_TRUE(parsed) << "batch " << index << " frame " << frameIndex;
            EXPECT_EQ(frameBatch, static_cast<std::uint32_t>(index));
            EXPECT_EQ(frameSequence, static_cast<std::uint32_t>(frameIndex));
            EXPECT_EQ(frameGeneration, static_cast<std::uint32_t>(index) + 1U);
            EXPECT_EQ(frameToken,
                      makeResultToken(static_cast<std::uint32_t>(index),
                                      static_cast<std::uint32_t>(frameIndex)));
            EXPECT_EQ(frameInstance, IBCS_CONCURRENCY_INSTANCE);
        }
    }
    EXPECT_EQ(resultReceiverResult.reopens.size(),
              IBCS_CONCURRENCY_ROUNDS - 1U);
    for (std::size_t index = 0U; index < resultReceiverResult.reopens.size();
         ++index)
    {
        const IBCS_CONCURRENCY_REOPEN_T &reopen =
            resultReceiverResult.reopens[index];
        EXPECT_EQ(reopen.round, static_cast<std::uint32_t>(index));
        EXPECT_FALSE(reopen.uri.empty());
        EXPECT_EQ(reopen.closeStatus, IBCS_OK);
        EXPECT_EQ(reopen.openStatus, IBCS_OK);
        EXPECT_GE(reopen.attempts, 1U);
        EXPECT_LT(reopen.ioCount, reopen.attempts);
        EXPECT_EQ(reopen.generation, static_cast<std::uint32_t>(index) + 2U);
        if (index < resultSenderResult.rebinds.size())
        {
            EXPECT_EQ(reopen.uri, resultSenderResult.rebinds[index].newUri);
            EXPECT_EQ(reopen.generation,
                      resultSenderResult.rebinds[index].generation);
        }
    }

    EXPECT_NE(jobClientResult.token, ctrl_reply);
    EXPECT_EQ(ctrl_reply, ctrl_token);
    EXPECT_NE(result_token, ctrl_reply);
    EXPECT_EQ(implicit_stops, 0U);

    expectOwnership(ctrlServerResult.handle, 1U, "ctrl_server");
    expectOwnership(ctrlClientResult.handle, 1U, "ctrl_client");
    expectOwnership(jobServerResult.handle, 1U, "job_server");
    expectOwnership(jobClientResult.handle, 1U, "job_client");
    expectOwnership(resultSenderResult.handle, IBCS_CONCURRENCY_ROUNDS,
                    "result_sender");
    expectOwnership(resultReceiverResult.handle, IBCS_CONCURRENCY_ROUNDS,
                    "result_receiver");
    /* Six handle owners and two concurrent callbacks are independent. */
    const std::array<std::thread::id, 8U> owners = {
        ctrlServerResult.worker,
        jobServerResult.worker,
        ctrlServerResult.handle.openThread,
        ctrlClientResult.handle.openThread,
        jobServerResult.handle.openThread,
        jobClientResult.handle.openThread,
        resultSenderResult.handle.openThread,
        resultReceiverResult.handle.openThread};
    const std::thread::id mainThread = std::this_thread::get_id();
    for (std::size_t i = 0U; i < owners.size(); ++i)
    {
        EXPECT_NE(owners[i], mainThread);
        for (std::size_t j = i + 1U; j < owners.size(); ++j)
        {
            EXPECT_NE(owners[i], owners[j]);
        }
    }

    const std::uint16_t initialResultPort =
        ibcstest::parseLoopbackPort(resultUri.c_str());
    const std::uint16_t finalResultPort =
        ibcstest::parseLoopbackPort(currentResultUri.c_str());
    EXPECT_NE(initialResultPort, 0U);
    EXPECT_NE(finalResultPort, 0U);
    std::cout << "[concurrency] channels ctrl=" << ctrlUri << " job=" << jobUri
              << " result_initial=" << resultUri
              << " result_final=" << currentResultUri
              << " result_initial_port=" << initialResultPort
              << " result_final_port=" << finalResultPort
              << " generation=" << resultGeneration << "\n";
    std::cout << "[concurrency] ctrl queries="
              << ctrlClientResult.queries.size()
              << " closed_window_queries=" << closedWindowQueries
              << " token=" << formatToken(ctrl_token)
              << " reply=" << formatToken(ctrl_reply)
              << " implicit_stops=" << implicit_stops << "\n";
    for (const IBCS_CONCURRENCY_CTRL_QUERY_T &query : ctrlClientResult.queries)
    {
        if (query.jobBlockedDuring && query.resultClosedDuring)
        {
            std::cout << "[concurrency] query seq=" << query.sequence
                      << " token=" << formatToken(query.token)
                      << " reply=" << formatToken(query.replyToken)
                      << " status=" << static_cast<std::int32_t>(query.status)
                      << " latency_us=" << query.elapsedUs
                      << " job_blocked=true result_closed=true\n";
        }
    }
    std::cout << "[concurrency] job token="
              << formatToken(jobClientResult.token)
              << " reply=" << formatToken(jobClientResult.replyToken)
              << " block_us=" << jobServerResult.blockUs
              << " call_us=" << jobClientResult.elapsedUs << " status="
              << static_cast<std::int32_t>(jobClientResult.callStatus) << "\n";
    for (std::size_t index = 0U; index < resultSenderResult.rebinds.size() &&
                                 index < resultReceiverResult.reopens.size();
         ++index)
    {
        const IBCS_CONCURRENCY_REBIND_T &senderRebind =
            resultSenderResult.rebinds[index];
        const IBCS_CONCURRENCY_REOPEN_T &receiverReopen =
            resultReceiverResult.reopens[index];
        std::cout << "[concurrency] result round=" << index
                  << " old_uri=" << senderRebind.oldUri
                  << " new_uri=" << senderRebind.newUri << " address_changed="
                  << (senderRebind.addressChanged ? "true" : "false")
                  << " sender_attempts=" << senderRebind.attempts
                  << " sender_io=" << senderRebind.ioCount
                  << " sender_close_us=" << senderRebind.closeUs
                  << " sender_rebind_us=" << senderRebind.rebindUs
                  << " receiver_uri=" << receiverReopen.uri
                  << " receiver_attempts=" << receiverReopen.attempts
                  << " receiver_io=" << receiverReopen.ioCount
                  << " receiver_close_us=" << receiverReopen.closeUs
                  << " receiver_reopen_us=" << receiverReopen.reopenUs
                  << " generation=" << senderRebind.generation
                  << " instance=" << formatToken(IBCS_CONCURRENCY_INSTANCE)
                  << "\n";
    }
    for (const IBCS_CONCURRENCY_RECEIVED_BATCH_T &batch :
         resultReceiverResult.batches)
    {
        std::cout << "[concurrency] batch=" << batch.batch
                  << " frames=" << batch.frames.size()
                  << " elapsed_us=" << batch.elapsedUs << " tokens=";
        bool first = true;
        for (const IBCS_CONCURRENCY_BYTES_T &frame : batch.frames)
        {
            std::uint32_t frameBatch = 0U;
            std::uint32_t frameSequence = 0U;
            std::uint32_t frameGeneration = 0U;
            IBCS_CONCURRENCY_TOKEN_T frameToken = {};
            IBCS_CONCURRENCY_TOKEN_T frameInstance = {};
            if (!first)
            {
                std::cout << ",";
            }
            if (parseResultFrame(frame, frameBatch, frameSequence,
                                 frameGeneration, frameToken, frameInstance))
            {
                std::cout << formatToken(frameToken);
            }
            else
            {
                std::cout << formatBytes(frame);
            }
            first = false;
        }
        std::cout << "\n";
    }
    std::cout << "[concurrency] owners ctrl_server="
              << threadNumber(ctrlServerResult.handle.openThread)
              << " ctrl_client="
              << threadNumber(ctrlClientResult.handle.openThread)
              << " job_server="
              << threadNumber(jobServerResult.handle.openThread)
              << " job_client="
              << threadNumber(jobClientResult.handle.openThread)
              << " result_sender="
              << threadNumber(resultSenderResult.handle.openThread)
              << " result_receiver="
              << threadNumber(resultReceiverResult.handle.openThread)
              << " main=" << threadNumber(mainThread) << "\n";
    std::cout << "[concurrency] result_token=" << formatToken(result_token)
              << " ctrl_reply=" << formatToken(ctrl_reply) << "\n";
}

/* Explicit IO on a busy loopback endpoint is retried with a bounded policy. */
TEST(Concurrency, RebindBusy)
{
    char text[IBCS_CONCURRENCY_ENDPOINT_CAPACITY] = {};
    std::uint16_t port = 0U;
    ASSERT_TRUE(ibcstest::allocateEndpointText(
        text, IBCS_CONCURRENCY_ENDPOINT_CAPACITY, port));
    ASSERT_NE(port, 0U);
    const std::string uri(text);

    IBCS_CHANNEL_T *first = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&first, &options), IBCS_OK);
    ASSERT_NE(first, nullptr);
    ASSERT_EQ(ibcsClose(&first), IBCS_OK);
    EXPECT_EQ(first, nullptr);

    /* Another listener acquires the fast-released port before the rebind. */
    IBCS_CHANNEL_T *blocker = nullptr;
    IBCS_STATUS_E blockerStatus = IBCS_IO;
    std::uint32_t blockerAttempts = 0U;
    for (std::uint32_t attempt = 0U; attempt < IBCS_CONCURRENCY_REBIND_ATTEMPTS;
         ++attempt)
    {
        blockerAttempts = attempt + 1U;
        const IBCS_CONFIG_T options2 = {IBCS_STREAM_TX, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        blockerStatus = ibcsOpen(&blocker, &options2);
        if (IBCS_OK == blockerStatus)
        {
            break;
        }
        if (IBCS_IO != blockerStatus)
        {
            break;
        }
        sleepBackoff();
    }
    ASSERT_EQ(blockerStatus, IBCS_OK);
    ASSERT_NE(blocker, nullptr);

    IBCS_CHANNEL_T *blocked = nullptr;
    const IBCS_CONFIG_T options3 = {IBCS_STREAM_TX, uri.c_str(),
                                    IBCS_QUEUE_POLICY_DEFAULT, 0U};
    const IBCS_STATUS_E busyStatus = ibcsOpen(&blocked, &options3);
    EXPECT_EQ(busyStatus, IBCS_IO);
    EXPECT_EQ(blocked, nullptr);
    ASSERT_EQ(ibcsClose(&blocker), IBCS_OK);
    EXPECT_EQ(blocker, nullptr);

    /* Once the port is released a bounded retry reopens the same address. */
    IBCS_CHANNEL_T *rebound = nullptr;
    IBCS_STATUS_E retryStatus = IBCS_IO;
    std::uint32_t retryAttempts = 0U;
    std::uint32_t retryIoCount = 0U;
    const std::uint64_t startUs = nowUs();
    for (std::uint32_t attempt = 0U; attempt < IBCS_CONCURRENCY_REBIND_ATTEMPTS;
         ++attempt)
    {
        retryAttempts = attempt + 1U;
        const IBCS_CONFIG_T options4 = {IBCS_STREAM_TX, uri.c_str(),
                                        IBCS_QUEUE_POLICY_DEFAULT, 0U};
        retryStatus = ibcsOpen(&rebound, &options4);
        if (IBCS_OK == retryStatus)
        {
            break;
        }
        if (IBCS_IO != retryStatus)
        {
            break;
        }
        ++retryIoCount;
        sleepBackoff();
    }
    const std::uint64_t elapsedUs = nowUs() - startUs;
    EXPECT_EQ(retryStatus, IBCS_OK);
    ASSERT_NE(rebound, nullptr);
    EXPECT_LE(retryAttempts, IBCS_CONCURRENCY_REBIND_ATTEMPTS);
    EXPECT_LT(retryIoCount, retryAttempts);
    EXPECT_EQ(ibcsClose(&rebound), IBCS_OK);
    EXPECT_EQ(rebound, nullptr);

    std::cout << "[concurrency] rebind_busy uri=" << uri << " port=" << port
              << " blocker_attempts=" << blockerAttempts
              << " busy_status=" << static_cast<std::int32_t>(busyStatus)
              << " retry_attempts=" << retryAttempts
              << " retry_io=" << retryIoCount << " retry_us=" << elapsedUs
              << "\n";
}
