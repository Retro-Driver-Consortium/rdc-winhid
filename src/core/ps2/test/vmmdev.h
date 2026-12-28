/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * vmmdev.h - the VMware backdoor scripted for the host fixtures, after Linux
 * v6.12 drivers/input/mouse/vmmouse.c, with the CPU's hypervisor name. The
 * including fixture defines check() first.
 */
#ifndef VMMDEV_H
#define VMMDEV_H

static const char *Hypervisor;      /* NULL: no CPUID or no hypervisor */
wh_s32 wh_ps2_hypervisor(wh_u32 sig[3])
{
    if (!Hypervisor) return WH_ABSENT;
    memcpy(sig, Hypervisor, 12);
    return WH_OK;
}

/* ---- the backdoor ---- */
#define QUEUE 1024
static void (*BackdoorEnable)(void);    /* runs as the Enable command arrives */
static struct {
    wh_u32 q[QUEUE];
    unsigned head, tail;
    int calls, enabled, absolute, disables, restricted;
    int present;                    /* GETVERSION answers with the magic */
    wh_u32 version;                 /* queued by ENABLE */
    int silent;                     /* ENABLE queues nothing */
    int error;                      /* STATUS reports an error */
    int odd;                        /* STATUS reports a queue of this length */
} Bd;

static void push(wh_u32 w) { Bd.q[Bd.tail++ % QUEUE] = w; }
static void record(wh_u32 flags, wh_u32 x, wh_u32 y, wh_u32 z) { push(flags); push(x); push(y); push(z); }

wh_s32 wh_vmw_backdoor(wh_u32 r[WH_VMW_REGS])
{
    wh_u32 cmd = r[WH_VMW_ECX], arg = r[WH_VMW_EBX], i;

    Bd.calls++;
    if (r[WH_VMW_EAX] != 0x564D5868UL || r[WH_VMW_EDX] != 0x5658UL) {
        check(0, "every command carries the magic and the port");
        return WH_OK;
    }
    switch (cmd) {
    case 10:
        if (Bd.present) { r[WH_VMW_EBX] = 0x564D5868UL; r[WH_VMW_EAX] = 6; }
        break;
    case 41:
        if (arg == 0x45414552UL) {
            if (BackdoorEnable) BackdoorEnable();
            Bd.enabled = 1;
            Bd.head = Bd.tail = 0;
            if (!Bd.silent) push(Bd.version);
        } else if (arg == 0xF5UL) {
            Bd.enabled = Bd.absolute = 0;
            Bd.disables++;
            Bd.head = Bd.tail = 0;
        } else if (arg == 0x53424152UL) {
            Bd.absolute = Bd.enabled;
        }
        break;
    case 40:
        r[WH_VMW_EAX] = Bd.error || !Bd.enabled ? 0xFFFF0000UL : Bd.odd ? (wh_u32)Bd.odd : Bd.tail - Bd.head;
        break;
    case 39:
        for (i = 0; i < arg && i < 4; i++) r[i] = Bd.q[Bd.head++ % QUEUE];   /* EAX, EBX, ECX, EDX */
        break;
    case 86:
        Bd.restricted = arg == 1;
        break;
    }
    return WH_OK;
}

#endif
