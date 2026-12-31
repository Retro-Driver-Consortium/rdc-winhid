/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: rdch64main.c setupx64.c setupargs.c */
/* s5-tests: x64_request_accepted x64_request_authenticated x64_request_wrong_frame x64_request_wrong_values x64_command_refused x64_reply_sent x64_switches_carried */
/* The worker end of the nt-x64 session (record 0011, section 7.6.8 item
 * 10), called in this process over real pipes. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "setupx64.h"
#include "facthash.h"
#pragma comment(lib, "user32.lib")

static const char *test;
static int failures, no_query;
static unsigned long parent;
static HANDLE request_read, request_write, reply_read, reply_write;
static struct setup_args args;
static int other_image;

#define CHECK(x) do { if (!(x)) { ++failures; printf("%s FAIL %d: %s\n", test, __LINE__, #x); } } while (0)

void real_zero(void *data, unsigned length)
{
    memset(data, 0, length);
}

static LONG WINAPI query_process(HANDLE process, ULONG class_id, PVOID out, ULONG size, PULONG used)
{
    CHECK(process == GetCurrentProcess() && class_id == 0 && size == 24);
    ((ULONG *)out)[5] = parent;
    *used = size;
    return 0;
}

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    HMODULE handle;
    (void)min_os;
    if (!strcmp(name, "NtQueryInformationProcess"))
        return no_query ? NULL : (void *)query_process;
    handle = LoadLibraryA(module);
    return handle ? (void *)GetProcAddress(handle, name) : NULL;
}

static void shut(HANDLE *h)
{
    if (*h)
        CloseHandle(*h);
    *h = NULL;
}

static void fill(struct setup_x64_request *q)
{
    unsigned i;
    memset(q, 0, sizeof(*q));
    q->caller = parent = 4321;
    q->family = SETUP_NT_X64;
    q->operation = SETUP_UPGRADE;
    q->mode = SETUP_UNATTENDED;
    q->yes_requested = 1;
    q->selected = CMP_PS2 | CMP_HIDI;
    q->usb = 0;
    q->serial = 2;
    strcpy(q->serial_choice, "COM2 elo");
    q->console = q->nopause = q->log_requested = 1;
    q->other_launch_image = 1;
    strcpy(q->log_path, "C:\\x.log");
    for (i = 0; i < sizeof(q->nonce); ++i)
        q->nonce[i] = (unsigned char)(i + 1);
}

/* Send size bytes and open the session as RDCH64.EXE would. */
static int open_bytes(const void *bytes, DWORD size)
{
    SECURITY_ATTRIBUTES inherit;
    char command[100];
    DWORD written;
    int ok;
    inherit.nLength = sizeof(inherit);
    inherit.lpSecurityDescriptor = NULL;
    inherit.bInheritHandle = TRUE;
    shut(&reply_read);
    CreatePipe(&request_read, &request_write, &inherit, 8192);
    CreatePipe(&reply_read, &reply_write, &inherit, 8192);
    WriteFile(request_write, bytes, size, &written, NULL);
    shut(&request_write);
    sprintf(command, "\"C:\\Media 1\\nt-x64\\RDCH64.EXE\" %lx %lx", (unsigned long)request_read,
            (unsigned long)reply_write);
    memset(&args, 0xcc, sizeof(args));
    ok = x64_worker_open(command, &args, &other_image);
    request_read = NULL;        /* closed by the worker, as is a refused reply pipe */
    if (!ok)
        reply_write = NULL;
    return ok;
}

static int open_request(struct setup_x64_request *q)
{
    x64_seal_request(q);
    return open_bytes(q, sizeof(*q));
}

/* A refused session sends nothing: the launcher reads the end of the pipe. */
static int silent(void)
{
    return !PeekNamedPipe(reply_read, NULL, 0, NULL, NULL, NULL) && GetLastError() == ERROR_BROKEN_PIPE;
}

static void end_session(void)
{
    struct setup_result r;
    memset(&r, 0, sizeof(r));
    x64_worker_reply(EXIT_DONE, &r, NULL);
    reply_write = NULL;
}

static void x64_request_accepted(void)
{
    struct setup_x64_request q;
    DWORD flags = 1;
    fill(&q);
    CHECK(open_request(&q));
    CHECK(args.request.family == SETUP_NT_X64 && args.request.operation == SETUP_UPGRADE &&
          args.request.mode == SETUP_UNATTENDED && args.request.selected == (CMP_PS2 | CMP_HIDI) &&
          !args.request.previous && !args.request.purge && args.request.log_requested == 1 &&
          args.request.yes_requested == 1);
    CHECK(args.serial == 1 && !strcmp(args.request.serial, "COM2 elo"));
    CHECK(args.usb == -1 && args.console == 1 && args.nopause == 1 &&
          !args.recover && !args.resume && !args.verify && !args.shellitems && other_image == 1);
    CHECK(!strcmp(args.log_path, "C:\\x.log"));
    CHECK(GetHandleInformation(reply_write, &flags) && !(flags & HANDLE_FLAG_INHERIT));
    end_session();
    fill(&q);
    q.operation = SETUP_INSTALL;
    q.mode = SETUP_INTERACTIVE;
    q.yes_requested = q.log_requested = q.console = 0;
    q.usb = 1;
    q.serial = 1;
    q.serial_choice[0] = 0;
    q.recover = 1;
    q.log_path[0] = 0;
    CHECK(open_request(&q) && args.recover == 1 && !args.console && !args.usb);
    end_session();
}

static void x64_request_authenticated(void)
{
    struct setup_x64_request q;
    fill(&q);
    parent = 4322;
    CHECK(!open_request(&q) && silent());
    fill(&q);
    q.caller = parent = 0;
    CHECK(!open_request(&q) && silent());
    fill(&q);
    no_query = 1;
    CHECK(!open_request(&q) && silent());
    no_query = 0;
}

static void reseal(struct setup_x64_request *q)
{
    struct fact_hash hash;
    hash_begin(&hash);
    hash_add(&hash, q, sizeof(*q) - sizeof(q->digest));
    hash_end(&hash, q->digest);
}

static void x64_request_wrong_frame(void)
{
    struct setup_x64_request q;
    unsigned char longer[sizeof(q) + 1];
    fill(&q);
    x64_seal_request(&q);
    q.digest[0] ^= 1;
    CHECK(!open_bytes(&q, sizeof(q)) && silent());
    fill(&q);
    x64_seal_request(&q);
    ++q.version;
    reseal(&q);
    CHECK(!open_bytes(&q, sizeof(q)) && silent());
    fill(&q);
    x64_seal_request(&q);
    --q.length;
    reseal(&q);
    CHECK(!open_bytes(&q, sizeof(q)) && silent());
    fill(&q);
    x64_seal_request(&q);
    CHECK(!open_bytes(&q, sizeof(q) - 1) && silent());
    memcpy(longer, &q, sizeof(q));
    longer[sizeof(q)] = 0;
    CHECK(!open_bytes(longer, sizeof(longer)) && silent());
}

static void x64_request_wrong_values(void)
{
    struct setup_x64_request q;
#define WRONG(change) do { fill(&q); change; CHECK(!open_request(&q) && silent()); } while (0)
    WRONG(q.family = SETUP_NT_X86);
    WRONG(q.operation = SETUP_UNINSTALL + 1);
    WRONG(q.mode = SETUP_PREVIEW + 1);
    WRONG(q.selected |= CMP_PROVIDER_FIRST);
    WRONG(q.previous = CMP_COMMON);
    WRONG(q.purge = 2);
    WRONG(q.usb = 3);
    WRONG(q.serial = 3);
    WRONG(q.serial = 0);
    WRONG(q.serial_choice[0] = 0);
    WRONG(memset(q.log_path, 'x', sizeof(q.log_path)); q.nonce[0] = 0);
    WRONG(q.log_requested = 0);
    WRONG(q.yes_requested = 0);
    WRONG(q.mode = SETUP_PREVIEW; q.yes_requested = 0);
    WRONG(q.console = 0);
    WRONG(q.recover = 1);
    WRONG(q.untried_touch = 2);
    WRONG(q.untried_apple = 2);
    WRONG(q.untried_elan = 2);
    WRONG(q.operation = SETUP_UNINSTALL; q.untried_touch = 1);
    WRONG(q.operation = SETUP_UNINSTALL; q.untried_apple = 1);
    WRONG(q.operation = SETUP_UNINSTALL; q.untried_elan = 1);
}

/* Every field of setup_args, in order. A carried one reaches the worker; the
 * others nt-x64 has no switch for. A new field fails the walk until it is
 * listed here. */
enum how { NUMBER, TEXT, NEVER };
#define FIELD(name, how) { offsetof(struct setup_args, name), sizeof(((struct setup_args *)0)->name), how, #name }
static const struct { size_t at, size; enum how how; const char *name; } fields[] = {
    FIELD(request.family, NUMBER), FIELD(request.operation, NUMBER), FIELD(request.mode, NUMBER),
    FIELD(request.selected, NUMBER), FIELD(request.previous, NUMBER), FIELD(request.purge, NUMBER),
    FIELD(request.log_requested, NUMBER), FIELD(request.yes_requested, NUMBER),
    FIELD(request.serial, TEXT), FIELD(usb, NUMBER), FIELD(pad, NEVER), FIELD(touchpad, NEVER),
    FIELD(i2c, NEVER), FIELD(serial, NUMBER), FIELD(untried_touch, NUMBER),
    FIELD(untried_apple, NUMBER), FIELD(untried_elan, NUMBER), FIELD(console, NUMBER),
    FIELD(nopause, NUMBER), FIELD(recover, NUMBER), FIELD(resume, NEVER), FIELD(verify, NEVER),
    FIELD(shellitems, NEVER), FIELD(detached, NEVER), FIELD(restore, NUMBER), FIELD(retry, NEVER),
    FIELD(log_path, TEXT), FIELD(folder, TEXT)
};
#define FIELDS (sizeof(fields) / sizeof(fields[0]))
/* 1: some command line gave the field another value than none. */
static unsigned char given_one[FIELDS];

/* One command line: what the launcher read is what the worker gets. */
static void carried(const char *line, int console)
{
    static struct setup_args given;
    struct setup_x64_request q;
    unsigned i;

    memset(&given, 0, sizeof(given));
    CHECK(setup_parse_args(line, SETUP_NT_X64, console, &given));
    setup_select(&given, CMP_HIDI, 1);
    x64_fill_request(&q, &given, 1);
    q.caller = parent = 4321;
    if (!open_request(&q)) {
        ++failures;
        printf("%s FAIL %d: refused: %s\n", test, __LINE__, line);
        return;
    }
    for (i = 0; i < FIELDS; ++i) {
        const char *a = (const char *)&given + fields[i].at, *b = (const char *)&args + fields[i].at;
        int same = fields[i].how == TEXT ? !strcmp(a, b) : !memcmp(a, b, fields[i].size);
        {
            size_t n;
            for (n = 0; n < fields[i].size; ++n)
                given_one[i] |= a[n] != 0;
        }
        if (!same) {
            ++failures;
            printf("%s FAIL %d: %s differs: %s\n", test, __LINE__, fields[i].name, line);
        }
    }
    CHECK(other_image == 1);
    end_session();
}

static void x64_switches_carried(void)
{
    static const char *const window[] = {
        "x", "x /upgrade", "x /uninstall", "x /uninstall /purge", "x /usb", "x /nousb",
        "x /serial=COM2,9600,elo", "x /noserial", "x /nousb /purge", "x /recover",
        "x /dir=D:\\RDC", "x /upgrade /dir=\"C:\\Program Files\\RDC\"", "x /panels", "x /apple", "x /elan", "x /untried-touch",
        "x /upgrade /panels /untried-apple /elan /usb /serial=COM1"
    };
    static const char *const typed[] = {
        "x /list", "x /yes", "x /unattended /nopause", "x /yes /log C:\\x.log",
        "x /yes /untried-elan", "x /unattended /untried-touch /untried-apple", "x /list /untried-elan"
    };
    static const char *const refused[] = {
        "x /i2c", "x /noi2c", "x /gamepad", "x /nogamepad", "x /touchpad", "x /notouchpad",
        "x /resume", "x /verify", "x /shellitems", "x /uninstall /untried-elan"
    };
    size_t end = 0;
    unsigned i;

    /* The fields have no padding between them, so a new one of any size moves
     * a later field or the end. */
    for (i = 0; i < FIELDS; ++i) {
        CHECK(fields[i].at == end);
        end = fields[i].at + fields[i].size;
    }
    CHECK(sizeof(struct setup_args) == end);
    for (i = 0; i < sizeof(window) / sizeof(window[0]); ++i)
        carried(window[i], 0);
    for (i = 0; i < sizeof(typed) / sizeof(typed[0]); ++i)
        carried(typed[i], 1);
    carried("x /restore", 0);
    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        static struct setup_args given;
        CHECK(!setup_parse_args(refused[i], SETUP_NT_X64, 0, &given));
    }
    /* A carried field that stays empty in every line has not been tried. */
    for (i = 0; i < FIELDS; ++i)
        if (fields[i].how != NEVER && !given_one[i]) {
            ++failures;
            printf("%s FAIL %d: no line sets %s\n", test, __LINE__, fields[i].name);
        }
}

static void x64_command_refused(void)
{
    static const char *const lines[] = {
        "", "RDCH64.EXE", "\"RDCH64.EXE\"", "\"RDCH64.EXE\" 4", "\"RDCH64.EXE\" 4 8 c",
        "\"RDCH64.EXE\" 0 8", "\"RDCH64.EXE\" 4 4", "\"RDCH64.EXE\" zz 8", "\"RDCH64.EXE\" 111111111 8"
    };
    char line[100];
    HANDLE a, b, file;
    unsigned i;
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i)
        CHECK(!x64_worker_open(lines[i], &args, &other_image));
    /* A handle that is not a pipe is not a session, and is left alone. */
    file = CreateFileA("NUL", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    CreatePipe(&a, &b, NULL, 0);
    sprintf(line, "\"x\" %lx %lx", (unsigned long)file, (unsigned long)b);
    CHECK(!x64_worker_open(line, &args, &other_image) && CloseHandle(file));
    CloseHandle(a);
    CloseHandle(b);
}

static void x64_reply_sent(void)
{
    struct setup_x64_request q;
    struct setup_x64_reply a;
    struct setup_result r;
    struct setup_event e;
    DWORD got = 0;
    memset(&r, 0, sizeof(r));
    memset(&e, 0, sizeof(e));
    r.reason = REASON_PENDING;
    r.verified = 3;
    r.unresolved = 4;
    r.target_count = 5;
    r.restart = 7;
    e.result = EXIT_PENDING;
    e.reason = REASON_CONSENT;
    e.selected = 1;
    e.blocked = 2;
    e.steps = 9;
    CHECK(!x64_worker_reply(EXIT_DONE, &r, &e));
    fill(&q);
    CHECK(open_request(&q));
    CHECK(x64_worker_reply(EXIT_RESTART, &r, &e));
    reply_write = NULL;
    CHECK(ReadFile(reply_read, &a, sizeof(a), &got, NULL) && got == sizeof(a) && silent());
    CHECK(x64_reply_sealed(&a) && a.caller == 4321 && a.worker == GetCurrentProcessId() &&
          a.kind == X64_REPLY_RESULT && a.operation == SETUP_UPGRADE && a.mode == SETUP_UNATTENDED &&
          !memcmp(a.nonce, q.nonce, sizeof(a.nonce)) && !memcmp(a.request, q.digest, sizeof(a.request)));
    CHECK(a.code == EXIT_RESTART && a.reason == REASON_PENDING && a.verified == 3 && a.unresolved == 4 &&
          a.target_count == 5 && a.restart == 1 && a.planned == 1 && a.plan_result == EXIT_PENDING &&
          a.plan_reason == REASON_CONSENT && a.selected == 1 && a.blocked == 2 && a.steps == 9);
    /* One reply ends the session. */
    CHECK(!x64_worker_reply(EXIT_DONE, &r, &e));
}

static const struct {
    const char *name;
    void (*run)(void);
} tests[] = {
#define TEST(x) { #x, x }
    TEST(x64_request_accepted), TEST(x64_request_authenticated), TEST(x64_request_wrong_frame),
    TEST(x64_request_wrong_values), TEST(x64_command_refused), TEST(x64_reply_sent),
    TEST(x64_switches_carried)
};

int main(int argc, char **argv)
{
    unsigned i;
    int total = 0;
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        test = tests[i].name;
        failures = 0;
        tests[i].run();
        if (!failures)
            printf("%s ok\n", test);
        total += failures;
    }
    return total != 0;
}
