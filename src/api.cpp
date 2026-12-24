/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        api.cpp
 * Author:      IBCS Team
 * Description: M1 C ABI boundary and argument validation.
 * History:     2026-12-23  T007  ABI guard for open and close entries.
 *              2026-12-23  T008  ABI guard for stream send and recv entries.
 *              2026-12-23  T009  ABI guard for the RPC call entry.
 *              2026-12-24  B07   ABI guard for the configured open entry.
 **********************************************************************/
#include <exception>
#include <new>

#include "channel.hpp"
#include "deadline.hpp"
#include "ibcs.h"

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsOpenChannel(
    IBCS_CHANNEL_T **channelOut, IBCS_ROLE_E role, const char *endpoint)
{
    try
    {
        if (nullptr == channelOut)
        {
            return IBCS_INVALID;
        }
        if (nullptr != *channelOut)
        {
            return IBCS_INVALID;
        }
        return ibcs::internal::openChannel(role, endpoint, nullptr, channelOut);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E
ibcsOpenChannelWithConfig(IBCS_CHANNEL_T **channelOut, IBCS_ROLE_E role,
                          const char *endpoint,
                          const IBCS_CHANNEL_CONFIG_T *config)
{
    try
    {
        if (nullptr == channelOut)
        {
            return IBCS_INVALID;
        }
        if (nullptr != *channelOut)
        {
            return IBCS_INVALID;
        }
        return ibcs::internal::openChannel(role, endpoint, config, channelOut);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E
ibcsCloseChannel(IBCS_CHANNEL_T **channel)
{
    try
    {
        if (nullptr == channel)
        {
            return IBCS_INVALID;
        }
        if (nullptr == *channel)
        {
            return IBCS_OK;
        }
        return ibcs::internal::closeChannel(channel);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsCallChannel(
    IBCS_CHANNEL_T *channel, const void *request, uint32_t requestLen,
    void *reply, uint32_t replyCap, uint32_t *replyLen, uint32_t timeoutMs)
{
    try
    {
        if (nullptr == replyLen)
        {
            return IBCS_INVALID;
        }
        *replyLen = 0U;
        if (nullptr == channel)
        {
            return IBCS_INVALID;
        }
        if ((0U < requestLen) && (nullptr == request))
        {
            return IBCS_INVALID;
        }
        if ((0U < replyCap) && (nullptr == reply))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::callChannel(channel, request, requestLen, reply,
                                           replyCap, replyLen, deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsSendMessage(
    IBCS_CHANNEL_T *channel, const void *data, uint32_t len, uint32_t timeoutMs)
{
    try
    {
        if (nullptr == channel)
        {
            return IBCS_INVALID;
        }
        if ((0U < len) && (nullptr == data))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::sendMessage(channel, data, len, deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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

extern "C" __attribute__((visibility("default"))) IBCS_STATUS_E ibcsRecvMessage(
    IBCS_CHANNEL_T *channel, void *data, uint32_t cap, uint32_t *actualLen,
    uint32_t timeoutMs)
{
    try
    {
        if (nullptr == actualLen)
        {
            return IBCS_INVALID;
        }
        *actualLen = 0U;
        if (nullptr == channel)
        {
            return IBCS_INVALID;
        }
        if ((0U < cap) && (nullptr == data))
        {
            return IBCS_INVALID;
        }
        const ibcs::internal::IBCS_DEADLINE_T deadline(timeoutMs);
        return ibcs::internal::recvMessage(channel, data, cap, actualLen,
                                           deadline);
    }
    catch (const std::bad_alloc &)
    {
        return IBCS_NOMEM;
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
