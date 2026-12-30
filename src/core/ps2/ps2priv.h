/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Internal interfaces for the split PS/2 pad decoder. */
#ifndef RDC_PS2PRIV_H
#define RDC_PS2PRIV_H

#include "ps2.h"
#include "wh_host.h"
#include "wh_transport.h"

#define BIT(n)          (1UL << (n))
/* Per-build family mask (record 0027 section 2.1). The NT builds turn every
   family on; the DOS and VxD build scripts name each family as 0 or 1 and a
   family they leave unnamed is off. A family that is off is not probed and
   its pad stays a plain mouse. */
#ifdef PS2_DOS9X
#define PS2_FAM_DEFAULT 0
#else
#define PS2_FAM_DEFAULT 1
#endif
#ifndef PS2_FAM_ALPS_V1
#define PS2_FAM_ALPS_V1 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ALPS_V3_V5
#define PS2_FAM_ALPS_V3_V5 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ALPS_V4
#define PS2_FAM_ALPS_V4 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ALPS_V6
#define PS2_FAM_ALPS_V6 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ALPS_V7
#define PS2_FAM_ALPS_V7 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ALPS_V8
#define PS2_FAM_ALPS_V8 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_SYN_OLD
#define PS2_FAM_SYN_OLD PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_ELAN_V1
#define PS2_FAM_ELAN_V1 PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_FOCALTECH
#define PS2_FAM_FOCALTECH PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_CYPRESS
#define PS2_FAM_CYPRESS PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_SENTELIC
#define PS2_FAM_SENTELIC PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_LIFEBOOK
#define PS2_FAM_LIFEBOOK PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_BYD
#define PS2_FAM_BYD PS2_FAM_DEFAULT
#endif
#ifndef PS2_FAM_VMMOUSE
#define PS2_FAM_VMMOUSE PS2_FAM_DEFAULT
#endif
/* Families with their own PS2PAD_* protocol and byte dispatch. */
#define PS2_FAM_OWN_PROTO (PS2_FAM_FOCALTECH || PS2_FAM_CYPRESS || PS2_FAM_SENTELIC || \
                           PS2_FAM_LIFEBOOK || PS2_FAM_BYD || PS2_FAM_VMMOUSE)

/* Recorded sizeof(PS2PAD) limits per build (record 0027 section 3.1): the
   measured size when the family union was added, plus room for the largest
   family's state. A family that needs more raises its limit with the reason. */
/* Measured with the placeholder union (GCC host, flat 32-bit, x64): DOS/9x
   452 bytes; NT with the pinch state of the WDM images, their largest form,
   x86 1292 and x64 1328 bytes; each limit adds 64. The FocalTech finger state
   takes 40 of them. On NT the touch pad engine's state has 48 bytes more since
   it can time a touch by the clock of a USB pad; a PS/2 pad does not use them.
   Its flag for a pad without a Pad Type takes 4 bytes more, 8 on x64. */
#define PS2PAD_SIZE_LIMIT_DOS9X 516
#define PS2PAD_SIZE_LIMIT_NT32  1404
#define PS2PAD_SIZE_LIMIT_NT64  1448
#ifdef PS2_DOS9X
#define PS2PAD_SIZE_LIMIT     PS2PAD_SIZE_LIMIT_DOS9X
#else
#define PS2PAD_SIZE_LIMIT     (sizeof(void *) > 4 ? PS2PAD_SIZE_LIMIT_NT64 : PS2PAD_SIZE_LIMIT_NT32)
#endif

#define PS2_SYN_OLDABS  1               /* Ver of a Synaptics pad with the older format */
#define ALPS_DUALPOINT  0x01
#define ALPS_BUTTONPAD  0x02
#define ALPS_PS2_INTERLEAVED 0x80
#define ALPS_E7_SS5     0x730328UL      /* Linux IS_SS4PLUS_DEV */
/* D-PS-35: opt in only on a model with evidence of sign-set idle axes. */
#define WH_PROFILE_D_PS_35_SIGN_ZERO 0x100

void Ps2Emit(PS2PAD *P, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan);
BOOLEAN Ps2Cmd(const PS2PAD_IO *Io, UCHAR C);
BOOLEAN Ps2Arg(const PS2PAD_IO *Io, UCHAR C, UCHAR A);
BOOLEAN Ps2CommandReply(const PS2PAD_IO *Io, UCHAR C, UCHAR *R, int N, UCHAR *Missing);
BOOLEAN Ps2ReadReply(PS2PAD *P, const PS2PAD_IO *Io, UCHAR C, UCHAR *R, int N);
BOOLEAN Ps2ReadStatus(PS2PAD *P, const PS2PAD_IO *Io, UCHAR *R);
ULONG Ps2ProbeTimeMs(void);
BOOLEAN Ps2ProbeReset(PS2PAD *P, const PS2PAD_IO *Io);
BOOLEAN Ps2Sliced(const PS2PAD_IO *Io, UCHAR C);
ULONG Ps2Be3(const UCHAR *R);
void Ps2PadName(PS2PAD *P, const char *S);
void Ps2Stick(PS2PAD *P, UCHAR Buttons, LONG Dx, LONG Dy);
#define PS2_STICK_FLAGS_VALID(b) (((b) & 0xC8) == 0x08)
void Ps2StickPacket(PS2PAD *P, UCHAR B0, UCHAR Bx, UCHAR By);
UCHAR Ps2StickState(const PS2PAD *P);
void Ps2StickButtons(PS2PAD *P, UCHAR B);
void Ps2Frame(PS2PAD *P, PTP_TOUCH *T, ULONG N, ULONG Have, UCHAR Buttons);
void Ps2PadStart(PS2PAD *P, ULONG Flags, PTP_OUT Out, void *Ctx);
int Ps2Synaptics(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
BOOLEAN Ps2SynValid(const PS2PAD *P, int I);
void Ps2SynPacket(PS2PAD *P);
#ifndef PS2_DOS9X
void Ps2SynGuestResult(PS2PAD *P, wh_s32 status);
#endif
int Ps2Elantech(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
BOOLEAN Ps2ElanPacket(PS2PAD *P);
BOOLEAN Ps2ElanWrite(const PS2PAD *P, const PS2PAD_IO *Io, UCHAR Reg, UCHAR Val);
int Ps2Alps(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
BOOLEAN Ps2AlpsRpt(PS2PAD *P, const PS2PAD_IO *Io, UCHAR Init, UCHAR Rep, UCHAR *R);
#ifdef PS2_DOS9X
BOOLEAN Ps2AlpsV2Guest(const PS2PAD *P);
#endif
BOOLEAN Ps2AlpsV2Pass(const PS2PAD_IO *Io, UCHAR Scale);
BOOLEAN Ps2AlpsEnter(PS2PAD *P, const PS2PAD_IO *Io);
BOOLEAN Ps2AlpsExit(PS2PAD *P, const PS2PAD_IO *Io);
int Ps2AlpsReadReg(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr);
BOOLEAN Ps2AlpsNibble(PS2PAD *P, const PS2PAD_IO *Io, int N);
BOOLEAN Ps2AlpsWriteCur(PS2PAD *P, const PS2PAD_IO *Io, int Val);
BOOLEAN Ps2AlpsWriteReg(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr, int Val);
BOOLEAN Ps2AlpsModify(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Addr, int Set, int Clear);
/* v3 treats this as no stick (D-PS-32); v7 refuses the pad (D-PS-33). */
#define ALPS_STICK_UNREAD (-2)
int Ps2AlpsStickPresent(PS2PAD *P, const PS2PAD_IO *Io, wh_u16 Base);
BOOLEAN Ps2AlpsV3Mode(PS2PAD *P, const PS2PAD_IO *Io);
void Ps2AlpsV2(PS2PAD *P);
void Ps2AlpsFrame(PS2PAD *P, PTP_TOUCH *T, UCHAR Buttons, UCHAR Extra, SHORT Wheel);
void Ps2AlpsV3V5(PS2PAD *P);
/* decoded fields of the bitmap generations (Linux struct alps_fields) */
typedef struct _ALPS_F {
    ULONG   XMap, YMap;
    int     Fingers, Pressure;
    LONG    StX, StY, MtX[2], MtY[2];
    UCHAR   FirstMp, IsMp, Buttons, Ts;
} ALPS_F;
int Ps2AlpsBitmap(PS2PAD *P, ALPS_F *F);
void Ps2AlpsV7(PS2PAD *P);

/* Record 0027 family entry points. A probe returns PS2PAD_* (PS2PAD_NONE:
   not this family, the device left so that the next probe can start); a
   byte function frames one byte of its family's stream at time Now; a lost
   function clears every pairing state the family keeps. */
#if PS2_FAM_ALPS_V1
void Ps2AlpsV1(PS2PAD *P);
#endif
#if PS2_FAM_ALPS_V4
BOOLEAN Ps2AlpsV4Setup(PS2PAD *P, const PS2PAD_IO *Io);
void Ps2AlpsV4(PS2PAD *P);
void Ps2AlpsV4Lost(PS2PAD *P);
#endif
#if PS2_FAM_ALPS_V6
BOOLEAN Ps2AlpsV6Setup(PS2PAD *P, const PS2PAD_IO *Io);
void Ps2AlpsV6(PS2PAD *P);
#endif
#if PS2_FAM_ALPS_V8
BOOLEAN Ps2AlpsV8Setup(PS2PAD *P, const PS2PAD_IO *Io);
void Ps2AlpsV8(PS2PAD *P);
#endif
#if PS2_FAM_SYN_OLD
BOOLEAN Ps2SynOldSetup(PS2PAD *P, const PS2PAD_IO *Io);
BOOLEAN Ps2SynOldValid(const PS2PAD *P, int I);
void Ps2SynOldPacket(PS2PAD *P);
#endif
#if PS2_FAM_ELAN_V1
BOOLEAN Ps2ElanV1Setup(PS2PAD *P, const PS2PAD_IO *Io);
BOOLEAN Ps2ElanV1Packet(PS2PAD *P);
#endif
/* FocalTech claim by PnP id (section 3.2), read by Ps2PadGate alone: a listed
   pad gets no other extension probe, whether or not its family is on. */
BOOLEAN Ps2FocalTechListed(const WH_PS2_IDENTITY *Id);
/* PS2_GATE_* for a device of this identity. */
UCHAR Ps2GateOf(const WH_PS2_IDENTITY *Id);
/* Text holds Part somewhere, as Linux's DMI_MATCH compares. */
BOOLEAN Ps2TextHolds(const char *Text, const char *Part);
/* Lifebook claim by system identity (section 6.4), whether or not its family
   is on; an identified system gets no other extension probe. */
BOOLEAN Ps2LifebookListed(const WH_PS2_IDENTITY *Id);
#if PS2_FAM_FOCALTECH
int Ps2FocalTech(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
void Ps2FocalTechByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2FocalTechLost(PS2PAD *P);
#endif
#if PS2_FAM_LIFEBOOK
int Ps2Lifebook(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, const WH_PS2_IDENTITY *Id);
void Ps2LifebookByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2LifebookLost(PS2PAD *P);
#endif
#if PS2_FAM_VMMOUSE
int Ps2Vmmouse(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx, const WH_PS2_IDENTITY *Id);
void Ps2VmmouseByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2VmmouseLost(PS2PAD *P);
void Ps2VmmouseService(PS2PAD *P);
void Ps2VmmouseStop(PS2PAD *P);
#endif
/* The system strings that name a VMware machine; built whatever the family mask. */
BOOLEAN Ps2VmwareListed(const WH_PS2_IDENTITY *Id);
#if PS2_FAM_CYPRESS
int Ps2Cypress(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
void Ps2CypressByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2CypressLost(PS2PAD *P);
#endif
int Ps2Byd(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
#if PS2_FAM_BYD
void Ps2BydTick(PS2PAD *P, ULONG Now);
void Ps2BydByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2BydLost(PS2PAD *P);
#endif
#if PS2_FAM_SENTELIC
int Ps2Sentelic(PS2PAD *P, const PS2PAD_IO *Io, PTP_OUT Out, void *Ctx);
void Ps2SentelicByte(PS2PAD *P, UCHAR B, ULONG Now);
void Ps2SentelicLost(PS2PAD *P);
#endif

void Ps2EngineFrame(PS2PAD *P, const PTP_TOUCH *T, ULONG N, UCHAR Buttons);
#ifdef PS2_DOS9X
/* S1 preserves DOS/9x packet semantics until the corresponding rows land. */
void Ps2DosQuery(UCHAR Op, UCHAR Query, const UCHAR *Reply);
void Ps2DosReport(const UCHAR *Bytes, unsigned Count);
void Ps2DosElanIdentify(PS2PAD *P);
void Ps2DosAlpsIdentify(UCHAR Ver, const UCHAR *E6, const UCHAR *E7, const UCHAR *Ec);
void Ps2DosReleaseEngine(PS2PAD *P);
BOOLEAN Ps2PadFlushDue(const PS2PAD *P, ULONG now);
void Ps2DosAlpsRelative(PS2PAD *P, const UCHAR *Bytes, LONG Dx, LONG Dy, BOOLEAN Buttons);
void Ps2DosSynIdentify(ULONG Ident);
void Ps2DosSynQuery(UCHAR Query, const UCHAR *Reply);
void Ps2DosSynEvidence(PS2PAD *P);
void Ps2DosSynRefused(const PS2PAD *P);
void Ps2DosSynRange(const PS2PAD *P);
void Ps2DosSynMode(UCHAR Mode);
void Ps2DosFrame(PS2PAD *P, const PTP_TOUCH *T, ULONG N, UCHAR Buttons);
void Ps2DosStick(PS2PAD *P, LONG Dx, LONG Dy, UCHAR Buttons);
UCHAR Ps2DosStickState(const PS2PAD *P);
void Ps2DosStickSeen(void);
BOOLEAN Ps2DosBusy(const PS2PAD *P);
void Ps2DosCancelTap(PS2PAD *P);
#endif

#endif
