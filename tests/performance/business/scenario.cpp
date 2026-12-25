/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * Subsystem: IBCS host performance tests
 * Author: IBCS Team
 * History: 2026-12-25 T504 host/card workload probe
 **********************************************************************/
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ibcs.h"

namespace
{
using Tick = std::int64_t;
using Count = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;
using Clock = std::chrono::steady_clock;
using Nanoseconds = std::chrono::nanoseconds;
constexpr Tick PERF_SECOND = 1000000000LL;
constexpr Count PERF_TIMEOUT = 4000U;
constexpr Count PERF_FILL = 0x35U;

/* Native Linux AArch64 / x86-64 little endian test peers only. */
struct PERF_WORKLOAD_T
{
    std::string address;
    Count port, seconds, hz, bytes, job, pause, depth;
    bool sharedClock;
    std::atomic<Tick> start{0};
    std::atomic<bool> finished{false};
    Count jobRate() const
    {
        return job == 64U ? 5U : 30U;
    }
};

/* Both roles fail closed on an unexpected length, sequence or status. */
void require(bool ok, const char *where)
{
    if (!ok)
    {
        std::cerr << where << std::endl;
        _exit(1);
    }
}
void checked(IBCS_STATUS_E code, const char *where)
{
    if (code != IBCS_OK)
    {
        std::cerr << where << " status=" << code << std::endl;
        _exit(1);
    }
}
Tick now()
{
    return std::chrono::duration_cast<Nanoseconds>(
               Clock::now().time_since_epoch())
        .count();
}
void until(Tick when)
{
    std::this_thread::sleep_until(Clock::time_point(Nanoseconds(when)));
}

/* The public handles stay on their creating thread until close. */
IBCS_CHANNEL_T *openChannel(const PERF_WORKLOAD_T &test, Count offset,
                            IBCS_ROLE_E role)
{
    std::string endpoint =
        "tcp://" + test.address + ":" + std::to_string(test.port + offset);
    IBCS_CONFIG_T cfg{};
    cfg.endpoint = endpoint.c_str();
    cfg.role = role;
    if (role == IBCS_STREAM_RX && test.depth)
    {
        cfg.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
        cfg.queueDepth = test.depth;
    }
    IBCS_CHANNEL_T *handle = nullptr;
    checked(ibcsOpen(&handle, &cfg), "business open");
    return handle;
}

/* Every channel reports one line after the last timed operation. */
struct PERF_SERIES_T
{
    std::vector<Tick> values;
    Count late = 0;
    explicit PERF_SERIES_T(Count limit)
    {
        values.reserve(limit);
    }
    void record(Tick elapsed, Count rate)
    {
        require(elapsed >= 0, "negative duration");
        values.push_back(elapsed);
        if (elapsed > PERF_SECOND / rate)
        {
            ++late;
        }
    }
    void emit(const char *label)
    {
        require(!values.empty(), "empty series");
        std::sort(values.begin(), values.end());
        std::ostringstream out;
        out << label << " n=" << values.size() << " late=" << late;
        for (auto rank : {50U, 95U, 99U, 100U})
        {
            const auto index = (rank * values.size() + 99U) / 100U - 1U;
            out << " p" << rank << "_us=" << values[index] / 1000.0;
        }
        out << "\n";
        const auto line = out.str();
        require(write(STDOUT_FILENO, line.data(), line.size()) ==
                    static_cast<ssize_t>(line.size()),
                "metrics");
    }
};

/* Use an independent handshake so Stream never races discovery and both
 * peers use identical profiles. Offset 3 is outside the measured channels. */
using Handshake = std::array<Count, 8>;
Handshake message(const PERF_WORKLOAD_T &test, Count phase)
{
    return {phase,    test.seconds, test.hz,    test.bytes,
            test.job, test.pause,   test.depth, test.sharedClock ? 1U : 0U};
}
IBCS_STATUS_E handshake(const IBCS_INPUT_T *in, IBCS_OUTPUT_T *out, void *user)
{
    auto &test = *static_cast<PERF_WORKLOAD_T *>(user);
    Handshake msg{};
    if (in->len != sizeof(msg) || out->capacity < sizeof(msg))
    {
        return IBCS_INVALID;
    }
    std::memcpy(msg.data(), in->data, sizeof(msg));
    if (msg != message(test, msg[0]))
    {
        return IBCS_INVALID;
    }
    if (1U == msg[0] && !test.start.load())
    {
        test.start = now() + 1250000000LL;
    }
    else if (2U == msg[0] && test.start.load())
    {
        test.finished = true;
    }
    else
    {
        return IBCS_INVALID;
    }
    std::memcpy(out->data, msg.data(), sizeof(msg));
    out->len = sizeof(msg);
    return IBCS_OK;
}
void sync(IBCS_CHANNEL_T *link, const PERF_WORKLOAD_T &test, Count phase)
{
    Handshake msg = message(test, phase), answer{};
    IBCS_INPUT_T in{msg.data(), sizeof(msg)};
    IBCS_OUTPUT_T out{answer.data(), sizeof(answer), 0};
    checked(ibcsCall(link, &in, &out, PERF_TIMEOUT), "handshake");
    require(out.len == sizeof(msg) && answer == msg, "case mismatch");
}

/* Timed callbacks do no inference. Localization returns a synthetic 4 KiB
 * result carrying the original request identifier in its first bytes. */
IBCS_STATUS_E echo(const IBCS_INPUT_T *in, IBCS_OUTPUT_T *out, void *user)
{
    const Count size = *static_cast<const Count *>(user);
    const Count reply = size == 32U ? 32U : 4096U;
    if (in->len != size || out->capacity < reply)
    {
        return IBCS_INVALID;
    }
    std::memcpy(out->data, in->data, std::min(size, reply));
    if (size < reply)
    {
        std::memset(static_cast<std::uint8_t *>(out->data) + size, PERF_FILL,
                    reply - size);
    }
    out->len = reply;
    return IBCS_OK;
}
IBCS_CHANNEL_T *serve(const PERF_WORKLOAD_T &test, Count offset,
                      IBCS_REQUEST_HANDLER_T handler, void *context)
{
    auto *link = openChannel(test, offset, IBCS_RPC_SERVER);
    checked(ibcsSetRequestHandler(link, handler, context), "handler");
    checked(ibcsStartServer(link), "start");
    return link;
}

/* Start each sample at the scheduled time, recording scheduling jitter
 * independently from time spent in the communication library. */
void requests(const PERF_WORKLOAD_T &test, Count offset, Count hz, Count size,
              Tick start)
{
    auto *link = openChannel(test, offset, IBCS_RPC_CLIENT);
    Count reply = offset == 1U ? 32U : 4096U;
    Buffer bytes(size, PERF_FILL), result(reply);
    IBCS_INPUT_T in{bytes.data(), size};
    IBCS_OUTPUT_T out{result.data(), reply, 0};
    PERF_SERIES_T samples(hz * test.seconds), jitter(hz * test.seconds);
    const Tick end = hz * test.seconds;
    for (Tick seq = -static_cast<Tick>(hz); seq < end; ++seq)
    {
        const Tick due = start + seq * PERF_SECOND / hz;
        until(due);
        std::memcpy(bytes.data(), &seq, sizeof(seq));
        const Tick begin = now();
        checked(ibcsCall(link, &in, &out, PERF_TIMEOUT), "business call");
        const Tick elapsed = now() - begin;
        require(out.len == reply &&
                    !std::memcmp(bytes.data(), result.data(),
                                 std::min(size, reply)) &&
                    result.back() == PERF_FILL,
                "wrong reply");
        if (seq >= 0)
        {
            samples.record(elapsed, hz);
            jitter.record(begin - due, hz);
        }
    }
    samples.emit(offset == 1U ? "CTRL" : "JOB");
    jitter.emit(offset == 1U ? "CTRL_WAKE" : "JOB_WAKE");
    checked(ibcsClose(&link), "RPC close");
}

/* Card sends observations while two RPC callbacks handle concurrent work. */
void produce(const PERF_WORKLOAD_T &test, IBCS_CHANNEL_T *link)
{
    Buffer bytes(test.bytes, PERF_FILL);
    IBCS_INPUT_T in{bytes.data(), test.bytes};
    PERF_SERIES_T jitter(test.hz * test.seconds);
    const Tick end = test.hz * test.seconds;
    for (Tick seq = -static_cast<Tick>(test.hz); seq < end; ++seq)
    {
        const Tick due = test.start.load() + seq * PERF_SECOND / test.hz;
        until(due);
        std::memcpy(bytes.data(), &seq, sizeof(seq));
        const Tick sent = now();
        std::memcpy(bytes.data() + sizeof(seq), &sent, sizeof(sent));
        checked(ibcsSend(link, &in, PERF_TIMEOUT), "RESULT send");
        if (seq >= 0)
        {
            jitter.record(sent - due, test.hz);
        }
    }
    jitter.emit("TX_WAKE");
}
void card(PERF_WORKLOAD_T &test)
{
    Count controlSize = 32U;
    auto *tx = test.hz ? openChannel(test, 0, IBCS_STREAM_TX) : nullptr;
    auto *ctrl = serve(test, 1, echo, &controlSize);
    auto *job = test.job ? serve(test, 2, echo, &test.job) : nullptr;
    auto *syncLink = serve(test, 3, handshake, &test);
    std::cout << "READY" << std::endl;
    const Tick deadline = now() + 60000000000LL;
    while (!test.start.load())
    {
        require(now() < deadline, "host timeout");
        usleep(1000);
    }
    if (tx)
    {
        produce(test, tx);
    }
    while (!test.finished.load())
    {
        require(now() < test.start.load() + (test.seconds + 15U) * PERF_SECOND,
                "end timeout");
        usleep(1000);
    }
    /* Allow the ACK to leave the asynchronous server. */
    usleep(50000);
    checked(ibcsClose(&syncLink), "handshake close");
    if (tx)
    {
        checked(ibcsClose(&tx), "TX close");
    }
    if (job)
    {
        checked(ibcsClose(&job), "JOB close");
    }
    checked(ibcsClose(&ctrl), "CTRL close");
}

/* In split mode there is no common clock. Report receive intervals only. */
void consume(const PERF_WORKLOAD_T &test, IBCS_CHANNEL_T *rx)
{
    Buffer bytes(test.bytes);
    IBCS_OUTPUT_T out{bytes.data(), test.bytes, 0};
    const Tick end = test.seconds * test.hz;
    PERF_SERIES_T samples(end);
    Tick last = -static_cast<Tick>(test.hz) - 1, previous = 0,
         nextPause = 2U * test.hz;
    while (last < end - 1)
    {
        if (test.pause && last + 1 >= nextPause && nextPause < end)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(test.pause));
            nextPause += 2U * test.hz;
        }
        checked(ibcsRecv(rx, &out, PERF_TIMEOUT), "RESULT receive");
        const Tick received = now();
        Tick seq = 0, sent = 0;
        std::memcpy(&seq, bytes.data(), sizeof(seq));
        std::memcpy(&sent, bytes.data() + sizeof(seq), sizeof(sent));
        require(out.len == test.bytes && bytes.back() == PERF_FILL &&
                    seq > last && seq < end && (test.depth || seq == last + 1),
                "RESULT sequence");
        if (seq >= 0)
        {
            if (test.sharedClock)
            {
                samples.record(received - sent, test.hz);
            }
            else if (previous)
            {
                samples.record(received - previous, test.hz);
            }
        }
        previous = received;
        last = seq;
    }
    samples.emit(test.sharedClock ? "RESULT" : "INTERVAL");
}
void host(PERF_WORKLOAD_T &test)
{
    auto *rx = test.hz ? openChannel(test, 0, IBCS_STREAM_RX) : nullptr;
    auto *link = openChannel(test, 3, IBCS_RPC_CLIENT);
    sync(link, test, 1);
    Tick start = now() + 1250000000LL;
    std::thread ctrl(requests, std::cref(test), 1U, 20U, 32U, start);
    std::thread job;
    if (test.job)
    {
        job = std::thread(requests, std::cref(test), 2U, test.jobRate(),
                          test.job, start);
    }
    if (rx)
    {
        consume(test, rx);
    }
    ctrl.join();
    if (test.job)
    {
        job.join();
    }
    sync(link, test, 2);
    if (rx)
    {
        checked(ibcsClose(&rx), "RX close");
    }
    checked(ibcsClose(&link), "sync close");
}
}  // namespace
/*
 * Function Name: main
 * Input: role, IPv4, base port, seconds, Hz, stream bytes, job bytes,
 *        pause duration in ms, RX depth, clock domain.
 * Output: role-specific metrics in microseconds.
 * Returns: zero only for a complete acknowledged trial.
 * Description: Host tests use local clocks, board tests use intervals.
 */
int main(int argc, char **argv)
{
    require(argc == 11, "expected ten arguments");
    auto value = [&](Count index) {
        const auto number = std::stoul(argv[index]);
        require(number <= 10000000U, "number out of bounds");
        return static_cast<Count>(number);
    };
    PERF_WORKLOAD_T test{argv[2],  value(3), value(4),
                         value(5), value(6), value(7),
                         value(8), value(9), std::string(argv[10]) == "local"};
    require(test.port >= 1024 && test.port <= 65532 && test.seconds >= 3 &&
                test.seconds <= 600 && test.hz <= 240 && test.bytes >= 32 &&
                test.bytes <= IBCS_MAX_MESSAGE_BYTES &&
                test.job <= IBCS_MAX_MESSAGE_BYTES &&
                (!test.job || test.job == 64 || test.job >= 4096) &&
                test.pause <= 500 && test.depth <= 1024,
            "profile bounds");
    require((test.sharedClock && test.address == "127.0.0.1") ||
                std::string(argv[10]) == "split",
            "clock domain");
    if (std::string(argv[1]) == "card")
    {
        card(test);
    }
    else if (std::string(argv[1]) == "host")
    {
        host(test);
    }
    else
    {
        require(false, "unknown role");
    }
    return 0;
}
