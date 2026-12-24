/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        stream.cpp
 * Author:      IBCS Team
 * Description: Contract tests for public single-frame stream transfer.
 * History:     2026-12-23  T008  initial stream contract tests.
 **********************************************************************/
/*
 * Tests consume only the public C header and shared library to validate
 * stream direction, zero-length messages, embedded zero bytes, length
 * limits, immediate timeouts, capacity errors and threaded transfer.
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
constexpr std::uint32_t IBCS_TEST_PORT_ATTEMPTS = 16U;
/* Finite send and receive budget for local loopback transfer tests. */
constexpr std::uint32_t IBCS_TEST_TIMEOUT_MS = 2000U;
/* Short positive budget for unconnected send coverage. */
constexpr std::uint32_t IBCS_TEST_SHORT_TIMEOUT_MS = 20U;
/* Sentinel byte used to verify untouched output storage. */
constexpr std::uint8_t IBCS_TEST_SENTINEL = 0xA5U;
/* Dedicated sender and receiver threads in one stream exchange. */
constexpr std::uint32_t IBCS_TEST_STREAM_THREADS = 2U;
/* Length of the payload with an embedded zero byte: 41 00 FF 42. */
constexpr std::uint32_t IBCS_TEST_PAYLOAD_LEN = 4U;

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
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_PORT_ATTEMPTS;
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
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    status = ibcsOpen(&rx, &options);
    if (IBCS_OK != status)
    {
        static_cast<void>(ibcsClose(&tx));
        return status;
    }
    return IBCS_OK;
}

/*
 * Function Name:    closePair
 * Input:            tx - opened sender handle;
 *                   rx - opened receiver handle.
 * Output:           tx - set to NULL after close;
 *                   rx - set to NULL after close.
 * Returns:          none
 * Description:      Close the receiver and then the sender with checks.
 */
void closePair(IBCS_CHANNEL_T *&tx, IBCS_CHANNEL_T *&rx)
{
    EXPECT_EQ(ibcsClose(&rx), IBCS_OK);
    EXPECT_EQ(rx, nullptr);
    EXPECT_EQ(ibcsClose(&tx), IBCS_OK);
    EXPECT_EQ(tx, nullptr);
}

/*
 * Shared ready state for two exclusive channel threads. The receiver
 * reports its empty receive check before the sender may transmit, so no
 * fixed sleep is needed.
 */
struct IBCS_STREAM_SYNC_T
{
    std::mutex mutex;             /* Guards the fields below. */
    std::condition_variable cond; /* Wakes both thread stages. */
    std::uint32_t openCount = 0U; /* Number of threads reporting open. */
    bool openFailed = false;      /* True when either open failed. */
    bool emptyChecked = false;    /* True after the empty receive check. */

    /*
     * Function Name:    reportOpen
     * Input:            ok - true when the caller opened its channel.
     * Output:           openCount and openFailed updated.
     * Returns:          none
     * Description:      Record one thread open result and wake waiters.
     */
    void reportOpen(bool ok)
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            if (!ok)
            {
                openFailed = true;
            }
            ++openCount;
        }
        cond.notify_all();
    }

    /*
     * Function Name:    waitBothOpen
     * Input:            none
     * Output:           none
     * Returns:          True when both threads opened their channels.
     * Description:      Wait until both threads reported an open result.
     */
    bool waitBothOpen()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock,
                  [this]() { return openCount >= IBCS_TEST_STREAM_THREADS; });
        return !openFailed;
    }

    /*
     * Function Name:    reportEmptyChecked
     * Input:            none
     * Output:           emptyChecked set to true.
     * Returns:          none
     * Description:      Tell the sender that the empty receive completed.
     */
    void reportEmptyChecked()
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            emptyChecked = true;
        }
        cond.notify_all();
    }

    /*
     * Function Name:    waitEmptyChecked
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Wait until the receiver performed the empty check.
     */
    void waitEmptyChecked()
    {
        std::unique_lock<std::mutex> lock(mutex);
        cond.wait(lock, [this]() { return emptyChecked; });
    }
};

/* Recorded outcomes of the exclusive sender thread. */
struct IBCS_STREAM_SENDER_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;       /* Sender channel open. */
    IBCS_STATUS_E firstSendStatus = IBCS_IO;  /* Payload send result. */
    IBCS_STATUS_E secondSendStatus = IBCS_IO; /* Empty frame send result. */
    IBCS_STATUS_E closeStatus = IBCS_IO;      /* Sender channel close. */
};

/* Recorded outcomes of the exclusive receiver thread. */
struct IBCS_STREAM_RECEIVER_RESULT_T
{
    IBCS_STATUS_E openStatus = IBCS_IO;  /* Receiver channel open. */
    IBCS_STATUS_E emptyStatus = IBCS_IO; /* Empty immediate receive. */
    std::uint32_t emptyLen =             /* Length after empty receive. */
        std::numeric_limits<std::uint32_t>::max();
    IBCS_STATUS_E firstRecvStatus = IBCS_IO;      /* Payload receive result. */
    std::uint32_t firstLen = 0U;                  /* Received payload length. */
    std::array<std::uint8_t, 8U> firstBytes = {}; /* Payload storage. */
    IBCS_STATUS_E secondRecvStatus = IBCS_IO;     /* Empty frame receive. */
    std::uint32_t secondLen =                     /* Empty frame length slot. */
        std::numeric_limits<std::uint32_t>::max();
    IBCS_STATUS_E closeStatus = IBCS_IO; /* Receiver channel close. */
};

/*
 * Function Name:    senderThread
 * Input:            uri - loopback endpoint text shared by the pair;
 *                   sync - ready synchronizer between the two threads.
 * Output:           result - recorded open, send and close statuses.
 * Returns:          none
 * Description:      Open a STREAM_TX handle in this thread, wait until the
 *                   receiver finished its empty check, send the embedded
 *                   zero payload and one empty frame, then close.
 */
void senderThread(const std::string &uri, IBCS_STREAM_SYNC_T &sync,
                  IBCS_STREAM_SENDER_RESULT_T &result)
{
    IBCS_CHANNEL_T *tx = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_TX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    result.openStatus = ibcsOpen(&tx, &options);
    sync.reportOpen(IBCS_OK == result.openStatus);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }
    if (!sync.waitBothOpen())
    {
        result.closeStatus = ibcsClose(&tx);
        return;
    }
    sync.waitEmptyChecked();

    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const IBCS_INPUT_T inputView = {
        payload, static_cast<std::uint32_t>(sizeof(payload))};
    result.firstSendStatus = ibcsSend(tx, &inputView, IBCS_TEST_TIMEOUT_MS);
    const IBCS_INPUT_T inputView2 = {nullptr, 0U};
    result.secondSendStatus = ibcsSend(tx, &inputView2, IBCS_TEST_TIMEOUT_MS);
    result.closeStatus = ibcsClose(&tx);
}

/*
 * Function Name:    receiverThread
 * Input:            uri - loopback endpoint text shared by the pair;
 *                   sync - ready synchronizer between the two threads.
 * Output:           result - recorded open, receive and close statuses.
 * Returns:          none
 * Description:      Open a STREAM_RX handle in this thread, check that an
 *                   immediate receive times out while no data exists, then
 *                   receive the payload and an empty frame before closing.
 */
void receiverThread(const std::string &uri, IBCS_STREAM_SYNC_T &sync,
                    IBCS_STREAM_RECEIVER_RESULT_T &result)
{
    IBCS_CHANNEL_T *rx = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    result.openStatus = ibcsOpen(&rx, &options);
    sync.reportOpen(IBCS_OK == result.openStatus);
    if (IBCS_OK != result.openStatus)
    {
        return;
    }
    if (!sync.waitBothOpen())
    {
        result.closeStatus = ibcsClose(&rx);
        return;
    }

    /* No sender may transmit before this immediate empty check completes. */
    IBCS_OUTPUT_T outputView = {nullptr, 0U, result.emptyLen};
    result.emptyStatus = ibcsRecv(rx, &outputView, 0U);
    result.emptyLen = outputView.len;
    sync.reportEmptyChecked();

    result.firstBytes.fill(IBCS_TEST_SENTINEL);
    IBCS_OUTPUT_T outputView2 = {
        result.firstBytes.data(),
        static_cast<std::uint32_t>(result.firstBytes.size()), result.firstLen};
    result.firstRecvStatus = ibcsRecv(rx, &outputView2, IBCS_TEST_TIMEOUT_MS);
    result.firstLen = outputView2.len;
    IBCS_OUTPUT_T outputView3 = {nullptr, 0U, result.secondLen};
    result.secondRecvStatus = ibcsRecv(rx, &outputView3, IBCS_TEST_TIMEOUT_MS);
    result.secondLen = outputView3.len;
    result.closeStatus = ibcsClose(&rx);
}

/*
 * Function Name:    runThreadedAttempt
 * Input:            uri - endpoint text for one transfer attempt.
 * Output:           senderResult - sender thread outcomes;
 *                   receiverResult - receiver thread outcomes.
 * Returns:          True when both channels opened successfully.
 * Description:      Run sender and receiver in two dedicated threads, each
 *                   owning its channel from open to close.
 */
bool runThreadedAttempt(const std::string &uri,
                        IBCS_STREAM_SENDER_RESULT_T &senderResult,
                        IBCS_STREAM_RECEIVER_RESULT_T &receiverResult)
{
    IBCS_STREAM_SYNC_T sync{};
    std::thread sender([&uri, &sync, &senderResult]() {
        senderThread(uri, sync, senderResult);
    });
    std::thread receiver([&uri, &sync, &receiverResult]() {
        receiverThread(uri, sync, receiverResult);
    });
    sender.join();
    receiver.join();
    return (IBCS_OK == senderResult.openStatus) &&
           (IBCS_OK == receiverResult.openStatus);
}
}  // namespace

/* Zero-length messages succeed and report length zero on both sides. */
TEST(Stream, Empty)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);
    ASSERT_NE(rx, nullptr);

    const std::uint32_t ms = IBCS_TEST_TIMEOUT_MS;
    std::uint32_t receivedLen = 123U;
    const IBCS_INPUT_T inputView = {nullptr, 0U};
    EXPECT_EQ(ibcsSend(tx, &inputView, ms), IBCS_OK);
    IBCS_OUTPUT_T outputView = {nullptr, 0U, receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, ms), IBCS_OK);
    receivedLen = outputView.len;
    EXPECT_EQ(receivedLen, 0U);

    closePair(tx, rx);
}

/* An unconnected immediate send times out and keeps the sender usable. */
TEST(Stream, UnconnectedSend)
{
    IBCS_CHANNEL_T *tx = nullptr;
    std::string uri;
    ASSERT_EQ(openFresh(IBCS_STREAM_TX, tx, uri), IBCS_OK);
    ASSERT_NE(tx, nullptr);

    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    const IBCS_INPUT_T inputView = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView, 0U), IBCS_TIMEOUT);
    const IBCS_INPUT_T inputView2 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView2, IBCS_TEST_SHORT_TIMEOUT_MS),
              IBCS_TIMEOUT);

    /* A later peer only receives the new message, not timed-out ones. */
    IBCS_CHANNEL_T *rx = nullptr;
    const IBCS_CONFIG_T options = {IBCS_STREAM_RX, uri.c_str(),
                                   IBCS_QUEUE_POLICY_DEFAULT, 0U};
    ASSERT_EQ(ibcsOpen(&rx, &options), IBCS_OK);
    ASSERT_NE(rx, nullptr);
    const IBCS_INPUT_T inputView3 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView3, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    std::uint8_t received[8] = {};
    std::uint32_t receivedLen = 0U;
    IBCS_OUTPUT_T outputView = {received, sizeof(received), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView.len;
    EXPECT_EQ(receivedLen, payloadSize);
    EXPECT_TRUE(std::equal(std::begin(payload), std::end(payload),
                           std::begin(received)));
    EXPECT_EQ(received[4], 0U);

    closePair(tx, rx);
}

/* Immediate receive without data times out first, then gets the payload. */
TEST(Stream, ImmediateRecvThenPayload)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);

    std::uint8_t buffer[8];
    std::fill(std::begin(buffer), std::end(buffer), IBCS_TEST_SENTINEL);
    std::uint32_t receivedLen = 77U;
    IBCS_OUTPUT_T outputView = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, 0U), IBCS_TIMEOUT);
    receivedLen = outputView.len;
    EXPECT_EQ(receivedLen, 0U);
    EXPECT_TRUE(std::all_of(
        std::begin(buffer), std::end(buffer),
        [](std::uint8_t value) { return IBCS_TEST_SENTINEL == value; }));

    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    const IBCS_INPUT_T inputView = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = 77U;
    IBCS_OUTPUT_T outputView2 = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView2.len;
    EXPECT_EQ(receivedLen, payloadSize);
    EXPECT_EQ(buffer[0], 0x41U);
    EXPECT_EQ(buffer[1], 0x00U);
    EXPECT_EQ(buffer[2], 0xFFU);
    EXPECT_EQ(buffer[3], 0x42U);
    EXPECT_EQ(buffer[4], IBCS_TEST_SENTINEL);

    closePair(tx, rx);
}

/* Zero-length, single-byte, embedded-zero and long payloads round-trip. */
TEST(Stream, PayloadLengths)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);

    std::vector<std::uint8_t> longPayload(256U);
    for (std::size_t i = 0U; i < longPayload.size(); ++i)
    {
        longPayload[i] = static_cast<std::uint8_t>(i & 0xFFU);
    }
    const std::vector<std::vector<std::uint8_t>> payloads = {
        std::vector<std::uint8_t>{}, std::vector<std::uint8_t>{0x00U},
        std::vector<std::uint8_t>{0x41U, 0x00U, 0xFFU, 0x42U},
        std::vector<std::uint8_t>{0x01U, 0x02U, 0x00U, 0x04U, 0x00U, 0x06U},
        longPayload};

    for (const std::vector<std::uint8_t> &payload : payloads)
    {
        const void *data = payload.empty() ? nullptr : payload.data();
        const std::uint32_t size = static_cast<std::uint32_t>(payload.size());
        const IBCS_INPUT_T inputView = {data, size};
        EXPECT_EQ(ibcsSend(tx, &inputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
        std::array<std::uint8_t, 300U> buffer;
        buffer.fill(IBCS_TEST_SENTINEL);
        std::uint32_t receivedLen = 999U;
        IBCS_OUTPUT_T outputView = {buffer.data(),
                                    static_cast<std::uint32_t>(buffer.size()),
                                    receivedLen};
        EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
        receivedLen = outputView.len;
        EXPECT_EQ(receivedLen, size);
        EXPECT_TRUE(std::equal(payload.begin(), payload.end(), buffer.begin()));
        if (size < static_cast<std::uint32_t>(buffer.size()))
        {
            EXPECT_EQ(buffer[size], IBCS_TEST_SENTINEL);
        }
    }

    /* A non-null pointer with zero length is also a zero-length frame. */
    const std::uint8_t dummy = 0x55U;
    const IBCS_INPUT_T inputView2 = {&dummy, 0U};
    EXPECT_EQ(ibcsSend(tx, &inputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    std::array<std::uint8_t, 4U> buffer;
    buffer.fill(IBCS_TEST_SENTINEL);
    std::uint32_t receivedLen = 999U;
    IBCS_OUTPUT_T outputView2 = {
        buffer.data(), static_cast<std::uint32_t>(buffer.size()), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView2.len;
    EXPECT_EQ(receivedLen, 0U);
    EXPECT_TRUE(std::all_of(
        buffer.begin(), buffer.end(),
        [](std::uint8_t value) { return IBCS_TEST_SENTINEL == value; }));

    closePair(tx, rx);
}

/* Capacity shortage consumes the whole frame and leaves later reads intact. */
TEST(Stream, TooSmallConsumes)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);

    const std::uint8_t payload[] = {0x10U, 0x00U, 0x20U, 0x30U, 0x40U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    std::uint8_t buffer[4];
    std::fill(std::begin(buffer), std::end(buffer), IBCS_TEST_SENTINEL);

    /* Capacity one byte short reports the required length, keeps data. */
    const IBCS_INPUT_T inputView = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    std::uint32_t receivedLen = 999U;
    IBCS_OUTPUT_T outputView = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_TOO_SMALL);
    receivedLen = outputView.len;
    EXPECT_EQ(receivedLen, payloadSize);
    EXPECT_TRUE(std::all_of(
        std::begin(buffer), std::end(buffer),
        [](std::uint8_t value) { return IBCS_TEST_SENTINEL == value; }));

    /* The oversized frame was consumed; the next immediate read times out. */
    receivedLen = 888U;
    IBCS_OUTPUT_T outputView2 = {nullptr, 0U, receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_TIMEOUT);
    receivedLen = outputView2.len;
    EXPECT_EQ(receivedLen, 0U);

    /* Later stream messages are delivered normally after TOO_SMALL. */
    const std::uint8_t next[] = {0x51U, 0x00U, 0x52U};
    const std::uint32_t nextSize = static_cast<std::uint32_t>(sizeof(next));
    const IBCS_INPUT_T inputView2 = {next, nextSize};
    EXPECT_EQ(ibcsSend(tx, &inputView2, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    std::uint8_t exact[3] = {};
    receivedLen = 777U;
    IBCS_OUTPUT_T outputView3 = {exact, sizeof(exact), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView3, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView3.len;
    EXPECT_EQ(receivedLen, nextSize);
    EXPECT_EQ(exact[0], 0x51U);
    EXPECT_EQ(exact[1], 0x00U);
    EXPECT_EQ(exact[2], 0x52U);

    /* Zero capacity still consumes a frame and reports the needed size. */
    const IBCS_INPUT_T inputView3 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView3, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = 666U;
    IBCS_OUTPUT_T outputView4 = {nullptr, 0U, receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView4, IBCS_TEST_TIMEOUT_MS), IBCS_TOO_SMALL);
    receivedLen = outputView4.len;
    EXPECT_EQ(receivedLen, payloadSize);

    /* A zero-capacity receive consumes an empty frame successfully. */
    const IBCS_INPUT_T inputView4 = {nullptr, 0U};
    EXPECT_EQ(ibcsSend(tx, &inputView4, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = 555U;
    IBCS_OUTPUT_T outputView5 = {nullptr, 0U, receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView5, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView5.len;
    EXPECT_EQ(receivedLen, 0U);

    closePair(tx, rx);
}

/* Wrong directions, invalid arguments and local limits do not submit. */
TEST(Stream, DirectionAndLimits)
{
    IBCS_CHANNEL_T *tx = nullptr;
    IBCS_CHANNEL_T *rx = nullptr;
    std::string uri;
    ASSERT_EQ(openPair(tx, rx, uri), IBCS_OK);

    const std::uint8_t payload[] = {0x41U, 0x00U, 0xFFU, 0x42U};
    const std::uint32_t payloadSize =
        static_cast<std::uint32_t>(sizeof(payload));
    std::uint8_t buffer[8] = {};
    std::uint32_t receivedLen = 555U;

    /* Stream direction is strict and returns STATE without touching data. */
    const IBCS_INPUT_T inputView = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(rx, &inputView, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);
    IBCS_OUTPUT_T outputView = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(tx, &outputView, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);
    receivedLen = outputView.len;
    EXPECT_EQ(receivedLen, 0U);

    /* No message was submitted by the rejected calls. */
    receivedLen = 444U;
    IBCS_OUTPUT_T outputView2 = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView2, 0U), IBCS_TIMEOUT);
    receivedLen = outputView2.len;
    EXPECT_EQ(receivedLen, 0U);

    /* Null channel, null payload with bytes and null length are invalid. */
    const IBCS_INPUT_T inputView2 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(nullptr, &inputView2, IBCS_TEST_TIMEOUT_MS),
              IBCS_INVALID);
    const IBCS_INPUT_T inputView3 = {nullptr, 1U};
    EXPECT_EQ(ibcsSend(tx, &inputView3, IBCS_TEST_TIMEOUT_MS), IBCS_INVALID);
    IBCS_OUTPUT_T outputView3 = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(nullptr, &outputView3, IBCS_TEST_TIMEOUT_MS),
              IBCS_INVALID);
    receivedLen = outputView3.len;
    EXPECT_EQ(ibcsRecv(rx, nullptr, IBCS_TEST_TIMEOUT_MS), IBCS_INVALID);
    receivedLen = 333U;
    IBCS_OUTPUT_T outputView4 = {nullptr, 1U, receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView4, IBCS_TEST_TIMEOUT_MS), IBCS_INVALID);
    receivedLen = outputView4.len;
    EXPECT_EQ(receivedLen, 0U);

    /* Length M+1 is rejected locally before any data is read. */
    const std::uint32_t overLimit =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES) + 1U;
    std::vector<std::uint8_t> overLimitBuffer(overLimit, 0U);
    const IBCS_INPUT_T inputView4 = {overLimitBuffer.data(), overLimit};
    EXPECT_EQ(ibcsSend(tx, &inputView4, IBCS_TEST_TIMEOUT_MS), IBCS_LIMIT);
    /* Direction is checked before the length limit for receive-only role. */
    const IBCS_INPUT_T inputView5 = {overLimitBuffer.data(), overLimit};
    EXPECT_EQ(ibcsSend(rx, &inputView5, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);

    /* Rejected calls submitted nothing; the next valid message arrives. */
    const IBCS_INPUT_T inputView6 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(tx, &inputView6, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = 222U;
    IBCS_OUTPUT_T outputView5 = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(rx, &outputView5, IBCS_TEST_TIMEOUT_MS), IBCS_OK);
    receivedLen = outputView5.len;
    EXPECT_EQ(receivedLen, payloadSize);
    EXPECT_TRUE(
        std::equal(std::begin(payload), std::end(payload), std::begin(buffer)));

    /* RPC client and unanswered server reject stream operations. */
    IBCS_CHANNEL_T *client = nullptr;
    std::string clientUri;
    ASSERT_EQ(openFresh(IBCS_RPC_CLIENT, client, clientUri), IBCS_OK);
    const IBCS_INPUT_T inputView7 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(client, &inputView7, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);
    IBCS_OUTPUT_T outputView6 = {buffer, sizeof(buffer), receivedLen};
    EXPECT_EQ(ibcsRecv(client, &outputView6, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);
    receivedLen = outputView6.len;
    EXPECT_EQ(ibcsClose(&client), IBCS_OK);
    EXPECT_EQ(client, nullptr);

    IBCS_CHANNEL_T *server = nullptr;
    std::string serverUri;
    ASSERT_EQ(openFresh(IBCS_RPC_SERVER, server, serverUri), IBCS_OK);
    /* Sending before receiving a request is an illegal server order. */
    const IBCS_INPUT_T inputView8 = {payload, payloadSize};
    EXPECT_EQ(ibcsSend(server, &inputView8, IBCS_TEST_TIMEOUT_MS), IBCS_STATE);
    EXPECT_EQ(ibcsClose(&server), IBCS_OK);
    EXPECT_EQ(server, nullptr);

    closePair(tx, rx);
}

/* Exclusive threads exchange an immediate timeout then payloads in order. */
TEST(Stream, ThreadedExchange)
{
    IBCS_STREAM_SENDER_RESULT_T senderResult{};
    IBCS_STREAM_RECEIVER_RESULT_T receiverResult{};
    bool opened = false;
    for (std::uint32_t attempt = 0U; attempt < IBCS_TEST_PORT_ATTEMPTS;
         ++attempt)
    {
        const std::string uri = allocateLoopbackEndpoint();
        if (uri.empty())
        {
            continue;
        }
        senderResult = IBCS_STREAM_SENDER_RESULT_T{};
        receiverResult = IBCS_STREAM_RECEIVER_RESULT_T{};
        opened = runThreadedAttempt(uri, senderResult, receiverResult);
        if (opened)
        {
            break;
        }
        if ((IBCS_IO != senderResult.openStatus) &&
            (IBCS_IO != receiverResult.openStatus))
        {
            break;
        }
    }
    ASSERT_TRUE(opened);
    EXPECT_EQ(senderResult.openStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.openStatus, IBCS_OK);

    /* The receiver checked an empty non-blocking attempt before any send. */
    EXPECT_EQ(receiverResult.emptyStatus, IBCS_TIMEOUT);
    EXPECT_EQ(receiverResult.emptyLen, 0U);

    /* Payload 41 00 FF 42 arrives intact; trailing storage stays sentinel. */
    EXPECT_EQ(senderResult.firstSendStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.firstRecvStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.firstLen, IBCS_TEST_PAYLOAD_LEN);
    EXPECT_EQ(receiverResult.firstBytes[0], 0x41U);
    EXPECT_EQ(receiverResult.firstBytes[1], 0x00U);
    EXPECT_EQ(receiverResult.firstBytes[2], 0xFFU);
    EXPECT_EQ(receiverResult.firstBytes[3], 0x42U);
    EXPECT_EQ(receiverResult.firstBytes[4], IBCS_TEST_SENTINEL);

    /* The following zero-length frame arrives as OK with length zero. */
    EXPECT_EQ(senderResult.secondSendStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.secondRecvStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.secondLen, 0U);

    EXPECT_EQ(senderResult.closeStatus, IBCS_OK);
    EXPECT_EQ(receiverResult.closeStatus, IBCS_OK);
}
