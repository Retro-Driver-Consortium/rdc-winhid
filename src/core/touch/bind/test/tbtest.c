/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tbtest.c - host tests of src/core/touch/bind (record 0030, section 11.1): the profile lookup
 * over the built-in, a generated and a hand-written table, function selection against
 * hand-built configuration descriptors, and the start-program interpreter against a scripted
 * device.
 */
#include <stdio.h>
#include <string.h>
#include "../tbind.h"

static int failures, group_failures;

#define CHECK(e) do { if (!(e)) { failures++; group_failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

static void begin(void)
{
    group_failures = 0;
}

static void end(const char *name)
{
    if (!group_failures) printf("PASS %s\n", name);
    else printf("FAIL %s\n", name);
}

/* ---------------------------------------------------------------- lookup */

static const struct tb_profile fixture[] = {
#include "tbfix.inc"
};
#define NFIX ((int)(sizeof(fixture) / sizeof(fixture[0])))

/* Overlapping rows, which the generator refuses, to hold the precedence of section 4.2. */
#define ROW(mi, lo, hi, any, cls, name) \
    { 0x1234, 0x0001, mi, lo, hi, any, cls, TB_TRANSPORT_HID, "hid", 0UL, "-", NULL, name, 0 }
static const struct tb_profile overlap[] = {
    ROW(TB_MI_ANY, 0x0000, 0xFFFF, 1, TB_CLASS_ANY, "any"),
    ROW(TB_MI_ANY, 0x0100, 0x01FF, 0, TB_CLASS_ANY, "any-bcd"),
    ROW(TB_MI_ANY, 0x0000, 0xFFFF, 1, 0x03, "any-cls"),
    ROW(TB_MI_ANY, 0x0100, 0x010F, 0, 0x03, "any-bcd-cls"),
    ROW(1, 0x0000, 0xFFFF, 1, TB_CLASS_ANY, "mi"),
    ROW(TB_MI_WHOLE, 0x0000, 0xFFFF, 1, TB_CLASS_ANY, "whole")
};
#define NOV ((int)(sizeof(overlap) / sizeof(overlap[0])))

static const char *src(const struct tb_profile *p)
{
    return p ? p->source : "(none)";
}

#define FIX(mi, bcd, cls) src(tb_lookup_in(fixture, NFIX, 0x1234, 0x0001, mi, bcd, cls))
#define OV(mi, bcd, cls) src(tb_lookup_in(overlap, NOV, 0x1234, 0x0001, mi, bcd, cls))

static void test_lookup(void)
{
    const struct tb_profile *p;
    int n;
    begin();
    /* The generated fixture rows, in the order of tfixture.tsv. */
    CHECK(NFIX == 6);
    CHECK(fixture[0].mi == TB_MI_WHOLE && !fixture[0].bcd_any && fixture[0].bcd_hi == 0x00FF);
    CHECK(fixture[0].cls == TB_CLASS_ANY && fixture[0].transport == TB_TRANSPORT_HID);
    CHECK(fixture[2].mi == 1 && fixture[2].cls == 3 && fixture[2].bcd_any);
    CHECK(fixture[3].transport == TB_TRANSPORT_VENDOR && fixture[3].cls == 0xFF &&
          !strcmp(fixture[3].decoder, "panjit") && !strcmp(fixture[3].start, "-"));
    CHECK(fixture[3].group && !strcmp(fixture[3].group, "tab1") && !fixture[2].group);
    CHECK(fixture[5].test && !fixture[0].test);
    CHECK(!strcmp(FIX(TB_MI_WHOLE, 0x0050, 3), "A"));
    CHECK(!strcmp(FIX(TB_MI_WHOLE, 0x00FF, 0xFF), "A"));
    CHECK(!strcmp(FIX(TB_MI_WHOLE, 0x0100, 3), "B"));
    CHECK(!strcmp(FIX(TB_MI_WHOLE, 0xFFFF, 3), "B"));
    CHECK(!strcmp(FIX(1, 0x0150, 3), "C"));
    CHECK(!strcmp(FIX(1, 0x0150, 0xFF), "D"));
    CHECK(!strcmp(FIX(1, 0x0150, 0x0A), "(none)"));
    CHECK(!strcmp(FIX(2, 0x7FFF, 0x0A), "E"));
    CHECK(!strcmp(FIX(2, 0x8000, 0x0A), "(none)"));
    CHECK(!strcmp(FIX(3, 0x0150, 3), "(none)"));
    CHECK(!tb_lookup_in(fixture, NFIX, 0x1234, 0x0002, TB_MI_WHOLE, 0x0150, 3));
    CHECK(!tb_lookup_in(fixture, NFIX, 0x4321, 0x0001, TB_MI_WHOLE, 0x0150, 3));
    CHECK(!strcmp(src(tb_lookup_in(fixture, NFIX, 0x1234, 0x0003, 0, 0, 3)), "test-only F"));
    CHECK(!tb_lookup_in(fixture, NFIX, 0x1234, 0x0003, TB_MI_WHOLE, 0, 3));

    /* Precedence: the scope, then the bcd range, then the class. */
    CHECK(!strcmp(OV(TB_MI_WHOLE, 0x0105, 3), "whole"));
    CHECK(!strcmp(OV(1, 0x0105, 3), "mi"));
    CHECK(!strcmp(OV(2, 0x0105, 3), "any-bcd-cls"));
    CHECK(!strcmp(OV(2, 0x0150, 3), "any-bcd"));
    CHECK(!strcmp(OV(2, 0x0150, 0xFF), "any-bcd"));
    CHECK(!strcmp(OV(2, 0x0050, 3), "any-cls"));
    CHECK(!strcmp(OV(2, 0x0050, 0xFF), "any"));

    /* The built-in table: the release 1 ids name their records, everything else is default. */
    p = tb_profiles(&n);
    CHECK(n == 105 && p);
    p = tb_lookup(0x04F3, 0x2D4A, TB_MI_WHOLE, 0x1234, 3);
    CHECK(p != tb_default_profile() && !strcmp(p->source, "record 0002 section 16.4"));
    CHECK(p->transport == TB_TRANSPORT_HID && !strcmp(p->decoder, "hid") && !p->quirks &&
          !strcmp(p->start, "-") && !p->group && !p->test && p->mi == TB_MI_ANY);
    CHECK(tb_lookup(0x04F3, 0x2D4A, 0, 0, 3) == p);
    p = tb_lookup(0x0430, 0x056A, TB_MI_WHOLE, 0, 3);
    CHECK(!strcmp(p->source, "record 0015"));
    p = tb_lookup(0x1209, 0x0006, TB_MI_WHOLE, 0, 3);
    CHECK(p->test);
    /* The vendor packet model: its bcdDevice gives the family. */
    for (n = 0; n < 4; n++) {
        static const char *const family[] = { "egalax", "mtouch", "gunze", "nexio" };
        p = tb_lookup(0x1209, 0x0007, TB_MI_WHOLE, (tw_u16)(0x0100 + n), 0xFF);
        CHECK(p->test && p->transport == TB_TRANSPORT_VENDOR && !strcmp(p->decoder, family[n]));
    }
    CHECK(tb_lookup(0x1209, 0x0007, TB_MI_WHOLE, 0x0104, 0xFF) == tb_default_profile());
    /* Wacom: the models of record 0030, section 8.4, on their HID interfaces. */
    p = tb_lookup(0x056A, 0x00E6, 1, 0x0100, 3);
    CHECK(p->transport == TB_TRANSPORT_WACOM && !strcmp(p->decoder, "wacom-tpc") &&
          p->group && !strcmp(p->group, "wacom"));
    CHECK(tb_lookup(0x056A, 0x00E6, 1, 0x0100, 0xFF) == tb_default_profile());
    p = tb_lookup(0x1209, 0x0009, TB_MI_WHOLE, 0x0101, 3);
    CHECK(p->test && !strcmp(p->decoder, "wacom-bamboo"));
    p = tb_lookup(0x046D, 0xC52B, TB_MI_WHOLE, 0x1200, 3);
    CHECK(p == tb_default_profile());
    CHECK(p->transport == TB_TRANSPORT_HID && !strcmp(p->decoder, "hid") && !p->quirks &&
          !strcmp(p->start, "-") && !p->group && p->mi == TB_MI_ANY && p->cls == TB_CLASS_ANY);
    CHECK(tb_lookup(0x04F3, 0x2D4B, 0, 0, 3) == tb_default_profile());
    end("lookup: scope, bcd and class precedence and the default profile");
}

/* ---------------------------------------------------------------- descriptors */

static tw_u8 cfg[512];
static tw_u32 clen;

static void bytes(const tw_u8 *b, int n)
{
    memcpy(cfg + clen, b, (size_t)n);
    clen += (tw_u32)n;
}

static void c_begin(int nintf)
{
    tw_u8 b[9] = { 9, 2, 0, 0, 0, 1, 0, 0x80, 50 };
    b[4] = (tw_u8)nintf;
    clen = 0;
    bytes(b, 9);
}

static void c_iface(int num, int alt, int nep, int cls)
{
    tw_u8 b[9] = { 9, 4, 0, 0, 0, 0, 0, 0, 0 };
    b[2] = (tw_u8)num;
    b[3] = (tw_u8)alt;
    b[4] = (tw_u8)nep;
    b[5] = (tw_u8)cls;
    bytes(b, 9);
}

static void c_hid(int rdlen)
{
    tw_u8 b[9] = { 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 0, 0 };
    b[7] = (tw_u8)rdlen;
    b[8] = (tw_u8)(rdlen >> 8);
    bytes(b, 9);
}

static void c_ep(int addr, int attr, int mps, int interval)
{
    tw_u8 b[7] = { 7, 5, 0, 0, 0, 0, 0 };
    b[2] = (tw_u8)addr;
    b[3] = (tw_u8)attr;
    b[4] = (tw_u8)mps;
    b[5] = (tw_u8)(mps >> 8);
    b[6] = (tw_u8)interval;
    bytes(b, 7);
}

static void c_iad(int first, int count)
{
    tw_u8 b[8] = { 8, 0x0B, 0, 0, 3, 0, 0, 0 };
    b[2] = (tw_u8)first;
    b[3] = (tw_u8)count;
    bytes(b, 8);
}

static tw_u32 c_end(void)
{
    cfg[2] = (tw_u8)clen;
    cfg[3] = (tw_u8)(clen >> 8);
    return clen;
}

/* A HID touch interface with an interrupt IN. */
static void c_touch(int num)
{
    c_iface(num, 0, 1, 3);
    c_hid(0x2C4);
    c_ep(0x81 + num, 3, 64, 1);
}

static int sel(int mi, int transport, struct tb_selection *s)
{
    return tb_select(cfg, c_end(), mi, transport, TB_CLASS_ANY, s);
}

static int selc(int mi, int transport, int cls, struct tb_selection *s)
{
    return tb_select(cfg, c_end(), mi, transport, cls, s);
}

static void test_select_good(void)
{
    struct tb_selection s;
    int r;
    begin();
    /* Single interface, whole device: as release 1. */
    c_begin(1);
    c_touch(0);
    r = sel(-1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK);
    CHECK(s.whole && !s.in_iad && s.present == 1 && s.config_value == 1);
    CHECK(s.ifc.number == 0 && s.ifc.cls == 3 && s.ifc.alternates == 1);
    CHECK(s.ifc.report_length == 0x2C4 && s.ifc.hid_version == 0x0111);
    CHECK(s.in.address == 0x81 && s.in.max_packet == 64 && s.in.interval == 1 && !s.out.address);
    CHECK(s.ifc.nep == 1);

    /* The HID descriptor after the endpoints, and an interrupt OUT. */
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_ep(0x81, 3, 8, 10);
    c_ep(0x02, 3, 8, 10);
    c_hid(105);
    r = sel(-1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.in.address == 0x81 && s.out.address == 0x02);
    CHECK(s.ifc.report_length == 105);

    /* A function of a composite device, full descriptor, no IAD. */
    c_begin(2);
    c_iface(0, 0, 1, 3);
    c_hid(63);
    c_ep(0x81, 3, 8, 10);
    c_touch(1);
    r = sel(1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && !s.whole && !s.in_iad && s.present == 2);
    CHECK(s.ifc.number == 1 && s.in.address == 0x82);
    r = sel(0, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.ifc.number == 0 && s.in.address == 0x81);

    /* An IAD that groups interfaces 1 and 2: interface 1 is served alone (section 5.1). */
    c_begin(3);
    c_iface(0, 0, 1, 3);
    c_hid(63);
    c_ep(0x81, 3, 8, 10);
    c_iad(1, 2);
    c_touch(1);
    c_iface(2, 0, 2, 0xFF);
    c_ep(0x83, 2, 64, 0);
    c_ep(0x03, 2, 64, 0);
    r = sel(1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.in_iad && s.present == 3);
    CHECK(s.ifc.number == 1 && s.ifc.nep == 1 && s.in.address == 0x82);
    r = sel(2, TB_TRANSPORT_VENDOR_BULK, &s);
    CHECK(r == TB_SEL_OK && s.in_iad && s.ifc.number == 2 && s.in.address == 0x83);
    r = sel(0, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && !s.in_iad);
    /* The same function cut down by a parent that folded the IAD's interfaces in. */
    c_begin(2);
    c_iad(1, 2);
    c_touch(1);
    c_iface(2, 0, 2, 0xFF);
    c_ep(0x83, 2, 64, 0);
    c_ep(0x03, 2, 64, 0);
    r = sel(1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.in_iad && s.present == 2 && s.ifc.number == 1);

    /* A parent-cut-down descriptor: only the function, bNumInterfaces kept or rewritten. */
    c_begin(3);
    c_touch(2);
    r = sel(2, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.present == 1 && s.num_interfaces == 3 && s.ifc.number == 2);
    c_begin(1);
    c_touch(2);
    r = sel(2, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.present == 1 && s.num_interfaces == 1);

    /* Alternate settings on a function: served at 0, the endpoints of 0. */
    c_begin(2);
    c_iface(0, 0, 0, 1);
    c_touch(1);
    c_iface(1, 1, 1, 3);
    c_hid(0x2C4);
    c_ep(0x82, 3, 512, 1);
    r = sel(1, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.ifc.alternates == 2 && s.in.max_packet == 64);

    /* A vendor interface, interrupt, under a "*" class and its own named class. */
    c_begin(1);
    c_iface(0, 0, 1, 0xFF);
    c_ep(0x81, 3, 16, 4);
    r = sel(-1, TB_TRANSPORT_VENDOR, &s);
    CHECK(r == TB_SEL_OK && s.in.address == 0x81 && !s.ifc.report_length);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR, 0xFF, &s) == TB_SEL_OK);
    /* No class list: any class the profile names, here 08h. */
    c_begin(1);
    c_iface(0, 0, 1, 8);
    c_ep(0x81, 3, 16, 4);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR, &s) == TB_SEL_OK);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR, 8, &s) == TB_SEL_OK);
    /* A panel that declares HID but sends vendor packets: only when the row names 03h. */
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_ep(0x81, 3, 16, 4);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR, 3, &s) == TB_SEL_OK);
    CHECK(tb_iface_class(cfg, c_end(), TB_MI_WHOLE) == 3);

    /* Bulk, class 0Ah as NEXIO, beside an interrupt function. */
    c_begin(2);
    c_iface(0, 0, 1, 2);
    c_ep(0x83, 3, 8, 16);
    c_iface(1, 0, 2, 0x0A);
    c_ep(0x82, 2, 64, 0);
    c_ep(0x02, 2, 64, 0);
    CHECK(tb_iface_class(cfg, c_end(), 1) == 0x0A && tb_iface_class(cfg, c_end(), 0) == 2);
    CHECK(tb_iface_class(cfg, c_end(), 2) == -1 && tb_iface_class(cfg, c_end(), -1) == -1);
    r = selc(1, TB_TRANSPORT_VENDOR_BULK, 0x0A, &s);
    CHECK(r == TB_SEL_OK && s.in.address == 0x82 && s.out.address == 0x02);
    CHECK((s.in.attributes & 3) == 2 && (s.out.attributes & 3) == 2);

    /* Another class's 21h functional descriptor and audio endpoints elsewhere are not ours. */
    c_begin(3);
    c_iface(0, 0, 0, 0xFE);
    {
        tw_u8 dfu[9] = { 9, 0x21, 0x0B, 0xFF, 0, 0, 4, 0x10, 0x01 };
        bytes(dfu, 9);
    }
    c_iface(1, 0, 1, 1);
    {
        tw_u8 aep[9] = { 9, 5, 0x85, 0x05, 0xC0, 0, 1, 0, 0 };
        bytes(aep, 9);
    }
    c_touch(2);
    r = sel(2, TB_TRANSPORT_HID, &s);
    CHECK(r == TB_SEL_OK && s.in.address == 0x83);
    end("function selection: single, composite, IAD ignored, cut-down, alternates, vendor, bulk");
}

static int sel_whole_two(void)
{
    struct tb_selection s;
    c_begin(2);
    c_touch(0);
    c_touch(1);
    return sel(-1, TB_TRANSPORT_HID, &s);
}

static void test_select_refused(void)
{
    struct tb_selection s;
    begin();
    /* Whole device rules. */
    CHECK(sel_whole_two() == TB_SEL_MULTI_INTERFACE);
    c_begin(1);
    c_touch(0);
    c_touch(1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_IFACE_COUNT);
    c_begin(1);
    c_touch(0);
    c_iface(0, 1, 1, 3);
    c_hid(0x2C4);
    c_ep(0x81, 3, 64, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ALTERNATES);
    c_begin(1);
    c_iface(0, 1, 1, 3);
    c_hid(0x2C4);
    c_ep(0x81, 3, 64, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_NO_INTERFACE);

    /* Function rules. */
    c_begin(2);
    c_touch(0);
    c_touch(1);
    CHECK(sel(2, TB_TRANSPORT_HID, &s) == TB_SEL_NO_INTERFACE);
    c_begin(1);
    c_touch(0);
    c_touch(1);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_IFACE_COUNT);
    c_begin(2);
    c_touch(0);
    c_iface(1, 1, 1, 3);
    c_hid(0x2C4);
    c_ep(0x82, 3, 64, 1);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_NO_INTERFACE);

    /* IADs around interface nn are allowed and ignored, however they are drawn. */
    c_begin(3);
    c_iad(0, 2);
    c_touch(0);
    c_touch(1);
    c_touch(2);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_OK && s.in_iad && s.ifc.number == 1);
    CHECK(sel(2, TB_TRANSPORT_HID, &s) == TB_SEL_OK && !s.in_iad);
    c_begin(3);
    c_iad(1, 3);
    c_touch(0);
    c_touch(1);
    c_touch(2);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_OK && s.in_iad);
    c_begin(2);
    c_iad(1, 0);
    c_iad(1, 1);
    c_touch(0);
    c_touch(1);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_OK && s.in_iad);
    c_begin(2);
    c_iad(1, 1);
    cfg[clen - 8] = 7;
    clen--;
    c_touch(0);
    c_touch(1);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_IAD_DESC);

    /* Transport rules. */
    c_begin(1);
    c_iface(0, 0, 1, 0xFF);
    c_ep(0x81, 3, 16, 4);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_CLASS);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_ep(0x81, 3, 16, 4);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 8);
    c_ep(0x81, 3, 16, 4);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR, 0xFF, &s) == TB_SEL_CLASS);
    /* A "*" vendor row never takes a HID class interface. */
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_ep(0x81, 3, 16, 4);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR, &s) == TB_SEL_CLASS);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR, 0xFF, &s) == TB_SEL_CLASS);
    /* Bulk: the pair alone; an interrupt endpoint beside it is refused. */
    c_begin(1);
    c_iface(0, 0, 3, 0x0A);
    c_ep(0x82, 2, 64, 0);
    c_ep(0x02, 2, 64, 0);
    c_ep(0x84, 3, 8, 16);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR_BULK, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 3, 0x0A);
    c_ep(0x82, 2, 64, 0);
    c_ep(0x02, 2, 64, 0);
    c_ep(0x83, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR_BULK, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    c_ep(0x82, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x01, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_NO_IN);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    c_ep(0x82, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    c_ep(0x82, 1, 64, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 2, 0xFF);
    c_ep(0x82, 2, 64, 0);
    c_ep(0x02, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR, &s) == TB_SEL_EXTRA_ENDPOINT);
    /* The vendor interrupt layout is one interrupt IN: an OUT beside it is refused. */
    c_begin(1);
    c_iface(0, 0, 2, 0xFF);
    c_ep(0x81, 3, 16, 4);
    c_ep(0x02, 3, 16, 4);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR, &s) == TB_SEL_EXTRA_ENDPOINT);
    c_begin(1);
    c_iface(0, 0, 1, 0xFF);
    c_ep(0x82, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR_BULK, &s) == TB_SEL_NO_OUT);
    c_begin(1);
    c_iface(0, 0, 1, 0xFF);
    c_ep(0x02, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR_BULK, &s) == TB_SEL_NO_IN);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_ep(0x82, 2, 64, 0);
    c_ep(0x02, 2, 64, 0);
    CHECK(sel(-1, TB_TRANSPORT_VENDOR_BULK, &s) == TB_SEL_CLASS);
    CHECK(selc(-1, TB_TRANSPORT_VENDOR_BULK, 3, &s) == TB_SEL_OK);
    end("function selection refusals: whole device, function, IAD, transport");
}

static void test_select_malformed(void)
{
    struct tb_selection s;
    tw_u32 n;
    begin();
    c_begin(1);
    c_touch(0);
    n = c_end();
    CHECK(tb_select(NULL, n, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, NULL) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, 256, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, TB_MI_ANY, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, -1, 0, TB_CLASS_ANY, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, -1, 4, TB_CLASS_ANY, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_VENDOR, 256, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_VENDOR, -2, &s) == TB_SEL_BAD_ARG);
    CHECK(tb_select(cfg, 8, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_CFG_LENGTH);
    CHECK(tb_select(cfg, n - 1, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_CFG_LENGTH);
    cfg[0] = 8;
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_CFG_HEADER);
    cfg[0] = 9;
    cfg[5] = 0;
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_CFG_HEADER);
    cfg[5] = 1;
    cfg[4] = 0;
    CHECK(tb_select(cfg, n, 0, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_CFG_HEADER);
    cfg[4] = 1;
    CHECK(tb_select(cfg, n, -1, TB_TRANSPORT_HID, TB_CLASS_ANY, &s) == TB_SEL_OK);

    /* A zero-length descriptor would loop for ever without its check. */
    c_begin(1);
    c_touch(0);
    cfg[clen++] = 0;
    cfg[clen++] = 0x24;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_LENGTH);
    /* A descriptor whose bLength runs past wTotalLength (truncated). */
    c_begin(1);
    c_touch(0);
    clen -= 2;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_LENGTH);
    c_begin(1);
    c_touch(0);
    cfg[clen++] = 5;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_LENGTH);
    c_begin(1);
    c_touch(0);
    cfg[clen++] = 1;
    cfg[clen++] = 0x24;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_LENGTH);
    /* Nested device or configuration descriptor. */
    c_begin(1);
    c_touch(0);
    {
        tw_u8 nested[9] = { 9, 2, 9, 0, 1, 1, 0, 0x80, 50 };
        bytes(nested, 9);
    }
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_NESTED);
    /* Interface descriptor length and a repeated interface and alternate. */
    c_begin(1);
    c_touch(0);
    cfg[9] = 10;
    cfg[clen++] = 0;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_IFACE_DESC);
    c_begin(2);
    c_touch(0);
    c_touch(1);
    c_touch(1);
    CHECK(sel(1, TB_TRANSPORT_HID, &s) == TB_SEL_IFACE_DESC);
    /* Endpoints. */
    c_begin(1);
    c_ep(0x81, 3, 64, 1);
    c_touch(0);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_touch(0);
    cfg[clen - 7] = 6;
    clen--;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_touch(0);
    cfg[clen - 7] = 9;
    cfg[clen++] = 0;
    cfg[clen++] = 0;
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x80, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x91, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 3, 0, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 3, 1025, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 0);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 0x0B, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 0, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_DESC);
    c_begin(1);
    c_iface(0, 0, 2, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_COUNT);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    c_ep(0x02, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_ENDPOINT_COUNT);
    /* HID descriptors. */
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(50);
    c_hid(50);
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    c_hid(0);
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    {
        tw_u8 two[12] = { 12, 0x21, 0x11, 0x01, 0, 2, 0x22, 50, 0, 0x22, 60, 0 };
        bytes(two, 12);
    }
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    {
        tw_u8 phys[12] = { 12, 0x21, 0x11, 0x01, 0, 2, 0x23, 50, 0, 0x22, 60, 0 };
        bytes(phys, 12);
    }
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_OK && s.ifc.report_length == 60);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    {
        tw_u8 bad[10] = { 10, 0x21, 0x11, 0x01, 0, 1, 0x22, 50, 0, 0 };
        bytes(bad, 10);
    }
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    {
        tw_u8 none[6] = { 6, 0x21, 0x11, 0x01, 0, 0 };
        bytes(none, 6);
    }
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    c_begin(1);
    c_iface(0, 0, 1, 3);
    {
        tw_u8 nonrep[9] = { 9, 0x21, 0x11, 0x01, 0, 1, 0x23, 50, 0 };
        bytes(nonrep, 9);
    }
    c_ep(0x81, 3, 8, 1);
    CHECK(sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_HID_DESC);
    CHECK(!strcmp(tb_sel_reason(TB_SEL_EXTRA_ENDPOINT), "endpoint the transport does not use"));
    CHECK(!strcmp(tb_sel_reason(TB_SEL_N), "?") && !strcmp(tb_sel_reason(-1), "?"));
    end("function selection: malformed and truncated descriptors");
}

/* ---------------------------------------------------------------- start programs */

#define K_CONTROL 0
#define K_BULK_IN 1
#define K_BULK_OUT 2

struct expect {
    int kind;
    tw_u8 bm, req;
    tw_u16 value, index, len;
    int status;
    tw_u8 reply[8];
    tw_u32 done;                    /* bytes moved; for OUT ALL means all */
};

#define ALL (~0UL)
#define NS(a) ((int)(sizeof(a) / sizeof(a[0])))

struct fake {
    const struct expect *script;
    int n, pos;
    int wrong;                      /* a call that did not match the script */
    tw_u32 waited;
    int waits;
    int gone_after;                 /* gone() reports 1 from this call on; -1 never */
    int gone_calls;
    int logs, log_step[8], log_status[8];
    int captures, cap_step;
    tw_u8 cap_keep;
    tw_u32 cap_len;
    tw_u8 cap[8];
    tw_u16 timeout;
    tw_u8 last_out[8];
};

static int fake_next(struct fake *f, int kind, tw_u8 bm, tw_u8 req, tw_u16 value, tw_u16 index,
                     tw_u8 *data, tw_u32 len, tw_u16 timeout, tw_u32 *done)
{
    const struct expect *e;
    f->timeout = timeout;
    if (f->pos >= f->n) {
        f->wrong++;
        return TB_IO_ERROR;
    }
    e = f->script + f->pos++;
    if (e->kind != kind || e->len != len ||
        (kind == K_CONTROL && (e->bm != bm || e->req != req || e->value != value ||
                               e->index != index))) {
        f->wrong++;
        return TB_IO_ERROR;
    }
    if (!(bm & 0x80) && kind != K_BULK_IN && len)
        memcpy(f->last_out, data, len < 8 ? len : 8);
    *done = e->done == ALL ? len : e->done;
    if (e->status == TB_IO_OK && ((bm & 0x80) || kind == K_BULK_IN))
        memcpy(data, e->reply, *done < 8 ? *done : 8);
    return e->status;
}

static int fake_control(void *ctx, tw_u8 bm, tw_u8 req, tw_u16 value, tw_u16 index,
                        tw_u8 *data, tw_u16 len, tw_u16 timeout, tw_u32 *done)
{
    return fake_next((struct fake *)ctx, K_CONTROL, bm, req, value, index, data, len, timeout,
                     done);
}

static int fake_bulk(void *ctx, int in, tw_u8 *data, tw_u32 len, tw_u16 timeout, tw_u32 *done)
{
    return fake_next((struct fake *)ctx, in ? K_BULK_IN : K_BULK_OUT, (tw_u8)(in ? 0x80 : 0), 0,
                     0, 0, data, len, timeout, done);
}

static void fake_wait(void *ctx, tw_u32 ms)
{
    struct fake *f = (struct fake *)ctx;
    f->waited += ms;
    f->waits++;
}

static int fake_gone(void *ctx)
{
    struct fake *f = (struct fake *)ctx;
    return f->gone_after >= 0 && f->gone_calls++ >= f->gone_after;
}

static void fake_log(void *ctx, int step, int status)
{
    struct fake *f = (struct fake *)ctx;
    if (f->logs < 8) {
        f->log_step[f->logs] = step;
        f->log_status[f->logs] = status;
    }
    f->logs++;
}

static void fake_capture(void *ctx, int step, tw_u8 keep, const tw_u8 *reply, tw_u32 len)
{
    struct fake *f = (struct fake *)ctx;
    f->captures++;
    f->cap_step = step;
    f->cap_keep = keep;
    f->cap_len = len;
    memcpy(f->cap, reply, len < 8 ? len : 8);
}

static const struct tb_io io = { fake_control, fake_bulk, fake_wait, fake_gone, fake_log,
                                 fake_capture };
static const struct tb_io io_nobulk = { fake_control, NULL, fake_wait, fake_gone, NULL, NULL };

static tw_u8 buf[64];

static void reset(struct fake *f, const struct expect *script, int ns, struct tb_run_result *r)
{
    memset(f, 0, sizeof(*f));
    f->script = script;
    f->n = ns;
    f->gone_after = -1;
    memset(r, 0, sizeof(*r));
    r->buf = buf;
    r->bufsize = sizeof(buf);
}

static int run(const struct tb_step *steps, int n, int mode, const struct expect *script,
               int ns, struct fake *f, struct tb_run_result *r, const struct tb_io *with)
{
    reset(f, script, ns, r);
    return tb_run(steps, n, mode, with, f, r);
}

/* A step with the common fields; the rest zero (start only, no retry, no keep). */
static struct tb_step mk(int kind, int bm, int req, int flags, int value, int index, int length)
{
    struct tb_step s;
    memset(&s, 0, sizeof(s));
    s.kind = (tw_u8)kind;
    s.bmRequestType = (tw_u8)bm;
    s.bRequest = (tw_u8)req;
    s.flags = (tw_u8)flags;
    s.wValue = (tw_u16)value;
    s.wIndex = (tw_u16)index;
    s.length = (tw_u16)length;
    return s;
}

static struct tb_step with_data(struct tb_step s, const tw_u8 *data, int ndata)
{
    s.data = data;
    s.ndata = (tw_u16)ndata;
    return s;
}

static struct tb_step check(int flags, const tw_u8 *data, const tw_u8 *mask, int n, int off)
{
    struct tb_step s = with_data(mk(TB_STEP_CHECK, 0, 0, flags, 0, 0, 0), data, n);
    s.mask = mask;
    s.check_offset = (tw_u16)off;
    return s;
}

static const tw_u8 mode_rep[3] = { 3, 2, 0 };
static const tw_u8 sel_rep[2] = { 4, 3 };

static void test_hid_program(void)
{
    struct tb_step st[6];
    struct fake f;
    struct tb_run_result r;
    int n, mode;
    /* P14s: Contact Count Maximum (id 2, 2 bytes), no mode feature (record 0002, 16.4). */
    static const struct expect p14s_start[] = {
        { K_CONTROL, 0x21, 0x0A, 0x0000, 0, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 10}, 2 }
    };
    static const struct expect p14s_wrong_id[] = {
        { K_CONTROL, 0x21, 0x0A, 0x0000, 0, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {3, 10}, 2 }
    };
    static const struct expect p14s_short[] = {
        { K_CONTROL, 0x21, 0x0A, 0x0000, 0, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2}, 1 }
    };
    static const struct expect idle_only[] = {
        { K_CONTROL, 0x21, 0x0A, 0x0000, 0, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect full[] = {
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x21, 0x09, 0x0304, 1, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x21, 0x0A, 0x0000, 1, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0305, 1, 2, TB_IO_OK, {5, 5}, 2 }
    };
    static const struct expect retry[] = {
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_TIMEOUT, {0}, 0 },
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x21, 0x09, 0x0304, 1, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x21, 0x0A, 0x0000, 1, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect refused[] = {
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x21, 0x09, 0x0304, 1, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x21, 0x0A, 0x0000, 1, 0, TB_IO_STALL, {0}, 0 }
    };
    static const struct expect mode_gone[] = {
        { K_CONTROL, 0x21, 0x09, 0x0303, 1, 3, TB_IO_GONE, {0}, 0 }
    };
    begin();
    /* P14s: SET_IDLE(0), then the maximum's GET_REPORT; recoveries send SET_IDLE alone. */
    n = tb_hid_program(st, 6, 0, NULL, 0, 0, NULL, 0, 0, 2, 2, 1);
    CHECK(n == 3);
    CHECK(st[0].kind == TB_STEP_CLASS_OUT && st[0].replay == TB_REPLAY_ALWAYS);
    CHECK(st[1].kind == TB_STEP_CLASS_GET_FEATURE && st[1].replay == TB_REPLAY_START &&
          st[1].keep == TB_KEEP_CCM && (st[1].flags & TB_SF_EXACT));
    CHECK(st[2].kind == TB_STEP_CHECK && st[2].replay == TB_REPLAY_START && st[2].data[0] == 2);
    CHECK(run(st, n, TB_MODE_START, p14s_start, NS(p14s_start), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 2 && !f.wrong && !r.failed_mask);
    CHECK(f.captures == 1 && f.cap_step == 1 && f.cap_keep == TB_KEEP_CCM && f.cap_len == 2 &&
          f.cap[1] == 10);
    for (mode = TB_MODE_RECOVERY_WHOLE; mode <= TB_MODE_RECOVERY_FUNCTION; mode++) {
        CHECK(run(st, n, mode, idle_only, NS(idle_only), &f, &r, &io) == TB_RUN_OK);
        CHECK(f.pos == 1 && !f.wrong && !f.captures && !r.skipped_whole && !f.logs);
    }
    /* A wrong report id or a short reply is the maximum's failure, not a refusal. */
    CHECK(run(st, n, TB_MODE_START, p14s_wrong_id, NS(p14s_wrong_id), &f, &r, &io) == TB_RUN_OK);
    CHECK(r.failed_mask == 4 && f.log_status[0] == TB_IO_MISMATCH);
    /* Release 1 checks the length and the id before it uses the maximum. */
    CHECK(!f.captures);
    CHECK(run(st, n, TB_MODE_START, p14s_short, NS(p14s_short), &f, &r, &io) == TB_RUN_OK);
    CHECK(r.failed_mask == 6 && f.log_status[0] == TB_IO_SHORT && !f.captures);
    /* An unnumbered maximum: no id check. */
    CHECK(tb_hid_program(st, 6, 0, NULL, 0, 0, NULL, 0, 0, 2, 0, 0) == 2);

    /* CF-F3: no startup feature access (record 0015): SET_IDLE(0) alone, every time. */
    n = tb_hid_program(st, 6, 0, NULL, 0, 0, NULL, 0, 0, 0, 0, 0);
    CHECK(n == 1);
    for (mode = TB_MODE_START; mode <= TB_MODE_RECOVERY_FUNCTION; mode++) {
        CHECK(run(st, n, mode, idle_only, NS(idle_only), &f, &r, &io) == TB_RUN_OK);
        CHECK(f.pos == 1 && !f.wrong);
    }

    /* A touch pad: mode, selective reporting, SET_IDLE, then the maximum. */
    n = tb_hid_program(st, 6, 1, mode_rep, 3, 3, sel_rep, 2, 4, 2, 5, 0);
    CHECK(n == 4);
    CHECK(st[0].kind == TB_STEP_CLASS_SET_FEATURE && st[0].retries == 1 &&
          st[0].delay_ms == 75 && !(st[0].flags & (TB_SF_REQUIRED | TB_SF_RETRY_STALL)));
    CHECK(run(st, n, TB_MODE_START, full, NS(full), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && !r.failed_mask && !f.waits);
    CHECK(run(st, n, TB_MODE_RECOVERY_FUNCTION, full, 3, &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 3 && !f.wrong && !memcmp(f.last_out, sel_rep, 2));
    /* Any failure of the mode is retried once, 75 ms later. */
    CHECK(run(st, 3, TB_MODE_START, retry, NS(retry), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && f.waited == 75 && !r.failed_mask);
    /* A refused mode is a fallback, not a refusal: the rest still runs. */
    CHECK(run(st, 3, TB_MODE_START, refused, NS(refused), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && r.failed_mask == 0x5 && r.optional_failures == 2);
    CHECK(f.logs == 2 && f.log_step[0] == 0 && f.log_status[0] == TB_IO_STALL &&
          f.log_step[1] == 2);
    /* A disconnect stops at once. */
    CHECK(run(st, 3, TB_MODE_START, mode_gone, NS(mode_gone), &f, &r, &io) == TB_RUN_GONE);
    CHECK(f.pos == 1 && !f.waits && r.step == 0);
    CHECK(tb_hid_program(st, 3, 0, mode_rep, 3, 3, sel_rep, 2, 4, 2, 5, 0) == -1);
    CHECK(tb_hid_program(st, 6, 0, NULL, 3, 3, NULL, 0, 0, 0, 0, 0) == -1);
    end("the default HID program: release 1's order, P14s, CF-F3, recoveries");
}

static const tw_u8 egalax_pkt[3] = { 0x0A, 0x01, 'A' };

static void test_run(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step vend[3];
    static const struct expect vend_ok[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 4, TB_IO_OK, {1, 2, 3, 4}, 2 }
    };
    static const struct expect vend_fail[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_TIMEOUT, {0}, 0 }
    };
    static const struct expect vend_timeouts[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_TIMEOUT, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_TIMEOUT, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 4, TB_IO_OK, {1, 2, 3, 4}, 4 }
    };
    static const struct expect vend_short[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_OK, {0}, 2 }
    };
    static const struct expect vend_long_in[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 4, TB_IO_OK, {0}, 5 }
    };
    static const struct expect stalls[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_STALL, {0}, 0 }
    };
    static const struct expect vend_gone[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_GONE, {0}, 0 }
    };
    static const struct expect vend_in_short[] = {
        { K_CONTROL, 0x40, 0x00, 0, 0, 3, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 4, TB_IO_OK, {9, 9, 9}, 3 }
    };
    /* egalax_init: a required vendor OUT, three tries on a stall only. */
    vend[0] = with_data(mk(TB_STEP_VENDOR_OUT, 0x40, 0x00, TB_SF_REQUIRED | TB_SF_RETRY_STALL,
                           0, 0, 3), egalax_pkt, 3);
    vend[0].retries = 2;
    vend[0].timeout_ms = 5000;
    vend[1] = mk(TB_STEP_WAIT, 0, 0, 0, 0, 0, 0);
    vend[1].delay_ms = 150;
    vend[2] = mk(TB_STEP_VENDOR_IN, 0xC0, 0x0A, TB_SF_EXACT, 0, 0, 4);
    vend[2].keep = 7;
    /* Requests to the device are whole steps (section 5.1). */
    vend[0].replay = vend[2].replay = TB_REPLAY_WHOLE;
    begin();
    CHECK(run(vend, 3, TB_MODE_START, vend_ok, NS(vend_ok), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && f.waited == 150 && f.waits == 1);
    CHECK(!memcmp(f.last_out, egalax_pkt, 3));
    /* The exact IN got 2 of 4 bytes: a failure, logged, nothing kept. */
    CHECK(r.failed_mask == 4 && f.log_status[0] == TB_IO_SHORT && !f.captures);
    /* A stall-only retry ends at the first other error. */
    CHECK(run(vend, 3, TB_MODE_START, vend_fail, NS(vend_fail), &f, &r, &io) == TB_RUN_FAILED);
    CHECK(r.step == 0 && r.io_status == TB_IO_TIMEOUT && f.pos == 2 && !f.wrong);
    CHECK(f.timeout == 5000);
    /* Without the flag any error is retried; the full exact IN is kept. */
    vend[0].flags = TB_SF_REQUIRED;
    CHECK(run(vend, 3, TB_MODE_START, vend_timeouts, NS(vend_timeouts), &f, &r, &io) ==
          TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && !r.failed_mask && f.timeout == 0);
    CHECK(f.captures == 1 && f.cap_step == 2 && f.cap_keep == 7 && f.cap_len == 4 &&
          f.cap[3] == 4 && r.reply_step == 2 && r.reply_len == 4);
    vend[0].flags = TB_SF_REQUIRED | TB_SF_RETRY_STALL;
    /* A short OUT did not deliver the request. */
    vend[0].retries = 0;
    CHECK(run(vend, 3, TB_MODE_START, vend_short, NS(vend_short), &f, &r, &io) == TB_RUN_FAILED);
    CHECK(r.step == 0 && r.io_status == TB_IO_SHORT && f.pos == 1);
    vend[0].retries = 2;
    /* An optional IN that overruns its length is logged and the program completes. */
    CHECK(run(vend, 3, TB_MODE_START, vend_long_in, NS(vend_long_in), &f, &r, &io) == TB_RUN_OK);
    CHECK(r.failed_mask == 4 && f.logs == 1 && f.log_status[0] == TB_IO_ERROR &&
          r.reply_step == -1);
    /* Without TB_SF_EXACT a short IN is a reply. */
    vend[2].flags = 0;
    CHECK(run(vend, 3, TB_MODE_START, vend_in_short, NS(vend_in_short), &f, &r, &io) ==
          TB_RUN_OK);
    CHECK(!r.failed_mask && r.reply_len == 3 && f.captures == 1);
    /* Disconnect stops at once: no retry, no further step. */
    CHECK(run(vend, 3, TB_MODE_START, vend_gone, NS(vend_gone), &f, &r, &io) == TB_RUN_GONE);
    CHECK(r.step == 0 && f.pos == 1 && !f.waits && !f.wrong);
    /* gone() before the first transfer's retry. */
    reset(&f, vend_ok, NS(vend_ok), &r);
    f.gone_after = 1;
    CHECK(tb_run(vend, 3, TB_MODE_START, &io, &f, &r) == TB_RUN_GONE && r.step == 0 &&
          f.pos == 1);
    /* gone() during a retry wait. */
    reset(&f, vend_ok, NS(vend_ok), &r);
    f.gone_after = 1;
    vend[0].delay_ms = 3;
    CHECK(tb_run(vend, 1, TB_MODE_START, &io, &f, &r) == TB_RUN_GONE && f.pos == 1 &&
          f.waited == 3);
    vend[0].delay_ms = 0;
    /* gone() during the last step, a wait: not started. */
    reset(&f, vend_timeouts + 2, 1, &r);
    f.gone_after = 2;
    CHECK(tb_run(vend, 2, TB_MODE_START, &io, &f, &r) == TB_RUN_GONE && r.step == 1 &&
          f.pos == 1 && f.waited == 150);
    /* mtouch_init's asynchronous report: stalls through every try count as done. */
    vend[0].flags = TB_SF_REQUIRED | TB_SF_RETRY_STALL | TB_SF_STALL_OK;
    CHECK(run(vend, 1, TB_MODE_START, stalls, NS(stalls), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 3 && !f.wrong && !r.failed_mask && !f.logs);
    CHECK(run(vend, 1, TB_MODE_START, vend_fail, NS(vend_fail), &f, &r, &io) == TB_RUN_FAILED);
    CHECK(r.io_status == TB_IO_TIMEOUT && f.pos == 2);
    vend[1].flags = TB_SF_STALL_OK;
    CHECK(run(vend, 2, TB_MODE_START, stalls, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 1);
    end("start programs: required, optional, stall-only and plain retries, exact, stall-ok, "
        "disconnect");
}

/* The Wacom-style mode write with a read-back check (wacom_set_device_mode). */
static const tw_u8 wmode[2] = { 2, 2 };
static const tw_u8 wexpect[1] = { 2 };
static const tw_u8 wmask[1] = { 0x0F };
static const tw_u8 wreply[2] = { 2, 0 };

static void test_check(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step prog[3], soft[4], two[4];
    static const struct expect then_match[] = {
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_STALL, {0}, 0 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0xF2}, 2 }
    };
    static const struct expect never[] = {
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 1}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2}, 1 }
    };
    static const struct expect soft_miss[] = {
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x0A, 0, 0, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect check_gone[] = {
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xA1, 0x01, 0x0302, 0, 2, TB_IO_OK, {2, 0}, 2 },
        { K_CONTROL, 0x21, 0x09, 0x0302, 0, 2, TB_IO_GONE, {0}, 0 }
    };
    prog[0] = with_data(mk(TB_STEP_CLASS_SET_FEATURE, 0x21, 0x09, 0, 0x0302, 0, 2), wmode, 2);
    prog[1] = mk(TB_STEP_CLASS_GET_FEATURE, 0xA1, 0x01, 0, 0x0302, 0, 2);
    prog[2] = check(TB_SF_REQUIRED, wexpect, wmask, 1, 1);
    prog[2].retries = 3;
    prog[2].delay_ms = 10;
    soft[0] = prog[0];
    soft[1] = prog[1];
    soft[2] = check(0, wexpect, NULL, 1, 1);
    soft[2].retries = 1;
    soft[3] = mk(TB_STEP_CLASS_OUT, 0x21, 0x0A, 0, 0, 0, 0);
    begin();
    /* Mismatch, a failed re-send, then a match under the mask: OUT and IN both re-sent. */
    CHECK(run(prog, 3, TB_MODE_START, then_match, NS(then_match), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 5 && !f.wrong && f.waited == 20 && r.reply_step == 1);
    /* Never matches: three retries of the pair, then the required check stops the program. */
    CHECK(run(prog, 3, TB_MODE_START, never, NS(never), &f, &r, &io) == TB_RUN_MISMATCH);
    CHECK(r.step == 2 && r.io_status == TB_IO_MISMATCH && f.pos == 8 && !f.wrong);
    /* An optional check is logged and the program goes on. */
    CHECK(run(soft, 4, TB_MODE_START, soft_miss, NS(soft_miss), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 5 && !f.wrong && r.failed_mask == 4 && f.logs == 1 &&
          f.log_status[0] == TB_IO_MISMATCH);
    /* A disconnect during the re-send stops at once. */
    CHECK(run(prog, 3, TB_MODE_START, check_gone, NS(check_gone), &f, &r, &io) == TB_RUN_GONE);
    CHECK(r.step == 0 && f.pos == 3);
    /* Two CHECK lists of one IN cannot run: the capture would come before the second. */
    two[0] = prog[1];
    two[1] = check(0, wexpect, NULL, 1, 1);
    two[2] = mk(TB_STEP_WAIT, 0, 0, 0, 0, 0, 0);
    two[3] = check(TB_SF_REQUIRED, wexpect, NULL, 1, 0);
    two[0].keep = 9;
    CHECK(run(two, 4, TB_MODE_START, never, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 3 &&
          !f.pos);
    /* One list of alternatives: the reply is kept once, after the list passed. */
    two[1].flags = TB_SF_ALT | TB_SF_REQUIRED;
    two[2] = check(TB_SF_REQUIRED, wreply, NULL, 2, 0);
    CHECK(run(two, 3, TB_MODE_START, never + 1, 1, &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 1 && f.captures == 1 && f.cap_keep == 9 && f.cap_len == 2);
    two[2] = check(TB_SF_REQUIRED, wexpect, NULL, 1, 1);
    CHECK(run(two, 3, TB_MODE_START, never + 1, 1, &f, &r, &io) == TB_RUN_MISMATCH &&
          !f.captures);
    end("start programs: read-back check, mismatch then match, retries");
}

/* dmc_tsc10_init's rate reply: byte 0 06h, or bytes 15h 01h; the buffer is FF FF first. */
static const tw_u8 dmc_prefill[2] = { 0xFF, 0xFF };
static const tw_u8 dmc_ack[1] = { 0x06 };
static const tw_u8 dmc_alt[2] = { 0x15, 0x01 };

static void test_alternatives(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step d[3];
    static const struct expect ack[] = {
        { K_CONTROL, 0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, {0x06}, 1 }
    };
    static const struct expect alt[] = {
        { K_CONTROL, 0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, {0x15, 0x01}, 2 }
    };
    static const struct expect half[] = {
        { K_CONTROL, 0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, {0x15}, 1 }
    };
    static const struct expect nak[] = {
        { K_CONTROL, 0xC0, 0x05, 0x45, 0, 2, TB_IO_OK, {0x15, 0x02}, 2 }
    };
    d[0] = with_data(mk(TB_STEP_VENDOR_IN, 0xC0, 0x05, TB_SF_REQUIRED, 0x45, 0, 2),
                     dmc_prefill, 2);
    d[1] = check(TB_SF_REQUIRED | TB_SF_ALT, dmc_ack, NULL, 1, 0);
    d[2] = check(TB_SF_REQUIRED, dmc_alt, NULL, 2, 0);
    d[0].replay = d[1].replay = d[2].replay = TB_REPLAY_WHOLE;
    begin();
    CHECK(run(d, 3, TB_MODE_START, ack, NS(ack), &f, &r, &io) == TB_RUN_OK && f.pos == 1);
    CHECK(run(d, 3, TB_MODE_START, alt, NS(alt), &f, &r, &io) == TB_RUN_OK && f.pos == 1);
    /* One byte 15h: the prefilled FF stays in byte 1, so neither reply matches. */
    CHECK(run(d, 3, TB_MODE_START, half, NS(half), &f, &r, &io) == TB_RUN_MISMATCH);
    CHECK(r.step == 1 && buf[0] == 0x15 && buf[1] == 0xFF);
    CHECK(run(d, 3, TB_MODE_START, nak, NS(nak), &f, &r, &io) == TB_RUN_MISMATCH);
    /* Without the prefill the second byte is not there to compare. */
    d[0] = mk(TB_STEP_VENDOR_IN, 0xC0, 0x05, TB_SF_REQUIRED, 0x45, 0, 2);
    d[0].replay = TB_REPLAY_WHOLE;
    CHECK(run(d, 3, TB_MODE_START, ack, NS(ack), &f, &r, &io) == TB_RUN_OK);
    CHECK(run(d, 3, TB_MODE_START, half, NS(half), &f, &r, &io) == TB_RUN_MISMATCH);
    /* A list that ends without a closing CHECK cannot run. */
    CHECK(run(d, 2, TB_MODE_START, ack, NS(ack), &f, &r, &io) == TB_RUN_BAD_STEP &&
          r.step == 1 && !f.pos);
    end("start programs: alternative replies over a prefilled buffer (DMC TSC-10)");
}

static const tw_u8 nexio_init[4] = { 0x82, 0x04, 0x0a, 0x0f };

static void test_bulk_selflen(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step nx[4], e2i;
    static const struct expect nexio_ok[] = {
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_OUT, 0, 0, 0, 0, 4, TB_IO_OK, {0}, ALL },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0x83, 4, '1', '2'}, 4 }
    };
    static const struct expect nexio_odd[] = {
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_OUT, 0, 0, 0, 0, 4, TB_IO_OK, {0}, ALL },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0x84, 9, 'a', 'b'}, 4 }
    };
    static const struct expect nexio_one[] = {
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0}, 0 },
        { K_BULK_OUT, 0, 0, 0, 0, 4, TB_IO_OK, {0}, ALL },
        { K_BULK_IN, 0, 0, 0, 0, 64, TB_IO_OK, {0x01}, 1 }
    };
    static const struct expect e2i_ok[] = {
        { K_CONTROL, 0x02, 0x01, 0x0000, 0x0081, 0, TB_IO_OK, {0}, ALL }
    };
    nx[0] = mk(TB_STEP_BULK_IN, 0, 0, TB_SF_REQUIRED, 0, 0, 64);
    nx[1] = nx[0];
    nx[2] = with_data(mk(TB_STEP_BULK_OUT, 0, 0, TB_SF_REQUIRED, 0, 0, 4), nexio_init, 4);
    nx[3] = mk(TB_STEP_BULK_IN, 0, 0, TB_SF_SELFLEN, 0, 0, 64);
    nx[3].len_offset = 1;
    nx[3].keep = 2;
    e2i = mk(TB_STEP_STANDARD_OUT, 0x02, 0x01, TB_SF_REQUIRED, 0, 0x81, 0);
    begin();
    CHECK(run(nx, 4, TB_MODE_START, nexio_ok, NS(nexio_ok), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && !r.failed_mask && !memcmp(f.last_out, nexio_init, 4));
    CHECK(f.captures == 1 && f.cap_keep == 2 && f.cap_len == 4 && f.cap[0] == 0x83);
    /* A reply whose own length byte disagrees is passed over. */
    CHECK(run(nx, 4, TB_MODE_START, nexio_odd, NS(nexio_odd), &f, &r, &io) == TB_RUN_OK);
    CHECK(r.failed_mask == 8 && f.log_status[0] == TB_IO_SHORT && !f.captures);
    CHECK(run(nx, 4, TB_MODE_START, nexio_one, NS(nexio_one), &f, &r, &io) == TB_RUN_OK);
    CHECK(r.failed_mask == 8 && !f.captures);
    CHECK(run(nx, 4, TB_MODE_START, nexio_ok, 0, &f, &r, &io_nobulk) == TB_RUN_BAD_STEP &&
          r.step == 0 && !f.pos);
    /* e2i_init: a standard CLEAR_FEATURE to endpoint 81h. */
    CHECK(run(&e2i, 1, TB_MODE_START, e2i_ok, NS(e2i_ok), &f, &r, &io) == TB_RUN_OK &&
          f.pos == 1 && !f.wrong);
    e2i.bmRequestType = 0x22;
    CHECK(run(&e2i, 1, TB_MODE_START, e2i_ok, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    e2i.bmRequestType = 0x03;
    CHECK(run(&e2i, 1, TB_MODE_START, e2i_ok, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    end("start programs: NEXIO bulk sequence with its length byte, e2i endpoint request");
}

static void test_replay(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step p[6];
    static const struct expect all[] = {
        { K_CONTROL, 0x40, 0x07, 1, 0, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 2, TB_IO_OK, {0x55, 0}, 2 },
        { K_CONTROL, 0x21, 0x0A, 0, 1, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x41, 0x01, 1, 1, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect whole[] = {
        { K_CONTROL, 0x40, 0x07, 1, 0, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0xC0, 0x0A, 0, 0, 2, TB_IO_OK, {0x55, 0}, 2 },
        { K_CONTROL, 0x21, 0x0A, 0, 1, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect function[] = {
        { K_CONTROL, 0x21, 0x0A, 0, 1, 0, TB_IO_OK, {0}, ALL }
    };
    static const struct expect fstart[] = {
        { K_CONTROL, 0x21, 0x0A, 0, 1, 0, TB_IO_OK, {0}, ALL },
        { K_CONTROL, 0x41, 0x01, 1, 1, 0, TB_IO_OK, {0}, ALL }
    };
    static const tw_u8 x55[1] = { 0x55 };
    /* A device reset (whole), a wait (start), a read with its check (whole), the interface's
       SET_IDLE (always), an interface mode (start). */
    p[0] = mk(TB_STEP_VENDOR_OUT, 0x40, 0x07, TB_SF_REQUIRED, 1, 0, 0);
    p[0].replay = TB_REPLAY_WHOLE;
    p[1] = mk(TB_STEP_WAIT, 0, 0, 0, 0, 0, 0);
    p[1].delay_ms = 150;
    p[2] = mk(TB_STEP_VENDOR_IN, 0xC0, 0x0A, TB_SF_REQUIRED, 0, 0, 2);
    p[2].replay = TB_REPLAY_WHOLE;
    p[3] = check(TB_SF_REQUIRED, x55, NULL, 1, 0);
    p[3].replay = TB_REPLAY_WHOLE;
    p[4] = mk(TB_STEP_CLASS_OUT, 0x21, 0x0A, 0, 0, 1, 0);
    p[4].replay = TB_REPLAY_ALWAYS;
    p[5] = mk(TB_STEP_VENDOR_OUT, 0x41, 0x01, TB_SF_REQUIRED, 1, 1, 0);   /* to the interface */
    begin();
    CHECK(run(p, 6, TB_MODE_START, all, NS(all), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 4 && !f.wrong && f.waited == 150 && !r.skipped_whole);
    CHECK(run(p, 6, TB_MODE_RECOVERY_WHOLE, whole, NS(whole), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 3 && !f.wrong && !f.waits && !r.skipped_whole && !f.logs);
    /* A required whole step keeps the program off a function node: nothing is sent. */
    CHECK(run(p, 6, TB_MODE_RECOVERY_FUNCTION, function, NS(function), &f, &r, &io) ==
          TB_RUN_BAD_STEP && r.step == 0 && !f.pos);
    CHECK(run(p, 6, TB_MODE_START_FUNCTION, function, NS(function), &f, &r, &io) ==
          TB_RUN_BAD_STEP && r.step == 0 && !f.pos);
    /* With the whole steps optional, a function node leaves them out and logs them. */
    p[0].flags = p[2].flags = p[3].flags = 0;
    CHECK(run(p, 6, TB_MODE_RECOVERY_FUNCTION, function, NS(function), &f, &r, &io) ==
          TB_RUN_OK);
    CHECK(f.pos == 1 && !f.wrong && !f.waits && r.skipped_whole == 3);
    CHECK(f.logs == 3 && f.log_step[0] == 0 && f.log_status[0] == TB_IO_SKIPPED &&
          f.log_step[1] == 2 && f.log_step[2] == 3 && f.log_status[2] == TB_IO_SKIPPED);
    /* At a function node's start the start steps run and the whole steps still do not. */
    CHECK(run(p, 6, TB_MODE_START_FUNCTION, fstart, NS(fstart), &f, &r, &io) == TB_RUN_OK);
    CHECK(f.pos == 2 && !f.wrong && f.waited == 150 && r.skipped_whole == 3 && f.logs == 3);
    p[0].flags = p[2].flags = p[3].flags = TB_SF_REQUIRED;
    /* A check must replay with the IN it checks. */
    p[3].replay = TB_REPLAY_ALWAYS;
    CHECK(run(p, 6, TB_MODE_START, all, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 3);
    p[3].replay = 3;
    CHECK(run(p, 6, TB_MODE_START, all, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 3);
    p[3].replay = TB_REPLAY_WHOLE;
    CHECK(run(p, 6, 4, all, 0, &f, &r, &io) == TB_RUN_BAD_STEP && !f.pos);
    end("start programs: replay marks under start, whole and function recoveries");
}

static void test_bad(void)
{
    struct fake f;
    struct tb_run_result r;
    struct tb_step bad[2];
    static const struct expect none[1] = { { 0, 0, 0, 0, 0, 0, 0, {0}, 0 } };
    static const struct expect getdesc[] = {
        { K_CONTROL, 0x80, 0x06, 0x0100, 0, 18, TB_IO_OK, {18, 1}, 18 }
    };
    begin();
    bad[0] = with_data(mk(TB_STEP_CLASS_SET_FEATURE, 0x41, 0x09, 0, 0x0302, 0, 2), wmode, 2);
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP && !f.pos);
    bad[0].bmRequestType = 0xA1;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].bmRequestType = 0x20;    /* a feature request to the device */
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].bmRequestType = 0x21;
    bad[0].wValue = 0x0202;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].wValue = 0x0302;
    bad[0].data = NULL;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].data = wmode;
    bad[0].ndata = 1;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].ndata = 2;
    bad[0].length = sizeof(buf) + 1;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].length = 2;
    bad[0].kind = TB_STEP_VENDOR_OUT;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].kind = TB_STEP_N;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].kind = TB_STEP_CLASS_SET_FEATURE;
    bad[0].flags = 0x80;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].flags = TB_SF_EXACT;     /* only an IN can be exact */
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].flags = TB_SF_ALT;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].flags = 0;
    bad[0].keep = 1;                /* only an IN can be kept */
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].keep = 0;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_OK && f.wrong == 1);
    /* A check with no IN before it, and a check past the buffer. */
    bad[1] = check(0, wexpect, NULL, 1, 0);
    CHECK(run(bad, 2, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 1 &&
          !f.pos);
    bad[0] = mk(TB_STEP_CLASS_GET_FEATURE, 0xA1, 0x01, 0, 0x0302, 0, 2);
    bad[1].check_offset = sizeof(buf);
    CHECK(run(bad, 2, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP && r.step == 1);
    /* An IN prefill longer than the read. */
    bad[0] = with_data(mk(TB_STEP_VENDOR_IN, 0xC0, 1, 0, 0, 0, 1), wmode, 2);
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    /* A request to the device must be a whole step, except the standard descriptor read. */
    bad[0] = mk(TB_STEP_VENDOR_OUT, 0x40, 1, 0, 0, 0, 0);
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0].replay = TB_REPLAY_ALWAYS;
    CHECK(run(bad, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0] = mk(TB_STEP_STANDARD_OUT, 0x00, 0x03, 0, 1, 0, 0);     /* SET_FEATURE, device */
    bad[0].replay = TB_REPLAY_ALWAYS;
    CHECK(run(bad, 1, TB_MODE_START_FUNCTION, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    bad[0] = mk(TB_STEP_STANDARD_IN, 0x80, 0x06, 0, 0x0100, 0, 18); /* GET_DESCRIPTOR */
    bad[0].replay = TB_REPLAY_ALWAYS;
    CHECK(run(bad, 1, TB_MODE_START_FUNCTION, getdesc, NS(getdesc), &f, &r, &io) ==
          TB_RUN_OK && f.pos == 1 && !f.wrong);
    bad[0] = mk(TB_STEP_VENDOR_OUT, 0x41, 1, 0, 0, 0, 0);          /* to the interface */
    CHECK(run(bad, 1, TB_MODE_START_FUNCTION, none, 0, &f, &r, &io) == TB_RUN_OK);
    CHECK(run(NULL, 1, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP);
    CHECK(run(NULL, 0, TB_MODE_START, none, 0, &f, &r, &io) == TB_RUN_OK);
    CHECK(tb_run(bad, 1, TB_MODE_START, &io, &f, NULL) == TB_RUN_BAD_STEP);
    end("start programs: programs refused before they run");
}

int main(void)
{
    test_lookup();
    test_select_good();
    test_select_refused();
    test_select_malformed();
    test_hid_program();
    test_run();
    test_check();
    test_alternatives();
    test_bulk_selflen();
    test_replay();
    test_bad();
    if (failures) {
        printf("FAIL tbtest: %d failed checks\n", failures);
        return 1;
    }
    printf("PASS tbtest\n");
    return 0;
}
