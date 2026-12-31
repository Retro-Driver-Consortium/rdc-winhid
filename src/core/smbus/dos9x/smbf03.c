/* SPDX-License-Identifier: GPL-2.0-only */
/* The stick behind RMI4 F03 for RDCHID.VXD (record 0027, section 10). The
 * three-byte packet is the PS/2 standard one, as smbtpdec.c reads it. No
 * platform code: the registers and the wait come from smbtp.c. */
#include "smbf03.h"
#ifdef HID_LIVE
#include "core.h"
#include "vxdlive.h"
struct rdch_live_data SmbF03Live;
#endif

extern TP_SETTINGS ps2tp_stick_cfg;    /* ps2tp.c */

/* A TrackPoint command was interrupted: no byte goes to the stick again while
 * the VxD stays loaded, which is until the next start of Windows. */
static wh_u8 F03Quiet;

void SmbF03Reset(SMBF03 *S, SMBF03_OUT Out)
{
    wh_u8 *p = (wh_u8 *)S;
    wh_u32 i;

    for (i = 0; i < sizeof(*S); i++) p[i] = 0;
    S->Out = Out;
}

int SmbF03Ask(SMBF03 *S)
{
    if (!S->Present || S->Due || !RmiF03Ask(&S->Port)) return 0;
    S->N = 0;                           /* a half packet this old has lost its rest */
    return 1;
}

static void LetGo(SMBF03 *S)
{
    wh_u8 had = S->StickButtons;

    S->Kept = 0;
    S->PacketButtons = 0;
    S->Held = S->Keys;          /* a lost release is no activity */
    S->Moved = 0;
    /* what the pad's GPIOs still read down; the middle one only where it is a plain button */
    S->StickButtons = (wh_u8)(S->Keys & (S->NoScroll ? 7 : 3));
    /* a lost release is not a middle click; a wired middle button that is still down
       keeps its hold and gives none when it goes up */
    if (S->Keys & 4) S->Scroll.Scrolled = 1;
    else S->Scroll.Held = 0;
    if (had != S->StickButtons && S->Out) S->Out(0, 0, 0, 0, S->StickButtons | S->PadButtons);
}

static void Release(SMBF03 *S)
{
    S->N = 0;
    LetGo(S);
}

/* A release may be gone: the stick is asked what is down. */
static void Doubtful(SMBF03 *S)
{
    if (S->PacketButtons && RmiF03Hold(&S->Port, S->Kept)) S->Kept = 1;
    else LetGo(S);
}

/* Bytes are gone. */
void SmbF03Lost(SMBF03 *S)
{
    RmiF03Lost(&S->Port);
    S->N = 0;
    Doubtful(S);
}

void SmbF03Found(SMBF03 *S, wh_u16 Query, wh_u16 Data, wh_u32 Irq)
{
    Release(S);
    S->Query = Query;
    S->Data = Data;
    S->Irq = Irq;
    S->Present = 1;
    S->Due = 1;
    S->Port.State = RMIF03_CLOSED;
}

int SmbF03Due(const SMBF03 *S) { return S->Due; }

wh_u32 SmbF03Setup(SMBF03 *S, const RMIF03_BUS *Bus)
{
    RMIF03_WORD word = S->Port.Word;
    int opened;

    S->Due = 0;
    Release(S);
    S->Stick.Variant = 0;
    opened = RmiF03Init(&S->Port, Bus, S->Query, S->Data, F03Quiet) == 0;
    S->Port.Word = word;
    if (!opened || RmiF03Take(&S->Port, 0, 0) != 0) return 0;
    (void)RmiF03Configure(&S->Port, &S->Stick, &ps2tp_stick_cfg);
    if (RmiF03Quiet(&S->Port)) F03Quiet = 1;
    if (!RmiF03Streaming(&S->Port)) return 0;
    return S->Irq;
}

wh_u8 SmbF03Read(const SMBF03 *S, wh_u16 *Address)
{
    if (!S->Present || S->Due || !RmiF03Streaming(&S->Port)) return 0;
    *Address = (wh_u16)(S->Data + RMIF03_OB_OFFSET);
    return S->Port.ObLength;
}

static void Stick(SMBF03 *S, long Dx, long Dy, wh_u8 Buttons)
{
    int wheel = 0, click = 0;

    /* never in the middle of a hold, and before the press that begins one */
    if (S->NextNoScroll && !(S->Held & 4)) {
        S->NoScroll = (wh_u8)(S->NextNoScroll - 1);
        S->NextNoScroll = 0;
    }
    S->PacketButtons = Buttons;
    Buttons |= S->Keys;
#ifdef HID_LIVE
    if (RDCH_LIVE_ON(&rdch_live))
        rdch_live_pointer(&rdch_live, &SmbF03Live, plat_ms(), Buttons, Dx, Dy, 0, 0);
#endif
    if (Dx || Dy || Buttons != S->Held) S->Moved = 1;
    S->Held = Buttons;
    /* without a streaming stick there is no motion to scroll with */
    if (!S->NoScroll && S->Irq && RmiF03Streaming(&S->Port)) {
        wheel = StickScrollStep(&S->Scroll, Buttons & 4, &Dx, &Dy, &click);
        Buttons &= 3;
        if (click) S->Out(0, 0, 0, 0, S->PadButtons | Buttons | 4);
    }
    if (!Dx && !Dy && !wheel && !click && Buttons == S->StickButtons) return;
    S->StickButtons = Buttons;
    S->Out((int)Dx, (int)Dy, wheel, 0, S->PadButtons | Buttons);
}

/* The stick said how its buttons stand: one it calls up lost its release, which is no
 * middle click. */
static void Level(SMBF03 *S)
{
    wh_u8 level = RmiF03Level(&S->Port);

    if (!(S->PacketButtons & ~level)) return;
    S->PacketButtons &= level;
    if (!((S->PacketButtons | S->Keys) & 4)) S->Scroll.Held = 0;
    Stick(S, 0, 0, S->PacketButtons);
}

int SmbF03Activity(SMBF03 *S)
{
    int active = S->Moved || S->Held;

    S->Moved = 0;
    return active;
}

void SmbF03Feed(SMBF03 *S, const wh_u8 *Obs, wh_u32 Length)
{
    wh_u8 bytes[RMIF03_STREAM_MAX];
    wh_u32 wire = S->Port.WireErrors;
    wh_u8 told = S->Port.Told;
    int n, i;

    if (!S->Present) return;
    n = RmiF03Attention(&S->Port, Obs, Length, bytes, (int)sizeof(bytes));
    if (RmiF03Forget(&S->Port)) S->N = 0;
    if (S->Port.WireErrors != wire) {
        /* A flagged byte is gone, so what is left may splice two packets. A
           reset reply seen among it is still obeyed: one set-up too many
           costs a pause, one too few leaves the stick dead. */
        SmbF03Lost(S);
        n = 0;
    }
    if (S->Port.Told != told && RmiF03ReplayPending(&S->Port)) told = S->Port.Told;
    for (i = 0; i < n; i++) {
        wh_u8 b = bytes[i];

        if (S->Port.Told != told && i == S->Port.ToldAt) {
            told = S->Port.Told;
            Level(S);
        }
        if (!S->N && (!(b & 0x08) || (b & 0xC0))) continue;     /* not a first byte */
        S->Pkt[S->N++] = b;
        if (S->N < 3) continue;
        S->N = 0;
        S->Kept = 0;
        Stick(S, (long)S->Pkt[1] - (S->Pkt[0] & 0x10 ? 256 : 0),
              -((long)S->Pkt[2] - (S->Pkt[0] & 0x20 ? 256 : 0)), (wh_u8)(S->Pkt[0] & 7));
    }
    if (S->Port.Told != told) Level(S);
    if (Obs && Length < S->Port.ObLength) S->N = 0;     /* a short read lost bytes */
    if (RmiF03Ran(&S->Port)) {
        S->N = 0;
        Doubtful(S);
    }
    if (RmiF03ReplayPending(&S->Port)) {                /* the stick reset itself */
        Release(S);
        S->Due = 1;
    }
}

void SmbF03Keys(SMBF03 *S, int Keys)
{
    wh_u8 held = (wh_u8)(S->Keys | Keys);       /* presses at once */

    S->NextKeys = (wh_u8)Keys;
    if (held == S->Keys) return;
    S->Keys = held;
    Stick(S, 0, 0, S->PacketButtons);
}

void SmbF03Settle(SMBF03 *S)
{
    if (S->Kept) {
        if (!S->Port.Doubt) S->Kept = 0;
        else if (!RmiF03Keep(&S->Port)) LetGo(S);
    }
    if (S->NextKeys == S->Keys) return;
    /* half a packet is in: its motion belongs under the held middle button. Not for
       ever: the rest may never come */
    if ((S->N || S->Port.HeldN) && (S->Keys & ~S->NextKeys & 4) && ++S->Waits < 4) return;
    S->Waits = 0;
    S->Keys = S->NextKeys;
    Stick(S, 0, 0, S->PacketButtons);
}

void SmbF03Refresh(SMBF03 *S)
{
    if (S->Keys) Stick(S, 0, 0, S->PacketButtons);
}

void SmbF03Pad(SMBF03 *S, int dx, int dy, int dz, int dw, int Buttons)
{
    S->PadButtons = (wh_u8)Buttons;
    S->Out(dx, dy, dz, dw, Buttons | S->StickButtons);
}
