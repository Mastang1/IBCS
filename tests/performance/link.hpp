/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * Subsystem: IBCS host performance tests
 * Author: IBCS Team
 * History: 2026-12-25 T501 WSL loopback benchmark
 **********************************************************************/
#ifndef IBCS_PERF_LINK_HPP
#define IBCS_PERF_LINK_HPP
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ibcs.h"

namespace perf
{
using Bytes = std::vector<std::uint8_t>;
/* One case is immutable until all workers have joined. */
struct PERF_CASE_T
{
    std::string stack, mode;   /* Transport backend and workload family. */
    std::uint32_t port;        /* First of three reserved port numbers. */
    std::uint32_t size, reply; /* Payload sizes, zero reply for Stream. */
    std::uint32_t ms, depth;   /* Send window and local queue depth. */
    std::string drop, pace;
};
void check(bool ok, const char *where);
/* Calls operate on preallocated input and output buffers. */
struct PERF_LINK_T
{
    virtual ~PERF_LINK_T() = default;
    virtual void send(Bytes &data) = 0;
    virtual void receive(Bytes &data) = 0;
    virtual void call(Bytes &request, Bytes &answer);
    virtual void closeLink() = 0;
};
std::unique_ptr<PERF_LINK_T> connectLink(const PERF_CASE_T &test, bool sender,
                                         std::int32_t control);
std::unique_ptr<PERF_LINK_T> connectDds(const PERF_CASE_T &test, bool sender);
void signalPeer(std::int32_t fd);
void waitPeer(std::int32_t fd);
}  // namespace perf
#endif
