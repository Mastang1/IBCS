/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * Subsystem: IBCS host performance tests
 * Author: IBCS Team
 * History: 2026-12-25 T501 WSL loopback benchmark
 **********************************************************************/
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <thread>

#include "link.hpp"

namespace perf
{
namespace
{
using PERF_FLOAT64_T = double;
static_assert(sizeof(PERF_FLOAT64_T) == 8);
using Tick = std::uint64_t;
Tick now()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
/* Metadata is part of the advertised application payload. */
struct PERF_HEADER_T
{
    Tick seq, stamp, origin, final;
};
static_assert(sizeof(PERF_HEADER_T) == 32);
/* Times are nanoseconds. Sort only after the transfer has finished. */
struct PERF_SAMPLES_T
{
    std::vector<Tick> times;
    Tick sum = 0, maximum = 0, count = 0;
    std::mt19937_64 generator{1729U};
    const Tick capacity;
    explicit PERF_SAMPLES_T(Tick limit = 2000000U) : capacity(limit)
    {
        times.reserve(capacity);
    }
    void add(Tick ns)
    {
        ++count;
        sum += ns;
        maximum = std::max(maximum, ns);
        if (times.size() < capacity)
        {
            times.push_back(ns);
        }
        else
        {
            /* Bounded reservoir for sustained high rates. */
            const Tick k =
                std::uniform_int_distribution<Tick>(0, count - 1)(generator);
            if (k < times.size())
            {
                times[k] = ns;
            }
        }
    }
    void dump(std::ostream &out, const std::string &key)
    {
        if (!count)
        {
            return;
        }
        std::sort(times.begin(), times.end());
        out << " " << key << "sampled_n=" << times.size() << " " << key
            << "avg_us=" << sum / 1000.0 / count << " " << key
            << "max_us=" << maximum / 1000.0;
        for (auto p : {50U, 90U, 95U, 99U})
        {
            out << " " << key << "p" << p
                << "_us=" << times[(p * times.size() + 99) / 100 - 1] / 1000.0;
        }
    }
};
std::uint64_t entries(const char *path)
{
    std::filesystem::directory_iterator it(path);
    return std::distance(it, std::filesystem::directory_iterator());
}
std::int64_t rss()
{
    std::ifstream file("/proc/self/statm");
    std::int64_t total = 0, resident = 0;
    file >> total >> resident;
    return resident * (sysconf(_SC_PAGESIZE) / 1024);
}
PERF_FLOAT64_T cpu()
{
    return static_cast<PERF_FLOAT64_T>(std::clock()) / CLOCKS_PER_SEC;
}
void syncPair(std::int32_t ctl)
{
    signalPeer(ctl);
    waitPeer(ctl);
}
/* Producer and consumer counters are reconciled in Python. */
struct PERF_STATS_T
{
    PERF_SAMPLES_T latency, api;
    Tick count = 0, last = 0, elapsed = 0, recovery = 0;
};
/* Admission is checked at both ends of each concurrent call. */
bool admit(Tick seq, bool before, bool after)
{
    return seq > 16U && before && after;
}
bool inOrder(const PERF_HEADER_T &frame, Tick last, Tick after, bool gaps)
{
    return frame.seq > last && (gaps || frame.seq == last + 1U) &&
           frame.origin <= frame.stamp && frame.stamp <= after &&
           frame.final <= 1U;
}
bool bodyValid(const Bytes &data, bool full)
{
    if (data.size() == sizeof(PERF_HEADER_T))
    {
        return true;
    }
    if (full)
    {
        return std::all_of(data.begin() + sizeof(PERF_HEADER_T), data.end(),
                           [](std::uint8_t byte) { return byte == 0x35U; });
    }
    return data[32] == 0x35U && data.back() == 0x35U;
}
bool windowEnd(Tick end, Tick start, bool final)
{
    return final || end - start >= 10000000000ULL;
}
bool resumed(Tick stamp, Tick resume, Tick previous)
{
    return resume && !previous && stamp >= resume;
}
bool pauseDue(Tick elapsed, Tick ms, bool paused)
{
    return !paused && elapsed > ms * 250000ULL;
}
bool slowDue(Tick elapsed, Tick ms)
{
    return elapsed < ms * 1000000ULL;
}
/* End with a marked data frame. No extra frames follow that marker. */
void transmit(PERF_LINK_T &link, const PERF_CASE_T &test, bool warm,
              PERF_STATS_T &stats)
{
    Bytes data(test.size, 0x35), answer(test.reply);
    Tick start = now(), limit = start + (warm ? 30 : test.ms) * 1000000ULL;
    const Tick hz = (!warm && test.pace.rfind("hz", 0) == 0)
                        ? std::stoul(test.pace.substr(2))
                        : 0;
    const Tick frames = test.ms * hz / 1000U;
    for (Tick i = 1;; ++i)
    {
        if (hz)
        {
            const Tick due = start + (i / hz) * 1000000000ULL +
                             (i % hz) * 1000000000ULL / hz;
            std::this_thread::sleep_until(std::chrono::steady_clock::time_point(
                std::chrono::nanoseconds(due)));
        }
        PERF_HEADER_T h{i, now(), start, 0};
        h.final = hz ? i == frames : h.stamp >= limit;
        std::memcpy(data.data(), &h, sizeof(h));
        if (test.reply)
        {
            link.call(data, answer);
        }
        else
        {
            link.send(data);
        }
        Tick end = now();
        if (test.reply)
        {
            check(!std::memcmp(answer.data(), &h, sizeof(h)) &&
                      bodyValid(answer, warm || h.final || !(i % 4096U)),
                  "reply corruption");
        }
        stats.api.add(end - h.stamp);
        stats.count = i;
        stats.elapsed = end - start;
        if (h.final)
        {
            break;
        }
    }
}
/* Observe delivery before pacing the next receive. */
void consume(PERF_LINK_T &link, const PERF_CASE_T &test, bool warm,
             PERF_STATS_T &stats)
{
    Bytes data(test.size), answer(test.reply, 0x35);
    Tick resume = 0, window = 0, delivered = 0, worst = 0;
    while (true)
    {
        Tick before = now();
        link.receive(data);
        Tick after = now();
        PERF_HEADER_T h{};
        std::memcpy(&h, data.data(), sizeof(h));
        check(inOrder(h, stats.last, after, test.drop != "none"),
              "sequence or timestamp");
        check(bodyValid(data, warm || h.final || !(h.seq % 4096U)),
              "data corruption");
        if (test.reply)
        {
            std::memcpy(answer.data(), data.data(),
                        std::min(data.size(), answer.size()));
            link.send(answer);
        }
        stats.last = h.seq;
        ++stats.count;
        stats.latency.add(after - h.stamp);
        stats.api.add(after - before);
        stats.elapsed = after - h.origin;
        if (!warm && test.mode == "soak")
        {
            ++delivered;
            worst = std::max(worst, after - h.stamp);
            if (windowEnd(stats.elapsed, window, h.final))
            {
                std::cerr << "WINDOW " << stats.elapsed << " "
                          << stats.elapsed - window << " " << delivered << " "
                          << worst << " " << rss() << "\n";
                window = stats.elapsed;
                delivered = 0;
                worst = 0;
            }
        }
        if (resumed(h.stamp, resume, stats.recovery))
        {
            stats.recovery = after - resume;
        }
        if (h.final)
        {
            break;
        }
        if (!warm && test.pace == "slow" && slowDue(stats.elapsed, test.ms))
        {
            usleep(500);
        }
        if (!warm && test.pace == "pause" &&
            pauseDue(stats.elapsed, test.ms, resume))
        {
            usleep(50000);
            resume = now();
        }
    }
}
/* Control and large-input RPC run on independent single-owner handles. */
struct PERF_MIXED_T
{
    PERF_CASE_T control, large;
    std::unique_ptr<PERF_LINK_T> server1, server2;
    std::thread small, bulk;
    std::atomic<bool> stop{false}, measuring{false};
    std::atomic<std::uint32_t> ready{0};
    PERF_SAMPLES_T controlTimes, largeTimes;
    explicit PERF_MIXED_T(const PERF_CASE_T &test) : control(test), large(test)
    {
        check(test.mode != "mixed" || test.stack == "ibcs",
              "mixed requires ibcs");
        control.size = 32;
        control.reply = 32;
        control.port++;
        large.size = 1048576;
        large.reply = 4096;
        large.port += 2;
    }
    void load(const PERF_CASE_T &test, PERF_SAMPLES_T &samples)
    {
        auto link = connectLink(test, true, -1);
        Bytes in(test.size, 0x35), out(test.reply);
        Tick sequence = 0;
        while (!stop.load())
        {
            /* Reject stale replies and exclude connection warm-up. */
            ++sequence;
            std::memcpy(in.data(), &sequence, sizeof(sequence));
            const bool active = measuring.load();
            Tick startTime = now();
            link->call(in, out);
            const Tick elapsed = now() - startTime;
            if (admit(sequence, active, measuring.load()))
            {
                samples.add(elapsed);
            }
            if (16U == sequence)
            {
                ++ready;
            }
            check(!std::memcmp(in.data(), out.data(), out.size()),
                  "mixed reply");
        }
        link->closeLink();
    }
    void start(bool sender)
    {
        if (sender)
        {
            small = std::thread([this] { load(control, controlTimes); });
            bulk = std::thread([this] { load(large, largeTimes); });
            while (ready.load() < 2U)
            {
                usleep(100);
            }
        }
        else
        {
            server1 = connectLink(control, false, -1);
            server2 = connectLink(large, false, -1);
        }
    }
    void finish(bool sender, std::int32_t ctl)
    {
        if (sender)
        {
            stop = true;
            small.join();
            bulk.join();
            signalPeer(ctl);
        }
        else
        {
            waitPeer(ctl);
            server1->closeLink();
            server2->closeLink();
        }
    }
};
/* Exclude initialization, discovery and teardown from load counters. */
void run(const PERF_CASE_T &test, bool sender, std::int32_t ctl)
{
    Tick opening = now();
    auto link = connectLink(test, sender, ctl);
    Tick opened = now();
    bool mixed = test.mode == "mixed";
    bool asyncServer = !sender && test.reply && test.stack == "ibcs";
    PERF_MIXED_T extra(test);
    syncPair(ctl);
    PERF_FLOAT64_T idle = cpu();
    Tick idleStart = now();
    usleep(30000);
    PERF_FLOAT64_T idleCpu = (cpu() - idle) * 1e11 / (now() - idleStart);
    PERF_STATS_T warm, stats;
    auto phase = [&](bool pre, PERF_STATS_T &s) {
        if (sender)
        {
            /* Admit complete RPC calls only inside the Stream window. */
            if (mixed && !pre)
            {
                extra.measuring = true;
            }
            transmit(*link, test, pre, s);
            if (mixed && !pre)
            {
                extra.measuring = false;
            }
        }
        else if (!asyncServer)
        {
            consume(*link, test, pre, s);
        }
        syncPair(ctl);
    };
    phase(true, warm);
    if (mixed)
    {
        extra.start(sender);
    }
    syncPair(ctl);
    std::int64_t startRss = rss();
    PERF_FLOAT64_T beginCpu = cpu();
    Tick begin = now();
    phase(false, stats);
    PERF_FLOAT64_T seconds = (now() - begin) * 1e-9,
                   active = (cpu() - beginCpu) * 100 / seconds;
    auto threads = entries("/proc/self/task"),
         fds = entries("/proc/self/fd") - 1;
    std::int64_t endRss = rss();
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    if (mixed)
    {
        extra.finish(sender, ctl);
    }
    Tick closing = now();
    link->closeLink();
    Tick closed = now();
    std::ostringstream out;
    out.precision(10);
    out << (sender ? "TX" : "RX") << " count=" << stats.count
        << " last=" << stats.last << " ns=" << stats.elapsed
        << " cpu_pct=" << active << " idle_pct=" << idleCpu
        << " rss_start_kib=" << startRss << " rss_kib=" << endRss
        << " peak_kib=" << std::max({usage.ru_maxrss, startRss, endRss})
        << " threads=" << threads << " fds=" << fds
        << " open_us=" << (opened - opening) / 1000.0
        << " close_us=" << (closed - closing) / 1000.0
        << " recovery_us=" << stats.recovery / 1000.0;
    stats.api.dump(out, "api_");
    stats.latency.dump(out, "age_");
    extra.controlTimes.dump(out, "ctrl_");
    extra.largeTimes.dump(out, "large_");
    out << " ctrl_n=" << extra.controlTimes.count
        << " large_n=" << extra.largeTimes.count << "\n";
    auto line = out.str();
    check(
        write(1, line.data(), line.size()) == static_cast<ssize_t>(line.size()),
        "metrics write");
}
/* Verify the same predicates and percentile calculator used by the pair. */
void selfCheck()
{
    PERF_SAMPLES_T samples(100U);
    for (Tick value = 100U; value > 0; --value)
    {
        samples.add(value * 1000U);
    }
    std::ostringstream log;
    samples.dump(log, "t_");
    check(log.str().find("t_p99_us=99 ") != std::string::npos ||
              log.str().find("t_p99_us=99") != std::string::npos,
          "nearest rank");
    for (Tick value = 0; value < 5000U; ++value)
    {
        samples.add(value);
    }
    check(samples.count == 5100U && samples.times.size() == 100U &&
              samples.maximum == 100000U,
          "reservoir");
    check(!admit(16U, true, true) && !admit(17U, true, false) &&
              !admit(17U, false, true) && admit(17U, true, true),
          "warm-up");
    PERF_HEADER_T frame{5U, 100U, 90U, 0U};
    check(!inOrder(frame, 6U, 102U, true) && !inOrder(frame, 5U, 102U, true) &&
              !inOrder(frame, 3U, 102U, false) &&
              inOrder(frame, 3U, 102U, true),
          "sequence");
    check(!inOrder(frame, 4U, 99U, false), "clock");
    Bytes data(4096U, 0x35U);
    data[2048] = 0;
    check(!bodyValid(data, true) && bodyValid(data, false),
          "middle corruption");
    check(!windowEnd(9U, 2U, false) && windowEnd(9U, 2U, true) &&
              windowEnd(10000000001ULL, 1U, false),
          "windows");
    check(resumed(11U, 10U, 0U) && !resumed(9U, 10U, 0U) &&
              !resumed(11U, 10U, 2U),
          "recovery");
    check(pauseDue(51000000U, 200U, false) &&
              !pauseDue(51000000U, 200U, true) &&
              !pauseDue(49000000U, 200U, false),
          "pause");
    check(!slowDue(200000000U, 200U) && slowDue(199999999U, 200U), "slow");
    std::cout << "OK: C++ measurement self-test 10/10\n";
}
}  // namespace
}  // namespace perf
/*
 * Function Name: main
 * Input: backend, mode, port, sizes, duration and queue profile.
 * Output: one metrics record per process.
 * Returns: zero after both processes exit successfully.
 * Description: Fork before creating any communication context.
 */
int main(int argc, char **argv)
{
    if (argc == 2 && std::string(argv[1]) == "--self-test")
    {
        perf::selfCheck();
        return 0;
    }
    if (argc != 10)
    {
        return 2;
    }
    try
    {
        auto num = [&](std::int32_t i) {
            return static_cast<std::uint32_t>(std::stoul(argv[i]));
        };
        perf::PERF_CASE_T test{argv[1], argv[2], num(3),  num(4), num(5),
                               num(6),  num(7),  argv[8], argv[9]};
        perf::check(test.size >= 32 && test.size <= IBCS_MAX_MESSAGE_BYTES &&
                        (!test.reply || (test.reply >= 32 &&
                                         test.reply <= IBCS_MAX_MESSAGE_BYTES)),
                    "sizes");
        std::int32_t ctl[2] = {};
        perf::check(!socketpair(AF_UNIX, SOCK_STREAM, 0, ctl), "socketpair");
        auto child = fork();
        perf::check(child >= 0, "fork");
        bool sender = child != 0;
        close(ctl[sender ? 1 : 0]);
        perf::run(test, sender, ctl[sender ? 0 : 1]);
        if (sender)
        {
            std::int32_t status = 0;
            perf::check(child == waitpid(child, &status, 0) && status == 0,
                        "peer exit");
        }
        return 0;
    }
    catch (const std::exception &ex)
    {
        std::cerr << ex.what() << std::endl;
        return 1;
    }
}
