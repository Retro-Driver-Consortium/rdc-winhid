/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef WH_HOST_H
#define WH_HOST_H

#include "wh_types.h"

wh_s32 wh_stall_us(wh_u32 host, wh_u16 us);

struct _PS2PAD;
struct _PTP_TOUCH;
/* S1 uses the serialized caller-owned pad as the binding context. */
wh_s32 wh_ps2_bind_engine(struct _PS2PAD *instance, wh_u32 flags);
wh_s32 wh_emit_pointer(struct _PS2PAD *sink, wh_s32 x, wh_s32 y,
                       wh_s32 wheel, wh_s32 pan, wh_u8 buttons);
wh_s32 wh_emit_contacts(struct _PS2PAD *sink, const struct _PTP_TOUCH *frame,
                        wh_u16 count, wh_u8 buttons);

/* S1 binds policy to the serialized pointer instance. The callback fills
 * rate and resolution on OK; ABSENT selects the common defaults. */
typedef wh_s32 (*wh_ps2_relative_parameters)(void *host, wh_u8 *rate,
                                             wh_u8 *resolution);

struct _PS2PAD_IO;
wh_s32 Ps2MouseApply(const struct _PS2PAD_IO *transaction,
                     wh_ps2_relative_parameters parameters, void *host);

typedef struct _WH_PS2_RELATIVE {
    wh_s32 x, y;
    wh_s16 wheel, pan;
    wh_u8 buttons;
} WH_PS2_RELATIVE;

void Ps2MouseDecode(wh_u8 id, const wh_u8 *packet, wh_u8 previous,
                    WH_PS2_RELATIVE *event);

#define WH_PS2_DIAG_PROBE       1
#define WH_PS2_DIAG_WIRE_FRAMES 2
#define WH_PS2_DIAG_WIRE_ERRORS 3

/* S1 borrows the adapter context for the call. No report or command
 * storage crosses this hook. Probe events carry the typed outcome. */
typedef wh_s32 (*wh_diag_sink)(void *host, wh_u16 event_id, wh_s32 status,
                          wh_u32 count);
wh_s32 wh_diag(const struct _PS2PAD *pad, wh_u16 event_id,
                        wh_diag_sink publish, void *host);

#endif
