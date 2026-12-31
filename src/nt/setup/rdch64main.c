/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "setupx64.h"
#include "realsys.h"

/* The worker end of the session in setupx64.h (record 0011, section 7.6.8
 * item 10). RDCH64.EXE runs the entry in setupmain.c with SETUP_NATIVE_WORKER
 * set: the entry takes its arguments from x64_worker_open instead of the
 * command line and hands its final result to x64_worker_reply. */

typedef LONG (WINAPI *query_process_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

/* ProcessBasicInformation, class 0 (winternl.h). */
struct process_basic {
    INT_PTR status;
    void *peb;
    UINT_PTR affinity;
    INT_PTR priority;
    UINT_PTR id, parent;
};

static struct {
    HANDLE reply;
    struct setup_x64_request request;
} session;

static const char *skip_space(const char *p)
{
    while (*p == ' ')
        ++p;
    return p;
}

static const char *handle_word(const char *p, HANDLE *handle)
{
    UINT_PTR value = 0;
    unsigned digits = 0;
    for (p = skip_space(p); *p && *p != ' '; ++p, ++digits) {
        if (digits == 8 || !((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f')))
            return NULL;
        value = value * 16 + (*p <= '9' ? *p - '0' : *p - 'a' + 10);
    }
    *handle = (HANDLE)value;
    return digits && value ? p : NULL;
}

/* "<image path>" <request handle> <reply handle>, both in hexadecimal. */
static int session_handles(const char *p, HANDLE *request, HANDLE *reply)
{
    if (*p++ != '"')
        return 0;
    while (*p && *p != '"')
        ++p;
    if (!*p++ || *p != ' ')
        return 0;
    p = handle_word(p, request);
    if (p)
        p = handle_word(p, reply);
    return p && !*p && *request != *reply && GetFileType(*request) == FILE_TYPE_PIPE &&
           GetFileType(*reply) == FILE_TYPE_PIPE;
}

/* The request and then the end of the pipe. */
static int read_request(HANDLE pipe, struct setup_x64_request *q)
{
    unsigned char *to = (unsigned char *)q, extra;
    DWORD used = 0, got;
    while (used < sizeof(*q)) {
        if (!ReadFile(pipe, to + used, sizeof(*q) - used, &got, NULL) || !got)
            return 0;
        used += got;
    }
    got = 0;
    return !ReadFile(pipe, &extra, 1, &got, NULL) && !got && GetLastError() == ERROR_BROKEN_PIPE;
}

static unsigned long parent_process(void)
{
    query_process_fn query = (query_process_fn)real_resolve("NTDLL.DLL", "NtQueryInformationProcess",
                                                            OS_NT31);
    struct process_basic basic;
    ULONG size = 0;
    real_zero(&basic, sizeof(basic));
    if (!query || query(GetCurrentProcess(), 0, &basic, sizeof(basic), &size) < 0 ||
        size != sizeof(basic))
        return 0;
    return (unsigned long)basic.parent;
}

static int text_closed(const char *text, unsigned size)
{
    while (size--)
        if (!*text++)
            return 1;
    return 0;
}

/* Only what the argument parser can produce for this family. */
static int request_valid(const struct setup_x64_request *q)
{
    const unsigned long all = CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL | CMP_HOSTED;
    int preview = q->mode == SETUP_PREVIEW;
    if (q->family != SETUP_NT_X64 || q->operation > SETUP_UNINSTALL || q->mode > SETUP_PREVIEW ||
        ((q->selected | q->previous) & ~all) || q->purge > 1 || q->log_requested > 1 ||
        q->yes_requested > 1 || q->usb > 2 || q->console > 1 || q->nopause > 1 ||
        q->recover > 1 || q->restore > 1 || q->other_launch_image > 1 || q->serial > 2 ||
        q->untried_touch > 1 || q->untried_apple > 1 || q->untried_elan > 1 ||
        ((q->untried_touch | q->untried_apple | q->untried_elan) &&
         (q->operation == SETUP_UNINSTALL || q->recover || q->restore)) ||
        !text_closed(q->serial_choice, sizeof(q->serial_choice)) ||
        (q->serial == 2) != (q->serial_choice[0] != 0) ||
        !text_closed(q->log_path, sizeof(q->log_path)) ||
        !text_closed(q->folder, sizeof(q->folder)))
        return 0;
    if (q->folder[0]) {
        char folder[SETUP_FOLDER];
        if (!setup_folder_text(q->folder, folder) || lstrcmpA(q->folder, folder) ||
            q->operation == SETUP_UNINSTALL || q->recover || q->restore)
            return 0;
    }
    return q->log_requested == (unsigned long)(q->log_path[0] != 0) &&
           q->yes_requested == (unsigned long)(q->mode == SETUP_UNATTENDED) &&
           !(preview && q->log_requested) &&
           (q->console || (!q->log_requested && !q->yes_requested)) &&
           !(q->restore && (q->mode != SETUP_INTERACTIVE || q->operation != SETUP_INSTALL || q->purge ||
                            q->console || q->recover || q->usb != 1 || q->serial != 1)) &&
           !(q->recover && (preview || q->operation != SETUP_INSTALL || q->purge ||
                            q->yes_requested || q->usb != 1 || q->serial != 1));
}

int x64_worker_open(const char *command_line, struct setup_args *a, int *other_launch_image)
{
    struct setup_x64_request *q = &session.request;
    HANDLE pipe, reply;
    int ok;

    if (!session_handles(command_line, &pipe, &reply))
        return 0;
    /* No program that Setup starts may hold the session open. */
    ok = SetHandleInformation(pipe, HANDLE_FLAG_INHERIT, 0) &&
         SetHandleInformation(reply, HANDLE_FLAG_INHERIT, 0) &&
         read_request(pipe, q) && x64_request_sealed(q) && q->caller &&
         q->caller == parent_process() && request_valid(q);
    CloseHandle(pipe);
    if (!ok) {
        CloseHandle(reply);
        return 0;
    }
    session.reply = reply;
    real_zero(a, sizeof(*a));
    a->request.family = SETUP_NT_X64;
    a->request.operation = (enum setup_operation)q->operation;
    a->request.mode = (enum setup_mode)q->mode;
    a->request.selected = (unsigned)q->selected;
    a->request.previous = (unsigned)q->previous;
    a->request.purge = (int)q->purge;
    a->request.log_requested = (int)q->log_requested;
    a->request.yes_requested = (int)q->yes_requested;
    a->usb = (int)q->usb - 1;
    a->serial = (int)q->serial - 1;
    lstrcpyA(a->request.serial, q->serial_choice);
    a->console = (int)q->console;
    a->nopause = (int)q->nopause;
    a->recover = (int)q->recover;
    a->restore = (int)q->restore;
    a->untried_touch = (int)q->untried_touch;
    a->untried_apple = (int)q->untried_apple;
    a->untried_elan = (int)q->untried_elan;
    lstrcpyA(a->log_path, q->log_path);
    lstrcpyA(a->folder, q->folder);
    *other_launch_image = (int)q->other_launch_image;
    return 1;
}

int x64_worker_reply(enum setup_exit code, const struct setup_result *r, const struct setup_event *e)
{
    const struct setup_x64_request *q = &session.request;
    struct setup_x64_reply a;
    DWORD written = 0;
    unsigned i;
    int ok;

    if (!session.reply)
        return 0;
    real_zero(&a, sizeof(a));
    a.caller = q->caller;
    a.worker = GetCurrentProcessId();
    a.kind = q->mode == SETUP_PREVIEW ? X64_REPLY_PLAN : X64_REPLY_RESULT;
    a.operation = q->operation;
    a.mode = q->mode;
    a.code = code;
    a.reason = r->reason;
    if (e) {
        a.planned = 1;
        a.plan_result = e->result;
        a.plan_reason = e->reason;
        a.selected = e->selected;
        a.blocked = e->blocked;
        a.steps = e->steps;
    }
    a.verified = r->verified;
    a.unresolved = r->unresolved;
    a.target_count = r->target_count;
    a.restart = r->restart != 0;
    for (i = 0; i < sizeof(a.nonce); ++i)
        a.nonce[i] = q->nonce[i];
    for (i = 0; i < sizeof(a.request); ++i)
        a.request[i] = q->digest[i];
    x64_seal_reply(&a);
    ok = WriteFile(session.reply, &a, sizeof(a), &written, NULL) && written == sizeof(a);
    ok = CloseHandle(session.reply) && ok;
    session.reply = NULL;
    return ok;
}
