/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        channel.hpp
 * Author:      IBCS Team
 * Description: Internal M2 channel handle definition and interface.
 * History:     2026-12-23  T007  initial channel open and close interface.
 *              2026-12-24  B07   add optional stream queue configuration.
 **********************************************************************/
#ifndef IBCS_SRC_CHANNEL_HPP
#define IBCS_SRC_CHANNEL_HPP

#include <array>
#include <cstdint>
#include <memory>
#include <thread>

#include "deadline.hpp"
#include "endpoint.hpp"
#include "ibcs.h"
#include "transport.hpp"

namespace ibcs::internal
{
/* Registration owned by the application thread until startup. */
struct IBCS_SERVER_T
{
    IBCS_REQUEST_HANDLER_T handler = nullptr;      /* One serial handler. */
    void *userData = nullptr;                      /* Borrowed until close. */
    std::array<std::int32_t, 2U> stopPipe{-1, -1}; /* Read, write. */
    std::thread worker;                            /* Joined before release. */
    IBCS_STATUS_E result = IBCS_OK;                /* Published by join. */
};

IBCS_STATUS_E setRequestHandler(IBCS_CHANNEL_T *channel,
                                IBCS_REQUEST_HANDLER_T handler,
                                void *userData) noexcept;
IBCS_STATUS_E startServer(IBCS_CHANNEL_T *channel) noexcept;
IBCS_STATUS_E stopServer(IBCS_CHANNEL_T &channel) noexcept;
bool inOwnCallback(const IBCS_CHANNEL_T *channel) noexcept;

/* Channel phase values used by the M2 handle state machine. */
enum IBCS_CHANNEL_PHASE_E : std::uint32_t
{
    IBCS_CHANNEL_PHASE_READY = 1U,          /* RPC client ready. */
    IBCS_CHANNEL_PHASE_SERVER_IDLE = 2U,    /* Before worker start. */
    IBCS_CHANNEL_PHASE_SERVER_RUNNING = 3U, /* Transferred REP. */
    IBCS_CHANNEL_PHASE_SENDABLE = 4U,       /* Stream sender can send. */
    IBCS_CHANNEL_PHASE_RECEIVABLE = 5U,     /* Stream receiver can receive. */
    IBCS_CHANNEL_PHASE_NEEDS_REBUILD = 6U,  /* RPC client must rebuild. */
    IBCS_CHANNEL_PHASE_INVALID = 7U         /* Handle may only be closed. */
};
}  // namespace ibcs::internal

/*
 * Global opaque channel handle owned by one caller thread. The complete
 * definition stays inside the library; M1 only passes pointers to it.
 */
struct IBCS_CHANNEL_T
{
    ibcs::internal::IBCS_ENDPOINT_T endpoint;   /* Copied endpoint text. */
    IBCS_ROLE_E role;                           /* Channel role value. */
    ibcs::internal::IBCS_CHANNEL_PHASE_E phase; /* Current channel phase. */
    std::unique_ptr<ibcs::internal::IBCS_SOCKET_T> pSocket; /* Owned socket. */
    std::unique_ptr<ibcs::internal::IBCS_SERVER_T> pServer; /* RPC only. */
};

namespace ibcs::internal
{
/*
 * Function Name:    openChannel
 * Input:            config - role, endpoint and Stream queue options.
 * Output:           out - receives the new handle only on success.
 * Returns:          IBCS_OK on success; IBCS_INVALID, IBCS_IO or
 *                   IBCS_NOMEM on failure with out unchanged.
 * Description:      Validate role, endpoint and configuration and
 *                   create a channel handle with one owned socket. The
 *                   DEFAULT policy keeps the existing
 *                   path; DROP_OLDEST is accepted only for STREAM roles
 *                   with 1 <= queueDepth <= 1024. The caller passes an
 *                   empty slot.
 */
IBCS_STATUS_E openChannel(const IBCS_CONFIG_T &config,
                          IBCS_CHANNEL_T **out) noexcept;

/*
 * Function Name:    callChannel
 * Input:            channel - open RPC client handle;
 *                   request - request bytes;
 *                   requestLen - request length in bytes;
 *                   reply - reply destination buffer;
 *                   replyCap - reply capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           replyLen - required or received reply length;
 *                   reply - reply bytes only when status is OK.
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/TOO_SMALL/LIMIT/IO/
 *                   PROTOCOL/NOMEM.
 * Description:      Perform one request/reply exchange within one budget.
 *                   M1 validates pointers and clears replyLen first.
 */
IBCS_STATUS_E callChannel(IBCS_CHANNEL_T *channel, const void *request,
                          std::uint32_t requestLen, void *reply,
                          std::uint32_t replyCap, std::uint32_t *replyLen,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/*
 * Function Name:    sendMessage
 * Input:            channel - open send-capable handle;
 *                   data - message bytes;
 *                   len - message length in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           none
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/LIMIT/IO/NOMEM.
 * Description:      Perform phase and local limit checks and send one
 *                   single-frame message.
 */
IBCS_STATUS_E sendMessage(IBCS_CHANNEL_T *channel, const void *data,
                          std::uint32_t len,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/*
 * Function Name:    recvMessage
 * Input:            channel - open receive-capable handle;
 *                   data - destination buffer;
 *                   cap - destination capacity in bytes;
 *                   deadline - shared monotonic wait budget.
 * Output:           actualLen - required or received length;
 *                   data - received bytes only when status is OK.
 * Returns:          IBCS_OK/INVALID/STATE/TIMEOUT/TOO_SMALL/IO/PROTOCOL/
 *                   NOMEM.
 * Description:      Consume one single frame and write actualLen on OK
 *                   or TOO_SMALL.
 */
IBCS_STATUS_E recvMessage(IBCS_CHANNEL_T *channel, void *data,
                          std::uint32_t cap, std::uint32_t *actualLen,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/*
 * Function Name:    closeChannel
 * Input:            channel - address of the handle pointer to close.
 * Output:           channel - set to NULL after the handle is released.
 * Returns:          IBCS_OK, worker or cleanup failure, INVALID for NULL,
 *                   STATE for an attempted self-close.
 * Description:      Close the owned socket and release the handle. A
 *                   null slot returns IBCS_OK without side effects.
 */
IBCS_STATUS_E closeChannel(IBCS_CHANNEL_T **channel) noexcept;

}  // namespace ibcs::internal

#endif  // IBCS_SRC_CHANNEL_HPP
