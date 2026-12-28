/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>

HGLOBAL WINAPI inventory_alloc(UINT flags, SIZE_T bytes);
HGLOBAL WINAPI inventory_free(HGLOBAL block);

#define GlobalAlloc inventory_alloc
#define GlobalFree inventory_free
