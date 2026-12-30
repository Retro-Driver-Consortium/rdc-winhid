/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the choices of the root SETUP.EXE (pick.c). */
#include <stdio.h>
#include <string.h>
#include "../pick.h"

static int failed;

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d\n", __LINE__); ++failed; } } while (0)

static int is(const char *got, const char *want)
{
    return want ? got && !strcmp(got, want) : !got;
}

int main(void)
{
    static const struct {
        enum launch_platform platform;
        unsigned major, minor;
        enum launch_arch arch;
        const char *folder;
    } systems[] = {
        { LAUNCH_WIN32S, 3, 10, LAUNCH_X86, NULL },
        { LAUNCH_9X, 4, 0, LAUNCH_X86, "95" },
        { LAUNCH_9X, 4, 10, LAUNCH_X86, "98-me" },
        { LAUNCH_9X, 4, 90, LAUNCH_X86, "98-me" },
        { LAUNCH_9X, 4, 3, LAUNCH_X86, NULL },
        { LAUNCH_NT, 3, 10, LAUNCH_X86, "nt3-4" },
        { LAUNCH_NT, 3, 50, LAUNCH_X86, "nt3-4" },
        { LAUNCH_NT, 3, 51, LAUNCH_X86, "nt3-4" },
        { LAUNCH_NT, 4, 0, LAUNCH_X86, "nt3-4" },
        { LAUNCH_NT, 4, 0, LAUNCH_ARCH_OTHER, NULL },
        { LAUNCH_NT, 5, 0, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 5, 1, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 5, 2, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 5, 2, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 5, 1, LAUNCH_AMD64, NULL },
        { LAUNCH_NT, 6, 0, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 6, 0, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 6, 1, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 6, 1, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 6, 1, LAUNCH_ARCH_OTHER, NULL },
        { LAUNCH_NT, 6, 2, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 6, 2, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 6, 3, LAUNCH_X86, "nt-x86" },
        { LAUNCH_NT, 6, 3, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 10, 0, LAUNCH_X86, "nt-x86" },   /* 10 and 11: build 19045, 22631 and up */
        { LAUNCH_NT, 10, 0, LAUNCH_AMD64, "nt-x64" },
        { LAUNCH_NT, 6, 2, LAUNCH_ARCH_OTHER, NULL },
        { LAUNCH_NT, 6, 3, LAUNCH_ARCH_OTHER, NULL },
        { LAUNCH_NT, 10, 0, LAUNCH_ARCH_OTHER, NULL },
    };
    char path[64], line[128];
    unsigned i;

    for (i = 0; i < sizeof(systems) / sizeof(systems[0]); ++i)
        if (!is(launch_folder(systems[i].platform, systems[i].major, systems[i].minor,
                              systems[i].arch), systems[i].folder)) {
            printf("FAIL system row %u\n", i);
            ++failed;
        }

    /* ARM64 (AA64h) shows an x86 or x64 view of itself to these programs. */
    CHECK(launch_machine(0x014c, LAUNCH_X86) == LAUNCH_X86);
    CHECK(launch_machine(0x8664, LAUNCH_AMD64) == LAUNCH_AMD64);
    CHECK(launch_machine(0xaa64, LAUNCH_X86) == LAUNCH_ARCH_OTHER);
    CHECK(launch_machine(0xaa64, LAUNCH_AMD64) == LAUNCH_ARCH_OTHER);

    CHECK(is(launch_tail("SETUP.EXE"), ""));
    CHECK(is(launch_tail("SETUP  /yes "), "  /yes "));
    CHECK(is(launch_tail("\"C:\\a b\\SETUP.EXE\" /log \"c d\""), " /log \"c d\""));
    CHECK(is(launch_tail("\"C:\\a b\\SETUP.EXE\"/usb"), "/usb"));
    CHECK(is(launch_tail("  \"C:\\a b\\SETUP.EXE"), ""));

    CHECK(!launch_console("s"));
    CHECK(!launch_console("s /usb /serial=COM2,penmount /uninstall /purge"));
    CHECK(launch_console("s /yes"));
    CHECK(launch_console("s /Unattended"));
    CHECK(launch_console("s /nopause"));
    CHECK(launch_console("s /log x.txt"));
    CHECK(launch_console("s \"/yes\""));
    CHECK(!launch_console("s /list \"/yes"));
    CHECK(!launch_console("s /yes \"x"));
    CHECK(!launch_console("s /list"));
    CHECK(!launch_console("s /list /log x.txt"));
    CHECK(!launch_console("s /list /yes"));
    CHECK(launch_console("s /list /nopause"));
    /* A switch against the closing quote is part of the first word. */
    CHECK(!launch_console("\"C:\\a b\\SETUP.EXE\"/yes"));
    CHECK(launch_console("\"C:\\a b\\SETUP.EXE\" /yes"));
    CHECK(launch_console("s /list /nopause"));
    CHECK(!launch_console("s /yesterday /serial=/yes"));
    CHECK(!launch_console("s \"a /yes b\""));
    CHECK(!launch_console("s a\\\"b"));
    CHECK(launch_console("s a\\\"b /yes"));
    /* Two backslashes before a quote are one, and the quote still closes. */
    CHECK(launch_console("s /list \"C:\\logs\\\\\"run.txt /nopause"));
    CHECK(launch_console("s /a-switch-longer-than-any-of-them /yes"));

    CHECK(launch_command("D:\\my kit\\", "nt-x86", "SETUP.EXE", " /usb", path, sizeof(path),
                         line, sizeof(line)));
    CHECK(is(path, "D:\\my kit\\nt-x86\\SETUP.EXE"));
    CHECK(is(line, "\"D:\\my kit\\nt-x86\\SETUP.EXE\" /usb"));
    CHECK(launch_command("D:\\", "95", "SETUP.EXE", "/usb", path, sizeof(path), line, sizeof(line)));
    /* Byte for byte, also where no blank followed the program's name. */
    CHECK(is(line, "\"D:\\95\\SETUP.EXE\"/usb"));
    CHECK(launch_command("D:\\", "95", "SETUP.EXE", "", path, sizeof(path), line, sizeof(line)));
    CHECK(is(line, "\"D:\\95\\SETUP.EXE\""));
    CHECK(!launch_command("D:\\", "95", "SETUP.EXE", "", path, 15, line, sizeof(line)));
    CHECK(launch_command("D:\\", "95", "SETUP.EXE", "", path, 16, line, sizeof(line)));
    CHECK(launch_command("D:\\", "95", "SETUP.EXE", " /usb", path, sizeof(path), line, 22) == 2);
    CHECK(is(path, "D:\\95\\SETUP.EXE"));
    CHECK(is(launch_tail_nt("SET\"UP EXE\" /list"), " /list"));
    CHECK(is(launch_tail_nt("\"C:\\a b\\SETUP.EXE\" /usb"), " /usb"));
    CHECK(is(launch_tail_nt("SETUP.EXE"), ""));
    CHECK(!launch_console("s /shellitems /nopause"));
    CHECK(!launch_console("s /shellitems /unattended"));

    if (failed)
        printf("%d checks failed\n", failed);
    else
        printf("PASS tpick\n");
    return failed != 0;
}
