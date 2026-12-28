/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WH_TRANSPORT_H
#define WH_TRANSPORT_H

#include "wh_types.h"

/* Serialized, already owned transaction. Send consumes its own ACK.
 * Read returns one logical device byte or -1 on expiry of the budget. */
typedef struct _PS2PAD_IO {
    void *Ctx;
    wh_u8 (*Send)(void *ctx, wh_u8 byte);
    int (*Read)(void *ctx, wh_u32 ms);
} PS2PAD_IO;
/* Synchronous bindings retain their native ACK wait and use a reply budget. */
wh_s32 wh_ps2_send(const struct _PS2PAD_IO *transaction, wh_u8 byte);
wh_s32 wh_ps2_read(const struct _PS2PAD_IO *transaction, wh_u32 budget, wh_u8 *byte);
void wh_ps2_settle_status(const struct _PS2PAD_IO *transaction, wh_u8 *missing);

#define WH_PS2_AUX_PORT     1
#define WH_PS2_ROUTE_SMBUS 1

/* Direct 8042 binding. The caller serializes access to the controller. */
#define WH_PS2_DISABLE_AUX_IRQ 0
#define WH_PS2_ENABLE_AUX_IRQ  1
#define WH_PS2_RESTORE_CCB     2
wh_s32 wh_ps2_begin_transaction(wh_u32 port, wh_u8 purpose, wh_u32 *transaction);
wh_s32 wh_ps2_end_transaction(wh_u32 transaction, wh_u8 disposition);
/* VxD receive scheduling uses a millisecond deadline on the platform clock. */
wh_s32 wh_ps2_schedule_rx(wh_u32 host, wh_u32 instance, wh_u32 deadline);
wh_s32 wh_ps2_poll_rate(wh_u32 port, wh_u8 mode, wh_u16 *period_ms, wh_u8 *rate_hz);
wh_s32 wh_ps2_claim_aux(wh_u32 port, wh_u8 route);
wh_s32 wh_ps2_release_aux(wh_u32 port, wh_u8 reason);
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route);

/* Optional host calls of record 0027. A host without the source returns
 * WH_ABSENT; ps2opt.c gives that default to every image whose adapter does
 * not define WH_PS2_HOST_IDENTITY, WH_PS2_HOST_VMW_BACKDOOR or
 * WH_PS2_HOST_SEND_ONCE. */
#define WH_PS2_PNP_IDS   4
#define WH_PS2_PNP_CHARS 9
#define WH_PS2_DMI_CHARS 48
typedef struct _WH_PS2_IDENTITY {
    char pnp[WH_PS2_PNP_IDS][WH_PS2_PNP_CHARS]; /* aux device PnP ids, NUL-terminated, "" unused */
    char manufacturer[WH_PS2_DMI_CHARS];        /* SMBIOS system manufacturer, "" unknown */
    char product[WH_PS2_DMI_CHARS];             /* SMBIOS system product name, "" unknown */
    char board[WH_PS2_DMI_CHARS];               /* SMBIOS baseboard product name, "" unknown */
} WH_PS2_IDENTITY;
/* Fills *id for the device on port; WH_OK when at least one field is known.
 * Called at probe time, outside packet decode, possibly at the controller's
 * interrupt level (the synchronized i8042prt probe): no wait, no allocation. */
wh_s32 wh_ps2_identity(wh_u32 port, WH_PS2_IDENTITY *id);

/* One byte sent once, and its reply: WH_OK for an ACK, WH_NACK for any other
 * reply or none, with the waits and the error stops of Send. A refusal (FE)
 * does not repeat the byte, as in Linux's ps2_sendbyte: the register access
 * of a Sentelic pad is made of refused bytes. Send is Linux's ps2_command,
 * which repeats one. Every shipped adapter defines WH_PS2_HOST_SEND_ONCE;
 * the default is wh_ps2_send, for a transaction that never repeats. */
wh_s32 wh_ps2_send_once(const struct _PS2PAD_IO *transaction, wh_u8 byte);

/* VMware backdoor (port 5658h): an IN with the full register set. regs
 * holds EAX, EBX, ECX, EDX, ESI, EDI on entry and their values on return. */
#define WH_VMW_EAX 0
#define WH_VMW_EBX 1
#define WH_VMW_ECX 2
#define WH_VMW_EDX 3
#define WH_VMW_ESI 4
#define WH_VMW_EDI 5
#define WH_VMW_REGS 6
wh_s32 wh_vmw_backdoor(wh_u32 regs[WH_VMW_REGS]);
/* The hypervisor's name: EBX, ECX, EDX of CPUID leaf 40000000h. WH_OK only
 * where the processor has CPUID and reports a hypervisor. An adapter that
 * implements it defines WH_PS2_HOST_VMW_CPUID. */
wh_s32 wh_ps2_hypervisor(wh_u32 sig[3]);

/* Reset replies have separate transport and protocol outcomes. On a
 * failed reset, do not issue setup commands until the route recovers. */
typedef struct _WH_PS2_RESET {
    wh_s32 ack;
    wh_s32 bat;
    wh_s32 id;
    wh_u8 device_id;
} WH_PS2_RESET;

wh_s32 wh_ps2_reset(const struct _PS2PAD_IO *transaction, WH_PS2_RESET *result);

/* Goal is a prior owner ID (0, 3 or 4) or an unrestricted probe. Start
 * with reporting disabled and the device in its default relative mode. */
#define WH_PS2_MOUSE_PROBE 255
wh_s32 wh_ps2_mouse_mode(const struct _PS2PAD_IO *transaction, wh_u8 goal,
                        wh_u8 *id);

wh_s32 wh_ps2_mouse_parameters(const struct _PS2PAD_IO *transaction,
                               wh_u8 rate, wh_u8 resolution);

/* WH_NOT_READY from frame/tick is a confirmed device reset. WH_OK from
 * frame exposes one packet in bytes. Otherwise keep the pending state. */
typedef struct _WH_PS2_MOUSE_RX {
    wh_u32 last_ms;
    wh_u32 errors;
    wh_u8 bytes[4];
    wh_u8 count;
    wh_u8 bat_candidate;
} WH_PS2_MOUSE_RX;

wh_s32 wh_ps2_reset_notice(WH_PS2_MOUSE_RX *rx, wh_u32 now, wh_u8 reason);
wh_s32 wh_ps2_mouse_tick(WH_PS2_MOUSE_RX *rx, wh_u32 now);
wh_s32 wh_ps2_mouse_frame(WH_PS2_MOUSE_RX *rx, wh_u32 now, wh_u8 id,
                         wh_u8 byte);

#endif
