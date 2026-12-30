/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the wizard's pages and texts (wizflow.c). */
#include <stdio.h>
#include <string.h>
#include "../wizflow.h"

static int failed, ran;
#define CHECK(x) do { ++ran; if (!(x)) { ++failed; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static void flows(void)
{
    struct wizflow f;

    memset(&f, 0, sizeof(f));
    CHECK(wizflow_enter(&f, SETUPWIZ_CHOOSE, 1, 0) == SETUPWIZ_STAY && f.page == WIZ_WELCOME);
    CHECK(!wizflow_has_back(&f) && wizflow_has_cancel(&f));
    CHECK(wizflow_next(&f, 0) == SETUPWIZ_STAY && f.page == WIZ_DEVICES);
    CHECK(wizflow_back(&f) == SETUPWIZ_STAY && f.page == WIZ_WELCOME);
    wizflow_next(&f, 0);
    /* Unchanged: the Summary with no new plan, and back again. */
    CHECK(wizflow_next(&f, 0) == SETUPWIZ_STAY && f.page == WIZ_SUMMARY);
    CHECK(wizflow_back(&f) == SETUPWIZ_STAY && f.page == WIZ_DEVICES);
    /* Changed: the caller plans again and the Summary follows. */
    CHECK(wizflow_next(&f, 1) == SETUPWIZ_CHANGE && f.page == WIZ_PROGRESS);
    CHECK(wizflow_next(&f, 0) == SETUPWIZ_STAY);
    CHECK(wizflow_enter(&f, SETUPWIZ_CHOOSE, 1, 0) == SETUPWIZ_STAY && f.page == WIZ_SUMMARY);
    CHECK(wizflow_next(&f, 0) == SETUPWIZ_OK && f.page == WIZ_PROGRESS);
    CHECK(wizflow_enter(&f, SETUPWIZ_FINISH, 0, 0) == SETUPWIZ_STAY && f.page == WIZ_FINISH);
    CHECK(!wizflow_has_cancel(&f) && !wizflow_has_back(&f) && wizflow_next(&f, 0) == SETUPWIZ_OK);
    /* A change that leaves nothing to agree to goes on by itself. */
    memset(&f, 0, sizeof(f));
    wizflow_enter(&f, SETUPWIZ_CHOOSE, 0, 0);
    wizflow_next(&f, 0);
    CHECK(wizflow_next(&f, 1) == SETUPWIZ_CHANGE);
    CHECK(wizflow_enter(&f, SETUPWIZ_CHOOSE, 0, 0) == SETUPWIZ_OK);
    /* Another request in between forgets the awaited Summary. */
    wizflow_enter(&f, SETUPWIZ_CHOOSE, 1, 0);
    wizflow_next(&f, 1);
    CHECK(wizflow_enter(&f, SETUPWIZ_NOTE, 0, 0) == SETUPWIZ_STAY && f.page == WIZ_NOTE);
    CHECK(wizflow_enter(&f, SETUPWIZ_CHOOSE, 1, 0) == SETUPWIZ_STAY && f.page == WIZ_DEVICES);
    /* A second question after the Summary (ownership) has no Back. */
    memset(&f, 0, sizeof(f));
    wizflow_enter(&f, SETUPWIZ_CHOOSE, 1, 0);
    wizflow_next(&f, 0);
    wizflow_enter(&f, SETUPWIZ_ASK, 1, 0);
    CHECK(!wizflow_has_back(&f));
    /* The 9x Setup: Devices, then its own question with Back. */
    memset(&f, 0, sizeof(f));
    wizflow_enter(&f, SETUPWIZ_CHOOSE, 0, 0);
    wizflow_next(&f, 0);
    CHECK(wizflow_next(&f, 0) == SETUPWIZ_OK);
    CHECK(wizflow_enter(&f, SETUPWIZ_ASK, 1, 1) == SETUPWIZ_STAY && wizflow_has_back(&f));
    CHECK(wizflow_back(&f) == SETUPWIZ_BACK);
    CHECK(wizflow_enter(&f, SETUPWIZ_CHOOSE, 0, 0) == SETUPWIZ_STAY && f.page == WIZ_DEVICES);
    /* A question with no Devices page before it has no Back. */
    memset(&f, 0, sizeof(f));
    wizflow_enter(&f, SETUPWIZ_ASK, 1, 0);
    CHECK(!wizflow_has_back(&f) && wizflow_has_cancel(&f) && wizflow_back(&f) == SETUPWIZ_STAY);
}

static void texts(void)
{
    static const char plan[] =
        "Setup installs the drivers for these devices.\r\n"
        "  PS/2 touch pad or mouse\r\n    ACPI\\PNP0F13\\4&1\r\n    Present driver: Microsoft, msmouse.inf\r\n"
        "    This driver stops working.\r\n"
        "  Driver for serial touch screens\r\n    COM2 elo\r\n"
        "  USB touch screen\r\n    USB\\VID_1\r\n    Windows itself serves this USB touch screen. It keeps its driver.\r\n"
        "  PCI Device\r\n    PCI\\VEN_8086\\3&1\r\n    Not selected: it keeps its driver.\r\n";
    static const char summary[] =
        "Setup installs the drivers for these devices.\r\n"
        "  PS/2 touch pad or mouse\r\n"
        "    This driver stops working.\r\n"
        "  Driver for serial touch screens\r\n    COM2 elo\r\n"
        "  USB touch screen\r\n    Windows itself serves this USB touch screen. It keeps its driver.\r\n"
        "  PCI Device\r\n    Not selected: it keeps its driver.\r\n";
    char out[1024], small[8];

    CHECK(wiz_summary_text(plan, out, sizeof(out)) && !strcmp(out, summary));
    CHECK(!wiz_summary_text(plan, small, sizeof(small)) && strlen(small) < sizeof(small));
    strcpy(out, "Devices.\r\nInstall?\r\n");
    CHECK(wiz_install_question(out) && !strcmp(out, "Devices.\r\n"));
    strcpy(out, "RDC WinHID Setup will install:\r\n    A\r\nContinue?\r\n");
    CHECK(wiz_install_question(out) && !strstr(out, "Continue?"));
    strcpy(out, "Drivers and programs to install:\r\nContinue?\r\n");
    CHECK(wiz_install_question(out));
    strcpy(out, "RDC WinHID Setup will remove:\r\nContinue?\r\n");
    CHECK(!wiz_install_question(out) && strstr(out, "Continue?"));
    strcpy(out, "RDC WinHID Setup will install:\r\n    A\r\nRDC WinHID Setup will remove:\r\n    B\r\nContinue?\r\n");
    CHECK(!wiz_install_question(out) && strstr(out, "Continue?"));
    strcpy(out, "Drivers and programs to install:\r\n  A\r\nPlan:\r\n  B\r\n");
    CHECK(wiz_install_question(out) && strstr(out, "Plan:"));
    strcpy(out, "Drivers and programs to install:\r\n  A\r\nPlan:\r\n  Remove: B\r\n");
    CHECK(!wiz_install_question(out));
    strcpy(out, "Drivers and programs to install:\r\n  A\r\nPlan:\r\n  Restore the PS/2 device B\r\n");
    CHECK(!wiz_install_question(out));
    strcpy(out, "Drivers and programs to install:\r\n  A\r\nPlan:\r\n  Serial touch screen: COM1\r\n");
    CHECK(!wiz_install_question(out));
    strcpy(out, "Drivers and programs to install:\r\n  Driver for serial touch screens\r\nPlan:\r\n  Serial touch screen: COM1\r\n");
    CHECK(wiz_install_question(out));
    CHECK(wizflow_takes_front(WIZ_FINISH) && wizflow_takes_front(WIZ_NOTE));
    CHECK(!wizflow_takes_front(WIZ_PROGRESS) && !wizflow_takes_front(WIZ_DEVICES));
    strcpy(out, "Remove?\r\n");
    CHECK(!wiz_install_question(out));
    {
        static const int h[] = { 10, 20, 10, 20, 10 };
        CHECK(wiz_rows_fit(h, 5, 0, 70) == 5 && wiz_rows_fit(h, 5, 0, 35) == 2);
        CHECK(wiz_rows_top(h, 5, 0, 1, 35) == 0 && wiz_rows_top(h, 5, 0, 3, 35) == 2);
        CHECK(wiz_rows_top(h, 5, 3, 0, 35) == 0 && wiz_rows_top(h, 5, 1, 9, 35) == 1);
    }
    CHECK(wiz_crlf("a\nb\r\nc", out, sizeof(out)) && !strcmp(out, "a\r\nb\r\nc"));
    CHECK(!wiz_crlf("abcdefghij", small, sizeof(small)) && strlen(small) < sizeof(small));
}

/* A template as the resource compiler writes one: font "MS Sans Serif", one
 * item after it. */
static unsigned make_template(unsigned char *t)
{
    static const char font[] = "MS Sans Serif";
    unsigned n, i;

    memset(t, 0, 256);
    t[0] = 0xC0;                 /* DS_MODALFRAME | DS_SETFONT */
    t[8] = 1;                    /* one item */
    n = 18;
    n += 2;                      /* menu */
    n += 2;                      /* class */
    t[n] = 'T';
    n += 4;                      /* title "T" */
    t[n] = 8;
    n += 2;
    for (i = 0; i < sizeof(font); ++i, n += 2)
        t[n] = (unsigned char)font[i];
    n = (n + 3) & ~3U;
    memcpy(t + n, "ITEMDATA", 8);
    return n + 8;
}

static void templates(void)
{
    unsigned char in[256], out[256];
    unsigned n = make_template(in), m;

    m = wiz_template(in, n, out, sizeof(out), "Segoe UI", 9, 4);
    CHECK(m && out[0] == 0xC4 && out[26] == 9 && out[28] == 'S' && out[m - 8] == 'I' && !((m - 8) & 3));
    CHECK(!memcmp(out + m - 8, "ITEMDATA", 8));
    m = wiz_template(in, n, out, sizeof(out), "MS Sans Serif Extended Face", 8, 0);
    CHECK(m > n && !memcmp(out + m - 8, "ITEMDATA", 8));
    CHECK(!wiz_template(in, 10, out, sizeof(out), "Tahoma", 8, 0));
    CHECK(!wiz_template(in, n, out, 20, "Tahoma", 8, 0));
    in[2] = 0xFF;
    in[3] = 0xFF;                /* DIALOGEX */
    CHECK(!wiz_template(in, n, out, sizeof(out), "Tahoma", 8, 0));
}

int main(void)
{
    flows();
    texts();
    templates();
    printf("wizflow: %d checks, %d failed\n", ran, failed);
    return failed != 0;
}
