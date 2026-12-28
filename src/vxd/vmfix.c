/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Issue 0010, record 0039. VMOUSE.VXD of 98, 98 SE and Me keeps the handle of
 * the event it queued for an absolute report after the event has run, and
 * cancels it at the next change of focus. By then VMM may have given the event
 * to its list of global time-outs, and no time-out runs again. The service
 * that routine calls is hooked: a handle that is no longer VMOUSE's own is
 * not passed on. */
#include "vmfix.h"

#define VMFIX_SERVICE   0x0001015BUL    /* the service of VMOUSE's cancel routine */
#define VMFIX_VMOUSE    0x000CUL        /* its device id */
#define VMFIX_WINDOW    0x200UL         /* from its control procedure */
#define DDB_CONTROL     0x18
#define VMFIX_THIRD     0x40UL
#define NODE_RUN        0x80000000UL    /* +8: run or cancelled */

extern rdch_u32 __cdecl vmm_version(void);
extern rdch_u32 __cdecl vmm_get_ddb(rdch_u32 id);
extern int __cdecl vmfix_hook(void);    /* vmfix.asm: nonzero on success */
extern int __cdecl vmfix_unhook(void);
extern void __cdecl vmfix_entry(void);
extern int __cdecl vmfix_probe(void);

rdch_u32 vmfix_ret;             /* 0: not hooked; vmfix.asm reads it */
/* Two tags, then the counts: a reading of memory finds them. */
static volatile rdch_u32 vmfix_counts[4];
static rdch_u32 vmfix_low, vmfix_high;
#define VMFIX_PASSED    vmfix_counts[2]
#define VMFIX_REFUSED   vmfix_counts[3]

static rdch_u32 dword(const unsigned char *p)
{
    return (rdch_u32)p[0] | (rdch_u32)p[1] << 8 | (rdch_u32)p[2] << 16 | (rdch_u32)p[3] << 24;
}

/* A service call, as written in the file or as VMM leaves it after its
   first run; the service of an indirect one cannot be told here. */
static int is_call(const unsigned char *p, rdch_u32 service)
{
    if (p[0] == 0xFF && p[1] == 0x15) return 1;
    return p[0] == 0xCD && p[1] == 0x20 && dword(p + 2) == service;
}

/* The relative report's place has, between mov esi,callback and the queueing,
   a call and mov [memory],ax; on 98 also cmp byte [memory],0 / je over them.
   The callback, or 0. */
static rdch_u32 relative_callback(const unsigned char *code, rdch_u32 at)
{
    const unsigned char *p = code + at;

    if (at < 17 || p[-6] != 0x66 || p[-5] != 0xA3 || !is_call(p - 12, 0x000D0011UL))
        return 0;
    if (p[-17] == 0xBE) return dword(p - 16);
    if (at < 26 || p[-14] != 0x74 || p[-13] != 0x0C || p[-21] != 0x80 || p[-20] != 0x3D ||
        p[-15] != 0x00 || p[-26] != 0xBE)
        return 0;
    return dword(p - 25);
}

/* xor esi,esi / xchg [edx+4],esi / the call / and byte [edx],0FEh / ret,
   the call as written in the file or as VMM leaves it after its first run.
   Exactly one such routine, or none. */
int vmfix_find(const unsigned char *code, rdch_u32 size, struct vmfix_site *site)
{
    static const unsigned char head[5] = { 0x33, 0xF6, 0x87, 0x72, 0x04 };
    static const unsigned char tail[4] = { 0x80, 0x22, 0xFE, 0xC3 };
    rdch_u32 at, i, found = 0;

    for (at = 0; at + 15 <= size; at++) {
        const unsigned char *p = code + at;
        rdch_u32 slot = 0;

        for (i = 0; i < sizeof(head) && p[i] == head[i]; i++) {}
        if (i < sizeof(head)) continue;
        for (i = 0; i < sizeof(tail) && p[11 + i] == tail[i]; i++) {}
        if (i < sizeof(tail)) continue;
        if (p[5] == 0xFF && p[6] == 0x15) slot = dword(p + 7);
        else if (p[5] != 0xCD || p[6] != 0x20 || dword(p + 7) != VMFIX_SERVICE) continue;
        site->ret = at + 11;
        site->slot = slot;
        found++;
    }
    if (found != 1) return 0;
    /* The two queueing places in the window, each ending in mov eax,400000h /
       mov ecx,9 / call / mov [edx+4],esi: one for the absolute report and one
       for the relative report. */
    site->low = site->high = 0;
    found = 0;
    for (at = 0; at + 19 <= size; at++) {
        static const unsigned char flags[10] =
            { 0xB8, 0x00, 0x00, 0x40, 0x00, 0xB9, 0x09, 0x00, 0x00, 0x00 };
        static const unsigned char store[3] = { 0x89, 0x72, 0x04 };
        const unsigned char *p = code + at;

        for (i = 0; i < sizeof(flags) && p[i] == flags[i]; i++) {}
        if (i < sizeof(flags) || !is_call(p + 10, 0x00010014UL)) continue;
        for (i = 0; i < sizeof(store) && p[16 + i] == store[i]; i++) {}
        if (i < sizeof(store)) continue;
        found++;
        if (at >= 5 && p[-5] == 0xBE)
            site->high = dword(p - 4);
        else
            site->low = relative_callback(code, at);
    }
    if (found != 2 || !site->low || !site->high) return 0;
    /* The third callback lies just in front of the relative one. */
    if (site->low >= site->high || site->high - site->low > 0x1000) return 0;
    site->low -= VMFIX_THIRD;
    return 1;
}

/* The run mark first: a node that is free has it, and one in use again has
   another owner's reference data. */
rdch_u32 __cdecl vmfix_filter(rdch_u32 ret, const rdch_u32 *node, rdch_u32 handle, rdch_u32 data)
{
    if (!vmfix_ret || ret != vmfix_ret || !handle) return handle;
    if (!(node[2] & NODE_RUN) && node[1] == data && node[0] >= vmfix_low && node[0] <= vmfix_high) {
        VMFIX_PASSED++;
        return handle;
    }
    VMFIX_REFUSED++;
    return 0;
}

int vmfix_install(void)
{
    rdch_u32 version = vmm_version(), ddb;
    const unsigned char *code;
    struct vmfix_site site;

    if (version < 0x40A) return VMFIX_OFF;      /* 95's VMOUSE.VXD was not read */
    if (vmfix_ret) return VMFIX_ON;
    ddb = vmm_get_ddb(VMFIX_VMOUSE);
    if (!ddb) return VMFIX_NO_VMOUSE;
    code = (const unsigned char *)(unsigned long)*(const rdch_u32 *)(unsigned long)(ddb + DDB_CONTROL);
    if (!vmfix_find(code, VMFIX_WINDOW, &site)) return VMFIX_NO_ROUTINE;
    if (!vmfix_probe()) return VMFIX_NO_LAYOUT;
    vmfix_low = site.low;
    vmfix_high = site.high;
    vmfix_counts[0] = 0x78464D56UL;                 /* "VMFx" */
    vmfix_counts[1] = 0x73746E43UL;                 /* "Cnts" */
    /* Set before the hook is made: a call may come at once. */
    vmfix_ret = (rdch_u32)(unsigned long)(code + site.ret);
    if (!vmfix_hook()) {
        vmfix_ret = 0;
        return VMFIX_NO_HOOK;
    }
    /* A call VMM has already made indirect has to lead to the hook now. */
    if (site.slot && *(const rdch_u32 *)(unsigned long)site.slot != (rdch_u32)(unsigned long)vmfix_entry) {
        if (vmfix_unhook()) vmfix_ret = 0;
        return VMFIX_NO_HOOK;
    }
    return VMFIX_ON;
}

int vmfix_remove(void)
{
    if (!vmfix_ret) return 1;
    if (!vmfix_unhook()) return 0;
    vmfix_ret = 0;
    return 1;
}

rdch_u32 vmfix_refused(void) { return VMFIX_REFUSED; }
