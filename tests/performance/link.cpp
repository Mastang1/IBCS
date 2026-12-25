/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * Subsystem: IBCS host performance tests
 * Author: IBCS Team
 * History: 2026-12-25 T501 WSL loopback benchmark
 **********************************************************************/
#include "link.hpp"

#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zmq.h>

#include <cstring>
#include <iostream>
#include <stdexcept>

namespace perf
{
void check(bool ok, const char *where)
{
    if (!ok)
    {
        throw std::runtime_error(where);
    }
}
void signalPeer(std::int32_t fd)
{
    check(1 == write(fd, "R", 1), "sync write");
}
void waitPeer(std::int32_t fd)
{
    std::uint8_t c = 0;
    check(1 == read(fd, &c, 1), "sync read");
}
void PERF_LINK_T::call(Bytes &request, Bytes &answer)
{
    send(request);
    receive(answer);
}

namespace
{
/* Fixed-size framing with no extra length word. */
class Tcp final : public PERF_LINK_T
{
    std::int32_t fd = -1;

public:
    Tcp(const PERF_CASE_T &test, bool sender, std::int32_t ctl)
    {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(test.port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        fd = socket(AF_INET, SOCK_STREAM, 0);
        check(fd >= 0, "socket");
        auto *sa = reinterpret_cast<sockaddr *>(&addr);
        std::int32_t yes = 1;
        if (!sender)
        {
            check(0 == setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes,
                                  sizeof(yes)),
                  "reuse");
            check(0 == bind(fd, sa, sizeof(addr)) && 0 == listen(fd, 1),
                  "bind");
            signalPeer(ctl);
            std::int32_t listener = fd;
            fd = accept(listener, nullptr, nullptr);
            close(listener);
            check(fd >= 0, "accept");
        }
        else
        {
            waitPeer(ctl);
            check(0 == connect(fd, sa, sizeof(addr)), "connect");
        }
        check(0 == setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes)),
              "nodelay");
    }
    void send(Bytes &data) override
    {
        std::size_t done = 0;
        while (done < data.size())
        {
            auto n = write(fd, data.data() + done, data.size() - done);
            check(n > 0, "tcp write");
            done += n;
        }
    }
    void receive(Bytes &data) override
    {
        std::size_t done = 0;
        while (done < data.size())
        {
            auto n = read(fd, data.data() + done, data.size() - done);
            check(n > 0, "tcp read");
            done += n;
        }
    }
    void closeLink() override
    {
        check(!close(fd), "close tcp");
    }
};
/* Match IBCS socket roles, immediate mode and local watermarks. */
class Zmq final : public PERF_LINK_T
{
    void *ctx = zmq_ctx_new(), *handle = nullptr;

public:
    Zmq(const PERF_CASE_T &test, bool sender, const char *uri)
    {
        bool rpc = test.reply > 0;
        handle = zmq_socket(ctx, rpc ? (sender ? ZMQ_REQ : ZMQ_REP)
                                     : (sender ? ZMQ_PUSH : ZMQ_PULL));
        check(handle, "zmq socket");
        std::int32_t limit = IBCS_SNDHWM;
        check(!zmq_setsockopt(handle, ZMQ_SNDHWM, &limit, sizeof(limit)),
              "sndhwm");
        limit = IBCS_RCVHWM;
        check(!zmq_setsockopt(handle, ZMQ_RCVHWM, &limit, sizeof(limit)),
              "rcvhwm");
        std::int32_t one = 1;
        if (rpc && sender)
        {
            check(!zmq_setsockopt(handle, ZMQ_IMMEDIATE, &one, sizeof(one)),
                  "immediate");
        }
        check(0 == ((sender != rpc) ? zmq_bind(handle, uri)
                                    : zmq_connect(handle, uri)),
              "zmq setup");
    }
    void send(Bytes &data) override
    {
        check(zmq_send(handle, data.data(), data.size(), 0) ==
                  static_cast<std::int32_t>(data.size()),
              "zmq send");
    }
    void receive(Bytes &data) override
    {
        check(zmq_recv(handle, data.data(), data.size(), 0) ==
                  static_cast<std::int32_t>(data.size()),
              "zmq receive");
    }
    void closeLink() override
    {
        check(!zmq_close(handle) && !zmq_ctx_term(ctx), "zmq close");
    }
};
void status(IBCS_STATUS_E code, const char *op)
{
    if (IBCS_OK != code)
    {
        throw std::runtime_error(std::string(op) +
                                 " status=" + std::to_string(code));
    }
}
/* Mimic the response work of the direct request/reply peers. */
IBCS_STATUS_E echo(const IBCS_INPUT_T *in, IBCS_OUTPUT_T *out, void *arg)
{
    const auto &test = *static_cast<const PERF_CASE_T *>(arg);
    if (in->len != test.size || test.reply > out->capacity)
    {
        return IBCS_INVALID;
    }
    std::memcpy(out->data, in->data, std::min(in->len, test.reply));
    if (test.reply > in->len)
    {
        std::memset(static_cast<std::uint8_t *>(out->data) + in->len, 0x35,
                    test.reply - in->len);
    }
    out->len = test.reply;
    return IBCS_OK;
}
/* V3 adapter uses public calls and keeps its config alive until close. */
class Ibcs final : public PERF_LINK_T
{
    IBCS_CHANNEL_T *channel = nullptr;
    std::uint32_t timeout = IBCS_DEFAULT_TIMEOUT_MS;

public:
    Ibcs(const PERF_CASE_T &test, bool sender, const char *uri)
    {
        if (test.mode == "soak")
        {
            timeout = 5000U;
        }
        IBCS_CONFIG_T cfg{};
        cfg.endpoint = uri;
        cfg.role = test.reply ? (sender ? IBCS_RPC_CLIENT : IBCS_RPC_SERVER)
                              : (sender ? IBCS_STREAM_TX : IBCS_STREAM_RX);
        if (test.drop == "both" || test.drop == (sender ? "tx" : "rx"))
        {
            cfg.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
            cfg.queueDepth = test.depth;
        }
        const auto opened = ibcsOpen(&channel, &cfg);
        if (IBCS_IO == opened &&
            (cfg.role == IBCS_STREAM_TX || cfg.role == IBCS_RPC_SERVER))
        {
            throw std::runtime_error("bind/open IO");
        }
        status(opened, "open");
        if (test.reply && !sender)
        {
            status(ibcsSetRequestHandler(channel, echo,
                                         const_cast<PERF_CASE_T *>(&test)),
                   "handler");
            status(ibcsStartServer(channel), "start");
        }
    }
    void send(Bytes &data) override
    {
        IBCS_INPUT_T in{data.data(), static_cast<std::uint32_t>(data.size())};
        status(ibcsSend(channel, &in, timeout), "send");
    }
    void receive(Bytes &data) override
    {
        IBCS_OUTPUT_T out{data.data(), static_cast<std::uint32_t>(data.size()),
                          0};
        status(ibcsRecv(channel, &out, timeout), "recv");
        check(out.len == data.size(), "length");
    }
    void call(Bytes &data, Bytes &answer) override
    {
        IBCS_INPUT_T in{data.data(), static_cast<std::uint32_t>(data.size())};
        IBCS_OUTPUT_T out{answer.data(),
                          static_cast<std::uint32_t>(answer.size()), 0};
        status(ibcsCall(channel, &in, &out, timeout), "call");
        check(out.len == answer.size(), "reply length");
    }
    void closeLink() override
    {
        status(ibcsClose(&channel), "close");
    }
};
}  // namespace
std::unique_ptr<PERF_LINK_T> connectLink(const PERF_CASE_T &test, bool sender,
                                         std::int32_t ctl)
{
    std::string uri = "tcp://127.0.0.1:" + std::to_string(test.port);
    if (test.stack == "tcp")
    {
        return std::make_unique<Tcp>(test, sender, ctl);
    }
    if (test.stack == "zmq")
    {
        return std::make_unique<Zmq>(test, sender, uri.c_str());
    }
#ifdef IBCS_PERF_DDS
    if (test.stack == "dds")
    {
        return connectDds(test, sender);
    }
#endif
    check(test.stack == "ibcs", "unknown backend");
    return std::make_unique<Ibcs>(test, sender, uri.c_str());
}
}  // namespace perf
