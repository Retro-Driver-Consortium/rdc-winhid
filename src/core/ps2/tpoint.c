/* SPDX-License-Identifier: GPL-2.0-only */
/* TrackPoint wire protocol follows Linux v6.12 drivers/input/mouse/trackpoint.c
 * and trackpoint.h, with TP_VARIANT_JYT_NDT from Linux commit ce8010f1.
 * Record 0001, sections 19.2 to 19.4, defines probe,
 * settings, safety defaults and pass-through use for this driver; record 0027,
 * section 9, adds the availability table and the button information of
 * trackpoint_detect. Linux's power-on reset and its writing of every value
 * are not taken (record 0001, section 19.3). Nor is its going on after a lost
 * acknowledgement: TpStart first brings the device back between commands.
 */
#include "ps2.h"
#include "tpoint.h"

#define TP_REPLY_MS 50
#define TP_DRAIN_MS 20
#define TP_BAT_MS   2500
#define TP_BAT_ID_MS 200

/* The command under way, for Settle when it fails. */
typedef struct _TP_STEP {
    wh_u8 Op;        /* 0: a register read */
    wh_u8 Location;
    wh_u8 Value;
    wh_u8 Last;      /* only the final byte went unacknowledged: the command
                      * was sent whole and may have taken effect */
    wh_u8 Written;   /* a write went out and was acknowledged */
} TP_STEP;

static const char * const VariantNames[] = {
    "IBM", "ALPS", "ELAN", "NXP", "JYT Synaptics", "Synaptics", "JYT NDT"
};

static wh_u8 ValidVariant(int Variant)
{
    return (wh_u8)(Variant >= TP_VARIANT_IBM && Variant <= TP_VARIANT_JYT_NDT);
}

const PS2PAD_IO *TpSelectIo(TP_FRAMING Framing, const PS2PAD_IO *Direct,
                          const PS2PAD_IO *PassThrough)
{
    switch (Framing) {
    case TP_DIRECT:
        return Direct;
    case TP_SYNAPTICS_PASS:
    case TP_ALPS_V2_PASS:
        return PassThrough;
    default:
        return NULL;
    }
}

wh_u8 TpDetect(const PS2PAD_IO *Io, TP_INFO *Info)
{
    int variant, firmware;

    Info->Variant = 0;
    Info->Firmware = 0;
    Info->Buttons = TP_BUTTONS_DEFAULT;
    Info->Start = 0;
    Info->Applied = 0;
    Info->Uncertain = 0;
    /* trackpoint_start_protocol: ACK to E1, then variant and firmware. */
    if (!Io || !Io->Send(Io->Ctx, TP_READ_ID)) return 0;
    variant = Io->Read(Io->Ctx, TP_REPLY_MS);
    if (variant < 0) return 0;
    firmware = Io->Read(Io->Ctx, TP_REPLY_MS);
    if (!ValidVariant(variant) || firmware < 0) return 0;

    Info->Variant = (wh_u8)variant;
    Info->Firmware = (wh_u8)firmware;
    return Info->Variant;
}

wh_u8 TpDetectRoute(TP_FRAMING Framing, const PS2PAD_IO *Direct,
                    const PS2PAD_IO *PassThrough, wh_u8 MouseId, TP_INFO *Info)
{
    const PS2PAD_IO *io = TpSelectIo(Framing, Direct, PassThrough);

    if (Framing == TP_DIRECT && MouseId != 0) io = NULL;
    return TpDetect(io, Info);
}

wh_u8 TpReadReg(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 *Value)
{
    int byte;

    if (!Io) return FALSE;
    /* trackpoint_read sends the location directly after E2. */
    if (!Io->Send(Io->Ctx, TP_COMMAND) || !Io->Send(Io->Ctx, Location)) return FALSE;
    byte = Io->Read(Io->Ctx, TP_REPLY_MS);
    if (byte < 0) return FALSE;
    *Value = (wh_u8)byte;
    return TRUE;
}

static void Begin(TP_STEP *Step, wh_u8 Op, wh_u8 Location, wh_u8 Value)
{
    Step->Op = Op;
    Step->Location = Location;
    Step->Value = Value;
    Step->Last = Step->Written = FALSE;
}

static wh_u8 CommandStep(const PS2PAD_IO *Io, wh_u8 Op, wh_u8 Location, wh_u8 Value, TP_STEP *Step)
{
    Begin(Step, Op, Location, Value);
    if (!Io->Send(Io->Ctx, TP_COMMAND) || !Io->Send(Io->Ctx, Op) ||
        !Io->Send(Io->Ctx, Location)) return FALSE;
    if (Io->Send(Io->Ctx, Value)) {
        Step->Written = TRUE;
        return TRUE;
    }
    Step->Last = TRUE;
    return FALSE;
}

static wh_u8 Command(const PS2PAD_IO *Io, wh_u8 Op, wh_u8 Location, wh_u8 Value)
{
    TP_STEP step;

    return CommandStep(Io, Op, Location, Value, &step);
}

wh_u8 TpWriteReg(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Value)
{
    if (!Io) return FALSE;
    /* trackpoint_write: E2, 81, location, value. */
    return Command(Io, TP_WRITE_MEM, Location, Value);
}

static wh_u8 ToggleStep(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Mask, TP_STEP *Step)
{
    /* trackpoint_toggle_bit restricts the location before sending E2. */
    if (Location < TP_TOGGLE_FIRST || Location > TP_TOGGLE_LAST) return FALSE;
    return CommandStep(Io, TP_TOGGLE, Location, Mask, Step);
}

wh_u8 TpToggleBit(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Mask)
{
    TP_STEP step;

    if (!Io) return FALSE;
    return ToggleStep(Io, Location, Mask, &step);
}

static wh_u8 SetBit(const PS2PAD_IO *Io, wh_u8 Location, wh_u8 Mask, wh_u8 Value, TP_STEP *Step)
{
    wh_u8 current;

    Begin(Step, 0, Location, 0);
    /* Read the device each time so repeated applies also work after a reset. */
    if (!TpReadReg(Io, Location, &current)) return FALSE;
    if (!!(current & Mask) == !!Value) return TRUE;
    return ToggleStep(Io, Location, Mask, Step);
}

static wh_u8 Safety(const PS2PAD_IO *Io, wh_u8 Variant, TP_STEP *Step)
{
    if (Variant != TP_VARIANT_IBM) return TRUE;
    if (!Io) return FALSE;
    /* Warm boots can leave bits set that interfere with packet decoding.
     * TpStart runs this after each detection and each reset.
     */
    return (wh_u8)(SetBit(Io, TP_TOGGLE_TWO_HAND, TP_MASK_TWO_HAND, TP_DEF_TWO_HAND, Step) &&
                     SetBit(Io, TP_TOGGLE_SOURCE_TAG, TP_MASK_SOURCE_TAG, TP_DEF_SOURCE_TAG, Step) &&
                     SetBit(Io, TP_TOGGLE_MIDDLE_DISABLE, TP_MASK_MIDDLE_DISABLE,
                            TP_DEF_MIDDLE_DISABLE, Step));
}

wh_u8 TpSafetyDefaults(const PS2PAD_IO *Io, wh_u8 Variant)
{
    TP_STEP step;

    return Safety(Io, Variant, &step);
}

typedef struct _TP_REGISTER {
    wh_u8 Location;
    wh_u8 Mask;  /* zero for a full-byte setting */
} TP_REGISTER;

/* In TP_SETTING order. Source tags are reserved for the safety step. */
static const TP_REGISTER Registers[TP_SETTING_COUNT] = {
    { TP_REG_SENSITIVITY, 0 },
    { TP_REG_INERTIA, 0 },
    { TP_REG_SPEED, 0 },
    { TP_REG_REACH, 0 },
    { TP_REG_DRAG_HYST, 0 },
    { TP_REG_MIN_DRAG, 0 },
    { TP_REG_THRESHOLD, 0 },
    { TP_REG_UP_THRESHOLD, 0 },
    { TP_REG_PRESS_SHARPNESS, 0 },
    { TP_REG_JENKS, 0 },
    { TP_REG_DRIFT_TIME, 0 },
    { TP_TOGGLE_PRESS_SELECT, TP_MASK_PRESS_SELECT },
    { TP_TOGGLE_MIDDLE_DISABLE, TP_MASK_MIDDLE_DISABLE },
    { TP_TOGGLE_EXTERNAL_DISABLE, TP_MASK_EXTERNAL_DISABLE },
    { TP_TOGGLE_TWO_HAND, TP_MASK_TWO_HAND },
    { TP_TOGGLE_SKIP_BACK, TP_MASK_SKIP_BACK }
};

wh_u8 TpAvailable(wh_u8 Variant, unsigned Setting)
{
    if (!ValidVariant(Variant) || Setting >= TP_SETTING_COUNT) return FALSE;
    return (wh_u8)(Variant == TP_VARIANT_IBM || Setting == TP_SET_SENSITIVITY ||
                   Setting == TP_SET_PRESS_SELECT);
}

void TpSetting(TP_SETTINGS *Settings, unsigned Setting, wh_u32 Value, wh_u8 Inverted)
{
    if (Setting >= TP_SETTING_COUNT || Value > (Registers[Setting].Mask ? 1UL : 0xFFUL)) return;
    if (Registers[Setting].Mask && Inverted) Value = !Value;
    Settings->Present |= TP_PRESENT(Setting);
    Settings->Value[Setting] = (wh_u8)Value;
}

/* The Stick rows of src/include/rdchset.tsv, in setting order.
 * StickMiddleButton and StickExtDevice name the enable; their toggles
 * disable. */
static const struct {
    const char *Name;
    wh_u8 Inverted;
} HostNames[TP_SETTING_COUNT] = {
    { "StickSensitivity", 0 },
    { "StickInertia", 0 },
    { "StickSpeed", 0 },
    { "StickReach", 0 },
    { "StickDragHyst", 0 },
    { "StickMinDrag", 0 },
    { "StickThresh", 0 },
    { "StickUpThresh", 0 },
    { "StickZTime", 0 },
    { "StickJenks", 0 },
    { "StickDriftTime", 0 },
    { "StickPressSelect", 0 },
    { "StickMiddleButton", 1 },
    { "StickExtDevice", 1 },
    { "StickTwoHand", 0 },
    { "StickSkipBack", 0 }
};

void TpHostSettings(TP_SETTINGS *Settings, TP_GET_CONFIG Get, void *Ctx)
{
    unsigned i;

    Settings->Present = 0;
    for (i = 0; i < TP_SETTING_COUNT; ++i) {
        Settings->Value[i] = 0;
        TpSetting(Settings, i, Get(Ctx, HostNames[i].Name, TP_NOT_SET), HostNames[i].Inverted);
    }
}

/* The DOS core has no settings reader and every caller there passes none
 * present, so its resident code leaves the register writes out. */
#ifdef RDCH_DOS_RESIDENT
#define TP_HAS_SETTINGS 0
#else
#define TP_HAS_SETTINGS 1
#endif

/* TpApply, counting the confirmed writes before the first failure and
 * naming (setting + 1) a write whose last acknowledgement was lost. */
static wh_u8 Apply(const PS2PAD_IO *Io, wh_u8 Variant, const TP_SETTINGS *Settings,
                   wh_u8 *Applied, wh_u8 *Uncertain, TP_STEP *Step)
{
    unsigned i;

    *Applied = 0;
    *Uncertain = 0;
    if (!Io || !ValidVariant(Variant)) return FALSE;
    for (i = 0; i < TP_SETTING_COUNT; ++i) {
        const TP_REGISTER *reg = &Registers[i];
        wh_u8 ok;

        if (!(Settings->Present & TP_PRESENT(i)) || !TpAvailable(Variant, i)) continue;
        if (reg->Mask) {
            ok = SetBit(Io, reg->Location, reg->Mask, Settings->Value[i], Step);
        } else {
            ok = CommandStep(Io, TP_WRITE_MEM, reg->Location, Settings->Value[i], Step);
        }
        if (!ok) {
            if (Step->Last) *Uncertain = (wh_u8)(i + 1);
            return FALSE;
        }
        if (Step->Written) ++*Applied;
    }
    return TRUE;
}

wh_u8 TpApplyReport(const PS2PAD_IO *Io, wh_u8 Variant, const TP_SETTINGS *Settings,
                    wh_u8 *Applied, wh_u8 *Uncertain)
{
    TP_STEP step;

    return Apply(Io, Variant, Settings, Applied, Uncertain, &step);
}

wh_u8 TpApply(const PS2PAD_IO *Io, wh_u8 Variant, const TP_SETTINGS *Settings)
{
    TP_STEP step;
    wh_u8 applied, uncertain;

    return Apply(Io, Variant, Settings, &applied, &uncertain, &step);
}

/* FALSE: the query failed part way. */
static wh_u8 Buttons(const PS2PAD_IO *Io, TP_INFO *Info)
{
    wh_u8 buttons = 0;

    Info->Buttons = TP_BUTTONS_DEFAULT;
    Info->Start &= (wh_u8)~TP_START_BUTTONS_READ;
    /* Newer variants do not support the extended button query. */
    if (Info->Variant != TP_VARIANT_IBM) return TRUE;
    if (!TpReadReg(Io, TP_EXT_BTN, &buttons)) return FALSE;
    if (!buttons) return TRUE;
    Info->Buttons = buttons;
    Info->Start |= TP_START_BUTTONS_READ;
    return TRUE;
}

void TpReadButtons(const PS2PAD_IO *Io, TP_INFO *Info)
{
    (void)Buttons(Io, Info);
}

wh_u8 TpHasMiddle(const TP_INFO *Info)
{
    return (wh_u8)((Info->Buttons & 0x0F) >= 3);
}

/* The failed byte may or may not have arrived, so the device is between
 * commands or waits for one of the arguments. Each byte sent here is harmless
 * in every place it can land in. Below E0 there is no PS/2 command: between
 * commands such a byte is refused. A value of E0 or more would be one, so DF
 * ends that write and the second attempt corrects it. */
static void Settle(const PS2PAD_IO *Io, const TP_STEP *Step)
{
#if TP_HAS_SETTINGS
    wh_u8 value = (wh_u8)(Step->Value < 0xE0 ? Step->Value : 0xDF);
#endif
    unsigned n;

#if TP_HAS_SETTINGS
    if (Step->Op == TP_WRITE_MEM) {
        /* The location first: as an operation it is a read, as the location it
         * is right, and as the value it goes into the same register. Which of
         * these it was cannot be told, so the value and then the whole write
         * follow, whatever is acknowledged; only the value is left after that. */
        if (!Step->Last) {
            wh_u8 command, write;

            (void)Io->Send(Io->Ctx, Step->Location);
            (void)Io->Send(Io->Ctx, value);
            command = Io->Send(Io->Ctx, TP_COMMAND);
            write = Io->Send(Io->Ctx, TP_WRITE_MEM);
            (void)Io->Send(Io->Ctx, Step->Location);
            /* With both acknowledged the stick is in a write, so the value
             * that follows is data, whatever it is. */
            if (command && write) value = Step->Value;
        }
        (void)Io->Send(Io->Ctx, value);
    } else
#endif
    {
        /* 0 is a read as an operation and changes nothing as a mask. As a
         * toggle location it may be refused: then the right one ends it. */
        (void)Io->Send(Io->Ctx, 0);
        if (Step->Op == TP_TOGGLE) {
            (void)Io->Send(Io->Ctx, 0);
            (void)Io->Send(Io->Ctx, Step->Location);
            (void)Io->Send(Io->Ctx, 0);
        }
    }
    for (n = 0; n < 8 && Io->Read(Io->Ctx, TP_DRAIN_MS) >= 0; ++n) {
    }
}

/* Only a device between commands answers the read-ID with both bytes, and
 * only one that took FF as a reset sends its self test. FALSE: neither. */
static wh_u8 Recover(const PS2PAD_IO *Io, wh_u8 Variant, const TP_STEP *Step)
{
    Settle(Io, Step);
    if (Io->Send(Io->Ctx, TP_READ_ID) && Io->Read(Io->Ctx, TP_REPLY_MS) == Variant &&
        Io->Read(Io->Ctx, TP_REPLY_MS) >= 0) return TRUE;
    if (!Io->Send(Io->Ctx, 0xFF) || Io->Read(Io->Ctx, TP_BAT_MS) != 0xAA) return FALSE;
    (void)Io->Read(Io->Ctx, TP_BAT_ID_MS);
    return TRUE;
}

wh_u8 TpStart(const PS2PAD_IO *Io, TP_INFO *Info, const TP_SETTINGS *Settings)
{
    TP_STEP step;
    unsigned tries;

    (void)Settings;
    Info->Start = 0;
    Info->Applied = 0;
    Info->Uncertain = 0;
    if (!Io || !ValidVariant(Info->Variant)) {
        Info->Start = TP_START_FAILED;
        return FALSE;
    }
    Begin(&step, 0, TP_EXT_BTN, 0);
    if (!Buttons(Io, Info) && !Recover(Io, Info->Variant, &step)) {
        Info->Start |= TP_START_FAILED | TP_START_LOST;
        return FALSE;
    }
    for (tries = 0; tries < 2; ++tries) {
        if (Safety(Io, Info->Variant, &step)
#if TP_HAS_SETTINGS
            && Apply(Io, Info->Variant, Settings, &Info->Applied, &Info->Uncertain, &step)
#endif
            ) return TRUE;
        if (!Recover(Io, Info->Variant, &step)) {
            Info->Start |= TP_START_LOST;
            break;
        }
    }
    Info->Start |= TP_START_FAILED;
    return FALSE;
}

void TpDescribe(const TP_INFO *Info, char *Buffer, int Size)
{
    if (Size <= 0) return;
    if (!ValidVariant(Info->Variant)) {
        Buffer[0] = 0;
        return;
    }
    UsbFormat(Buffer, Size, "TrackPoint, variant %s, firmware %02x",
              VariantNames[Info->Variant - TP_VARIANT_IBM], (unsigned)Info->Firmware);
}
