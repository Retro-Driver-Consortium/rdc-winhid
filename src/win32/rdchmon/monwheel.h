/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONWHEEL_H
#define RDCH_MONWHEEL_H
#include <windows.h>

void mon_wheel_start(HWND, unsigned, HANDLE);
void mon_wheel_settings(HKEY);
int mon_wheel_message(UINT, WPARAM, LPARAM);
int mon_wheel_stop(void);
#endif
