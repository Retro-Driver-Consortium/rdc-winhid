/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HIDTRACE_H
#define HIDTRACE_H

#if defined(RDCH_DOS_RESIDENT)
/* Keyboard output can defer admission and all subsequent pad logging. */
#define HID_LOG(level, args) do { } while (0)
#define HID_LOG_DEBUG(level, args) do { } while (0)
#define HID_LOG_DEBUG2(level, args) do { } while (0)
#elif defined(RDCH_DOS_MODULE)
/* The module publishes binary evidence and has no client text log. */
#define HID_LOG_BUFFER
#define HID_LOG(level, args) do { } while (0)
#define HID_LOG_DEBUG(level, args) do { } while (0)
#define HID_LOG_DEBUG2(level, args) do { } while (0)
#elif defined(PKG_HID)
#include "hidlog.h"
#define HID_LOG_DEBUG(level, args) HID_LOG(level, args)
#define HID_LOG_DEBUG2(level, args) HID_LOG(level, args)
#elif defined(DOS_PROBE_LOG)
/* Acquisition timing must not affect the serial or screen log. */
extern char DOS_PROBE_LOG[256];
#define HID_LOG_BUFFER
#define DOS_PROBE_PRINTF(...) ksnprintf(DOS_PROBE_LOG, sizeof(DOS_PROBE_LOG), __VA_ARGS__)
#define HID_LOG(level, args) DOS_PROBE_PRINTF args
#define HID_LOG_DEBUG(level, args) do { if (dbg_level) DOS_PROBE_PRINTF args; } while (0)
#define HID_LOG_DEBUG2(level, args) do { if (dbg_level > 1) DOS_PROBE_PRINTF args; } while (0)
#else
/* The move-check build keeps exactly the original kprintf arguments. */
#define HID_LOG_BUFFER
#define HID_LOG(level, args) kprintf args
#define HID_LOG_DEBUG(level, args) DBG args
#define HID_LOG_DEBUG2(level, args) DBG2 args
#endif

#endif
