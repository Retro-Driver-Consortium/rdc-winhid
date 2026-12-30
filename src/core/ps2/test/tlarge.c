/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Q63 link fixture. The common objects link without a controller or engine. */
#include "ps2priv.h"

typedef char large_model_int[sizeof(int) == 2 ? 1 : -1];
typedef char large_model_pointer[sizeof(void *) == 4 ? 1 : -1];

ULONG Ps2DosTimeMs(void) { return 0; }
ULONG Ps2ProbeTimeMs(void) { return 0; }
wh_s32 wh_stall_us(wh_u32 host, wh_u16 us) { return WH_UNSUPPORTED; }
wh_s32 wh_ps2_choose_companion(wh_u32 port, wh_u8 family, wh_u8 address,
                               wh_u32 caps, wh_u8 *route) { return WH_UNSUPPORTED; }
void Ps2AlpsFrame(PS2PAD *pad, PTP_TOUCH *touch, UCHAR buttons, UCHAR extra, SHORT wheel) {}
void Ps2DosQuery(UCHAR op, UCHAR query, const UCHAR *reply) {}
void Ps2DosReport(const UCHAR *bytes, unsigned count) {}
void Ps2DosElanIdentify(PS2PAD *pad) {}
void Ps2DosAlpsIdentify(UCHAR version, const UCHAR *e6, const UCHAR *e7, const UCHAR *ec) {}
void Ps2DosReleaseEngine(PS2PAD *pad) {}
void Ps2DosCancelTap(PS2PAD *pad) {}
void Ps2DosAlpsRelative(PS2PAD *pad, const UCHAR *bytes, LONG dx, LONG dy, BOOLEAN buttons) {}
void Ps2DosSynIdentify(ULONG ident) {}
void Ps2DosSynQuery(UCHAR query, const UCHAR *reply) {}
void Ps2DosSynEvidence(PS2PAD *pad) {}
void Ps2DosSynRefused(const PS2PAD *pad) {}
void Ps2DosSynRange(const PS2PAD *pad) {}
void Ps2DosSynMode(UCHAR mode) {}
void Ps2DosFrame(PS2PAD *pad, const PTP_TOUCH *touches, ULONG count, UCHAR buttons) {}
void Ps2DosStick(PS2PAD *pad, LONG dx, LONG dy, UCHAR buttons) {}
UCHAR Ps2DosStickState(const PS2PAD *pad) { return 0; }
BOOLEAN Ps2DosBusy(const PS2PAD *pad) { return FALSE; }

wh_s32 wh_ps2_bind_engine(PS2PAD *pad, wh_u32 flags) { return WH_NO_TARGET; }

int ksnprintf(char *buffer, wh_u32 size, const char *format, ...)
{
    if (size) buffer[0] = 0;
    return 0;
}

int main(void)
{
    static PS2PAD pad;
    Ps2PadTickAt(&pad, 0);
    return 0;
}
