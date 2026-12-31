/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONTRAY_H
#define RDCH_MONTRAY_H
#include <windows.h>

void mon_tray_start(HWND, HINSTANCE, unsigned, unsigned, int, HANDLE);
void mon_tray_key(DWORD);
void mon_tray_setting(HKEY);
int mon_tray_pending(void);
void mon_tray_tick(void);
void mon_first_use(void);
void mon_tray_show(void);
void mon_tray_stop(void);
int mon_tray_message(UINT, WPARAM, LPARAM);
int mon_tray_argument(const char *);
HANDLE mon_gate_open(const char *, DWORD *);
void mon_gate_close(HANDLE);
#define mon_status_argument() mon_tray_argument("/STATUS")
#endif
