/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "report.h"
#include "privacy.h"
#include "zip.h"
#include "rdchctl.h"
#include "calcli/callink.h"

static unsigned passed, failed;
static char output[512 * 1024];
static unsigned used;
static struct cf_output out;

static void check(int ok, const char *name)
{
    if (ok) ++passed;
    else {
        ++failed;
        printf("FAIL %s\n", name);
    }
}

static int collect(void *p, const void *data, unsigned n)
{
    (void)p;
    if (n >= sizeof(output) - used) return 0;
    memcpy(output + used, data, n);
    used += n;
    output[used] = 0;
    return 1;
}

static void reset(void)
{
    used = 0;
    output[0] = 0;
    out.write = collect;
    out.context = NULL;
    out.failed = 0;
}

static unsigned visits, flushes, log_reads;
static int report_order;

static int emit_part(void *p, enum cf_reader reader, struct cf_output *o)
{
    (void)p;
    if (reader == CF_READ_LOG) {
        ++log_reads;
        cf_text(o, "ONE LOG\n");
        return visits == CF_DRIVERS + 1 && flushes == CF_DRIVERS;
    }
    if (visits != (unsigned)reader || visits != flushes) report_order = 0;
    ++visits;
    cf_text(o, "part\n");
    return reader != CF_READ_DEVICES;
}

static int flush_part(void *p)
{
    (void)p;
    ++flushes;
    return 1;
}

static int reject_flush(void *p)
{
    (void)p;
    return 0;
}

static int probe(void *p, const char *base)
{
    unsigned *calls = p;
    ++*calls;
    if (strcmp(base, "C310958B") == 0) return 1;
    return 0;
}

static int reject(void *p, const char *base)
{
    (void)p;
    (void)base;
    return -1;
}

static void test_names(void)
{
    unsigned calls = 0;
    char base[9], name[13];
    check(cf_snapshot_base(base, 12, 31, 9, 58, probe, &calls) &&
          calls == 2 && !strcmp(base, "C310958B"), "base collision");
    check(cf_snapshot_name(name, "C310958B", 0, 0) &&
          !strcmp(name, "C310958B.S0"), "first decoded name");
    check(cf_snapshot_name(name, "C310958B", 35, 1) &&
          !strcmp(name, "C310958B.RZ"), "last raw name");
    check(!cf_snapshot_name(name, "C310958B", 36, 0), "index overflow");
    check(!cf_snapshot_base(base, 0, 15, 9, 58, probe, &calls), "invalid month");
    check(!cf_snapshot_base(base, 12, 15, 9, 58, reject, NULL), "reservation error");
    calls = 0;
    check(!cf_snapshot_base(base, 12, 30, 9, 58, probe, &calls) && calls == 26,
          "all names taken");
}

static int snapshot_exists(void *p, const char *name)
{
    const char *existing = p;
    return existing && strcmp(existing, name) == 0;
}

static int reserve_snapshot(void *p, const char *base)
{
    return cf_snapshot_set_available(base, snapshot_exists, p);
}

static int snapshot_lookup_failed(void *p, const char *name)
{
    (void)p;
    (void)name;
    return -1;
}

static void test_snapshot_settings(void)
{
    char base[9] = { 0 }, name[13] = { 0 };

    check(cf_snapshot_base(base, 12, 31, 9, 58, reserve_snapshot, NULL) &&
          !strcmp(base, "C310958A"), "free snapshot takes first letter");
    cf_snapshot_settings_name(name, base);
    check(!strcmp(name, "C310958A.SET"), "settings follow the snapshot base");
    check(cf_snapshot_base(base, 12, 31, 9, 58, reserve_snapshot, name) &&
          !strcmp(base, "C310958B"), "settings-only collision advances the snapshot letter");
    check(cf_snapshot_set_available("C310958A", snapshot_exists, "C310958A.S0") == 0,
          "decoded snapshot collision");
    check(cf_snapshot_set_available("C310958A", snapshot_exists, "C310958A.RZ") == 0,
          "raw snapshot collision at last index");
    check(cf_snapshot_set_available("C310958A", snapshot_lookup_failed, NULL) == -1,
          "snapshot lookup failure");
    cf_snapshot_settings_name(name, NULL);
    check(!strcmp(name, "RDCHSET.TXT"), "quick save keeps its settings name");
}

static void test_setting_names(void)
{
    static const char *const withheld[] = { "ApiTokenBackup", "TouchRotationBackup" };
    static const char *const allowed[] = { "Options", "debuglevel", "Ps2Poll", "SerialTouch",
                                          "TouchRotation", "TouchNativeAuto", "MouseSpeed" };
    const struct cf_private_paths paths = { 0 };
    unsigned i;
    for (i = 0; i < sizeof(withheld) / sizeof(withheld[0]); ++i) {
        reset();
        check(!cf_setting_value_name(&out, withheld[i], strlen(withheld[i]), &paths) &&
              !output[0], withheld[i]);
    }
    for (i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        reset();
        check(cf_setting_value_name(&out, allowed[i], strlen(allowed[i]), &paths) &&
              !strncmp(output, allowed[i], strlen(allowed[i])) &&
              !strcmp(output + strlen(allowed[i]), " = "), allowed[i]);
    }
}

static void test_known_path_tails(void)
{
    static const struct {
        const char *input, *expected;
    } cases[] = {
        { "file C:\\WINDOWS\\PrivateData\\claim.txt after",
          "file %SystemRoot%\\<path>" },
        { "file \"C:\\WINDOWS\\SYSTEM32\\PrivateData\\claim.txt\" after",
          "file \"%SystemRoot%\\SYSTEM32\\<path>\" after" },
        { "file 'C:\\WINDOWS\\INF\\RDCMOU.INF private'",
          "file '%SystemRoot%\\<path>'" },
        { "file C:\\Profiles\\Alice\\notes.txt",
          "file %USERPROFILE%\\<path>" },
        { "file \"C:\\RDC\\sub\\RDCHID.VXD\" after", "file \"\\<path>\" after" },
        { "file \"C:\\RDC\\RDC_CF-1.EXE\" after", "file \"RDC_CF-1.EXE\" after" },
        { "\"C:\\WINDOWS\\SYSTEM\\RDCHID.VXD\", \"C:\\WINDOWS\\INF\\RDCMOU.INF\"]",
          "\"%SystemRoot%\\SYSTEM\\RDCHID.VXD\", \"%SystemRoot%\\INF\\RDCMOU.INF\"]" },
        { "C:/WINDOWS\\system32/Drivers\\RDCHID.SYS|",
          "%SystemRoot%\\SYSTEM32/Drivers\\RDCHID.SYS|" },
        { "C:\\WINDOWS\\/INF\\RDCMOU.INF", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\SYSTEM32\\..\\claim.txt", "%SystemRoot%\\SYSTEM32\\<path>" },
        { "C:\\WINDOWS\\PRIVAT~1\\CLAIM.TXT", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\RDCMOU~1.INF", "%SystemRoot%\\INF\\RDCMOU~1.INF" },
        { "C:\\WINDOWS\\INF\\RDC.MOU.INF", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\123456789.TXT", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\TEMP.", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\TEMP", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\TEMP.TXT:stream", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\INF\\OTHER", "%SystemRoot%\\INF\\OTHER" },
        { "C:\\WINDOWS\\SYSTEM\\98231475.TXT", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\SYSTEM32\\PLATPS.REG", "%SystemRoot%\\SYSTEM32\\<path>" },
        { "C:\\WINDOWS\\SYSTEM\\mouse.drv", "%SystemRoot%\\SYSTEM\\mouse.drv" },
        { "C:\\WINDOWS\\SYSTEM\\SETUP.INI", "%SystemRoot%\\SYSTEM\\SETUP.INI" },
        { "C:\\RDC\\PERSNL.DLL", "\\<path>" },
        { "C:\\RDC\\RDCNOTES.TXT", "\\<path>" },
        { "C:\\RDC\\PLAT.VXD", "PLAT.VXD" },
        { "C:\\RDC\\rdchid.sys", "rdchid.sys" },
        { "C:\\RDC\\RDCHSET.TXT", "RDCHSET.TXT" },
        { "C:\\RDC\\REPORT.TXT", "REPORT.TXT" },
        { "C:\\RDC\\README.TXT", "README.TXT" },
        { "C:\\RDC\\RDCHID-LOG.TXT", "RDCHID-LOG.TXT" },
        { "C:\\RDC\\rdchcf32-report.txt", "rdchcf32-report.txt" },
        { "C:\\RDC\\C310958A.SET", "C310958A.SET" },
        { "C:\\RDC\\C310958A.S0", "C310958A.S0" },
        { "C:\\RDC\\C310958A.RZ", "C310958A.RZ" },
        { "C:\\RDC\\C310958A.LCK", "C310958A.LCK" },
        { "C:\\RDC\\NOTMINE.SET", "\\<path>" },
        { "C:\\RDC\\C310958A.X0", "\\<path>" },
        { "C:\\RDC\\9999999A.SET", "\\<path>" },
        { "C:\\RDC\\RDCHSET.TXT:stream", "\\<path>" }
    };
    const struct cf_private_paths paths = {
        "C:\\Profiles\\Alice", NULL, NULL, NULL,
        "C:\\WINDOWS", "C:\\WINDOWS\\SYSTEM32", "C:\\RDC"
    };
    unsigned i;
    int ok = 1;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_text(&out, cases[i].input, strlen(cases[i].input), &paths);
        if (out.failed || strcmp(output, cases[i].expected)) {
            printf("path case %u got [%s]\n", i + 1, output);
            ok = 0;
        }
    }
    check(ok, "known folder tails");
    if (ok) puts("PASS known folder tails");
}

static void test_known_folder_boundaries(void)
{
    static const char test[] = "known folder boundaries in quoted and unquoted paths";
    static const struct {
        const char *input, *expected;
    } cases[] = {
        { "\"C:\\WINDOWS,Archive\\Customers\\invoice.txt\", copied", "\"<path>\", copied" },
        { "'C:\\SYSTEM32;Archive\\Customers\\invoice.txt' after", "'<path>' after" },
        { "\"C:\\RDC]Archive\\Customers\\invoice.txt\"", "\"<path>\"" },
        { "\"C:\\Profiles\\Alice'Archive\\Customers\\invoice.txt\"", "\"<path>\"" },
        { "\"C:\\WINDOWS Archive\\Customers\\invoice.txt\"", "\"<path>\"" },
        { "\"C:\\WINDOWS,\"", "\"<path>\"" },
        { "\"C:\\WINDOWS", "\"<path>" },
        { "\"C:\\WINDOWS\" after", "\"%SystemRoot%\" after" },
        { "'C:\\SYSTEM32' after", "'%SystemRoot%\\SYSTEM32' after" },
        { "\"C:\\RDC/RDCMOU.DRV\" after", "\"RDCMOU.DRV\" after" },
        { "\"C:\\Profiles\\Alice\\notes.txt\" after", "\"%USERPROFILE%\\<path>\" after" },
        { "C:\\WINDOWS,Archive\\Customers\\invoice.txt", "%SystemRoot%\\<path>" },
        { "C:\\SYSTEM32;Archive\\Customers\\invoice.txt", "%SystemRoot%\\<path>" },
        { "C:\\RDC]Archive\\Customers\\invoice.txt", "\\<path>" },
        { "C:\\Profiles\\Alice'Archive\\Customers\\invoice.txt", "%USERPROFILE%\\<path>" },
        { "C:\\WINDOWS after", "%SystemRoot% after" },
        { "C:\\SYSTEM32 after", "%SystemRoot%\\SYSTEM32 after" },
        { "C:\\RDC\\RDCMOU.DRV after", "RDCMOU.DRV after" },
        { "C:\\Profiles\\Alice\\notes.txt", "%USERPROFILE%\\<path>" }
    };
    const struct cf_private_paths paths = {
        "C:\\Profiles\\Alice", NULL, NULL, NULL, "C:\\WINDOWS", "C:\\SYSTEM32", "C:\\RDC"
    };
    unsigned i;
    int ok = 1;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_text(&out, cases[i].input, strlen(cases[i].input), &paths);
        if (out.failed || strcmp(output, cases[i].expected)) {
            printf("Folder boundary for [%s] produced [%s], expected [%s]\n",
                   cases[i].input, output, cases[i].expected);
            ok = 0;
        }
    }
    check(ok, test);
    if (ok) printf("PASS %s\n", test);
}

static void test_unquoted_path_tails(void)
{
    static const struct {
        const char *input, *expected;
    } cases[] = {
        { "C:\\WINDOWS\\SYSTEM Backup\\ClientName\\notes.txt", "%SystemRoot%\\<path>" },
        { "%SystemRoot%\\SYSTEM Backup\\ClientName\\notes.txt", "%SystemRoot%\\<path>" },
        { "C:\\RDC\\RDCMOU.DRV Archive\\ClientName\\notes.txt", "\\<path>" },
        { "RDCMOU.DRV Archive\\ClientName\\notes.txt", "<path>" },
        { "C:\\WINDOWS\\SYSTEM Backup/ClientName/notes.txt D:\\private\\notes.txt",
          "%SystemRoot%\\<path> <path>" },
        { "C:\\WINDOWS\\SYSTEM Backup/ClientName/notes.txt %SystemRoot%\\INF",
          "%SystemRoot%\\<path> %SystemRoot%\\INF" },
        { "C:\\WINDOWS\\SYSTEM Backup/ClientName/notes.txt \"C:\\RDC\\RDCMOU.DRV\"",
          "%SystemRoot%\\<path> \"RDCMOU.DRV\"" },
        { "C:\\WINDOWS\\SYSTEM,Backup\\ClientName\\notes.txt", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\SYSTEM]", "%SystemRoot%\\<path>" },
        { "C:\\WINDOWS\\SYSTEM Backup\\ClientName\\notes.txt D:private/notes.txt",
          "%SystemRoot%\\<path> <path>" },
        { "C:\\WINDOWS\\SYSTEM Backup\\ClientName\\notes.txt %TEMP%\\private\\notes.txt",
          "%SystemRoot%\\<path> <path>" },
        { "C:\\WINDOWS\\SYSTEM|Backup\\ClientName\\notes.txt",
          "%SystemRoot%\\SYSTEM|Backup\\ClientName\\notes.txt" },
        { "RDCHID.VXD loaded from C:\\WINDOWS\\SYSTEM\\RDCHID.VXD",
          "RDCHID.VXD loaded from %SystemRoot%\\SYSTEM\\RDCHID.VXD" },
        { "C:\\WINDOWS\\SYSTEM\\RDCHID.VXD loaded successfully",
          "%SystemRoot%\\SYSTEM\\RDCHID.VXD loaded successfully" },
        { "C:\\RDC\\RDCMOU.DRV copied to C:\\WINDOWS\\SYSTEM\\RDCMOU.DRV",
          "RDCMOU.DRV copied to %SystemRoot%\\SYSTEM\\RDCMOU.DRV" }
    };
    const struct cf_private_paths paths = {
        NULL, NULL, NULL, NULL, "C:\\WINDOWS", "C:\\WINDOWS\\SYSTEM", "C:\\RDC"
    };
    unsigned i;
    int ok = 1;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_text(&out, cases[i].input, strlen(cases[i].input), &paths);
        if (out.failed || strcmp(output, cases[i].expected)) {
            printf("unquoted path case %u got [%s]\n", i + 1, output);
            ok = 0;
        }
    }
    check(ok, "unquoted path tails stop at unambiguous boundaries");
    if (ok) puts("PASS unquoted path tails stop at unambiguous boundaries");
}

static void test_relative_privacy(void)
{
    static const char private_text[] =
        "..\\Customer Records\\Intake.ini\r\n"
        ".\\x\\y\r\n"
        "Source=Customer Records\\Intake.ini\r\n"
        "Copying Customer Records\\Intake.ini\r\n"
        "Copying \"Customer Records\\Intake.ini\"\r\n"
        "Copying Private\\Drivers\\RDCHID.VXD\r\n"
        "Source=../Customer Records/Intake.ini\r\n"
        "Source=Customer (Records)\\Intake.ini\r\n"
        "Source=PCI\\Customer Records\\Intake.ini\r\n"
        "Source=Alice\\Intake.ini\r\n"
        "DomainName=RIGWORKGROUP\r\nWorkgroup: X\r\nLogonDomain=\r\nPrimaryDomain=\r\n"
        "WorkgroupName=Offline\r\nUserDomain=Local";
    static const char expected[] =
        "<path>\r\n<path>\r\nSource=<path>\r\nCopying <path>\r\n"
        "Copying \"<path>\"\r\nCopying <path>\r\nSource=<path>\r\n"
        "Source=<path>\r\nSource=<path>\r\nSource=<path>\r\n"
        "<private field>\r\n<private field>\r\n<private field>\r\n<private field>\r\n"
        "<private field>\r\n<private field>";
    static const char public_text[] =
        "PCI\\VEN_1234&DEV_5678\r\nACPI\\PNP0F13\\0\r\n"
        "*PNP0F13\\0000\r\nHID\\VID_1234&PID_5678\\6&1a2b3c&0&1\r\n"
        "HKLM\\System\\CurrentControlSet\\Services\r\n"
        "System\\CurrentControlSet\\Services\\RDCHID\r\nEnum\\ACPI\\PNP0F13\\0\r\n"
        "12:34:56 setup: opened PCI\\VEN_1234&DEV_5678\r\n"
        "12:34:56 setup: opened HKLM\\Enum\\ACPI\\PNP0F13\\0\r\n"
        "12:34:56 setup: device (PCI\\VEN_1234&DEV_5678) present\r\n"
        "ps2: report 3 bytes: 01 02 03\r\ni2c: device 0, address 2c\r\n"
        "ps2: no PS/2 mouse\r\n"
        "smb: ELAN over SMBus, 0-100 x 0-200, 50 x 60 units/mm\r\n"
        "vxd: Plug and Play start (options 00000000/1234)\r\n"
        "Windows 95/98/ME: skipped";
    const struct cf_private_paths paths = { NULL, "Alice", NULL, NULL, NULL, NULL, NULL };
    int ok;

    reset();
    cf_private_text(&out, private_text, sizeof(private_text) - 1, &paths);
    ok = !out.failed && !strcmp(output, expected);
    check(ok, "relative paths and domain fields are private");
    if (ok) puts("PASS relative paths and domain fields are private");
    reset();
    cf_private_text(&out, public_text, sizeof(public_text) - 1, NULL);
    if (out.failed || strcmp(output, public_text)) printf("filtered public text [%s]\n", output);
    check(!out.failed && !strcmp(output, public_text),
          "device ids, registry paths and log lines survive filtering");
}

static void test_rooted_privacy(void)
{
    static const char input[] =
        "copy \\PrivateFolder\\personal.txt\r\n"
        "copy \"\\Private Folder\\personal.txt\" then\r\n"
        "Source=\\personal.txt\r\n"
        "copy \\_SB.PCI0\\personal.txt\r\n"
        "copy \\x D:\\private\\other.txt";
    static const char expected[] =
        "copy <path>\r\ncopy \"<path>\" then\r\nSource=<path>\r\n"
        "copy <path>\r\ncopy <path> <path>";
    int ok;

    reset();
    cf_private_text(&out, input, sizeof(input) - 1, NULL);
    ok = !out.failed && !strcmp(output, expected);
    check(ok, "current-drive rooted paths are private");
    if (ok) puts("PASS current-drive rooted paths are private");
}

/* Select a non-ASCII letter pair representable by the host code pages. */
static int private_name_fixture(char *name, char *mixed, char *oem)
{
    static const WCHAR pairs[][2] = {
        { 0x00c9, 0x00e9 }, { 0x0416, 0x0436 }, { 0xff21, 0xff41 }
    };
    WCHAR upper_name[] = { 'A', 'N', 'D', 'R', 0, 0 };
    WCHAR mixed_name[] = { 'A', 'n', 'd', 'r', 0, 0 };
    unsigned i;

    for (i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i) {
        upper_name[4] = pairs[i][0];
        mixed_name[4] = pairs[i][1];
        if (WideCharToMultiByte(CP_ACP, 0, upper_name, -1, name, 16, NULL, NULL) > 0 &&
            WideCharToMultiByte(CP_ACP, 0, mixed_name, -1, mixed, 16, NULL, NULL) > 0 &&
            (unsigned char)name[4] >= 128 && (unsigned char)mixed[4] >= 128 &&
            strcmp(name + 4, mixed + 4) &&
            CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, name, -1, mixed, -1) == 2) {
            if (!WideCharToMultiByte(CP_OEMCP, 0, mixed_name, -1, oem, 16, NULL, NULL))
                *oem = 0;
            return 1;
        }
    }
    return 0;
}

static void test_ansi_names(void)
{
    struct cf_private_paths paths = { 0 };
    char name[16], mixed[16], oem[16], input[96], expected[96];
    int ok;

    if (!private_name_fixture(name, mixed, oem)) {
        puts("SKIP ANSI private names require a representable non-ASCII case pair");
        return;
    }
    sprintf(input, "[%s] %sAlice %sAlice %s", mixed, mixed + 4, mixed, mixed);
    sprintf(expected, "[<user>] %sAlice %sAlice <user>", mixed + 4, mixed);
    paths.user = name;
    reset();
    cf_private_text(&out, input, strlen(input), &paths);
    ok = !out.failed && !strcmp(output, expected);
    /* Check both sides with an ASCII name next to a non-ASCII letter. */
    paths.user = NULL;
    paths.computer = "Alice";
    paths.domain = name;
    sprintf(input, "%sAlice Alice%s Alice (%s)", mixed + 4, mixed + 4, mixed);
    sprintf(expected, "%sAlice Alice%s <computer> (<domain>)", mixed + 4, mixed + 4);
    reset();
    cf_private_text(&out, input, strlen(input), &paths);
    ok = ok && !out.failed && !strcmp(output, expected);
    check(ok, "ANSI private names use system case and character boundaries");
    if (ok) puts("PASS ANSI private names use system case and character boundaries");
}

static void test_dbcs_names(void)
{
    static const char input[] = "\x95\x5c" "Alice Alice\x95\x5c" " [\x95\x5c" "NB]";
    static const char expected[] = "\x95\x5c" "Alice Alice\x95\x5c" " [<computer>]";
    const struct cf_private_paths paths = { NULL, "Alice", "\x95\x5c" "nb", NULL,
                                            NULL, NULL, NULL };
    int ok;

    if (GetACP() != 932) {
        puts("SKIP DBCS private name trail-byte fixture requires ANSI code page 932");
        return;
    }
    reset();
    cf_private_text(&out, input, sizeof(input) - 1, &paths);
    ok = !out.failed && !strcmp(output, expected);
    check(ok, "DBCS private name matching keeps a trail backslash inside its character");
    if (ok) puts("PASS DBCS private name matching keeps a trail backslash inside its character");
}

static void test_instance_punctuation(void)
{
    static const char input[] =
        "USB\\VID_1234&PID_5678\\DEVICE;PRIVATE\r\n"
        "USB\\VID_1234&PID_5678\\DEVICE,PRIVATE\r\n"
        "USB\\VID_1234&PID_5678\\DEVICE]'PRIVATE\r\n"
        "USB\\VID_1234&PID_5678\\DEVICE\"PRIVATE\r\n"
        "(USB\\VID_1234&PID_5678\\DEVICE) present\r\n"
        "'USB\\VID_1234&PID_5678\\DEVICE'; next\r\n"
        "USB\\VID_1234&PID_5678\\DEVICE, next\r\n"
        "USB\\VID_1234&PID_5678\\6&1a2b3c&0&1;";
    static const char expected[] =
        "USB\\VID_1234&PID_5678\\<address or identifier>\r\n"
        "USB\\VID_1234&PID_5678\\<address or identifier>\r\n"
        "USB\\VID_1234&PID_5678\\<address or identifier>\r\n"
        "USB\\VID_1234&PID_5678\\<address or identifier>\r\n"
        "(USB\\VID_1234&PID_5678\\<address or identifier>) present\r\n"
        "'USB\\VID_1234&PID_5678\\<address or identifier>'; next\r\n"
        "USB\\VID_1234&PID_5678\\<address or identifier>, next\r\n"
        "USB\\VID_1234&PID_5678\\6&1a2b3c&0&1;";
    int ok;

    reset();
    cf_private_text(&out, input, sizeof(input) - 1, NULL);
    ok = !out.failed && !strcmp(output, expected);
    check(ok, "device instance punctuation needs a surrounding delimiter");
    if (ok) puts("PASS device instance punctuation needs a surrounding delimiter");
}

static void test_instance_privacy(void)
{
    static const char input[] =
        "opened USB\\VID_1111&PID_2222\\UniqueSerial123\r\n"
        "device (hid\\VID_1111&PID_2222\\x) present\r\n"
        "USBSTOR\\Disk&Ven_Test&Prod_Flash&Rev_1.00\\12345678&0\r\n"
        "USB\\VID_1111&PID_2222\\12345678\r\n"
        "Enum\\USB\\VID_1111&PID_2222\\Serial123\\Device Parameters\r\n"
        "\"HID\\VID_1111&PID_2222\\SerialWith&Separator\", USB\\VID_3333&PID_4444\\next\r\n"
        "USB\\VID_1111&PID_2222\\6&1a2b3c&0&1\r\n"
        "HID\\VID_1111&PID_2222\\6&1a2b3c&0&1\r\n"
        "USB\\VID_1111&PID_2222\r\n"
        "ACPI\\PNP0F13\\0, PCI\\VEN_1111&DEV_2222\\6&1a2b3c&0&1, *PNP0F13\\0000";
    static const char expected[] =
        "opened USB\\VID_1111&PID_2222\\<address or identifier>\r\n"
        "device (hid\\VID_1111&PID_2222\\<address or identifier>) present\r\n"
        "USBSTOR\\Disk&Ven_Test&Prod_Flash&Rev_1.00\\<address or identifier>\r\n"
        "USB\\VID_1111&PID_2222\\<address or identifier>\r\n"
        "Enum\\USB\\VID_1111&PID_2222\\<address or identifier>\\Device Parameters\r\n"
        "\"HID\\VID_1111&PID_2222\\<address or identifier>\", USB\\VID_3333&PID_4444\\<address or identifier>\r\n"
        "USB\\VID_1111&PID_2222\\6&1a2b3c&0&1\r\n"
        "HID\\VID_1111&PID_2222\\6&1a2b3c&0&1\r\n"
        "USB\\VID_1111&PID_2222\r\n"
        "ACPI\\PNP0F13\\0, PCI\\VEN_1111&DEV_2222\\6&1a2b3c&0&1, *PNP0F13\\0000";
    int ok;

    reset();
    cf_private_text(&out, input, sizeof(input) - 1, NULL);
    ok = !out.failed && !strcmp(output, expected);
    if (!ok) printf("filtered device instances [%s]\n", output);
    check(ok, "USB, USBSTOR and HID device serials are private");
    if (ok) puts("PASS USB, USBSTOR and HID device serials are private");
}

static void test_dns_suffix_privacy(void)
{
    static const char labels[] =
        "Primary DNS Suffix: local.test\r\n"
        "Connection-specific DNS Suffix: link.test\r\n"
        "DNS Suffix Search List: search.test\r\n";
    static const char continued[] =
        "Primary Dns Suffix  . . . . . . . : local.test\r\n"
        "Connection-specific DNS Suffix  . : link.test\n"
        "DNS Suffix Search List . . . . . . : search.test\r\n"
        "                                      more.test\r"
        "\tlast-suffix \t\n"
        "   Link status: ready\r\n"
        "   public-text\r\n";
    static const char hidden_labels[] =
        "<private field>\r\n<private field>\r\n<private field>\r\n";
    static const char hidden_continued[] =
        "<private field>\r\n"
        "<private field>\r\n"
        "<private field>\r\n"
        "                                      <private field>\r\n"
        "\t<private field>\r\n"
        "   <private field>\r\n"
        "   <private field>\r\n";
    int ok;

    reset();
    cf_private_text(&out, labels, sizeof(labels) - 1, NULL);
    ok = !out.failed && !strcmp(output, hidden_labels);
    check(ok, "privacy withholds DNS suffix fields");
    if (ok) puts("PASS privacy withholds DNS suffix fields");

    reset();
    cf_private_setup_text(&out, continued, sizeof(continued) - 1, NULL, 0);
    ok = !out.failed && !strcmp(output, hidden_continued);
    check(ok, "privacy withholds dotted DNS fields and search-list continuations");
    if (ok) puts("PASS privacy withholds dotted DNS fields and search-list continuations");
}

static void test_private_field_continuations(void)
{
    static const char input[] =
        "Setup summary:\r\n"
        "  Public multiline text\r\n"
        "    Public detail\r\n"
        "Product key:\r\n"
        "   AAAAA-BBBBB-CCCCC-DDDDD-EEEEE\r\n"
        "SerialNumber:\n"
        "\tExampleSerial\r"
        "    more serial detail\r\n"
        "    SSID:\r\n"
        "      Example Wireless\r\n"
        "Registered owner:\r\n"
        "   Example Owner\r\n"
        "    Driver version:1.2.3.4\r\n"
        "    Public version detail\r\n"
        "Password =\r\n"
        "   ExamplePassword\r\n"
        "Setup finished\r\n"
        "   Public summary detail";
    static const char expected[] =
        "<private field>\r\n"
        "  <private field>\r\n"
        "    <private field>\r\n"
        "<private field>\r\n"
        "   <private field>\r\n"
        "<private field>\r\n"
        "\t<private field>\r\n"
        "    <private field>\r\n"
        "    <private field>\r\n"
        "      <private field>\r\n"
        "<private field>\r\n"
        "   <private field>\r\n"
        "    Driver <private field>\r\n"
        "    <private field>\r\n"
        "<private field>\r\n"
        "   <private field>\r\n"
        "<private field>\r\n"
        "   <private field>";
    int ok;

    reset();
    cf_private_setup_text(&out, input, sizeof(input) - 1, NULL, 0);
    ok = !out.failed && !strcmp(output, expected);
    check(ok, "setup hides unlisted text in each line of a folded field");
    if (ok) puts("PASS setup hides unlisted text in each line of a folded field");
}

static void test_private_field_delimiters(void)
{
    static const struct {
        const char *input, *expected, *name;
    } cases[] = {
        { "  SSID:\r\n"
          "    Guest:Office\r\n"
          "   Additional detail\r\n"
          "Setup complete\r\n"
          "    Public multiline text",
          "  <private field>\r\n"
          "    <private field>\r\n"
          "   <private field>\r\n"
          "<private field>\r\n"
          "    <private field>",
          "privacy withholds an indented SSID containing a colon" },
        { "  SSID:\r\n"
          "  Guest Office\r\n"
          "\r\n"
          "    Guest:Office\r\n"
          "  Status: connected",
          "  <private field>\r\n"
          "  <private field>\r\n"
          "\r\n"
          "    <private field>\r\n"
          "  <private field>",
          "privacy withholds a value at its heading's depth and one after an empty line" },
        { "Network key:\r\n"
          "    beta=gamma\r\n"
          "    Driver version: 1.2.3.4\r\n"
          "    Public version detail",
          "<private field>\r\n"
          "    <private field>\r\n"
          "    Driver version: <private field>\r\n"
          "    <private field>",
          "privacy withholds an indented network key containing an equals sign" },
        { "  SSID:\r\n"
          "\tGuest:Office\r\n"
          "\tDebugLevel=1\r\n"
          "\tPublic setting detail",
          "  <private field>\r\n"
          "\t<private field>\r\n"
          "\tDebugLevel=1\r\n"
          "\t<private field>",
          "privacy compares mixed indentation and keeps known settings" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_setup_text(&out, cases[i].input, strlen(cases[i].input), NULL, 0);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_network_address_and_email(void)
{
    static const struct {
        const char *input, *expected, *name;
    } cases[] = {
        { "Network Address: build-cache.example.test\r\n"
          "  backup.example.test\r\n"
          "[Setup] NetworkAddress=cache\r\n"
          "Bus address: 002C\r\n",
          "<private field>\r\n<private field>\r\n<private field>\r\n"
          "Bus address: 002C\r\n",
          "privacy withholds network address fields with host names" },
        { "Contact: operator@example.test\r\n"
          "Status: send to <a.b+build@sub.example.test>, (other_user@EXAMPLE.TEST).\r\n"
          "contacting operations@example.test\r\n"
          "See mailto:desk@support.example.test; user@localhost\r\n",
          "Contact: <address or identifier>\r\n"
          "Status: send to <<address or identifier>>, (<address or identifier>).\r\n"
          "contacting <address or identifier>\r\n"
          "See mailto:<address or identifier>; <address or identifier>\r\n",
          "privacy replaces email addresses in copied text" },
        { "Send to build-team@intranet.\r\n",
          "Send to <address or identifier>.\r\n",
          "privacy withholds email with a single-label domain" },
        { "Mail to build-team@[192.0.2.30], <ops@[IPv6:2001:db8::30]>.\r\n",
          "Mail to <address or identifier>, <<address or identifier>>.\r\n",
          "privacy withholds email with an address literal" },
        { "Resolved build-cache.example.test to 192.0.2.30\r\n",
          "Resolved <address or identifier> to <address or identifier>\r\n",
          "privacy withholds a host after Resolved" },
        { "Could not resolve build-cache.example.test.\r\n",
          "Could not resolve <address or identifier>.\r\n",
          "privacy withholds a host after resolve" },
        { "Lookup of build-cache.example.test completed\r\n",
          "Lookup of <address or identifier> completed\r\n",
          "privacy withholds a host after Lookup of" },
        { "Looked up \"build-cache.example.test\"\r\n",
          "Looked up \"<address or identifier>\"\r\n",
          "privacy withholds a host after Looked up" },
        { "Name resolution for build-cache.example.test failed\r\n",
          "Name resolution for <address or identifier> failed\r\n",
          "privacy withholds a host after Name resolution for" },
        { "Pinging build-cache.example.test [192.0.2.30]\r\n",
          "Pinging <address or identifier> [<address or identifier>]\r\n",
          "privacy withholds a host after Pinging" },
        { "Ping build-cache.example.test.\r\n",
          "Ping <address or identifier>.\r\n",
          "privacy withholds a host after Ping" },
        { "Copy account@local\\Secret Directory\\filename.dat",
          "Copy <path>",
          "privacy withholds a path starting with a single-label email address" },
        { "Copy ops@[192.0.2.30]/Secret Directory/filename.dat",
          "Copy <path>",
          "privacy withholds a path starting with an IPv4 email literal" },
        { "Copy ops@[IPv6:2001:db8::30]\\Secret Directory\\filename.dat",
          "Copy <path>",
          "privacy withholds a path starting with an IPv6 email literal" },
        { "Copy \"account name\"@local\\Secret Directory\\filename.dat",
          "Copy <path>",
          "privacy withholds a path starting with a quoted email recipient" },
        { "Ping host.example/Secret Directory/filename.dat",
          "Ping <path>",
          "privacy withholds a path starting with a Ping host" },
        { "Ping [192.0.2.30]/Secret Directory/filename.dat",
          "Ping <path>",
          "privacy withholds a path starting with a bracketed host" },
        { "Contacting account@local/Secret Directory/filename.dat",
          "Contacting <path>",
          "privacy withholds a path starting with an email connection target" },
        { "Resolved host.example\\Secret Directory\\filename.dat",
          "Resolved <path>",
          "privacy withholds a path starting with a resolved host" },
        { "Could not resolve host.example/Secret Directory/filename.dat",
          "<path>",
          "privacy withholds a path starting with a resolve target" },
        { "Lookup of host.example/Secret Directory/filename.dat",
          "Lookup of <path>",
          "privacy withholds a path starting with a Lookup of host" },
        { "Looked up host.example/Secret Directory/filename.dat",
          "Looked up <path>",
          "privacy withholds a path starting with a Looked up host" },
        { "Name resolution for host.example/Secret Directory/filename.dat",
          "Name resolution for <path>",
          "privacy withholds a path starting with a name resolution target" },
        { "Tracing route to build-cache.example.test [192.0.2.30]\r\n",
          "Tracing route to <address or identifier> [<address or identifier>]\r\n",
          "privacy withholds a host after Tracing route to" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_text(&out, cases[i].input, strlen(cases[i].input), NULL);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        if (!ok) printf("Filtered [%s], expected [%s]\n", output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_network_field_privacy(void)
{
    static const char *const labels[] = {
        "FQDN", "Host", "Host Name", "Server", "DNS server", "DNS Servers",
        "DHCP Server", "WINS Server", "Primary WINS Server", "Proxy Server",
        "Mail Server", "Logon Server", "Gateway", "Default Gateway"
    };
    static const char continued[] =
        "FQDN: pc01.workshop.example\r\n"
        "DNS Servers . . . : resolver.workshop.example\r\n"
        "                    resolver2.workshop.example, resolver3.workshop.example\r\n"
        "                    fe80::53%4\r\n"
        "Proxy server: cache.workshop.example:8080\r\n"
        "              backup.workshop.example:8080\r\n"
        "              [fe80::80]:8080\r\n"
        "    Driver version:1.2.3.4\r\n"
        "    File: rdc.setup.log\r\n"
        "    Legacy file: server.dll\r\n";
    static const char expected[] =
        "<private field>\r\n"
        "<private field>\r\n"
        "                    <private field>\r\n"
        "                    <private field>\r\n"
        "<private field>\r\n"
        "              <private field>\r\n"
        "              <private field>\r\n"
        "    Driver <private field>\r\n"
        "    <private field>\r\n"
        "    <private field>\r\n";
    unsigned i;
    char input[128];
    int ok = 1;

    for (i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        sprintf(input, "%s: pc01.workshop.example", labels[i]);
        reset();
        cf_private_text(&out, input, strlen(input), NULL);
        if (strcmp(output, "<private field>")) ok = 0;
    }
    check(ok, "privacy withholds host and server fields");
    if (ok) puts("PASS privacy withholds host and server fields");

    reset();
    cf_private_setup_text(&out, continued, sizeof(continued) - 1, NULL, 0);
    ok = !strcmp(output, expected);
    check(ok, "setup filters network continuations and keeps allowed numbers and names");
    if (ok) puts("PASS setup filters network continuations and keeps allowed numbers and names");
}

static void test_setup_allow_list(void)
{
    static const struct { const char *name, *input, *expected; } cases[] = {
#define SETUP_CASE(name, input, expected) { name, input, expected },
#include "setupcases.h"
#undef SETUP_CASE
    };
    const struct cf_private_paths paths = { 0, 0, 0, 0, "C:\\Win Folder", 0, 0 };
    unsigned i;
    int stable = 1;
    char again[1024];
    char name[128];

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_setup_text(&out, cases[i].input, strlen(cases[i].input), &paths, 0);
        sprintf(name, "setup allow-list: %s", cases[i].name);
        if (strcmp(output, cases[i].expected))
            printf("Filtered [%s], expected [%s]\n", output, cases[i].expected);
        check(!out.failed && !strcmp(output, cases[i].expected), name);
        if (!out.failed && !strcmp(output, cases[i].expected)) printf("PASS %s\n", name);
        strcpy(again, output);
        reset();
        cf_private_setup_text(&out, again, strlen(again), NULL, 0);
        if (strcmp(output, again)) printf("Changed [%s] to [%s]\n", again, output);
        if (out.failed || strcmp(output, again)) stable = 0;
    }
    check(stable, "setup allow-list is idempotent");
    if (stable) puts("PASS setup allow-list is idempotent");
}

static void test_setup_allow_identity_and_paths(void)
{
    const struct cf_private_paths paths = {
        "C:\\Private Profile", "Mouse", "Ports", "Local Domain",
        "C:\\Win Folder", "C:\\Win Folder\\SYSTEM", "C:\\Private Program"
    };
    const char input[] =
        "mOuSe PORTS Local Domain\r\n"
        "\"c:\\win folder\\system\\RDCHID.VXD\"\r\n"
        "\"C:\\Private Profile\" \"C:\\Private Profile\\RDCHID.VXD\"\r\n"
        "\"C:\\Private Program\\RDCHID.VXD\"\r\n"
        "%SystemRoot%\\SYSTEM\\Mouse.DRV";
    const char expected[] =
        "<user> <computer> <domain>\r\n"
        "\"%SystemRoot%\\SYSTEM\\RDCHID.VXD\"\r\n"
        "\"%USERPROFILE%\" <private field>\r\n"
        "<private field>\r\n"
        "<private field>";
    int ok;

    reset();
    cf_private_setup_text(&out, input, sizeof(input) - 1, &paths, 0);
    ok = !out.failed && !strcmp(output, expected);
    if (!ok) printf("Setup identities and folders produced [%s]\n", output);
    check(ok, "setup allow-list normalizes identities and folders before cutting");
    if (ok) puts("PASS setup allow-list normalizes identities and folders before cutting");
}

static void test_setup_network_names(void)
{
    static const struct { const char *input, *expected, *name; } cases[] = {
        { "Profile : ExampleWirelessName\r\n"
          "[setup] WLAN profile name = ExampleWirelessName\r\n"
          "    All User Profile     : ExampleWirelessName\r\n"
          "Hardware profile: Docked\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "    <private field>\r\n"
          "<private field>\r\n",
          "setup log withholds wireless profiles" },
        { "SSID Name: PrivateWireless\r\n"
          "SSID 1: PrivateWireless\r\n"
          "BSSID 1 : 00123456789A\r\n"
          "[setup] Wi-Fi network: PrivateWireless\r\n"
          "Wireless Network Name = PrivateWireless\r\n"
          "WLAN SSID: PrivateWireless\r\n"
          "Network Name 2: PrivateWireless\r\n"
          "Wi-Fi Name: PrivateWireless\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "setup log withholds SSID and network name field variants" },
        { "Connecting to depot.example.invalid port 21\r\n"
          "Connected to 'Private Wireless' successfully\r\n"
          "Connection to [fe80::1]:8080 failed\r\n"
          "Contacting 192.0.2.1 now\r\n"
          "Contacting 192.0.2.2...\r\n"
          "Using server depot.example.invalid.\r\n"
          "Resolving 192.0.2.1.example.invalid again\r\n"
          "Resolving depot.example.invalid...\r\n"
          "Downloading from \\\\depot\\share now\r\n"
          "Logging on to \"Private Workgroup\" now\r\n"
          "Joining 'Private Wireless' now\r\n"
          "Joining 'Someone's wireless'. Done.\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "setup log withholds connection targets" },
        { "Connecting to PRINTSERVER\r\n"
          "Connected to print-server_2:9100.\r\n"
          "Using server PRINTSERVER.\r\n"
          "Joining TEAMROOM now.\r\n"
          "Resolving 12345.\r\n"
          "Contacting abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0!\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "setup log withholds single-label connection targets" },
        { "Connecting to Device Manager\r\n"
          "Connected to WINDOWS.\r\n"
          "Connection to internet failed.\r\n"
          "Connected to RDCHID.VXD.\r\n"
          "Contacting rdchidi.sys, then the controller.\r\n"
          "Joining two paths.\r\n"
          "Connected to this port, not its peer.\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "setup log withholds allowed words after unlisted connection text" },
        { "Connected to Q:9100.\r\n"
          "Opening C:private.txt\r\n"
          "Connected to C:private.txt\r\n"
          "Connected to PLATPS2.SYS\r\n"
          "Connecting to plathidi\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "connection targets distinguish ports, paths and legacy drivers" },
        { "Connected to device.example.invalid\r\n"
          "Connected to RDCHID.VXD.example.invalid\r\n"
          "Connected to DEVICE-7\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "public connection exceptions match whole targets" },
        { "Connected to the device\r\nConnecting to the touch pad\r\n"
          "Resolving dependencies.\r\nUsing server software.\r\nJoining the network.\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n"
          "<private field>\r\n",
          "setup log withholds unlisted connection prose" },
        { "Pinging examplehost.local [10.20.30.40] with 32 bytes of data:",
          "<private field>",
          "setup log withholds the ping target" },
        { "Reply from EXAMPLEHOST: bytes=32 time<1ms TTL=128",
          "<private field>",
          "setup log withholds the ping reply host" },
        { "Tracing route to examplehost.local\r\n"
          "  1    <1 ms    <1 ms    <1 ms  router [fe80::1%2]\r\n",
          "<private field>\r\n"
          "  1    <private field>\r\n",
          "setup log withholds trace targets and hops" },
        { "Server: resolver.example\r\nName: examplehost.local\r\n"
          "Device name: Standard PS/2 Mouse\r\n",
          "<private field>\r\n"
          "<private field>\r\n"
          "Device <private field>\r\n",
          "setup log withholds lookup names and device name values" },
        { "Endpoint examplehost.local[10.20.30.40]; source \"peer\" [10.20.30.41]",
          "<private field>",
          "setup log withholds names beside bracketed addresses" },
        { "Opened \\\\examplehost\\share\r\nHost \\\\examplehost",
          "<private field>\r\n"
          "<private field>",
          "setup log withholds UNC hosts" },
        { "File: server.dll [loaded]\r\nDriver version: 4.10.2222.0\r\n",
          "<private field>\r\n"
          "Driver version: 4.10.2222.0\r\n",
          "setup log withholds unlisted Windows and driver text" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_setup_text(&out, cases[i].input, strlen(cases[i].input), NULL, 0);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_report_privacy_gaps(void)
{
    static const struct { const char *name, *input, *expected; } cases[] = {
        { "numeric USB instance is private",
          "USB\\VID_1111&PID_2222\\1234",
          "USB\\VID_1111&PID_2222\\<address or identifier>" },
        { "numeric HID instance is private",
          "HID\\VID_1111&PID_2222\\0001",
          "HID\\VID_1111&PID_2222\\<address or identifier>" },
        { "short USBSTOR instance is private",
          "USBSTOR\\Disk&Ven_Test&Prod_Flash&Rev_1.00\\1234",
          "USBSTOR\\Disk&Ven_Test&Prod_Flash&Rev_1.00\\<address or identifier>" },
        { "account SIDs are private inside and outside registry paths",
          "HKEY_USERS\\S-1-5-21-1-2-3-1001\\Software; "
          "HKU\\s-1-5-21-4-5-6-1002_Classes; owner=(S-1-5-21-7-8-9-1003)",
          "HKEY_USERS\\<address or identifier>\\Software; "
          "HKU\\<address or identifier>_Classes; owner=(<address or identifier>)" },
        { "short well-known SIDs survive filtering",
          "S-1-5-18, S-1-5-32-544", "S-1-5-18, S-1-5-32-544" },
        { "forward-slash current-drive paths are private",
          "/PrivateFolder/HiddenFile\r\ncopy \"/Private Folder/HiddenFile\" then",
          "<path>\r\ncopy \"<path>\" then" },
        { "diagnostic switches and slash tokens survive filtering",
          "/report /NOPS2\r\nPS/2: I/O at 10 units/mm",
          "/report /NOPS2\r\nPS/2: I/O at 10 units/mm" },
        { "slash dates survive filtering",
          "Setup 12/31/2001 at 12:34:56\r\n2001/12/31",
          "Setup 12/31/2001 at 12:34:56\r\n2001/12/31" },
        { "NT SystemRoot service path retains its system filename",
          "ImagePath=\\SystemRoot\\System32\\drivers\\rdcps2.sys",
          "ImagePath=%SystemRoot%\\System32\\drivers\\rdcps2.sys" },
        { "net use drive target is private without a drive-letter false match",
          "Z: -> \\\\server\\share", "Z: -> <network path>" },
        { "device inventory USB serial string is private",
          "USB Serial Number String: IndividualDevice123", "<private field>" },
        { "setup computer hostname is private",
          "[setup] Host Name: workstation-example", "<private field>" },
        { "setup disk serial is private",
          "Volume Serial Number is ABCD-1234", "<private field>" },
        { "setup physical address is private",
          "Physical Address. . . . . . . . . : 00123456789A", "<private field>" },
        { "IPv6 with a MAC-shaped prefix is fully private",
          "Address: [ab:cd:ef:01:23:45:6789:abcd]",
          "Address: [<address or identifier>]" },
        { "MAC requires boundaries at both ends",
          "tag_ab:cd:ef:01:23:45 ab:cd:ef:01:23:45z (ab:cd:ef:01:23:45)",
          "tag_ab:cd:ef:01:23:45 ab:cd:ef:01:23:45z (<address or identifier>)" },
        { "IPv6 with an embedded IPv4 tail keeps sentence punctuation",
          "Address: ab:cd:ef:01:23:45:192.0.2.1.",
          "Address: <address or identifier>." },
        { "MAC accepts colons next to labels and prose",
          "Address:ab:cd:ef:01:23:45: ready",
          "Address:<address or identifier>: ready" },
        { "IPv6 named scope is private in copied text",
          "Address: [fe80::1%Local-Network]", "Address: [<address or identifier>]" },
        { "EUI-64 address is private in copied text",
          "Address: 02-12-34-FF-FE-56-78-9A", "Address: <address or identifier>" },
        { "native registry path retains its hierarchy and hides the SID",
          "\\Registry\\User\\S-1-5-21-1-2-3-1001\\Software",
          "\\Registry\\User\\<address or identifier>\\Software" },
        { "profile variable retains its label and hides the tail",
          "%UserProfile%\\Personal\\hidden.txt", "%USERPROFILE%\\<path>" },
        { "unquoted setup path keeps an apostrophe inside the redaction",
          "copy C:\\Private 'IndividualName.txt", "copy <path>" },
        { "single-quoted setup path keeps an embedded apostrophe private",
          "copy 'C:\\Private\\John'sDetails.txt' done", "copy '<path>' done" },
        { "punctuation inside a device instance is private",
          "\"USB\\VID_1111&PID_2222\\Serial'Part]Two\"",
          "\"USB\\VID_1111&PID_2222\\<address or identifier>\"" },
        { "setup user and computer fields are private",
          "User = another-account\r\nComputer: another-workstation",
          "<private field>\r\n<private field>" },
        { "known folder relative traversal is private",
          "%SystemRoot%\\System32\\..\\Private\\secret.sys", "%SystemRoot%\\<path>" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_text(&out, cases[i].input, strlen(cases[i].input), NULL);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        if (!ok) printf("Filtered [%s], expected [%s]\n", output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

/* Report, inventory and snapshot fields, including inline inventory labels.
 * Keep their values readable when they occur in copied logs or setup text. */
static void test_public_field_labels(void)
{
    static const char *const fields[] = {
        " - DevLoader", " - DevLoader of the PS/2 mouse", " - Why", " - class driver",
        " - configuration flags", " - driver", " - problem", " - service state",
        " - start type", " - status", " - upper filter", " Start", " log level",
        "8042 status byte", "ACPI path", "ACPI state",
        "Attempt", "Aux interrupt evidence", "BIOS version", "Bus address",
        "Bus speed (kHz)", "Buttons", "Bytes lost", "Capabilities", "Companion",
        "Companion PCI location", "Companion address", "Computer maker", "Computer model",
        "Contacts", "Detail", "Detail 2", "Device index", "Driver device index",
        "Driver version", "Evidence value 1", "File", "File version", "Firmware 1",
        "Firmware 2", "Firmware 3", "Firmware 4", "Flags", "Function", "HID ids", "HID version", "Height (0.1 mm)",
        "Host configuration", "Host notify", "Host status", "Identity", "Incomplete",
        "Interrupt", "Local time", "Log flags", "Log level", "Made by",
        "Minutes since Windows started", "Model", "Overwritten records", "PCI class",
        "PCI id", "PCI location", "PNP CID", "PNP HID", "PNP id", "PS/2 id", "Platform",
        "Processor architecture", "Protocol", "Reason", "Recovered PS/2 aux bytes",
        "Record bytes", "Route", "SYSTEM.INI PLATDRV options", "SYSTEM.INI mouse", "SYSTEM.INI mouse.drv",
        "Service state", "Skipped unknown block", "Start type", "State", "Status", "Step",
        "Uptime (ms)", "Version", "Wait limit (ms)", "Waited (ms)", "Width (0.1 mm)",
        "Windows BIOS inventory, BIOS version", "Windows BIOS inventory, computer maker",
        "Windows BIOS inventory, computer model", "Windows port", "X maximum", "X minimum", "X units/mm", "Y maximum", "Y minimum",
        "Y units/mm",
    };
    /* The client settings list includes the names in rdchid-options.md. */
    static const char *const settings[] = {
        "AutoScroll", "AutoScrollSpeed", "BackKeys", "Button1", "Button2", "Button3",
        "Button4", "Button5", "BootWaitMs", "ClockCheck", "DebugLevel", "DebugPort",
        "DisableKeyboard", "DisableMouse", "ForwardKeys", "Hotkey", "I2cHid", "I2cHidAml",
        "I2cHidGpio", "Invert", "KeyboardLayout", "KeyboardNumLock", "KeyboardRepeatDelay",
        "KeyboardRepeatRate", "Lines", "MiddleButton", "MouseAccel", "MouseInvertWheel",
        "MouseSpeed", "MouseSwapButtons", "NoAutoScroll", "NoPollTimer", "Options",
        "PciReloc", "Ps2", "Ps2MouseRate", "Ps2MouseResolution", "Ps2Poll", "Ps2Touchpad",
        "ReportWheel", "SerialTouch", "Smbus", "SmbusTouchpad", "StickDragHyst",
        "StickDriftTime", "StickEnable", "StickExtDevice", "StickGain", "StickInertia",
        "StickJenks", "StickMiddleButton", "StickMiddleScroll", "StickMinDrag",
        "StickPressSelect", "StickReach", "StickSensitivity", "StickSkipBack",
        "StickSpeed", "StickThresh", "StickTwoHand", "StickUpThresh", "StickZTime",
        "Swipe3Left", "Swipe3Right", "Tap1", "Tap2", "Tap3", "TimerResolution",
        "TouchDoubleTapSlop", "TouchDoubleTapSnap", "TouchDoubleTapTime", "TouchEnable",
        "TouchFeedback", "TouchFourFingerDown", "TouchFourFingerLeft",
        "TouchFourFingerRight", "TouchFourFingerTap", "TouchFourFingerUp", "TouchHold",
        "TouchHoldTime", "TouchHorizontalScroll", "TouchInvertX", "TouchInvertY",
        "TouchMultiFinger", "TouchNative", "TouchNativeAuto", "TouchNaturalScroll",
        "TouchpadAccel", "TouchpadCornerAction1", "TouchpadCornerAction2",
        "TouchpadCornerAction3", "TouchpadCornerAction4", "TouchpadCornerRight", "TouchpadCornerTap",
        "TouchpadDisableTyping", "TouchpadDisableWithMouse", "TouchpadDragLock",
        "TouchpadEdgeScroll", "TouchpadEdgeTap", "TouchpadEnable", "TouchpadGestures",
        "TouchpadPalm", "TouchpadPinch", "TouchpadScroll", "TouchpadScrollCircular",
        "TouchpadScrollSpeed", "TouchpadSpeed", "TouchpadSwipe", "TouchpadTap",
        "TouchpadTapDrag", "TouchpadTapTime", "TouchpadTwoFingerRight", "TouchPenHold", "TouchPinchZoom",
        "TouchRotation", "TouchScrollStep", "TouchSwapXY", "TouchTapSlop",
        "TouchThreeFingerDown", "TouchThreeFingerLeft", "TouchThreeFingerRight",
        "TouchThreeFingerTap", "TouchThreeFingerUp", "TouchTwoFingerScroll",
        "TouchTwoFingerTap", "TouchTwoFingerTapTime", "TouchXMax", "TouchXMin",
        "TouchYMax", "TouchYMin", "TouchZoomCtrlHold", "TouchZoomStep", "TrayIcon",
        "WheelLines", "WheelMode", "WheelTarget", "XButtons",
    };
    /* Driver log labels and the options that can appear in their values. */
    static const char *const logs[] = {
        "Elantech v3 with a broken absolute mode",
        "Synaptics with the old absolute format", "gesture", "hidi", "i2c", "kbc",
        "keyboard", "no interrupt", "pnp", "ps2", "ps2 filter", "ps2tp", "ptp",
        "serial log", "smb", "smbtp", "smbus", "touch pad in its native mode",
        "vxd", "winlib",
    };
    static const char *const lines[] = {
        "serial log: dropped 2 lines",
        "Serial port: COM1",
        "Serial-Port Speed = 9600",
        "SerialPortBaudRate=9600",
        "Class GUID: unknown",
        "SMBus host 00:1f.3 at 0400",
        "ps2: report 3 bytes: 08 0A 0B",
        "smb: report 4 bytes: 01 02 03 04",
        "Options = /NOPS2 /NOSMB /NOTP /NOHIDI /NOKBC /D /COM1 /S",
        "Identity: 001122AABBCC",
        "General address: 001122AABBCC",
        "Bus address: 001122AABBCC",
        "Firmware 1: 001122AABBCC",
        "Machine type: 001122AABBCC",
        "Machine=descriptive text",
        "Device name: adapter MAC value is unknown",
        "Macintosh model: 001122AABBCC"
    };
    unsigned i;
    int ok = 1;
    char line[128];
    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
        sprintf(line, "%s: value", fields[i]);
        reset();
        cf_private_text(&out, line, strlen(line), NULL);
        if (strcmp(output, line)) {
            printf("Field changed: %s -> %s\n", line, output);
            ok = 0;
        }
    }
    for (i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i) {
        sprintf(line, "%s = value", settings[i]);
        reset();
        cf_private_text(&out, line, strlen(line), NULL);
        if (strcmp(output, line)) {
            printf("Setting changed: %s -> %s\n", line, output);
            ok = 0;
        }
    }
    for (i = 0; i < sizeof(logs) / sizeof(logs[0]); ++i) {
        sprintf(line, "%s: value", logs[i]);
        reset();
        cf_private_text(&out, line, strlen(line), NULL);
        if (strcmp(output, line)) {
            printf("Log field changed: %s -> %s\n", line, output);
            ok = 0;
        }
    }
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        reset();
        cf_private_text(&out, lines[i], strlen(lines[i]), NULL);
        if (strcmp(output, lines[i])) {
            printf("Log line changed: %s -> %s\n", lines[i], output);
            ok = 0;
        }
    }
    check(ok, "client fields, documented settings and driver log labels remain readable");
    if (ok) puts("PASS client fields, documented settings and driver log labels remain readable");
}

static void test_private_field_labels(void)
{
    static const char *const lines[] = {
        "MAC=001122AABBCC",
        "Adapter MAC address: 001122AABBCC",
        "AdapterMACAddress=001122AABBCC",
        "Physical Address. . . : 001122AABBCC",
        "Node Address: 001122AABBCC",
        "Network Address=001122AABBCC",
        "Physical: 001122AABBCC",
        "Node: 001122AABBCC",
        "Disk Serial No.: WD-WCC4ABC12345",
        "[setup] Disk sEr.IaL No. : WD-WCC4ABC12345",
        "Disk Serial Port Serial No.: WD-WCC4ABC12345",
        "SerialTouch Serial Number: WD-WCC4ABC12345",
        "System UUID string: unique",
        "Machine GUID value = unique",
        "BIOS GUID: unique",
        "GUID of the machine: unique",
        "Windows Product Key ID: secret",
        "WindowsProductIdString: unique",
        "Installed Licence Code: unique",
        "InstalledLicenseCode: unique",
        "System Asset Label: unique",
        "Dell Service Tag Number: unique",
        "Primary DNS domain name: example",
        "Computer name string: unique",
        "User name string: unique",
        "Network name string: unique",
        "Workgroup name string: unique",
        "Host name string: unique",
        "An extended inventory label from a setup application that puts many words in the "
        "name and records the hard disk Serial No. and firmware type in one field: secret"
    };
    unsigned i;
    int ok = 1;
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        reset();
        cf_private_text(&out, lines[i], strlen(lines[i]), NULL);
        if (strcmp(output, "<private field>")) {
            printf("Field passed: %s\n", output);
            ok = 0;
        }
    }
    check(ok, "private identifiers in whole field labels are withheld");
    if (ok) puts("PASS private identifiers in whole field labels are withheld");
}

static void test_privacy(void)
{
    static const char *const hide[] = {
        "ApiKey", "WPA2PSK", "wifiSSID", "PIN-CODE_MATERIAL4", "passwords_1_HASHES",
        "DBPASSWORD", "pAssWord", "LicenseHex2", "Password_HASHES", "CredentialList",
        "apiTOKEN2", "WPAPSK", "Pwd", "Passphrase", "Passwd", "Key1_ValueS",
        "SecretMaterial", "PRODUCTKEY", "PINCODE"
    };
    static const char *const show[] = {
        "HotKey", "ShortcutKeys", "KeyboardLayout", "spin", "Design",
        "bypasswd", "PasswordHistory", "KeyUsage", "PinCodePolicy"
    };
    const struct cf_private_paths paths = {
        "C:\\Profiles\\Alice", "Alice", "LABBOX", "LABDOM",
        "C:\\WINDOWS", "C:\\WINDOWS\\SYSTEM32", "C:\\RDC"
    };
    const char *line = "Alice LABBOX LABDOM C:\\Profiles\\Alice\\rdc\r\n"
                       "\\\\server\\share\r\n\\\\?\\UNC\\host\\share\r\n"
                       "192.168.2.3 00:12:34:56:78:9A "
                       "2001:db8::1 ::ffff:192.0.2.1 fe80::1%11 C:\\WINDOWS\\SYSTEM32\\test.sys "
                       "C:\\RDC\\RDCHID.VXD 00-12-34-56-78-9A.\r\nZ:\\private\\test\r\n"
                       "SSID=home\r\nSerial Number = secret-serial\r\nUUID=unique\r\n"
                       "Product Key=secret-key\r\nNetwork Name=internal\r\nsafe line\r\n";
    unsigned i;
    for (i = 0; i < sizeof(hide) / sizeof(hide[0]); ++i)
        check(cf_secret(hide[i]), hide[i]);
    for (i = 0; i < sizeof(show) / sizeof(show[0]); ++i)
        check(!cf_secret(show[i]), show[i]);
    reset();
    cf_private_text(&out, line, strlen(line), &paths);
    check(!out.failed && strstr(output, "%USERPROFILE%") &&
          strstr(output, "<user> <computer> <domain>"), "profile and identities");
    check(strstr(output, "<network path>") && !strstr(output, "server") &&
          !strstr(output, "host\\share") && !strstr(output, "private\\test"), "network and other paths");
    check(!strstr(output, "192.168") && !strstr(output, "00:12:34") &&
          !strstr(output, "00-12-34") && !strstr(output, "2001:db8") &&
          !strstr(output, "192.0.2.1") && !strstr(output, "fe80"), "addresses");
    check(strstr(output, "%SystemRoot%\\SYSTEM32\\test.sys") &&
          strstr(output, "RDCHID.VXD") && !strstr(output, "C:\\RDC"), "system and program paths");
    check(!strstr(output, "home") && !strstr(output, "secret-serial") &&
          !strstr(output, "unique") && !strstr(output, "secret-key") &&
          !strstr(output, "internal") && strstr(output, "safe line"), "sensitive fields");
    reset();
    line = "notice Password = leaked\r\n[setup] SSID: private-wifi\r\n"
           "path \\\\server\\share\\Personal Folder\\unique.txt\r\n"
           "build at 12:34:56\r\n"
           "12:34:56 setup: computer name = workstation-example\r\n";
    cf_private_text(&out, line, strlen(line), &paths);
    check(!strstr(output, "leaked") && !strstr(output, "private-wifi"), "fields after log prefixes");
    check(!strstr(output, "Personal Folder") && !strstr(output, "unique.txt"), "unquoted path with spaces");
    check(strstr(output, "12:34:56") != NULL, "timestamp is not an address");
    check(!strstr(output, "workstation-example"), "private field after timestamp");
    reset();
    line = "Version 1.2.3.4 v 2.3.4.5 V3.4.5.6 version: 4.5.6.7\r\n"
           "4.10.2222.0 1.256.2.3 1234.2.3.4 1.2.3.4.5\r\n"
           "Hosts: 255.10.2.3, 1.2.3.4.";
    cf_private_text(&out, line, strlen(line), &paths);
    check(strstr(output, "Version 1.2.3.4 v 2.3.4.5 V3.4.5.6 version: 4.5.6.7") != NULL,
          "version labels preserve four-part versions");
    check(strstr(output, "4.10.2222.0 1.256.2.3 1234.2.3.4 1.2.3.4.5") != NULL,
          "address redaction requires four octets of one to three digits");
    check(strstr(output, "Hosts: <address or identifier>, <address or identifier>.") != NULL,
          "valid IPv4 remains private with trailing punctuation");
    reset();
    line = "C:\\WINDOWS\\SYSTEM\\RDCHID.VXD";
    {
        struct cf_private_paths paths9x = paths;
        paths9x.system = "C:\\WINDOWS\\SYSTEM";
        cf_private_text(&out, line, strlen(line), &paths9x);
    }
    check(!strcmp(output, "%SystemRoot%\\SYSTEM\\RDCHID.VXD"), "9x system folder tail");
    {
        struct cf_private_paths root = paths;
        root.program = "A:\\";
        reset();
        line = "file \"A:\\ Private Folder\\details.txt\"\r\nA:\\other\\details.txt";
        cf_private_text(&out, line, strlen(line), &root);
    }
    check(!strcmp(output, "file \"<path>\"\r\n<path>"), "program at drive root hides both paths");
}

static void test_records(void)
{
    struct rdch_refusal rf;
    struct rdch_snapshot snap;
    struct rdch_snapshot_block blocks[2];
    rdch_u8 reply[RDCH_RF_SIZE], identity[4] = { 0xaa, 0xbb, 0, 0 };
    rdch_u8 packet[2] = { 1, 0xaa };
    rdch_u32 version, caps, n;
    memset(&rf, 0, sizeof(rf));
    rf.id.driver = RDCH_DRV_VXD;
    rf.step = RDCH_STEP_RESOURCES;
    rf.reason = RDCH_REASON_PS2_NO_INTERRUPT;
    rdch_refusal_write(reply, &rf);
    reset();
    check(cf_refusal(&out, reply, sizeof(reply), 0) &&
          strstr(output, "earlier start") && strstr(output, "no interrupt") &&
          !strstr(output, "52 48 52 46"), "refusal rendering uses decoded fields");
    reset();
    check(cf_refusal(&out, reply, sizeof(reply), 1) &&
          strstr(output, "current start"), "current refusal");
    rf.id.function = RDCH_FN_PS2;
    rf.value_count = 2;
    rf.values[0].code = RDCH_VALUE_KBC_COMMAND_BYTE;
    rf.values[0].value = 0x12;
    rf.values[1].code = RDCH_VALUE_PS2;
    rf.values[1].value = 1;
    rdch_refusal_write(reply, &rf);
    reset();
    check(cf_refusal(&out, reply, sizeof(reply), 1) &&
          !strstr(output, "Evidence value 26") && !strstr(output, "1A 00 00 00 12 00 00 00") &&
          strstr(output, "Evidence value 4: 00000001"), "earlier refusal omits the retired evidence value");
    check(!cf_refusal(&out, reply, 16, 0), "short refusal");
    rdch_put32(reply + 4, 99);
    check(!cf_refusal(&out, reply, sizeof(reply), 0), "future refusal");

    snap.driver = RDCH_DRV_VXD;
    snap.index = 9;
    snap.function = RDCH_FN_PS2;
    snap.level = 1;
    snap.flags = 0;
    blocks[0].type = RDCH_SN_PS2_ID;
    blocks[0].length = sizeof(identity);
    blocks[0].data = identity;
    blocks[1].type = 999;
    blocks[1].length = sizeof(packet);
    blocks[1].data = packet;
    n = rdch_snapshot_write(reply, sizeof(reply), &snap, blocks, 2);
    reset();
    check(cf_snapshot(&out, reply, n, RDCH_DRV_VXD, RDCH_FN_PS2, 9) &&
          strstr(output, "RDCHID.VXD") && strstr(output, "index: 9") &&
          strstr(output, "Identity: 0000BBAA") && strstr(output, "Withheld below"),
          "snapshot rendering");
    check(strstr(output, "Skipped unknown block: 999") != NULL, "unknown block skipped");
    check(!cf_snapshot(&out, reply, n - 1, RDCH_DRV_VXD, RDCH_FN_PS2, 9), "short snapshot");
    check(!cf_snapshot(&out, reply, n, RDCH_DRV_VXD, RDCH_FN_PS2, 1), "wrong device index");
    check(!cf_snapshot(&out, reply, n, RDCH_DRV_PS2, RDCH_FN_PS2, 9), "wrong driver");
    blocks[1].type = RDCH_SN_PS2_PACKETS;
    snap.level = 2;
    n = rdch_snapshot_write(reply, sizeof(reply), &snap, blocks, 2);
    rdch_put32(reply + 28, 1);
    check(!cf_snapshot(&out, reply, n, RDCH_DRV_VXD, RDCH_FN_PS2, 9), "unexpected packet block");
    rdch_put32(reply + 28, 2);
    check(cf_snapshot(&out, reply, n, RDCH_DRV_VXD, RDCH_FN_PS2, 9), "level 2 packet block");

    rdch_put32(reply, 0x0100);
    rdch_put32(reply + 4, RDCHCAP_VALID | RDCHCAP_GET_LOG);
    rdch_put32(reply + 8, RDCH_DRV_VXD);
    check(cf_version(reply, 12, &version, &caps) && version == 0x0100 &&
          caps == (RDCHCAP_VALID | RDCHCAP_GET_LOG), "12-byte version");
    check(!cf_version(reply, 8, &version, &caps), "8-byte version");
    rdch_put32(reply + 4, RDCHCAP_GET_LOG);
    check(!cf_version(reply, 12, &version, &caps), "version valid bit");
    rdch_put32(reply + 4, RDCHCAP_VALID);
    rdch_put32(reply + 8, RDCH_DRV_DOS);
    check(!cf_version(reply, 12, &version, &caps), "version driver code");
}

static void copy_ring(char *dst, rdch_u32 max, rdch_u32 *n)
{
    if (max >= 4) {
        memcpy(dst, "RING", 4);
        *n = 4;
    }
}

static const char path_log[] =
    "pnp: PLATPS backup=C:\\WINDOWS\\SYSTEM\\PLATPS.REG\n"
    "acpi: \\_SB.PCI0.I2C0 00 01 FF\r\nVersion 1.2.3.4\0end";

static void copy_path_log(char *dst, rdch_u32 max, rdch_u32 *n)
{
    if (max >= sizeof(path_log) - 1) {
        memcpy(dst, path_log, sizeof(path_log) - 1);
        *n = sizeof(path_log) - 1;
    }
}

static void test_report(void)
{
    struct rdch_log_head head;
    struct rdch_log_info info;
    const struct cf_private_paths no_paths = { 0 };
    const struct cf_private_paths paths = {
        NULL, NULL, NULL, NULL, "C:\\WINDOWS", "C:\\WINDOWS\\SYSTEM", NULL
    };
    rdch_u8 log[RDCH_LG_SIZE + 2 * sizeof(path_log)];
    const char *found;
    rdch_u32 size;

    reset();
    visits = flushes = log_reads = 0;
    report_order = 1;
    check(cf_report(&out, emit_part, flush_part, NULL) == CF_INCOMPLETE &&
          report_order && visits == CF_PARTS && flushes == CF_PARTS + 1, "ordered, flushed report");
    {
        const char *detail = strstr(output, "\r\nDevice detail\r\n");
        const char *usb = strstr(output, "\r\nUSB devices winhid does not serve\r\n");
        const char *inventory = strstr(output, "\r\nPlatform inventory\r\n");
        const char *refusals = strstr(output, "\r\nRefusal records\r\n");
        const char *store = strstr(output, "\r\nCalibration store\r\n");
        const char *coexistence = strstr(output, "\r\nCoexistence\r\n");
        check(detail && usb && inventory && refusals && store && coexistence &&
              detail < usb && usb < inventory && inventory < refusals &&
              store < coexistence, "R1b report part order");
    }
    found = strstr(output, "ONE LOG");
    check(log_reads == 1 && found && !strstr(found + 1, "ONE LOG") &&
          found > strstr(output, "Drivers and logs") && found < strstr(output, "Settings"),
          "only the drivers part reads the log");
    check(strstr(output, "End of the report.\r\nIncomplete: Devices\r\n") != NULL,
          "footer names missing part");
    visits = flushes = 0;
    check(cf_report(&out, emit_part, reject_flush, NULL) == CF_FAILED && visits == 1,
          "stop when flushing fails");
    check(cf_redirected(1, 1) && cf_redirected(1, 3) &&
          !cf_redirected(1, 2) && !cf_redirected(1, 0) &&
          !cf_redirected(0, 1), "stdout disk and pipe only");

    rdch_log_init(&head, 2);
    rdch_log_capture(&head, "HEAD", 4);
    memset(&info, 0, sizeof(info));
    info.driver = RDCH_DRV_VXD;
    info.ring_bytes = 4;
    info.ring_size = 4;
    info.ring_total = 4;
    size = rdch_log_answer(log, sizeof(log), &head, &info, copy_ring);
    reset();
    check(cf_log(&out, log, size, &no_paths) && (found = strstr(output, "HEAD")) &&
          strstr(found, "RING") && !strstr(found + 1, "HEAD"), "head and ring in order");
    check(!cf_log(&out, log, size - 1, &no_paths), "truncated log");
    rdch_put32(log + RDCH_LG_RING_OFFSET, RDCH_LG_SIZE);
    check(!cf_log(&out, log, size, &no_paths), "overlapping log ranges");

    rdch_log_init(&head, 0);
    info.ring_bytes = info.ring_total = 0;
    size = rdch_log_answer(log, sizeof(log), &head, &info, copy_ring);
    reset();
    check(cf_log(&out, log, size, &no_paths) &&
          strstr(output, "Start head\r\nNo log bytes captured.\r\n"
                         "Ring (oldest first)\r\nNo log bytes captured.\r\n"),
          "empty log buffers have explicit results");

    rdch_log_init(&head, 2);
    rdch_log_capture(&head, path_log, sizeof(path_log) - 1);
    info.ring_bytes = info.ring_total = info.ring_size = sizeof(path_log) - 1;
    size = rdch_log_answer(log, sizeof(log), &head, &info, copy_path_log);
    reset();
    check(cf_log(&out, log, size, &paths) &&
          !strstr(output, "C:\\WINDOWS") &&
          (found = strstr(output, "pnp: PLATPS backup=%SystemRoot%\\SYSTEM\\<path>\r\n")) &&
          strstr(found + 1, "pnp: PLATPS backup=%SystemRoot%\\SYSTEM\\<path>\r\n") &&
          !strstr(output, "PLATPS.REG"), "both log buffers hide a registry backup path");
    check(strstr(output, "acpi: \\_SB.PCI0.I2C0 00 01 FF\r\nVersion 1.2.3.4?end\r\n") != NULL,
          "log keeps ACPI paths, hex bytes and versions");
}

static void test_log_packet_lines(void)
{
    static const char head_text[] =
        "head before\nps2: report 2 bytes: a1 a2\r\nsmb: report 1 bytes: a3\ni2c: report 1 bytes\n"
        "head after\nps2: report 1 bytes: a4\n";
    static const char ring_text[] =
        "1 b2 b3 ...\r\nps2: report 1 bytes: b4\n"
        "ring after\nps2: report 1 bytes: bus stalled\n"
        "other: ps2: report 1 bytes: ee\r\n"
        "smb: report 33 bytes: b5 b6 ...\r\ni2c: report 2 bytes\nps2: report 2 bytes: c1 c";
    static const char marker[] = "Withheld below log level 2.\r\n";
    static const char expected_head[] =
        "Start head\r\nhead before\r\nWithheld below log level 2.\r\n"
        "i2c: report 1 bytes\r\nhead after\r\nWithheld below log level 2.\r\n\r\n";
    static const char expected_ring[] =
        "Ring (oldest first)\r\nWithheld below log level 2.\r\n"
        "ring after\r\nps2: report 1 bytes: bus stalled\r\n"
        "other: ps2: report 1 bytes: ee\r\nWithheld below log level 2.\r\n"
        "i2c: report 2 bytes\r\nWithheld below log level 2.\r\n\r\n";
    enum { head_len = sizeof(head_text) - 1, ring_len = sizeof(ring_text) - 1 };
    struct rdch_log_head head;
    struct rdch_log_info info;
    rdch_u8 log[RDCH_LG_SIZE + head_len + ring_len];
    const struct cf_private_paths paths = { 0 };
    unsigned level;
    int ok = 1;

    rdch_log_init(&head, RDCH_LEVEL_DIAG);
    rdch_log_capture(&head, head_text, head_len);
    memset(&info, 0, sizeof(info));
    info.driver = RDCH_DRV_VXD;
    rdch_log_answer(log, RDCH_LG_SIZE + head_len, &head, &info, copy_ring);
    rdch_put32(log + RDCH_LG_BYTES, sizeof(log));
    rdch_put32(log + RDCH_LG_RING_OFFSET, RDCH_LG_SIZE + head_len);
    rdch_put32(log + RDCH_LG_RING_BYTES, ring_len);
    rdch_put32(log + RDCH_LG_FLAGS, RDCH_LG_F_FULL);
    memcpy(log + RDCH_LG_SIZE + head_len, ring_text, ring_len);

    for (level = RDCH_LEVEL_OFF; level < RDCH_LEVEL_DIAG; ++level) {
        rdch_put32(log + RDCH_LG_LEVEL, level);
        reset();
        if (!cf_log(&out, log, sizeof(log), &paths) ||
            !strstr(output, expected_head) || !strstr(output, expected_ring))
            ok = 0;
    }
    check(ok, "log packet runs below level 2");
    if (ok) puts("PASS log packet runs below level 2");

    {
        static const char *const clipped[] = {
            "b1 b2 ...\nnormal\n", " b1 b2\nnormal\n", "b b2\nnormal\n",
            "...\nnormal\n", ".\nnormal\n", "tes: b1 b2\nnormal\n",
            "ort 2 bytes: b1 b2\nnormal\n",
            "2c: report 2 bytes: b1 b2\nnormal\n"
        };
        unsigned i, n;
        ok = 1;
        for (i = 0; i < sizeof(clipped) / sizeof(clipped[0]); ++i) {
            n = strlen(clipped[i]);
            rdch_put32(log + RDCH_LG_BYTES, RDCH_LG_SIZE + head_len + n);
            rdch_put32(log + RDCH_LG_RING_BYTES, n);
            memcpy(log + RDCH_LG_SIZE + head_len, clipped[i], n);
            reset();
            if (!cf_log(&out, log, RDCH_LG_SIZE + head_len + n, &paths) ||
                !strstr(output, "Ring (oldest first)\r\nnormal\r\n\r\n")) ok = 0;
        }
        check(ok, "wrapped ring drops a lone packet fragment");
        if (ok) puts("PASS wrapped ring drops a lone packet fragment");
    }
    rdch_put32(log + RDCH_LG_BYTES, sizeof(log));
    rdch_put32(log + RDCH_LG_RING_BYTES, ring_len);
    memcpy(log + RDCH_LG_SIZE + head_len, ring_text, ring_len);
    reset();
    rdch_put32(log + RDCH_LG_FLAGS, 0);
    check(cf_log(&out, log, sizeof(log), &paths) && strstr(output, "1 b2 b3 ...\r\n"),
          "partial first line retained when the ring is not full");

    {
        static const char dns[] = "DNS Suffix Search List: one.test\r\n   two.test";
        static const char hidden[] = "Ring (oldest first)\r\n<private field>\r\n<private field>\r\n";
        unsigned size = RDCH_LG_SIZE + head_len + sizeof(dns) - 1;
        int hidden_ok;
        rdch_put32(log + RDCH_LG_BYTES, size);
        rdch_put32(log + RDCH_LG_RING_BYTES, sizeof(dns) - 1);
        memcpy(log + RDCH_LG_SIZE + head_len, dns, sizeof(dns) - 1);
        reset();
        hidden_ok = cf_log(&out, log, size, &paths) && strstr(output, hidden);
        check(hidden_ok, "level 1 log withholds continued DNS search suffixes");
        if (hidden_ok) puts("PASS level 1 log withholds continued DNS search suffixes");
        rdch_put32(log + RDCH_LG_BYTES, sizeof(log));
        rdch_put32(log + RDCH_LG_RING_BYTES, ring_len);
        memcpy(log + RDCH_LG_SIZE + head_len, ring_text, ring_len);
    }

    reset();
    rdch_put32(log + RDCH_LG_FLAGS, RDCH_LG_F_FULL);
    rdch_put32(log + RDCH_LG_LEVEL, RDCH_LEVEL_DIAG);
    check(cf_log(&out, log, sizeof(log), &paths) && !strstr(output, marker) &&
          strstr(output, "a1 a2") && strstr(output, "a3") &&
          strstr(output, "i2c: report 1 bytes\r\n") &&
          strstr(output, "i2c: report 2 bytes\r\n") &&
          strstr(output, "1 b2 b3 ...\r\n") && strstr(output, "c1 c\r\n"),
          "level 2 retains packet lines and ring fragments");
}

static int zip_read(void *ctx, unsigned member, rdch_u32 offset, void *data, unsigned n)
{
    unsigned *passes = ctx;
    if (member == 1) return !offset && !n;
    if (member || offset || n != 9) return 0;
    memcpy(data, "123456789", n);
    if (passes && ++*passes == 2) ((char *)data)[0] = '0';
    return 1;
}

#include "inventory-alloc.inc"

static void test_zip(void)
{
    rdch_u32 crc;
    unsigned passes = 0;
    FILE *fp;
    struct cf_zip_entry entries[] = {
        { "REPORT.TXT", 9, 0, 0 }, { "EMPTY.TXT", 0, 0, 0 }
    };
    crc = cf_crc_update(0xffffffffUL, "1234", 4);
    crc = cf_crc_update(crc, "56789", 5) ^ 0xffffffffUL;
    check(crc == 0xcbf43926UL, "incremental ZIP CRC-32");
    reset();
    check(cf_zip(&out, entries, 2, 0x00210000UL, zip_read, NULL) && used > 100,
          "stored zip with empty entry");
    fp = fopen("sample.zip", "wb");
    if (fp) {
        const unsigned wrote = fwrite(output, 1, used, fp);
        check(fclose(fp) == 0 && wrote == used, "zip fixture written");
    } else {
        check(0, "zip fixture written");
    }
    reset();
    inventory_allocations = inventory_live = 0;
    inventory_fail_at = 1;
    check(!cf_zip(&out, entries, 2, 0, zip_read, &passes) && !used && !passes &&
          inventory_allocations == 1 && !inventory_live,
          "ZIP buffer allocation failure leaves input and output untouched");
    inventory_fail_at = 0;
    reset();
    check(!cf_zip(&out, entries, 2, 0, zip_read, &passes) && passes == 2,
          "zip fails if the member changes between passes");
    reset();
    entries[0].size = 8;
    check(!cf_zip(&out, entries, 2, 0x00210000UL, zip_read, NULL), "zip read failure");
    reset();
    entries[0].name = "../file";
    check(!cf_zip(&out, entries, 2, 0, zip_read, NULL) && used == 0, "zip rejects paths");
    entries[0].name = "REPORT.TXT";
    entries[0].size = 0xfffffffeUL;
    check(!cf_zip(&out, entries, 2, 0, zip_read, NULL) && used == 0, "zip size overflow");
}

static void test_hardware_keys(void)
{
    const char *instance = "ROOT\\*PNP0F13\\0000";
    check(cf_hardware_key_matches("Root\\*pnp0f13\\0000", instance),
          "match a live 9x HardwareKey regardless of case");
    check(cf_hardware_key_matches("Enum\\Root\\*PNP0F13\\0000", instance),
          "match a live 9x HardwareKey with an Enum prefix");
    check(!cf_hardware_key_matches("ROOT\\*PNP0F13\\0001", instance) &&
          !cf_hardware_key_matches("ROOT\\*PNP0F13", instance) &&
          !cf_hardware_key_matches("", instance), "reject other or missing HardwareKeys");
}

static void test_reg_number(void)
{
    static const rdch_u8 bytes[] = { 0x12, 0x34, 0x56, 0x89, 0 };
    rdch_u32 value = 0;

    check(cf_reg_number(4, bytes, 4, &value) && value == 0x89563412UL,
          "four-byte REG_DWORD is little-endian");
    value = 0;
    check(cf_reg_number(3, bytes, 4, &value) && value == 0x89563412UL,
          "four-byte REG_BINARY is little-endian");
    value = RDCH_UNKNOWN;
    check(!cf_reg_number(3, bytes, 3, &value) && value == RDCH_UNKNOWN,
          "short REG_BINARY is unsupported");
    check(!cf_reg_number(3, bytes, 5, &value) && value == RDCH_UNKNOWN,
          "long REG_BINARY is unsupported");
    check(!cf_reg_number(4, bytes, 3, &value) && value == RDCH_UNKNOWN,
          "short REG_DWORD is unsupported");
    check(!cf_reg_number(5, bytes, 4, &value) && value == RDCH_UNKNOWN,
          "REG_DWORD_BIG_ENDIAN is unsupported");
}

#include "tinventory.inc"
#include "thidclass.inc"
#include "tr4io.inc"
#include "tusbview.inc"
#include "twinreport.inc"

/* These report and command fixtures run without the calibration window. */
int cal_rotation_needed(enum cal_source source, const struct rdch_st_row *row)
{
    if (source == CAL_SERIAL && serial_open) ++serial_open_checks;
    (void)row;
    return 0;
}

int cal_has_offer(void) { return 0; }

static int test_cal_result = -1;
static unsigned test_cal_starts;

int cal_command_line(const char *line, HANDLE *child)
{
    (void)line;
    (void)child;
    ++test_cal_starts;
    return test_cal_result;
}

#include "tsave.inc"
#include "twindow.inc"


static void test_vxd_inf_settings(void);
static void test_unreadable_serial_touch(void);
static void test_log_command(void);
static void test_quicksave_command(void);
static void test_type_switch_command(void);
static void test_dbcs_paths(void);
static void test_public_outputs(void);

static void test_serial_pipe_reply(void)
{
    char name[80];
    HANDLE server, client;
    rdch_u8 reply[] = {0, 0, 0, 0, 0};
    unsigned written;
    DWORD done;
    int ok = 0;

    sprintf(name, "\\\\.\\pipe\\RdcSerialHostTest%lu", GetCurrentProcessId());
    server = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX,
                              PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE,
                              1, 800, 800, 0, NULL);
    if (server != INVALID_HANDLE_VALUE) {
        client = CreateFileA(name, FILE_READ_DATA | FILE_WRITE_DATA, 0, NULL,
                             OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (client != INVALID_HANDLE_VALUE) {
            if (WriteFile(server, reply, sizeof reply, &done, NULL) && done == sizeof reply) {
                ok = cal_pipe_call(&client, RDCHCTL_GET_VERSION, NULL, 0, NULL, 0,
                                   &written) == CAL_MALFORMED &&
                     !written && client == INVALID_HANDLE_VALUE &&
                     cal_pipe_call(&client, RDCHCTL_STATUS, NULL, 0, NULL, 0,
                                   &written) == CAL_UNSUPPORTED;
            }
            if (client != INVALID_HANDLE_VALUE) CloseHandle(client);
        }
        CloseHandle(server);
    }
    check(ok, "malformed pipe reply retires the client connection");
}

int main(int argc, char **argv)
{
#ifndef RDCH_WINDOW_EARLY
    if (argc == 2 && !strcmp(argv[1], "close")) {
        test_quick_close();
        return failed != 0;
    }
    test_quick_close();
#endif
    if (argc == 2 && !strcmp(argv[1], "limits")) {
        test_sidecar_limits();
#ifdef CF_USB_ITEM_LIMIT
        test_usb_mixed_items();
#endif
        printf("RDCHCF32 output caps: %u passed, %u failed\n", passed, failed);
        return failed != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "pertype")) {
        test_type_switches();
        test_type_switch_command();
        test_devices_type_rows();
        return failed != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "stale")) {
        test_stale_quicksave();
        return failed != 0;
    }
    if (argc == 2 && !strcmp(argv[1], "publish")) {
        test_quicksave_publication();
        return failed != 0;
    }
    test_stale_quicksave();
    test_quicksave_publication();
    test_type_switches();
    test_type_switch_command();
    test_serial_pipe_reply();
    test_hid_class();
    test_r4_ancestry_cache();
    test_r4_pnp_limits();
    test_r4_wire_bounds();
    test_r4_deadline();
    test_usb_view();
    test_usb_scale();
    test_usb_boundaries();
    test_hid_ownership();
    test_status_kinds();
    test_devices_view();
    test_devices_type_rows();
    test_serial_status();
    test_full_report();
    test_review_report();
    test_reg_number();
    test_hardware_keys();
    test_windows_inventory();
    test_inventory_registry_reads();
    test_inventory_stack_cases();
    test_nt_inventory_long_values();
    test_nt_started_with_problem();
    test_inventory_privacy();
    test_smbus_inventory();
    test_i2c_inventory();
    test_windows_report();
    test_system_inventory();
    test_touch9x_ownership();
    test_report_stack_cases();
    test_detail_allocations();
    test_settings_types();
    test_public_outputs();
    test_vxd_inf_settings();
    test_unreadable_serial_touch();
    test_driver_image_paths();
    test_nt_driver_fields();
    test_dbcs_paths();
    test_refusal_origin();
    test_i2c_interface_reason();
    test_vxd_start_type();
    test_names();
    test_snapshot_settings();
    test_snapshot_setting_types();
    test_snapshot_settings_failures();
    test_snapshot_pair_validation();
    test_snapshot_short_retry();
    test_privacy();
    test_private_field_labels();
    test_public_field_labels();
    test_relative_privacy();
    test_rooted_privacy();
    test_ansi_names();
    test_dbcs_names();
    test_instance_punctuation();
    test_instance_privacy();
    test_report_privacy_gaps();
    test_dns_suffix_privacy();
    test_private_field_continuations();
    test_private_field_delimiters();
    test_network_field_privacy();
    test_network_address_and_email();
    test_setup_allow_list();
    test_setup_allow_identity_and_paths();
    test_setup_network_names();
    test_known_path_tails();
    test_known_folder_boundaries();
    test_unquoted_path_tails();
    test_nt_log_levels();
    test_nt_without_log();
    test_devices_capture();
    test_log_report_level();
    test_log_command();
    test_quicksave_command();
    test_level_controls();
    test_device_column_width();
    test_calibrate_place();
    test_calibrate_again();
    test_quicksave();
    test_quick_key();
    test_setting_names();
    test_records();
    test_report();
    test_log_packet_lines();
    test_zip();
    printf("RDCHCF32 core: %u passed, %u failed\n", passed, failed);
    return failed != 0;
}

/* Run the actual command with redirected output in memory. The other client
 * tests supply their own definitions of the renamed entry points. */
static const char command_output = 0;
static DWORD stdout_type = FILE_TYPE_PIPE;

static HANDLE WINAPI command_create(LPCSTR path, DWORD access, DWORD share,
                                    LPSECURITY_ATTRIBUTES security, DWORD creation,
                                    DWORD flags, HANDLE template_file)
{
    if (!strcmp(path, "A:\\RDC\\log.txt") && access == GENERIC_WRITE && creation == CREATE_ALWAYS)
        return (HANDLE)&command_output;
    return CreateFileA(path, access, share, security, creation, flags, template_file);
}

static unsigned command_flush_refused;  /* flushes of a real file, which fail */
static BOOL WINAPI command_flush(HANDLE file)
{
    if (file == (HANDLE)&command_output) return TRUE;
    ++command_flush_refused;
    return FALSE;
}
static BOOL WINAPI command_close(HANDLE file)
{
    return file == (HANDLE)&command_output || CloseHandle(file);
}

static HANDLE WINAPI command_std_handle(DWORD which)
{
    return which == STD_OUTPUT_HANDLE && stdout_type ? (HANDLE)&command_output : INVALID_HANDLE_VALUE;
}

static DWORD WINAPI command_file_type(HANDLE file)
{
    return file == (HANDLE)&command_output ? stdout_type : FILE_TYPE_UNKNOWN;
}

static BOOL WINAPI command_write(HANDLE file, LPCVOID data, DWORD size,
                                 LPDWORD wrote, LPOVERLAPPED overlapped)
{
    if (file != (HANDLE)&command_output) return WriteFile(file, data, size, wrote, overlapped);
    if (!collect(NULL, data, size)) return FALSE;
    *wrote = size;
    return TRUE;
}

static int WINAPI command_message_box(HWND owner, LPCSTR text, LPCSTR title, UINT style)
{
    (void)owner;
    (void)text;
    (void)title;
    (void)style;
    check(0, "redirected command avoids a message box");
    return 0;
}

BOOL WINAPI cp932_lead_byte(BYTE byte)
{
    return (byte >= 0x81 && byte <= 0x9f) || (byte >= 0xe0 && byte <= 0xfc);
}

#define IsDBCSLeadByte cp932_lead_byte
#define CreateFileA command_create
#define CloseHandle command_close
#define FlushFileBuffers command_flush
#define GetStdHandle command_std_handle
#define GetFileType command_file_type
#define WriteFile command_write
#define MessageBoxA command_message_box
#define app command_app
#define cf_services command_services
#define cf_zero command_zero
#define cf_dword command_dword
#define cf_reg_text_result command_reg_text_result
#define cf_reg_text command_reg_text
#define cf_service_key command_service_key
#define cf_docs command_docs
#define cf_open_scm command_open_scm
#define cf_service_status command_service_status
#define cf_close_scm command_close_scm
#define cf_ioctl command_ioctl
#define cf_level command_level
#define cf_set_level command_set_level
#define cf_file_write command_file_write
#define cf_file_flush command_file_flush
#define cf_finish command_finish
#define cf_output_file command_output_file
#define cf_one_output command_one_output
#ifdef RDCH_CLIENT_MUTANT
#include "client-mutant.c"
#else
#include "../client.c"
#endif
#undef CreateFileA
#undef CloseHandle
#undef FlushFileBuffers
#undef app
#undef cf_file_flush
#undef IsDBCSLeadByte

static void test_dbcs_paths(void)
{
    static const char dir[] = "C:\\dir\x95\x5c";
    static const char joined[] = "C:\\dir\x95\x5c\\file.txt";
    static const char relative[] = "\x95\x5c" "file.txt";
    char path[CF_PATH], image[] = "  \"C:\\dir\x95\x7c\\driver.sys\" \t";
    char *trimmed;
    int ok;

    ok = cf_join(path, dir, "file.txt") && !strcmp(path, joined);
    strcpy(path, dir);
    ok = cf_join(path, path, "file.txt") && !strcmp(path, joined) && ok;
    strcpy(path, "C:\\dir\x95\x5c\\");
    ok = cf_join(path, path, "file.txt") && !strcmp(path, joined) && ok;
    ok = cf_join(path, "", relative) && !strcmp(path, relative) && ok;
    ok = cf_join(path, "C:/dir/", "file.txt") && !strcmp(path, "C:/dir/file.txt") && ok;
    check(ok, "CP932 path join distinguishes trail bytes from separators");
    if (ok) puts("PASS CP932 path join distinguishes trail bytes from separators");

    ok = !strcmp(cf_basename(joined), "file.txt") &&
         !strcmp(cf_basename(relative), relative) &&
         !strcmp(cf_basename(dir), "dir\x95\x5c");
    check(ok, "CP932 basename keeps a trail backslash");
    if (ok) puts("PASS CP932 basename keeps a trail backslash");

    trimmed = image_path_text(image);
    ok = trimmed && !strcmp(trimmed, "C:\\dir\x95\x7c\\driver.sys");
    check(ok, "CP932 ImagePath trimming keeps a trail pipe");
    if (ok) puts("PASS CP932 ImagePath trimming keeps a trail pipe");
}

/* Record 0013, section 14.4: a type switch takes nothing after it. */
static void test_type_switch_command(void)
{
    test_window_opened = 0;
    check(command("/touchpad") == CF_DONE && test_window_opened == 1 &&
          test_window_kind == RDCH_ST_KIND_PAD, "/touchpad opens the Devices page for pads");
    check(command("/TrackPoint") == CF_DONE && test_window_opened == 2 &&
          test_window_kind == RDCH_ST_KIND_STICK, "/TrackPoint opens the Devices page for sticks");
    check(command("/touchpad extra") == CF_REFUSED && test_window_opened == 2,
          "a type switch with an argument prints the usage");
    check(command("/trackpoint /touchpad") == CF_REFUSED && test_window_opened == 2,
          "two type switches print the usage");
}

static void test_quicksave_command(void)
{
    static const DWORD types[] = {FILE_TYPE_PIPE, FILE_TYPE_DISK, FILE_TYPE_CHAR, 0};
    char expected[CF_PATH + 2];
    unsigned i;

    prepare_quicksave();
    quick_report_result = CF_INCOMPLETE;
    for (i = 0; i < sizeof types / sizeof types[0]; ++i) {
        int result;
        stdout_type = types[i];
        reset();
        result = command("/quicksave");
        sprintf(expected, "%s\r\n", quick_folder);
        check(result == CF_INCOMPLETE && (i < 2 ? !strcmp(output, expected) : !used),
              "/quicksave writes a folder line only to redirected stdout");
    }
    app.program[0] = 0;
    stdout_type = FILE_TYPE_PIPE;
}

static void test_log_command(void)
{
    int ok;

    app.vxd = 1;
    app.caps = RDCHCAP_GET_LOG;
    first_log_level = later_log_level = RDCH_LEVEL_DIAG;
    test_log_reads = 0;
    reset();
    check(command("/log") == CF_DONE && test_log_reads == 1 && !strstr(output, test_packet),
          "redirected /log withholds packets from a pre-existing level 2 session");
    test_log_reads = 0;
    reset();
    check(command("/log A:\\RDC\\log.txt") == CF_DONE && test_log_reads == 1 &&
          !strstr(output, test_packet),
          "/log file withholds packets from a pre-existing level 2 session");
    /* A save over a file that fails leaves that file as it was. The writes
     * to a real file go through here and its flush fails. */
    {
        char kept[8] = "";
        FILE *file = fopen("kept-log.txt", "wb");
        size_t n = 0;
        if (file) {
            fputs("old", file);
            fclose(file);
        }
        reset();
        command_flush_refused = 0;
        ok = command("/log kept-log.txt") == CF_FAILED && command_flush_refused == 1;
        file = fopen("kept-log.txt", "rb");
        if (file) {
            n = fread(kept, 1, sizeof(kept) - 1, file);
            fclose(file);
        }
        check(ok && n == 3 && !strcmp(kept, "old"), "a failed /log keeps the file it was to replace");
        remove("kept-log.txt");
    }
    test_log_save();
    test_snapshot_menu();
    test_log_in_work_area();

    first_log_level = RDCH_LEVEL_NORMAL;
    later_log_level = RDCH_LEVEL_DIAG;
    test_log_reads = 0;
    reset();
    ok = command("/log") == CF_DONE && test_log_reads == 1 &&
         strstr(output, "Withheld below log level 2.") &&
         !strstr(output, test_log_warning) && !strstr(output, test_packet);
    check(ok, "/log at level 1 withholds packets without a warning");
    if (ok) puts("PASS /log at level 1 withholds packets without a warning");
    app.caps = 0;
}

static void test_vxd_inf_settings(void)
{
    static const char test[] = "9x INF defaults produce complete /settings output";
    static const struct {
        const char *data, *line, *name;
        DWORD type, size;
    } cases[] = {
        { "COM2", "SerialTouch = COM2\r\n", "9x /settings displays nonempty SerialTouch text", REG_SZ, 5 },
        { "192.0.2.1", "SerialTouch = <address or identifier>\r\n",
          "9x /settings filters privacy in SerialTouch text", REG_EXPAND_SZ, 10 },
        { "\xab\xcd", "SerialTouch = AB CD\r\n", "9x /settings displays stored SerialTouch bytes", REG_BINARY, 2 }
    };
    const char *serial;
    unsigned i;
    int result, ok;

    app.vxd = 1;
    use_vxd_defaults = 1;
    reset();
    result = command("/settings");
    use_vxd_defaults = 0;
    serial = strstr(output, "SerialTouch = ");
    ok = result == 0 && serial && !strncmp(serial, "SerialTouch = \r\n", 16) &&
         strstr(output, "TouchHoldTime = 900\r\n") && strstr(output, "TouchEnable = 1\r\n");
    if (!ok) printf("9x INF /settings returned %d; SerialTouch line: %.50s\n",
                    result, serial ? serial : "");
    check(ok, test);
    if (ok) printf("PASS %s\n", test);
    setting_name = "SerialTouch";
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        setting_data = cases[i].data;
        setting_type = cases[i].type;
        setting_size = cases[i].size;
        reset();
        result = command("/settings");
        ok = result == 0 && strstr(output, cases[i].line);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
    setting_name = NULL;
}

static int read_serial_touch_settings(void *context, enum cf_reader reader, struct cf_output *o)
{
    return reader != CF_READ_SETTINGS || read_part(context, reader, o);
}

static void test_unreadable_serial_touch(void)
{
    static const char test[] = "unreadable 9x SerialTouch leaves settings incomplete";
    static const char unreadable[] = "SerialTouch = <unreadable>\r\n";
    const char *footer;
    int result, ok;

    app.vxd = 1;
    use_vxd_defaults = 1;
    serial_touch_error = ERROR_ACCESS_DENIED;
    reset();
    result = command("/settings");
    ok = result == CF_INCOMPLETE && strstr(output, unreadable);
    if (!ok) printf("Unreadable SerialTouch /settings returned %d\n", result);

    reset();
    result = cf_report(&out, read_serial_touch_settings, cf_file_flush, NULL);
    footer = strstr(output, "End of the report.\r\n");
    if (result != CF_INCOMPLETE || !strstr(output, unreadable) ||
        !footer || strcmp(footer, "End of the report.\r\nIncomplete: Settings\r\n")) {
        printf("Unreadable SerialTouch report returned %d, footer [%s]\n",
               result, footer ? footer : "");
        ok = 0;
    }
    serial_touch_error = ERROR_SUCCESS;
    use_vxd_defaults = 0;
    check(ok, test);
    if (ok) printf("PASS %s\n", test);
}

#include "tpublic.inc"
