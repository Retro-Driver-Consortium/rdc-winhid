/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: setupx64.c setupargs.c */
/* s5-tests: x64_image_verified x64_image_refused x64_manifest_refused x64_reply_accepted x64_reply_wrong_session x64_reply_wrong_frame x64_reply_wrong_values x64_reply_wrong_size x64_worker_death x64_exit_status x64_start_failure */
/* The launcher end of the nt-x64 session (record 0011, section 7.6.8 item
 * 10). The fixture runs itself as the worker, so that the pipes, the
 * inherited handles and the exit status are the system's own. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "setupx64.h"
#include "facthash.h"
#pragma comment(lib, "user32.lib")

typedef char request_size[sizeof(struct setup_x64_request) ==
                          21 * 4 + SETUP_SERIAL_CHOICE + SETUP_ROOT + SETUP_FOLDER + 48 ? 1 : -1];
typedef char reply_size[sizeof(struct setup_x64_reply) == 19 * 4 + 80 ? 1 : -1];

static const char *test;
static int failures, no_uuid, refuse_create, creates;
static unsigned long create_flags;
static char self[MAX_PATH], base[MAX_PATH];
static const char *child_fault = "none";
static const char worker_path[] = "C:\\Media 1\\nt-x64\\RDCH64.EXE";

#define CHECK(x) do { if (!(x)) { ++failures; printf("%s FAIL %d: %s\n", test, __LINE__, #x); } } while (0)

void real_zero(void *data, unsigned length)
{
    memset(data, 0, length);
}

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    HMODULE handle = LoadLibraryA(module);
    (void)min_os;
    if (no_uuid && !strcmp(name, "UuidCreate"))
        return NULL;
    return handle ? (void *)GetProcAddress(handle, name) : NULL;
}

/* --- the worker side --------------------------------------------------- */

static int is(const char *fault, const char *name)
{
    return !strcmp(fault, name);
}

static int worker(const char *fault, HANDLE in, HANDLE out)
{
    struct setup_x64_request q;
    struct setup_x64_reply a;
    unsigned char bytes[sizeof(a) + 1];
    DWORD done = 0, size = sizeof(a);
    int code = EXIT_DONE;

    if (is(fault, "silent"))
        return 0;
    if (!ReadFile(in, &q, sizeof(q), &done, NULL) || done != sizeof(q) || !x64_request_sealed(&q))
        return 77;
    if (is(fault, "die"))
        return 1;
    memset(&a, 0, sizeof(a));
    if (!strncmp(fault, "code", 4))
        code = fault[4] - '0';
    a.caller = q.caller;
    a.worker = GetCurrentProcessId();
    a.kind = q.mode == SETUP_PREVIEW ? X64_REPLY_PLAN : X64_REPLY_RESULT;
    a.operation = q.operation;
    a.mode = q.mode;
    a.code = code;
    a.restart = code == EXIT_RESTART;
    a.planned = 1;
    a.selected = CMP_PS2 | CMP_SMB;
    a.steps = 3;
    a.verified = 5;
    memcpy(a.nonce, q.nonce, sizeof(a.nonce));
    memcpy(a.request, q.digest, sizeof(a.request));
    if (is(fault, "nonce")) a.nonce[15] ^= 1;
    if (is(fault, "caller")) ++a.caller;
    if (is(fault, "worker")) ++a.worker;
    if (is(fault, "request")) a.request[0] ^= 1;
    if (is(fault, "operation")) a.operation = SETUP_UNINSTALL;
    if (is(fault, "mode")) a.mode = SETUP_UNATTENDED;
    if (is(fault, "kind")) a.kind = 3 - a.kind;
    if (is(fault, "badcode")) a.code = EXIT_OWNER + 1;
    if (is(fault, "badreason")) a.reason = REASON_OLD_PLATFORM_INPUT + 1;
    if (is(fault, "badmask")) a.selected = 64;
    if (is(fault, "badsteps")) a.steps = SETUP_LIMIT + 1;
    if (is(fault, "badplan")) a.planned = 0;
    if (is(fault, "restart")) a.restart = 1;
    x64_seal_reply(&a);
    if (is(fault, "version") || is(fault, "length")) {
        /* A frame of another version or length with a digest of its own. */
        struct fact_hash hash;
        if (is(fault, "version")) ++a.version; else --a.length;
        hash_begin(&hash);
        hash_add(&hash, &a, sizeof(a) - sizeof(a.digest));
        hash_end(&hash, a.digest);
    }
    if (is(fault, "digest")) a.digest[31] ^= 1;
    if (is(fault, "field")) a.verified = 6;
    memcpy(bytes, &a, sizeof(a));
    bytes[sizeof(a)] = 0;
    if (is(fault, "short")) --size;
    if (is(fault, "extra")) ++size;
    if (!WriteFile(out, bytes, size, &done, NULL))
        return 78;
    return is(fault, "status") ? 4 : (int)setup_exit_code((enum setup_exit)code);
}

/* --- the launcher side ------------------------------------------------- */

static BOOL WINAPI start(LPCSTR image, LPSTR command, LPSECURITY_ATTRIBUTES p, LPSECURITY_ATTRIBUTES t,
                         BOOL inherit, DWORD flags, LPVOID environment, LPCSTR directory,
                         LPSTARTUPINFOA startup, LPPROCESS_INFORMATION process)
{
    char line[2 * MAX_PATH];
    const char *handles = strrchr(command, 34) + 1;
    ++creates;
    create_flags = flags;
    CHECK(!strcmp(image, worker_path));
    CHECK(command[0] == '"' && !strncmp(command + 1, worker_path, strlen(worker_path)));
    if (refuse_create)
        return FALSE;
    sprintf(line, "\"%s\" worker %s%s", self, child_fault, handles);
    return CreateProcessA(self, line, p, t, inherit, flags & ~DETACHED_PROCESS, environment, directory,
                          startup, process);
}

static void request(struct setup_x64_request *q, enum setup_mode mode)
{
    memset(q, 0, sizeof(*q));
    q->family = SETUP_NT_X64;
    q->mode = mode;
    q->usb = 1;
    q->serial = 1;
    q->console = 1;
}

static int session(const char *fault, enum setup_mode mode, struct setup_result *r)
{
    struct setup_x64_request q;
    request(&q, mode);
    child_fault = fault;
    memset(r, 0xcc, sizeof(*r));
    return x64_session(worker_path, INVALID_HANDLE_VALUE, &q, start, r);
}

/* Without a valid reply a preview is a refusal. After an operation the
 * system may have changed, so that is a failure. */
static void refused(const char *fault)
{
    struct setup_result r;
    if (session(fault, SETUP_PREVIEW, &r) || r.code != EXIT_REFUSED || r.reason != REASON_REQUEST) {
        ++failures;
        printf("%s FAIL %d: preview %s\n", test, __LINE__, fault);
    }
    if (session(fault, SETUP_INTERACTIVE, &r) || r.code != EXIT_FAILED || r.reason != REASON_EVIDENCE ||
        r.restart || r.targets || r.target_count || r.retained) {
        ++failures;
        printf("%s FAIL %d: operation %s\n", test, __LINE__, fault);
    }
}

static void x64_reply_accepted(void)
{
    struct setup_result r;
    CHECK(session("none", SETUP_INTERACTIVE, &r) && r.code == EXIT_DONE && r.reason == REASON_NONE &&
          r.verified == 5 && !r.restart && !r.targets && creates == 1 && !create_flags);
    CHECK(session("none", SETUP_PREVIEW, &r) && r.code == EXIT_DONE);
}

static void x64_reply_wrong_session(void)
{
    refused("nonce"); refused("caller"); refused("worker"); refused("request");
    refused("operation"); refused("mode"); refused("kind");
}

static void x64_reply_wrong_frame(void)
{
    refused("version"); refused("length"); refused("digest"); refused("field");
}

static void x64_reply_wrong_values(void)
{
    struct setup_result r;
    refused("badcode"); refused("badreason"); refused("badmask"); refused("badsteps"); refused("badplan");
    CHECK(!session("restart", SETUP_PREVIEW, &r) && r.code == EXIT_REFUSED);
    CHECK(session("restart", SETUP_INTERACTIVE, &r) && r.restart == 1);
}

static void x64_reply_wrong_size(void)
{
    refused("short"); refused("extra");
}

static void x64_worker_death(void)
{
    refused("silent"); refused("die");
}

static void x64_exit_status(void)
{
    static const char *const codes[] = { "code0", "code1", "code2", "code3", "code4", "code5" };
    struct setup_result r;
    unsigned i;
    for (i = 0; i < 6; ++i)
        CHECK(session(codes[i], SETUP_INTERACTIVE, &r) && r.code == (enum setup_exit)i &&
              r.restart == (i == EXIT_RESTART));
    CHECK(!session("code3", SETUP_PREVIEW, &r) && r.code == EXIT_REFUSED);
    refused("status");
}

static void x64_start_failure(void)
{
    struct setup_x64_request q;
    struct setup_result r;
    refuse_create = 1;
    CHECK(!session("none", SETUP_INTERACTIVE, &r) && r.code == EXIT_REFUSED && r.reason == REASON_ACCESS);
    request(&q, SETUP_INTERACTIVE);
    q.console = 0;
    CHECK(!x64_session(worker_path, INVALID_HANDLE_VALUE, &q, start, &r));
    CHECK(create_flags == DETACHED_PROCESS);
    refuse_create = 0;
    creates = 0;
    no_uuid = 1;
    CHECK(!session("none", SETUP_INTERACTIVE, &r) && r.code == EXIT_REFUSED && r.reason == REASON_ACCESS);
    CHECK(!creates);
    no_uuid = 0;
}

/* --- the image --------------------------------------------------------- */

static unsigned char program[600];

static void put(const char *relative, const void *data, unsigned size)
{
    char path[MAX_PATH];
    FILE *f;
    sprintf(path, "%s\\%s", base, relative);
    f = fopen(path, "wb");
    if (!f || fwrite(data, 1, size, f) != size) {
        ++failures;
        printf("%s FAIL %d: write %s\n", test, __LINE__, path);
    }
    if (f)
        fclose(f);
}

static void row(char *line, const void *data, unsigned size, const char *name)
{
    struct fact_hash hash;
    unsigned char digest[32];
    unsigned i;
    hash_begin(&hash);
    hash_add(&hash, data, size);
    hash_end(&hash, digest);
    for (i = 0; i < 32; ++i)
        sprintf(line + 2 * i, "%02x", digest[i]);
    sprintf(line + 64, "  %s\r\n", name);
}

/* A minimal PE32+ console program for AMD64 in nt-x64 and its inventory. */
static void media(void)
{
    char text[512];
    memset(program, 0, sizeof(program));
    program[0] = 'M'; program[1] = 'Z'; program[60] = 128;
    program[128] = 'P'; program[129] = 'E';
    program[132] = 0x64; program[133] = 0x86;
    program[148] = 240;
    program[150] = 0x22;
    program[152] = 0x0b; program[153] = 2;
    program[220] = 3;
    put("nt-x64\\RDCH64.EXE", program, sizeof(program));
    row(text, "x", 1, "nt-x64/SETUP.EXE");
    row(text + strlen(text), program, sizeof(program), "nt-x64/RDCH64.EXE");
    put("SHA256.TXT", text, (unsigned)strlen(text));
}

static int opens(const char *package, const char *install)
{
    struct real_system r;
    char path[SETUP_ROOT];
    HANDLE image, second;
    memset(&r, 0, sizeof(r));
    sprintf(r.package_dir, "%s\\%s", base, package);
    sprintf(r.install_dir, "%s\\%s", base, install);
    image = x64_open_worker(&r, path);
    if (image == INVALID_HANDLE_VALUE)
        return 0;
    /* The verified image cannot change while the launcher holds it. */
    second = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(second == INVALID_HANDLE_VALUE);
    CHECK(!DeleteFileA(path));
    CloseHandle(image);
    return 1;
}

/* The image with one byte changed and the inventory made to match. */
static int accepts(unsigned at, unsigned char value)
{
    unsigned char changed[sizeof(program)];
    char text[128];
    int ok;
    memcpy(changed, program, sizeof(program));
    changed[at] = value;
    put("nt-x64\\RDCH64.EXE", changed, sizeof(changed));
    row(text, changed, sizeof(changed), "nt-x64/RDCH64.EXE");
    put("SHA256.TXT", text, (unsigned)strlen(text));
    ok = opens("nt-x64", "RDCHID");
    media();
    return ok;
}

static void x64_image_verified(void)
{
    char text[128];
    media();
    CHECK(opens("nt-x64", "RDCHID"));
    CHECK(accepts(300, 1));
    /* The installed entry has the inventory beside it. */
    put("RDCHID\\RDCH64.EXE", program, sizeof(program));
    CHECK(!opens("RDCHID", "RDCHID"));
    row(text, program, sizeof(program), "nt-x64/RDCH64.EXE");
    put("RDCHID\\SHA256.TXT", text, (unsigned)strlen(text));
    CHECK(opens("RDCHID", "RDCHID"));
    CHECK(!opens("RDCHID", "nt-x64"));
    /* An upgrade was cut after the new worker: its inventory lies there
     * under the name it has until the upgrade is done. */
    put("RDCHID\\SHA256.NEW", text, (unsigned)strlen(text));
    row(text, "old", 3, "nt-x64/RDCH64.EXE");
    put("RDCHID\\SHA256.TXT", text, (unsigned)strlen(text));
    CHECK(opens("RDCHID", "RDCHID"));
    put("RDCHID\\SHA256.NEW", text, (unsigned)strlen(text));
    CHECK(!opens("RDCHID", "RDCHID"));
    /* The package has the one inventory. */
    row(text, program, sizeof(program), "nt-x64/RDCH64.EXE");
    put("SHA256.NEW", text, (unsigned)strlen(text));
    put("SHA256.TXT", "", 0);
    CHECK(!opens("nt-x64", "RDCHID"));
}

static void x64_image_refused(void)
{
    char path[MAX_PATH];
    media();
    program[599] = 1;
    put("nt-x64\\RDCH64.EXE", program, sizeof(program));
    CHECK(!opens("nt-x64", "RDCHID"));
    media();
    CHECK(!accepts(0, 'N'));
    CHECK(!accepts(128, 'N'));
    CHECK(!accepts(132, 0x4c));
    CHECK(!accepts(151, 0x20));
    CHECK(!accepts(150, 0));
    CHECK(!accepts(153, 1));
    CHECK(!accepts(220, 2));
    CHECK(!accepts(61, 0xff));
    sprintf(path, "%s\\nt-x64\\RDCH64.EXE", base);
    DeleteFileA(path);
    CHECK(!opens("nt-x64", "RDCHID"));
}

static void x64_manifest_refused(void)
{
    char text[512], path[MAX_PATH];
    unsigned n;
    media();
    row(text, program, sizeof(program), "nt-x64/RDCH64.EXE");
    n = (unsigned)strlen(text);
    memcpy(text + n, text, n);
    put("SHA256.TXT", text, 2 * n);
    CHECK(!opens("nt-x64", "RDCHID"));
    put("SHA256.TXT", text, n - 1);
    CHECK(!opens("nt-x64", "RDCHID"));
    put("SHA256.TXT", text, n + 1);
    CHECK(!opens("nt-x64", "RDCHID"));
    text[n] = 'x'; text[n + 1] = '\r'; text[n + 2] = '\n';
    put("SHA256.TXT", text, n + 3);
    CHECK(!opens("nt-x64", "RDCHID"));
    row(text, program, sizeof(program), "nt-x86/RDCH64.EXE");
    put("SHA256.TXT", text, n);
    CHECK(!opens("nt-x64", "RDCHID"));
    row(text, "x", 1, "nt-x64/RDCH64.EXE");
    put("SHA256.TXT", text, n);
    CHECK(!opens("nt-x64", "RDCHID"));
    sprintf(path, "%s\\SHA256.TXT", base);
    DeleteFileA(path);
    CHECK(!opens("nt-x64", "RDCHID"));
    media();
    /* The folder names the family of the package. */
    put("other\\RDCH64.EXE", program, sizeof(program));
    CHECK(!opens("other", "RDCHID"));
    CHECK(opens("nt-x64", "RDCHID"));
}

static const struct {
    const char *name;
    void (*run)(void);
} tests[] = {
#define TEST(x) { #x, x }
    TEST(x64_image_verified), TEST(x64_image_refused), TEST(x64_manifest_refused),
    TEST(x64_reply_accepted), TEST(x64_reply_wrong_session), TEST(x64_reply_wrong_frame),
    TEST(x64_reply_wrong_values), TEST(x64_reply_wrong_size), TEST(x64_worker_death),
    TEST(x64_exit_status), TEST(x64_start_failure)
};

int main(int argc, char **argv)
{
    static const char *const folders[] = { "nt-x64", "RDCHID", "other" };
    char path[MAX_PATH];
    unsigned i;
    int total = 0;
    if (argc == 5 && !strcmp(argv[1], "worker"))
        return worker(argv[2], (HANDLE)strtoul(argv[3], NULL, 16), (HANDLE)strtoul(argv[4], NULL, 16));
    GetModuleFileNameA(NULL, self, sizeof(self));
    GetCurrentDirectoryA(sizeof(base), base);
    strcat(base, "\\media");
    CreateDirectoryA(base, NULL);
    for (i = 0; i < 3; ++i) {
        sprintf(path, "%s\\%s", base, folders[i]);
        CreateDirectoryA(path, NULL);
    }
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        test = tests[i].name;
        failures = creates = 0;
        tests[i].run();
        if (!failures)
            printf("%s ok\n", test);
        total += failures;
    }
    return total != 0;
}
