/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ibcs_config.h
 * Author:      IBCS Team
 * Description: Compile-time configuration macros for IBCS.
 * History:     2026-12-23  T002  initial configuration macros.
 *              2026-12-23  V0.3  add parentheses and U suffixes.
 **********************************************************************/
#ifndef IBCS_CONFIG_H
#define IBCS_CONFIG_H

/* Maximum single-frame message size M in bytes, range 38..2147483647. */
#ifndef IBCS_MAX_MESSAGE_BYTES
#define IBCS_MAX_MESSAGE_BYTES (4U * 1024U * 1024U)
#endif
/* Send high-water mark in messages, range 1..2147483646. */
#ifndef IBCS_SNDHWM
#define IBCS_SNDHWM (4U)
#endif
/* Receive high-water mark in messages, range 1..2147483646. */
#ifndef IBCS_RCVHWM
#define IBCS_RCVHWM (4U)
#endif
/* Default call timeout in milliseconds, range 0..4294967295. */
#ifndef IBCS_DEFAULT_TIMEOUT_MS
#define IBCS_DEFAULT_TIMEOUT_MS (1000U)
#endif

/* Application policy for replaceable RESULT observations only. */
#ifndef IBCS_RESULT_PREFER_LATEST
#define IBCS_RESULT_PREFER_LATEST (1U)
#endif

#if (IBCS_MAX_MESSAGE_BYTES) < 38 || (IBCS_MAX_MESSAGE_BYTES) > 2147483647
#error "IBCS_MAX_MESSAGE_BYTES outside 38..2147483647"
#endif
#if (IBCS_SNDHWM) < 1 || (IBCS_SNDHWM) > 2147483646 || (IBCS_RCVHWM) < 1 || \
    (IBCS_RCVHWM) > 2147483646
#error "IBCS HWM outside 1..2147483646"
#endif
#if (IBCS_DEFAULT_TIMEOUT_MS) < 0 || (IBCS_DEFAULT_TIMEOUT_MS) > 4294967295ULL
#error "Invalid IBCS_DEFAULT_TIMEOUT_MS"
#endif
#if (IBCS_RESULT_PREFER_LATEST) != 0 && (IBCS_RESULT_PREFER_LATEST) != 1
#error "IBCS_RESULT_PREFER_LATEST must be 0 or 1"
#endif

/* Check the expressions in the consumer's language as well. */
#ifdef __cplusplus
static_assert((IBCS_MAX_MESSAGE_BYTES) >= 38 &&
                  (IBCS_MAX_MESSAGE_BYTES) <= 2147483647,
              "M");
static_assert((IBCS_SNDHWM) >= 1 && (IBCS_SNDHWM) <= 2147483646, "SNDHWM");
static_assert((IBCS_RCVHWM) >= 1 && (IBCS_RCVHWM) <= 2147483646, "RCVHWM");
static_assert((unsigned long long)(IBCS_DEFAULT_TIMEOUT_MS) <= 4294967295ULL,
              "timeout");
static_assert((IBCS_RESULT_PREFER_LATEST) == 0 ||
                  (IBCS_RESULT_PREFER_LATEST) == 1,
              "policy");
#else
_Static_assert((IBCS_MAX_MESSAGE_BYTES) >= 38 &&
                   (IBCS_MAX_MESSAGE_BYTES) <= 2147483647,
               "M");
_Static_assert((IBCS_SNDHWM) >= 1 && (IBCS_SNDHWM) <= 2147483646, "SNDHWM");
_Static_assert((IBCS_RCVHWM) >= 1 && (IBCS_RCVHWM) <= 2147483646, "RCVHWM");
_Static_assert((unsigned long long)(IBCS_DEFAULT_TIMEOUT_MS) <= 4294967295ULL,
               "timeout");
_Static_assert((IBCS_RESULT_PREFER_LATEST) == 0 ||
                   (IBCS_RESULT_PREFER_LATEST) == 1,
               "policy");
#endif
#endif
