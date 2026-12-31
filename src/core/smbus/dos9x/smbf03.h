/* SPDX-License-Identifier: GPL-2.0-only */
/* The stick behind RMI4 F03 for RDCHID.VXD (record 0027, section 10): the
 * glue between smbtp.c and the transport of rmif03.c. */
#ifndef RDC_SMBF03_H
#define RDC_SMBF03_H

#include "../rmif03.h"
#include "../../ps2/stickscroll.h"

typedef void (*SMBF03_OUT)(int dx, int dy, int dz, int dw, int buttons);

typedef struct _SMBF03 {
    RMIF03 Port;
    TP_INFO Stick;
    SMBF03_OUT Out;
    wh_u32 Irq;                 /* F03's interrupt bit */
    wh_u16 Query, Data;
    wh_u8 Present, Due;         /* found in the page table; the set-up is due */
    wh_u8 Pkt[3], N, Kept;      /* Kept: a button waits for the stick's word */
    wh_u8 PadButtons, StickButtons, NoScroll;
    wh_u8 NextNoScroll;         /* 1 + a changed NoScroll: taken when the middle button is up */
    wh_u8 Keys, PacketButtons;  /* the buttons wired to the pad, and the last packet's */
    wh_u8 NextKeys;             /* the wired level as last read: releases wait for SmbF03Settle */
    wh_u8 Waits;                /* polls a middle release has waited for half a packet */
    wh_u8 Held, Moved;          /* for Status: the stick's buttons down; it moved or one changed */
    STICK_SCROLL Scroll;
} SMBF03;

/* A new session: nothing found, no button down. */
void SmbF03Reset(SMBF03 *S, SMBF03_OUT Out);
/* A poll went through whole: nonzero when the stick is to be asked whether it still
 * reports, with RMIF03_ASK_BYTE to its transmit register (record 0027, section 10.1). */
int SmbF03Ask(SMBF03 *S);
/* The page table names F03: the set-up is due, also after a recovery. */
void SmbF03Found(SMBF03 *S, wh_u16 Query, wh_u16 Data, wh_u32 Irq);
int SmbF03Due(const SMBF03 *S);
/* The set-up of section 10, where waiting is allowed. Returns the interrupt
 * bit to enable, 0 when the stick is off. Nothing goes out: what came with
 * Enable's ACK waits for SmbF03Feed(S, 0, 0), once the bit is enabled. */
wh_u32 SmbF03Setup(SMBF03 *S, const RMIF03_BUS *Bus);
/* Where the output buffers are and how long, 0 while nothing is read. */
wh_u8 SmbF03Read(const SMBF03 *S, wh_u16 *Address);
/* The output buffers of a read: stick motion and buttons go out. */
void SmbF03Feed(SMBF03 *S, const wh_u8 *Obs, wh_u32 Length);
/* Whether the stick is in use now, for Status: it moved or a button changed since
 * the last call, or a button of it is down. */
int SmbF03Activity(SMBF03 *S);
/* A read of the output buffers failed: what it held is gone, so no button
 * stays down and no half packet is kept. */
void SmbF03Lost(SMBF03 *S);
/* The stick's buttons where they are wired to the pad's GPIOs (bit 0 left, 1 right,
 * 2 middle): the same buttons as those of its packets, middle scrolling included
 * while the stick streams. */
void SmbF03Keys(SMBF03 *S, int Keys);
/* The releases of the last level, once the packets queued under the held buttons
 * have been fed: motion pushed while the middle button was down still scrolls. */
void SmbF03Settle(SMBF03 *S);
/* The set-up ended: what the wired buttons drive follows the stick's state. */
void SmbF03Refresh(SMBF03 *S);
/* The pad's report: its buttons and the stick's drive one pointer. */
#ifdef HID_LIVE
extern struct rdch_live_data SmbF03Live;     /* the stick's, record 0047 */
#endif
void SmbF03Pad(SMBF03 *S, int dx, int dy, int dz, int dw, int Buttons);

#endif
