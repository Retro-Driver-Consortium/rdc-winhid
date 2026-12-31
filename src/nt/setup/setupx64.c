/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "setupx64.h"
#include "realsys.h"
#include "facthash.h"

#define MANIFEST "SHA256.TXT"
#define NEXT_MANIFEST "SHA256.NEW" /* of an upgrade that was cut, infsetup.c */
#define MANIFEST_FOLDER "nt-x64"
#define MANIFEST_LINE (SETUP_ROOT + 68)
#define REPARSE_ATTRIBUTE 0x400
#define HANDLE_INHERIT 1UL              /* HANDLE_FLAG_INHERIT */

typedef BOOL (WINAPI *pipe_fn)(PHANDLE, PHANDLE, LPSECURITY_ATTRIBUTES, DWORD);
typedef BOOL (WINAPI *inherit_fn)(HANDLE, DWORD, DWORD);
typedef LONG (WINAPI *uuid_fn)(GUID *);

static int same_bytes(const void *a, const void *b, unsigned size)
{
    const unsigned char *left = a, *right = b;
    while (size--)
        if (*left++ != *right++)
            return 0;
    return 1;
}

static void copy_bytes(void *to, const void *from, unsigned size)
{
    unsigned char *d = to;
    const unsigned char *s = from;
    while (size--)
        *d++ = *s++;
}

/* --- frames ------------------------------------------------------------ */

/* The digest is the last member of either frame and covers all before it. */
static void frame_digest(const void *frame, unsigned size, unsigned char *digest)
{
    struct fact_hash hash;
    hash_begin(&hash);
    hash_add(&hash, frame, size - SETUP_X64_DIGEST);
    hash_end(&hash, digest);
}

static int sealed(const void *frame, unsigned size, const unsigned char *digest)
{
    unsigned char actual[SETUP_X64_DIGEST];
    frame_digest(frame, size, actual);
    return same_bytes(actual, digest, sizeof(actual));
}

void x64_seal_request(struct setup_x64_request *q)
{
    q->version = SETUP_X64_VERSION;
    q->length = sizeof(*q);
    frame_digest(q, sizeof(*q), q->digest);
}

int x64_request_sealed(const struct setup_x64_request *q)
{
    return q->version == SETUP_X64_VERSION && q->length == sizeof(*q) &&
           sealed(q, sizeof(*q), q->digest);
}

void x64_seal_reply(struct setup_x64_reply *a)
{
    a->version = SETUP_X64_VERSION;
    a->length = sizeof(*a);
    frame_digest(a, sizeof(*a), a->digest);
}

int x64_reply_sealed(const struct setup_x64_reply *a)
{
    return a->version == SETUP_X64_VERSION && a->length == sizeof(*a) &&
           sealed(a, sizeof(*a), a->digest);
}

/* --- worker image ------------------------------------------------------ */

static int join(char *path, const char *directory, const char *leaf)
{
    unsigned n = (unsigned)lstrlenA(directory);
    if (!n || n + 1 + (unsigned)lstrlenA(leaf) >= SETUP_ROOT)
        return 0;
    lstrcpyA(path, directory);
    if (path[n - 1] != '\\')
        path[n++] = '\\';
    lstrcpyA(path + n, leaf);
    return 1;
}

static HANDLE open_plain(const char *path)
{
    DWORD attributes = GetFileAttributesA(path);
    if (attributes == (DWORD)-1 ||
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | REPARSE_ATTRIBUTE)))
        return INVALID_HANDLE_VALUE;
    return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* One inventory row, "<64 lower-case hex digits>  <path>" and CR LF. */
static int manifest_row(char *line, unsigned length, unsigned char *digest)
{
    unsigned i;
    if (length < 68 || line[length - 1] != '\r' || line[64] != ' ' || line[65] != ' ')
        return 0;
    for (i = 0; i < SETUP_X64_DIGEST; ++i) {
        int high = hex_digit(line[2 * i]), low = hex_digit(line[2 * i + 1]);
        if (high < 0 || low < 0)
            return 0;
        digest[i] = (unsigned char)(high * 16 + low);
    }
    line[length - 1] = 0;
    return 1;
}

/* The digest of the single worker row. A malformed inventory is refused
 * whole, even when the row itself can be read. */
static int manifest_digest(const char *path, unsigned char *expected)
{
    unsigned char buffer[1024], digest[SETUP_X64_DIGEST];
    char line[MANIFEST_LINE];
    unsigned used = 0, found = 0, i;
    HANDLE file = open_plain(path);
    DWORD size;
    BOOL ok;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &size, NULL)) != 0 && size) {
        for (i = 0; i < size; ++i) {
            if (buffer[i] != '\n') {
                if (used == sizeof(line) || !buffer[i] || buffer[i] > 127)
                    goto refused;
                line[used++] = (char)buffer[i];
                continue;
            }
            if (!manifest_row(line, used, digest))
                goto refused;
            used = 0;
            if (!lstrcmpiA(line + 66, SETUP_X64_ROW)) {
                ++found;
                copy_bytes(expected, digest, sizeof(digest));
            }
        }
    }
    CloseHandle(file);
    return ok && !used && found == 1;
refused:
    CloseHandle(file);
    return 0;
}

/* The release inventory lies in the folder above nt-x64. The installed
 * entry finds its copy beside itself in the application directory. */
static int manifest_path(const struct real_system *r, const char *name, char *path)
{
    char root[SETUP_ROOT];
    unsigned n = (unsigned)lstrlenA(r->package_dir);
    if (!lstrcmpiA(r->package_dir, r->install_dir))
        return join(path, r->install_dir, name);
    lstrcpyA(root, r->package_dir);
    while (n && root[n - 1] != '\\')
        --n;
    if (lstrcmpiA(name, MANIFEST) || n < 3 ||
        lstrcmpiA(root + n, MANIFEST_FOLDER))
        return 0;
    root[n - 1] = 0;
    return join(path, root, MANIFEST);
}

static unsigned long value_at(const unsigned char *head, unsigned at, unsigned bytes)
{
    unsigned long value = 0;
    while (bytes--)
        value = (value << 8) | head[at + bytes];
    return value;
}

/* A PE32+ console program for AMD64, from its first bytes. */
static int native_image(const unsigned char *head, unsigned size)
{
    unsigned long pe;
    if (size < 64 || head[0] != 'M' || head[1] != 'Z')
        return 0;
    pe = value_at(head, 60, 4);
    if (pe < 64 || pe > size || size - pe < 24 + 112 || value_at(head, (unsigned)pe, 4) != 0x4550)
        return 0;
    head += pe;
    return value_at(head, 4, 2) == 0x8664 &&            /* IMAGE_FILE_MACHINE_AMD64 */
           value_at(head, 20, 2) >= 112 &&              /* the PE32+ optional header */
           (value_at(head, 22, 2) & 0x2002) == 2 &&     /* executable, not a DLL */
           value_at(head, 24, 2) == 0x20b &&
           value_at(head, 24 + 68, 2) == 3;             /* console subsystem */
}

static HANDLE open_listed(const struct real_system *r, const char *inventory, char *path)
{
    char manifest[SETUP_ROOT];
    unsigned char buffer[4096], head[1024], expected[SETUP_X64_DIGEST], actual[SETUP_X64_DIGEST];
    struct fact_hash hash;
    unsigned kept = 0, i;
    HANDLE file;
    DWORD size;
    BOOL ok;

    if (!manifest_path(r, inventory, manifest) || !join(path, r->package_dir, SETUP_X64_IMAGE) ||
        !manifest_digest(manifest, expected))
        return INVALID_HANDLE_VALUE;
    file = open_plain(path);
    if (file == INVALID_HANDLE_VALUE)
        return file;
    hash_begin(&hash);
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &size, NULL)) != 0 && size) {
        hash_add(&hash, buffer, size);
        for (i = 0; i < size && kept < sizeof(head); ++i)
            head[kept++] = buffer[i];
    }
    hash_end(&hash, actual);
    if (ok && same_bytes(actual, expected, sizeof(actual)) && native_image(head, kept))
        return file;
    CloseHandle(file);
    return INVALID_HANDLE_VALUE;
}

/* An upgrade replaces the installed worker and its inventory one after the
 * other. The new inventory is there under its own name before both. */
HANDLE x64_open_worker(const struct real_system *r, char *path)
{
    HANDLE file = open_listed(r, MANIFEST, path);
    return file != INVALID_HANDLE_VALUE ? file : open_listed(r, NEXT_MANIFEST, path);
}

/* --- session ----------------------------------------------------------- */

static void set_result(struct setup_result *r, enum setup_exit code, enum setup_reason reason)
{
    real_zero(r, sizeof(*r));
    r->code = code;
    r->reason = reason;
    r->removal_command.presence = STATE_ABSENT;
}

static void close_handle(HANDLE *handle)
{
    if (*handle)
        CloseHandle(*handle);
    *handle = NULL;
}

/* A pipe whose one end the worker inherits. */
static int open_pipe(pipe_fn create, inherit_fn inherit, HANDLE *read, HANDLE *write, int child_reads)
{
    if (!create(read, write, NULL, sizeof(struct setup_x64_request) * 2)) {
        *read = *write = NULL;
        return 0;
    }
    return inherit(child_reads ? *read : *write, HANDLE_INHERIT, HANDLE_INHERIT);
}

/* Read one frame and the end of the pipe. Anything shorter or longer is
 * no reply. The pipe ends when the worker closes its handle or ends. */
static int read_reply(HANDLE pipe, struct setup_x64_reply *reply)
{
    unsigned char *to = (unsigned char *)reply, extra;
    DWORD used = 0, got;
    while (used < sizeof(*reply)) {
        if (!ReadFile(pipe, to + used, sizeof(*reply) - used, &got, NULL) || !got)
            return 0;
        used += got;
    }
    got = 0;
    return !ReadFile(pipe, &extra, 1, &got, NULL) && !got && GetLastError() == ERROR_BROKEN_PIPE;
}

static int reply_bound(const struct setup_x64_reply *a, const struct setup_x64_request *q,
                       unsigned long worker)
{
    return a->caller == q->caller && a->worker == worker &&
           same_bytes(a->nonce, q->nonce, sizeof(a->nonce)) &&
           same_bytes(a->request, q->digest, sizeof(a->request)) &&
           a->operation == q->operation && a->mode == q->mode &&
           a->kind == (unsigned long)(q->mode == SETUP_PREVIEW ? X64_REPLY_PLAN : X64_REPLY_RESULT);
}

static int reply_valid(const struct setup_x64_reply *a, unsigned long exit_status)
{
    const unsigned long all = CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL | CMP_HOSTED | CMP_COMMON;
    if (a->code > EXIT_OWNER || a->reason > REASON_OLD_PLATFORM_INPUT || a->planned > 1 ||
        a->restart > 1 || a->target_count > SETUP_LIMIT || a->steps > SETUP_LIMIT ||
        a->plan_result > EXIT_OWNER || a->plan_reason > REASON_OLD_PLATFORM_INPUT ||
        ((a->selected | a->blocked) & ~all) ||
        exit_status != setup_exit_code((enum setup_exit)a->code))
        return 0;
    if (!a->planned && (a->plan_result || a->plan_reason || a->selected || a->blocked || a->steps))
        return 0;
    /* A preview changes nothing, so it cannot ask for a restart. */
    return a->kind != X64_REPLY_PLAN ||
           (!a->restart && !a->target_count && a->code != EXIT_RESTART);
}

static int session_nonce(unsigned char *nonce)
{
    uuid_fn create = (uuid_fn)real_resolve("rpcrt4.dll", "UuidCreate", OS_NT31);
    GUID id;
    LONG status;
    if (!create)
        return 0;
    real_zero(&id, sizeof(id));
    status = create(&id);
    if (status != 0 && status != 1824L)     /* RPC_S_UUID_LOCAL_ONLY */
        return 0;
    copy_bytes(nonce, &id, SETUP_X64_NONCE);
    return 1;
}

int x64_session(const char *path, HANDLE image, struct setup_x64_request *q, x64_create create,
                struct setup_result *result)
{
    pipe_fn pipe = (pipe_fn)real_resolve("kernel32.dll", "CreatePipe", OS_OTHER);
    inherit_fn inherit = (inherit_fn)real_resolve("kernel32.dll", "SetHandleInformation", OS_OTHER);
    HANDLE request_read = NULL, request_write = NULL, reply_read = NULL, reply_write = NULL;
    char command[SETUP_ROOT + 24];
    struct setup_x64_reply reply;
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    DWORD written, status = 0;
    int sent, received, started = 0;

    q->caller = GetCurrentProcessId();
    set_result(result, EXIT_REFUSED, REASON_ACCESS);
    if (pipe && inherit && session_nonce(q->nonce) &&
        open_pipe(pipe, inherit, &request_read, &request_write, 1) &&
        open_pipe(pipe, inherit, &reply_read, &reply_write, 0)) {
        x64_seal_request(q);
        /* Handle values have 32 significant bits in both environments. */
        wsprintfA(command, "\"%s\" %lx %lx", path, (unsigned long)(UINT_PTR)request_read,
                  (unsigned long)(UINT_PTR)reply_write);
        real_zero(&startup, sizeof(startup));
        startup.cb = sizeof(startup);
        /* The worker is a console program. It shares the console of
         * RDCHCMD.EXE and gets none from the windowed entry. */
        started = create(path, command, NULL, NULL, TRUE, q->console ? 0 : DETACHED_PROCESS, NULL,
                         NULL, &startup, &process) != 0;
    }
    if (image != INVALID_HANDLE_VALUE)
        CloseHandle(image);
    close_handle(&request_read);
    close_handle(&reply_write);
    if (!started) {
        close_handle(&request_write);
        close_handle(&reply_read);
        return 0;
    }
    CloseHandle(process.hThread);
    sent = WriteFile(request_write, q, sizeof(*q), &written, NULL) && written == sizeof(*q);
    close_handle(&request_write);
    real_zero(&reply, sizeof(reply));
    received = read_reply(reply_read, &reply);
    close_handle(&reply_read);
    received &= WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
                GetExitCodeProcess(process.hProcess, &status) != 0;
    CloseHandle(process.hProcess);

    if (sent && received && x64_reply_sealed(&reply) &&
        reply_bound(&reply, q, process.dwProcessId) && reply_valid(&reply, status)) {
        set_result(result, (enum setup_exit)reply.code, (enum setup_reason)reply.reason);
        result->verified = (unsigned)reply.verified;
        result->unresolved = (unsigned)reply.unresolved;
        result->restart = (int)reply.restart;
        return 1;
    }
    /* A preview writes nothing, whatever became of the worker. Otherwise
     * the worker may have changed the system before it was lost: the
     * outcome is unknown, the record tells the next run. */
    set_result(result, q->mode == SETUP_PREVIEW ? EXIT_REFUSED : EXIT_FAILED,
               q->mode == SETUP_PREVIEW ? REASON_REQUEST : REASON_EVIDENCE);
    return 0;
}

void x64_fill_request(struct setup_x64_request *request, const struct setup_args *a,
                      int other_launch_image)
{
    struct setup_x64_request q;
    real_zero(&q, sizeof(q));
    q.family = a->request.family;
    q.operation = a->request.operation;
    q.mode = a->request.mode;
    q.selected = a->request.selected;
    q.previous = a->request.previous;
    q.purge = a->request.purge;
    q.log_requested = a->request.log_requested;
    q.yes_requested = a->request.yes_requested;
    q.usb = (unsigned long)(a->usb + 1);
    q.serial = (unsigned long)(a->serial + 1);
    copy_bytes(q.serial_choice, a->request.serial, sizeof(q.serial_choice));
    q.console = a->console;
    q.nopause = a->nopause;
    q.recover = a->recover;
    q.restore = a->restore;
    q.untried_touch = a->untried_touch;
    q.untried_apple = a->untried_apple;
    q.untried_elan = a->untried_elan;
    q.other_launch_image = other_launch_image;
    lstrcpyA(q.log_path, a->log_path);
    lstrcpyA(q.folder, a->folder);
    copy_bytes(request, &q, sizeof(q));
}

int x64_launch(const struct real_system *r, const struct setup_args *a, struct setup_result *result)
{
    struct setup_x64_request q;
    char path[SETUP_ROOT];
    HANDLE image = x64_open_worker(r, path);
    if (image == INVALID_HANDLE_VALUE) {
        set_result(result, EXIT_REFUSED, REASON_SOURCE);
        return 0;
    }
    x64_fill_request(&q, a, r->other_launch_image);
    return x64_session(path, image, &q, CreateProcessA, result);
}
