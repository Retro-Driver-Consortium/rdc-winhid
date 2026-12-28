/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Record 0039: the search for VMOUSE's cancel routine, the decision about a
   handle, and the install and removal of the hook, over stubs of VMM. */
#include <stdio.h>
#include <string.h>
#include "../vmfix.c"

static int failed, checks;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

/* As read: the file of 98 FE, and the memory of Me once the call has run. */
static const unsigned char fresh[15] =
    { 0x33, 0xF6, 0x87, 0x72, 0x04, 0xCD, 0x20, 0x5B, 0x01, 0x01, 0x00, 0x80, 0x22, 0xFE, 0xC3 };
static const unsigned char patched[15] =
    { 0x33, 0xF6, 0x87, 0x72, 0x04, 0xFF, 0x15, 0xB4, 0x4D, 0x00, 0xC0, 0x80, 0x22, 0xFE, 0xC3 };

/* The two queueing places, in the shapes that were read, with made-up
   addresses. form: 0 Me (relative, patched or not), 1 98 and 98 SE. */
static unsigned place(unsigned char *w, unsigned at, const unsigned char *bytes, unsigned n)
{
    memcpy(w + at, bytes, n);
    return at + n;
}

static const unsigned char q_end_fresh[19] =
    { 0xB8, 0, 0, 0x40, 0, 0xB9, 9, 0, 0, 0, 0xCD, 0x20, 0x14, 0, 1, 0, 0x89, 0x72, 0x04 };
static const unsigned char q_end_patched[19] =
    { 0xB8, 0, 0, 0x40, 0, 0xB9, 9, 0, 0, 0, 0xFF, 0x15, 0x98, 0x48, 0, 0xC0, 0x89, 0x72, 0x04 };

static void absolute(unsigned char *w, unsigned at)
{
    at = place(w, at, (const unsigned char *)"\xBE\x6A\xAB\x2D\xC0", 5);
    place(w, at, q_end_patched, sizeof(q_end_patched));
}

static void relative(unsigned char *w, unsigned at, int form)
{
    at = place(w, at, (const unsigned char *)"\xBE\x5C\xA9\x2D\xC0", 5);
    if (form)
        at = place(w, at, (const unsigned char *)"\x80\x3D\x34\xDA\x0D\xC0\x00\x74\x0C", 9);
    at = place(w, at, (const unsigned char *)"\xCD\x20\x11\x00\x0D\x00", 6);
    at = place(w, at, (const unsigned char *)"\x66\xA3\x87\xA0\x0D\xC0", 6);
    place(w, at, q_end_fresh, sizeof(q_end_fresh));
}

static void queues(unsigned char *w, unsigned at1, unsigned at2)
{
    absolute(w, at1);
    relative(w, at2, 0);
}

#define ABS_END 24      /* bytes of each place */
#define REL_END 36
#define REL98_END 45

static void search(void)
{
    unsigned char w[160];
    struct vmfix_site s;
    unsigned i, form;

    for (form = 0; form < 2; form++) {
        memset(w, 0x90, sizeof(w));
        memcpy(w + 20, fresh, sizeof(fresh));
        absolute(w, 40);
        relative(w, 70, form);
        CHECK(vmfix_find(w, sizeof(w), &s) && s.ret == 31 && !s.slot);
        CHECK(s.low == 0xC02DA95CUL - 0x40 && s.high == 0xC02DAB6AUL);
    }
    memset(w, 0x90, sizeof(w));
    absolute(w, 40);
    relative(w, 70, 0);
    memcpy(w + 20, patched, sizeof(patched));
    CHECK(vmfix_find(w, sizeof(w), &s) && s.ret == 31 && s.slot == 0xC0004DB4UL);
    CHECK(vmfix_find(w, 70 + REL_END, &s));             /* ends with the window */
    CHECK(!vmfix_find(w, 69 + REL_END, &s));
    CHECK(!vmfix_find(w, 10, &s));
    for (i = 0; i < 15; i++) {                          /* any other byte, any other service */
        if (i >= 7 && i < 11) continue;                 /* the slot's address */
        memcpy(w + 20, patched, sizeof(patched));
        w[20 + i] ^= 1;
        CHECK(!vmfix_find(w, sizeof(w), &s));
    }
    for (i = 0; i < 15; i++) {
        memcpy(w + 20, fresh, sizeof(fresh));
        w[20 + i] ^= 1;
        CHECK(!vmfix_find(w, sizeof(w), &s));
    }
    memcpy(w + 2, fresh, sizeof(fresh));
    memcpy(w + 20, fresh, sizeof(fresh));
    CHECK(!vmfix_find(w, sizeof(w), &s));               /* two of them: neither */
    memset(w, 0x90, sizeof(w));
    memcpy(w + 20, fresh, sizeof(fresh));
    CHECK(!vmfix_find(w, sizeof(w), &s));               /* no queueing place */
    absolute(w, 40);
    CHECK(!vmfix_find(w, sizeof(w), &s));               /* the absolute one alone */
    relative(w, 70, 0);
    CHECK(vmfix_find(w, sizeof(w), &s));
    absolute(w, 110);
    CHECK(!vmfix_find(w, sizeof(w), &s));               /* three places */
    memset(w, 0x90, sizeof(w));
    memcpy(w + 20, fresh, sizeof(fresh));
    absolute(w, 40);
    absolute(w, 70);
    CHECK(!vmfix_find(w, sizeof(w), &s));               /* no relative one */
    for (form = 0; form < 2; form++) {                  /* each byte of the relative shape */
        unsigned end = form ? REL98_END : REL_END;
        for (i = 0; i < end; i++) {
            /* the callback, the addresses and the slot may differ */
            if (i >= 1 && i < 5) continue;
            if (form && ((i >= 7 && i < 11) || (i >= 22 && i < 26))) continue;
            if (!form && i >= 13 && i < 17) continue;
            memset(w, 0x90, sizeof(w));
            memcpy(w + 20, fresh, sizeof(fresh));
            absolute(w, 40);
            relative(w, 70, form);
            w[70 + i] ^= 1;
            CHECK(!vmfix_find(w, sizeof(w), &s));
        }
    }
}

static rdch_u32 version_, ddb_, hooks, unhooks;
static int hook_ok, unhook_ok, probe_ok;
static rdch_u32 kept_at_hook;         /* of a pending event, when a call can first arrive */
static unsigned char vmouse[VMFIX_WINDOW];
static rdch_u32 ddb_words[8], slot_word;

rdch_u32 __cdecl vmm_version(void) { return version_; }
rdch_u32 __cdecl vmm_get_ddb(rdch_u32 id) { CHECK(id == 0x000C); return ddb_; }
void __cdecl vmfix_entry(void) {}
int __cdecl vmfix_probe(void) { return probe_ok; }
int __cdecl vmfix_hook(void)
{
    static const rdch_u32 pending[3] = { 0xC02DAB6A, 0x1000, 0x00004000 };

    kept_at_hook = vmfix_ret ? vmfix_filter(vmfix_ret, pending, 7, 0x1000) : 0;
    if (hook_ok) hooks++;
    return hook_ok;
}
int __cdecl vmfix_unhook(void) { if (unhook_ok) unhooks++; return unhook_ok; }

static void reset(void)
{
    vmfix_ret = 0;
    memset((void *)vmfix_counts, 0, sizeof(vmfix_counts));
    version_ = 0x45A;
    hooks = unhooks = 0;
    hook_ok = unhook_ok = probe_ok = 1;
    memset(vmouse, 0x90, sizeof(vmouse));
    memcpy(vmouse + 0x90, fresh, sizeof(fresh));
    queues(vmouse, 0xD9, 0x14A);
    ddb_words[DDB_CONTROL / 4] = (rdch_u32)(unsigned long)vmouse;
    ddb_ = (rdch_u32)(unsigned long)ddb_words;
}

static void install(void)
{
    rdch_u32 ret;

    reset(); version_ = 0x400;
    CHECK(vmfix_install() == VMFIX_OFF && !hooks);
    reset(); ddb_ = 0;
    CHECK(vmfix_install() == VMFIX_NO_VMOUSE && !hooks);
    reset(); vmouse[0x90] = 0x90;
    CHECK(vmfix_install() == VMFIX_NO_ROUTINE && !hooks);
    reset(); probe_ok = 0;
    CHECK(vmfix_install() == VMFIX_NO_LAYOUT && !hooks && !vmfix_ret);
    reset(); hook_ok = 0;
    CHECK(vmfix_install() == VMFIX_NO_HOOK && !vmfix_ret);
    reset(); version_ = 0x40A;
    CHECK(vmfix_install() == VMFIX_ON && hooks == 1);
    CHECK(kept_at_hook == 7 && vmfix_counts[2] == 1);    /* judged in full already */
    CHECK(vmfix_install() == VMFIX_ON && hooks == 1);
    reset(); memcpy(vmouse + 0x90, patched, sizeof(patched));
    {
        rdch_u32 at = (rdch_u32)(unsigned long)&slot_word;
        memcpy(vmouse + 0x97, &at, 4);
    }
    slot_word = (rdch_u32)(unsigned long)vmfix_entry;
    CHECK(vmfix_install() == VMFIX_ON && !unhooks);
    reset(); memcpy(vmouse + 0x90, patched, sizeof(patched));
    {
        rdch_u32 at = (rdch_u32)(unsigned long)&slot_word;
        memcpy(vmouse + 0x97, &at, 4);
    }
    slot_word = 1;                                      /* some other service's slot */
    CHECK(vmfix_install() == VMFIX_NO_HOOK && unhooks == 1 && !vmfix_ret);

    reset();
    CHECK(vmfix_install() == VMFIX_ON);
    ret = (rdch_u32)(unsigned long)(vmouse + 0x9B);
    CHECK(vmfix_ret == ret);
    unhook_ok = 0;
    CHECK(!vmfix_remove() && vmfix_ret == ret);
    unhook_ok = 1;
    CHECK(vmfix_remove() && !vmfix_ret && unhooks == 1);
    CHECK(vmfix_remove() && unhooks == 1);
}

static void filter(void)
{
    rdch_u32 pending[3] = { 0xC02DAB6A, 0x1000, 0x00004000 };
    rdch_u32 third[3] = { 0xC02DA93B, 0x1000, 0x00004000 };
    rdch_u32 foreign[3] = { 0xC000BFC5, 0x1000, 0x00004000 };
    rdch_u32 above[3] = { 0xC02DAB6B, 0x1000, 0x00004000 };
    rdch_u32 run[3] = { 0xC02DAB6A, 0x1000, 0x80004000 };
    rdch_u32 reused[3] = { 0xC000BFC5, 0xC0005020, 0x00004000 };
    rdch_u32 ret;

    reset();
    CHECK(vmfix_filter(0, reused, 7, 0x1000) == 7);     /* not installed */
    CHECK(vmfix_install() == VMFIX_ON);
    vmfix_counts[2] = 0;                                /* the one at the hook */
    ret = vmfix_ret;
    CHECK(vmfix_filter(ret, pending, 7, 0x1000) == 7);
    CHECK(vmfix_filter(ret, third, 7, 0x1000) == 7);
    CHECK(!vmfix_refused() && vmfix_counts[2] == 2);
    CHECK(vmfix_filter(ret, foreign, 7, 0x1000) == 0);  /* not VMOUSE's procedure */
    CHECK(vmfix_filter(ret, above, 7, 0x1000) == 0);
    vmfix_counts[3] = 0;
    CHECK(vmfix_filter(ret, run, 7, 0x1000) == 0);
    CHECK(vmfix_filter(ret, reused, 7, 0x1000) == 0);   /* the worker of issue 0010 */
    CHECK(vmfix_refused() == 2);
    CHECK(vmfix_filter(ret, pending, 7, 0x2000) == 0);  /* another VM's event */
    CHECK(vmfix_filter(ret + 1, reused, 7, 0x1000) == 7);
    CHECK(vmfix_filter(ret, reused, 0, 0x1000) == 0 && vmfix_refused() == 3);
}

int main(void)
{
    search();
    install();
    filter();
    printf("vmfix: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
