/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_WINAPI_H
#define RDCH_WINAPI_H

#include "rdchword.h"

#define RDCH_WIN_READ 0x80000000UL
#define RDCH_WIN_WRITE 0x40000000UL
#define RDCH_WIN_SHARE_READ 1
#define RDCH_WIN_SHARE_RW 3
#define RDCH_WIN_CREATE_NEW 1
#define RDCH_WIN_CREATE_ALWAYS 2
#define RDCH_WIN_OPEN_EXISTING 3
#define RDCH_WIN_OPEN_ALWAYS 4
#define RDCH_WIN_NOT_FOUND 2
#define RDCH_WIN_PATH_NOT_FOUND 3
#define RDCH_WIN_DENIED 5
#define RDCH_WIN_SHARING 32
#define RDCH_WIN_EXISTS 183
#define RDCH_WIN_DIRECTORY 0x10u
#define RDCH_WIN_REPARSE_POINT 0x400u
#define RDCH_WIN_TOO_LARGE 223
#define RDCH_WIN_MORE_DATA 234
#define RDCH_WIN_BINARY 3
#define RDCH_WIN_MULTI 7
#define RDCH_WIN_QUERY 1
#define RDCH_WIN_SET 2
#define RDCH_WIN_WAIT_ABANDONED 128
#define RDCH_WIN_WAIT_TIMEOUT 258

/* Error-returning calls use Win32 error numbers, with zero for success.
 * All opens are private. The registry root is HKEY_LOCAL_MACHINE.
 * open_mutex checks object type on both platforms. On NT its creation
 * must use the restricted DACL, and validate_mutex checks owner and DACL. */
struct rdch_winapi {
    unsigned (*open_file)(const char *, rdch_u32, rdch_u32, rdch_u32, void **);
    unsigned (*close)(void *);
    unsigned (*read_file)(void *, void *, rdch_u32, rdch_u32 *);
    /* On an unrepresentable end position, return RDCH_WIN_TOO_LARGE. */
    unsigned (*seek_file)(void *, int, rdch_u32, rdch_u32 *);
    unsigned (*write_file)(void *, const void *, rdch_u32, rdch_u32 *);
    unsigned (*flush_file)(void *);
    unsigned (*move_file)(const char *, const char *);
    unsigned (*delete_file)(const char *);
    unsigned (*mkdir)(const char *);
    unsigned (*attributes)(const char *, rdch_u32 *);
    unsigned (*reset_drive)(unsigned);
    void (*sleep)(unsigned);
    int (*version)(int *, unsigned *);
    int (*native64)(void);

    unsigned (*open_key)(const char *, rdch_u32, void **);
    unsigned (*query_value)(void *, const char *, rdch_u32 *, void *, rdch_u32 *);
    unsigned (*set_value)(void *, const char *, rdch_u32, const void *, rdch_u32);
    unsigned (*delete_value)(void *, const char *);
    unsigned (*flush_key)(void *);
    unsigned (*close_key)(void *);

    unsigned (*open_mutex)(const char *, int, void **);
    int (*validate_mutex)(void *);
    rdch_u32 (*wait)(void *, unsigned);
    void (*release)(void *);
    /* NT 5 and later. Return a local volume device path for this directory. */
    unsigned (*backing_volume)(const char *, char *, unsigned);
};

extern const struct rdch_winapi rdch_winapi_real;
/* Separate admission DACL. Supply the canonical name and namespace
 * after family validation. Release and close via rdch_winapi_real. */
int rdch_win_setup_mutex(const char *, int nt, void **);
#endif
