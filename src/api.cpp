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
 **********************************************************************/
#include <exception>
#include <new>

#include "channel.hpp"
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
        return ibcs::internal::openChannel(role, endpoint, channelOut);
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
