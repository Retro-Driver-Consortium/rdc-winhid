/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef HIDLOG_H
#define HIDLOG_H

#include "core.h"
#include "rdchdiag.h"

void hid_log_init(u32 level_read);
int hid_log_set_level(u32 level);
const struct rdch_log_head *hid_log_head(void);
void hid_log_emit(const char *line, int length);
#ifdef PKG_HID
#ifdef RDCH_I2C_TRACE
void hid_log_i2c_setup(u32 ms, unsigned device, int follows, int has_pin,
                       unsigned pin, int readable, int seen);
#endif
void hid_log_copy(char *dst, u32 max, u32 *outlen);
void hid_log_set_serial(int enabled);
int hid_log_serial_enabled(void);
/* Pending and clear are called with interrupts masked. */
int hid_log_serial_pending(void);
void hid_log_serial_clear(void);
void hid_log_serial_drain(void);
#endif

/* winlib's va_list formatter is
 * private, so use a C89 tuple to call ksnprintf once with the original
 * arguments. Example: HID_LOG(level, (HID_LOG_BUFFER "ps2: %u\n", n)).
 * The buffer keeps the same truncation limit as winlib. */
#define HID_LOG_BUFFER hid_log_line_, (u32)sizeof(hid_log_line_),
#define HID_LOG(level, args) do { \
    if (rdch_log_allows(hid_log_head(), (level))) { \
        char hid_log_line_[200]; \
        int hid_log_len_ = ksnprintf args; \
        hid_log_emit(hid_log_line_, hid_log_len_); \
    } \
} while (0)

#endif
