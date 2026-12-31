/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONSERIAL_H
#define RDCH_MONSERIAL_H
#include <windows.h>
#include "calibcap.h"
#include "serialwire.h"

void mon_serial_start(HANDLE stop, const OSVERSIONINFOA *);
void mon_serial_stop(void);
void mon_serial_session_change(unsigned);
void mon_serial_notifications(void);
int mon_serial_view(rdch_u8 *, int *);
/* This program's own look at its screen, as the pipe answers Live: bytes. */
unsigned mon_serial_live(rdch_u8 *out, unsigned capacity);

void mon_zero(void *, unsigned);
DWORD mon_pipe_console(void);
HANDLE mon_pipe_guard(void);
DWORD mon_mutex_claim(const char *, HANDLE *);
int mon_mutex_security(PSECURITY_DESCRIPTOR, PACL, DWORD, PSID);
int mon_pipe_owner_security(PSECURITY_DESCRIPTOR, PSID);
int mon_pipe_dacl(PACL, DWORD, PSID, PSID, PSID, PSID);
int mon_pipe_start(int first, int remote_filter);
int mon_pipe_serving(void);
void mon_pipe_stop(void);
LONG mon_serial_epoch(void);
unsigned mon_serial_call(const struct rdch_pipe_request *, const void *, LONG, int, int,
                         const rdch_u8 *, rdch_u8 *, unsigned *);
void mon_serial_disconnect(const void *);
#endif
