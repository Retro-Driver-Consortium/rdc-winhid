/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SETUPX64_H
#define RDC_SETUPX64_H
#include <windows.h>
#include "setupargs.h"
#include "setupreal.h"

/* The session between the 32-bit nt-x64 Setup entry and its native worker
 * RDCH64.EXE (record 0011, section 7.6.8 item 10). The launcher verifies
 * the worker image, starts it with two private pipe handles on its command
 * line, writes one request and accepts one reply. The worker shows every
 * Setup window and all console text itself. The launcher only waits, and
 * speaks for itself when no valid reply arrives.
 *
 * Both frames hold only 32-bit fields and byte arrays, so both compilers
 * give them one layout. */
#define SETUP_X64_VERSION 3UL
#define SETUP_X64_NONCE 16
#define SETUP_X64_DIGEST 32
#define SETUP_X64_IMAGE "RDCH64.EXE"
#define SETUP_X64_ROW "nt-x64/RDCH64.EXE"

struct setup_x64_request {
    unsigned long version, length;
    unsigned long caller;               /* process ID of the launcher */
    unsigned long family, operation, mode, selected, previous;
    unsigned long purge, log_requested, yes_requested;
    unsigned long usb;                  /* the choice plus one */
    unsigned long console, nopause, recover, restore;
    unsigned long other_launch_image;   /* the launcher is not SETUP.EXE */
    unsigned long serial;               /* the serial choice plus one */
    unsigned long untried_touch, untried_apple, untried_elan;
    char serial_choice[SETUP_SERIAL_CHOICE];
    char log_path[SETUP_ROOT];
    char folder[SETUP_FOLDER];          /* /DIR=, or empty */
    unsigned char nonce[SETUP_X64_NONCE];
    unsigned char digest[SETUP_X64_DIGEST];
};

enum setup_x64_kind { X64_REPLY_PLAN = 1, X64_REPLY_RESULT };

struct setup_x64_reply {
    unsigned long version, length;
    unsigned long caller, worker;       /* process IDs of both ends */
    unsigned long kind, operation, mode;
    unsigned long code, reason;         /* the final enum setup_exit and reason */
    unsigned long planned;              /* the plan fields below hold a plan */
    unsigned long plan_result, plan_reason, selected, blocked, steps;
    unsigned long verified, unresolved, target_count, restart;
    unsigned char nonce[SETUP_X64_NONCE];
    unsigned char request[SETUP_X64_DIGEST];
    unsigned char digest[SETUP_X64_DIGEST];
};

/* Seal a filled frame, or check the version, length and digest of one. */
void x64_seal_request(struct setup_x64_request *);
int x64_request_sealed(const struct setup_x64_request *);
void x64_seal_reply(struct setup_x64_reply *);
int x64_reply_sealed(const struct setup_x64_reply *);

/* Open RDCH64.EXE beside the running entry. The image is returned open and
 * shared for reading only, so that it stays the verified one until it has
 * started. path receives SETUP_ROOT bytes. */
HANDLE x64_open_worker(const struct real_system *, char *path);

typedef BOOL (WINAPI *x64_create)(LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
                                  BOOL, DWORD, LPVOID, LPCSTR, LPSTARTUPINFOA,
                                  LPPROCESS_INFORMATION);
/* Run one session with the given image. Return nonzero when result is the
 * worker's own, already shown to the user, and zero when result is the
 * launcher's refusal or failure and still has to be shown. */
int x64_session(const char *path, HANDLE image, struct setup_x64_request *, x64_create,
                struct setup_result *);
int x64_launch(const struct real_system *, const struct setup_args *, struct setup_result *);
/* What of the launcher's arguments the worker gets. A field of setup_args
 * that nt-x64 takes has to be carried here and in x64_worker_open; a change
 * of the request needs a new SETUP_X64_VERSION. */
void x64_fill_request(struct setup_x64_request *, const struct setup_args *,
                      int other_launch_image);

/* rdch64main.c, in the worker only. x64_worker_open authenticates the
 * session and returns the request; the caller reads no target before it
 * succeeds. x64_worker_reply sends the one reply and ends the session. */
int x64_worker_open(const char *command_line, struct setup_args *, int *other_launch_image);
int x64_worker_reply(enum setup_exit, const struct setup_result *, const struct setup_event *);
#endif
