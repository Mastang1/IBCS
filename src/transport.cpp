/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        transport.cpp
 * Author:      IBCS Team
 * Description: M3 cppzmq socket creation, options and close behavior.
 * History:     2026-12-23  T006  initial socket open and close.
 **********************************************************************/
#include "transport.hpp"

#include <cerrno>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <zmq.hpp>

#include "config.hpp"
#include "context.hpp"

namespace
{
/* Normal close LINGER budget in milliseconds (design 06 section 8.3). */
constexpr std::int32_t IBCS_CLOSE_LINGER_MS = 1000;
/* Zero LINGER used before bind/connect and for failure or rollback close. */
constexpr std::int32_t IBCS_SOCKET_ZERO_LINGER_MS = 0;

/*
 * ZeroMQ socket configuration selected for one IBCS channel role.
 */
struct IBCS_TRANSPORT_ROLE_T
{
    zmq::socket_type socketType; /* ZeroMQ socket type for the role. */
    bool bindsEndpoint;          /* True when the card-side role binds. */
    bool needsImmediate;         /* True only for the request client. */
};

/*
 * Function Name:    resolveRole
 * Input:            role - IBCS channel role to resolve.
 * Output:           roleSpec - socket type, direction and immediate flag.
 * Returns:          True for one of the four supported roles.
 * Description:      Map IBCS roles to ZeroMQ socket type and direction.
 */
bool resolveRole(IBCS_ROLE_E role, IBCS_TRANSPORT_ROLE_T &roleSpec) noexcept
{
    if (IBCS_RPC_CLIENT == role)
    {
        roleSpec.socketType = zmq::socket_type::req;
        roleSpec.bindsEndpoint = false;
        roleSpec.needsImmediate = true;
        return true;
    }
    else if (IBCS_RPC_SERVER == role)
    {
        roleSpec.socketType = zmq::socket_type::rep;
        roleSpec.bindsEndpoint = true;
        roleSpec.needsImmediate = false;
        return true;
    }
    else if (IBCS_STREAM_TX == role)
    {
        roleSpec.socketType = zmq::socket_type::push;
        roleSpec.bindsEndpoint = true;
        roleSpec.needsImmediate = false;
        return true;
    }
    else if (IBCS_STREAM_RX == role)
    {
        roleSpec.socketType = zmq::socket_type::pull;
        roleSpec.bindsEndpoint = false;
        roleSpec.needsImmediate = false;
        return true;
    }
    else
    {
        return false;
    }
}

/*
 * Function Name:    mapZmqError
 * Input:            errorNumber - errno value from a ZeroMQ error.
 * Output:           none
 * Returns:          IBCS_NOMEM for ENOMEM; otherwise IBCS_IO.
 * Description:      Map unrecoverable socket creation failures to status.
 */
IBCS_STATUS_E mapZmqError(int errorNumber) noexcept
{
    if (ENOMEM == errorNumber)
    {
        return IBCS_NOMEM;
    }
    return IBCS_IO;
}

/*
 * Function Name:    configureSocket
 * Input:            socket - newly created socket before bind/connect;
 *                   needsImmediate - true only for IBCS_RPC_CLIENT.
 * Output:           none
 * Returns:          none
 * Description:      Set LINGER=0 first, then message size and both high
 *                   water marks, and enable IMMEDIATE only for the REQ
 *                   client. Any option failure throws zmq::error_t.
 */
void configureSocket(zmq::socket_t &socket, bool needsImmediate)
{
    socket.set(zmq::sockopt::linger,
               static_cast<int>(IBCS_SOCKET_ZERO_LINGER_MS));
    socket.set(zmq::sockopt::maxmsgsize,
               static_cast<std::int64_t>(
                   ibcs::internal::IBCS_CONFIG_MAX_MESSAGE_BYTES));
    socket.set(zmq::sockopt::sndhwm,
               static_cast<int>(ibcs::internal::IBCS_CONFIG_SNDHWM));
    socket.set(zmq::sockopt::rcvhwm,
               static_cast<int>(ibcs::internal::IBCS_CONFIG_RCVHWM));
    if (needsImmediate)
    {
        socket.set(zmq::sockopt::immediate, true);
    }
}
}  // namespace

namespace ibcs::internal
{
/*
 * Function Name:    open
 * Input:            role - channel role selecting socket type and
 *                         bind/connect direction;
 *                   endpoint - validated fixed-buffer endpoint.
 * Output:           out - receives the socket owner only on success.
 * Returns:          IBCS_OK on success; IBCS_IO or IBCS_NOMEM on failure
 *                   with out left empty.
 * Description:      Create, configure and bind/connect a socket for role
 *                   and endpoint. Temporary ownership rolls back on any
 *                   failure before ownership is transferred to out.
 */
IBCS_STATUS_E IBCS_SOCKET_T::open(IBCS_ROLE_E role,
                                  const IBCS_ENDPOINT_T &endpoint,
                                  std::unique_ptr<IBCS_SOCKET_T> &out) noexcept
{
    try
    {
        IBCS_TRANSPORT_ROLE_T roleSpec = {};
        if (!resolveRole(role, roleSpec))
        {
            return IBCS_IO;
        }

        /* The local owner alone holds the socket until open succeeds. */
        std::unique_ptr<IBCS_SOCKET_T> pOwner(new IBCS_SOCKET_T());
        pOwner->pSocket =
            std::make_unique<zmq::socket_t>(getContext(), roleSpec.socketType);
        configureSocket(*pOwner->pSocket, roleSpec.needsImmediate);
        if (roleSpec.bindsEndpoint)
        {
            pOwner->pSocket->bind(endpoint.sText);
        }
        else
        {
            pOwner->pSocket->connect(endpoint.sText);
        }
        out = std::move(pOwner);
        return IBCS_OK;
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
    }
    catch (const zmq::error_t &error)
    {
        return mapZmqError(error.num());
    }
    catch (const std::exception &)
    {
        return IBCS_IO;
    }
    catch (...)
    {
        return IBCS_IO;
    }
}

/*
 * Function Name:    closeNormal
 * Input:            none
 * Output:           none
 * Returns:          IBCS_OK, or IBCS_IO when setting finite LINGER failed
 *                   while the socket was still closed.
 * Description:      Set the finite normal-close LINGER and close the
 *                   socket once. A failed option update keeps zero LINGER.
 */
IBCS_STATUS_E IBCS_SOCKET_T::closeNormal() noexcept
{
    if (!pSocket)
    {
        return IBCS_OK;
    }

    IBCS_STATUS_E status = IBCS_OK;
    try
    {
        pSocket->set(zmq::sockopt::linger,
                     static_cast<int>(IBCS_CLOSE_LINGER_MS));
    }
    catch (const std::exception &)
    {
        status = IBCS_IO;
    }
    catch (...)
    {
        status = IBCS_IO;
    }
    pSocket->close();
    pSocket.reset();
    return status;
}

/*
 * Function Name:    closeFailure
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Close with the existing zero LINGER without changing
 *                   socket options, preserving the triggering failure.
 */
void IBCS_SOCKET_T::closeFailure() noexcept
{
    if (!pSocket)
    {
        return;
    }
    pSocket->close();
    pSocket.reset();
}

/*
 * Function Name:    ~IBCS_SOCKET_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Clean up a still-held socket through closeFailure.
 */
IBCS_SOCKET_T::~IBCS_SOCKET_T() noexcept
{
    closeFailure();
}

/*
 * Function Name:    IBCS_SOCKET_T
 * Input:            none
 * Output:           none
 * Returns:          none
 * Description:      Construct an empty owner before a socket is assigned.
 */
IBCS_SOCKET_T::IBCS_SOCKET_T() noexcept : pSocket()
{}

}  // namespace ibcs::internal
