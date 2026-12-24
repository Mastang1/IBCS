/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        transport.hpp
 * Author:      IBCS Team
 * Description: Internal M3 cppzmq socket adapter interface.
 * History:     2026-12-23  T006  initial socket open and close interface.
 *              2026-12-24  B07   add queued stream open delegation.
 **********************************************************************/
#ifndef IBCS_SRC_TRANSPORT_HPP
#define IBCS_SRC_TRANSPORT_HPP

#include <cstdint>
#include <memory>

#include "deadline.hpp"
#include "endpoint.hpp"
#include "ibcs.h"

namespace zmq
{
class socket_t;
}  // namespace zmq

namespace ibcs::internal
{
class IBCS_STREAM_QUEUE_T;
struct IBCS_SERVER_T;

/*
 * Exclusive cppzmq socket adapter used by M2.
 */
class IBCS_SOCKET_T
{
public:
    /*
     * Function Name:    open
     * Input:            role - channel role selecting socket type and
     *                         bind/connect direction;
     *                   endpoint - validated fixed-buffer endpoint.
     * Output:           out - receives the socket owner only on success.
     * Returns:          IBCS_OK on success; IBCS_IO or IBCS_NOMEM on
     *                   failure with out left empty.
     * Description:      Create, configure and bind/connect a socket for
     *                   role and endpoint.
     */
    static IBCS_STATUS_E open(IBCS_ROLE_E role, const IBCS_ENDPOINT_T &endpoint,
                              std::unique_ptr<IBCS_SOCKET_T> &out) noexcept;

    /*
     * Function Name:    openQueued
     * Input:            role - IBCS_STREAM_TX or IBCS_STREAM_RX;
     *                   endpoint - validated fixed-buffer endpoint;
     *                   depth - runtime queue depth N, 1..1024.
     * Output:           out - receives the socket owner only on success.
     * Returns:          IBCS_OK, or IBCS_INVALID/IO/NOMEM with empty out.
     * Description:      Create and configure one STREAM socket with the
     *                   same options and bind/connect direction as open,
     *                   then hand it to M8 with an N-slot queue and
     *                   worker thread.
     */
    static IBCS_STATUS_E openQueued(
        IBCS_ROLE_E role, const IBCS_ENDPOINT_T &endpoint, std::uint32_t depth,
        std::unique_ptr<IBCS_SOCKET_T> &out) noexcept;

    /*
     * Function Name:    send
     * Input:            data - message bytes;
     *                   len - message length already checked by M2;
     *                   deadline - shared monotonic wait budget.
     * Output:           none
     * Returns:          IBCS_OK/TIMEOUT/IO/NOMEM; REP OK only confirms
     *                   local completion.
     * Description:      Submit one single-frame message.
     */
    IBCS_STATUS_E send(const void *data, std::uint32_t len,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * Function Name:    recv
     * Input:            buffer - destination storage;
     *                   cap - destination capacity in bytes;
     *                   deadline - shared monotonic wait budget.
     * Output:           actualLen - required or received length;
     *                   buffer - received bytes only when status is OK.
     * Returns:          IBCS_OK/TOO_SMALL/PROTOCOL/TIMEOUT/IO/NOMEM.
     * Description:      Consume one complete single frame, checking
     *                   multipart before capacity.
     */
    IBCS_STATUS_E recv(void *buffer, std::uint32_t cap,
                       std::uint32_t &actualLen,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * Function Name:    closeNormal
     * Input:            none
     * Output:           none
     * Returns:          IBCS_OK, or IBCS_IO when setting finite LINGER
     *                   failed while still closing the socket.
     * Description:      Set finite LINGER on normal close and close once.
     */
    IBCS_STATUS_E closeNormal() noexcept;

    /*
     * Function Name:    closeFailure
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Close with the existing zero LINGER while
     *                   preserving the triggering failure.
     */
    void closeFailure() noexcept;

    /*
     * Function Name:    ~IBCS_SOCKET_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Clean up a still-held socket on destruction.
     */
    ~IBCS_SOCKET_T() noexcept;

    /* Dispatch single-frame RPCs until this server is stopped. */
    IBCS_STATUS_E runServer(IBCS_SERVER_T &server) noexcept;

    IBCS_SOCKET_T(const IBCS_SOCKET_T &) = delete;
    IBCS_SOCKET_T &operator=(const IBCS_SOCKET_T &) = delete;

private:
    /*
     * Function Name:    IBCS_SOCKET_T
     * Input:            none
     * Output:           none
     * Returns:          none
     * Description:      Empty owner; open constructs the object and then
     *                   the socket.
     */
    IBCS_SOCKET_T() noexcept;

    std::unique_ptr<zmq::socket_t> pSocket; /* Owned default-mode socket. */
    std::unique_ptr<IBCS_STREAM_QUEUE_T> pQueue; /* Owned queued stream. */
};

}  // namespace ibcs::internal

#endif  // IBCS_SRC_TRANSPORT_HPP
