/* SPDX-License-Identifier: GPL-2.0-only */
/* TrackPoint set-up fixtures. The wire follows Linux v6.12
 * drivers/input/mouse/trackpoint.c and trackpoint.h (trackpoint_detect's
 * button information, trackpoint_is_attr_available); the write rule is
 * record 0001, section 19.3, as record 0027, section 9 keeps it: no
 * power-on reset, the IBM safety step, then only the settings the user set.
 * They are kept apart from ttpoint.c so that the frozen trace corpus of
 * that fixture stays as captured.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../ps2.h"
#include "../tpoint.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

enum phase { IDLE, COMMAND, WRITE_LOC, WRITE_VALUE, TOGGLE_LOC, TOGGLE_MASK };

typedef struct _MODEL {
    UCHAR Reg[256], Trace[256], Response[16], Id, Location;
    unsigned Sent, Ready, Next, RejectAt, Writes, Resets;
    unsigned LoseAt;        /* this byte arrives and its acknowledgement does not */
    unsigned LoseFrom;      /* as LoseAt, and every byte behind it */
    unsigned PortResets;    /* FF between commands */
    unsigned Orders;        /* other PS/2 commands between commands */
    BOOLEAN AnyToggle;      /* a stick that takes every toggle location */
    BOOLEAN Mute;           /* no read-ID until a reset */
    BOOLEAN DeadBat;        /* a reset without its self test */
    BOOLEAN RefuseButtons;
    BOOLEAN LoseLocation;   /* every location byte of a write arrives, its acknowledgement does not */
    enum phase Phase;
} MODEL;

static const UCHAR PowerOn[][2] = {
    { 0x4A, 0x80 }, { 0x4D, 0x06 }, { 0x60, 0x61 }, { 0x57, 0x0A }, { 0x58, 0xFF },
    { 0x59, 0x14 }, { 0x5C, 0x08 }, { 0x5A, 0xFF }, { 0x5E, 0x26 }, { 0x5D, 0x87 },
    { 0x5F, 0x05 }
};

static void Reset(MODEL *M, UCHAR Id)
{
    unsigned i;

    memset(M, 0, sizeof(*M));
    M->Id = Id;
    for (i = 0; i < COUNT(PowerOn); ++i) M->Reg[PowerOn[i][0]] = PowerOn[i][1];
    M->Reg[TP_EXT_BTN] = 0x33;
}

/* A warm-booted stick: values and toggles left by an earlier owner. */
static void Dirty(MODEL *M)
{
    M->Reg[0x4A] = 0x42;
    M->Reg[0x60] = 0x10;
    M->Reg[0x2C] = 0x01;
    M->Reg[0x20] = 0x80;
    M->Reg[0x23] = 0x03;
    M->Reg[0x2D] = 0x09;
}

/* behind the replies nobody has read yet, as in the controller */
static void Answer(MODEL *M, unsigned Count, UCHAR First, UCHAR Second)
{
    if (M->Next == M->Ready) M->Next = M->Ready = 0;
    if (Count > 0 && M->Ready < COUNT(M->Response)) M->Response[M->Ready++] = First;
    if (Count > 1 && M->Ready < COUNT(M->Response)) M->Response[M->Ready++] = Second;
}

static BOOLEAN Take(MODEL *m, UCHAR Byte)
{
    switch (m->Phase) {
    case IDLE:
        if (Byte == 0xE1 && !m->Mute) {
            Answer(m, 2, m->Id, 0x0E);
            return TRUE;
        }
        if (Byte == 0xFF) {
            ++m->PortResets;
            m->Mute = FALSE;
            Answer(m, m->DeadBat ? 0 : 2, 0xAA, 0x00);
            return TRUE;
        }
        if (Byte > 0xE2) ++m->Orders;
        if (Byte != 0xE2) return FALSE;
        m->Phase = COMMAND;
        break;
    case COMMAND:
        m->Phase = IDLE;
        if (Byte == 0x81) {
            m->Phase = WRITE_LOC;
        } else if (Byte == 0x47) {
            m->Phase = TOGGLE_LOC;
        } else if (Byte == 0x7F) {
            /* the power-on reset that record 0001, section 19.3 rules out: counted */
            ++m->Resets;
            Answer(m, 2, 0xAA, 0x00);
        } else if (Byte == TP_EXT_BTN && m->RefuseButtons) {
            return FALSE;
        } else {
            Answer(m, 1, m->Reg[Byte], 0);
        }
        break;
    case WRITE_LOC:
    case TOGGLE_LOC:
        if (m->Phase == TOGGLE_LOC && !m->AnyToggle && (Byte < 0x20 || Byte > 0x2E)) return FALSE;
        m->Location = Byte;
        m->Phase = m->Phase == WRITE_LOC ? WRITE_VALUE : TOGGLE_MASK;
        break;
    case WRITE_VALUE:
        m->Reg[m->Location] = Byte;
        ++m->Writes;
        m->Phase = IDLE;
        break;
    case TOGGLE_MASK:
        m->Reg[m->Location] ^= Byte;
        ++m->Writes;
        m->Phase = IDLE;
        break;
    }
    return TRUE;
}

static BOOLEAN Send(void *Ctx, UCHAR Byte)
{
    MODEL *m = (MODEL *)Ctx;
    BOOLEAN taken, location;

    if (m->Sent == COUNT(m->Trace)) return FALSE;
    m->Trace[m->Sent++] = Byte;
    if (m->Sent == m->RejectAt) return FALSE;
    location = m->Phase == WRITE_LOC;
    taken = Take(m, Byte);
    if (location && m->LoseLocation) return FALSE;
    if (m->Sent == m->LoseAt || (m->LoseFrom && m->Sent >= m->LoseFrom)) return FALSE;
    return taken;
}

static int Read(void *Ctx, ULONG Ms)
{
    MODEL *m = (MODEL *)Ctx;

    (void)Ms;
    if (m->Next == m->Ready) return -1;
    return m->Response[m->Next++];
}

int UsbFormat(char *Buf, int Size, const char *Fmt, ...)
{
    va_list ap;
    int n;

    if (Size <= 0) return 0;
    va_start(ap, Fmt);
    n = _vsnprintf(Buf, Size, Fmt, ap);
    va_end(ap);
    if (n < 0 || n >= Size) n = Size - 1;
    Buf[n] = 0;
    return n;
}

static unsigned Checks, Failures;

static void Check(int Result, const char *Name)
{
    ++Checks;
    if (!Result) {
        ++Failures;
        printf("FAIL %s\n", Name);
    }
}

#define TRACE(model, bytes) \
    ((model).Sent == sizeof(bytes) && !memcmp((model).Trace, (bytes), sizeof(bytes)))

static void Setup(MODEL *M, PS2PAD_IO *Io, TP_INFO *Info, TP_SETTINGS *S, UCHAR Variant)
{
    Reset(M, Variant);
    Io->Ctx = M;
    Io->Send = Send;
    Io->Read = Read;
    memset(Info, 0, sizeof(*Info));
    Info->Variant = Variant;
    Info->Firmware = 0x0E;
    memset(S, 0, sizeof(*S));
}

static void Availability(void)
{
    unsigned variant, setting, count;

    for (setting = 0; setting < TP_SETTING_COUNT; ++setting) {
        Check(TpAvailable(TP_VARIANT_IBM, setting), "IBM has every setting");
        Check(!TpAvailable(0, setting) && !TpAvailable(8, setting),
              "an unknown variant has no setting");
    }
    Check(!TpAvailable(TP_VARIANT_IBM, TP_SETTING_COUNT), "setting range");
    for (variant = TP_VARIANT_ALPS; variant <= TP_VARIANT_JYT_NDT; ++variant) {
        count = 0;
        for (setting = 0; setting < TP_SETTING_COUNT; ++setting) {
            count += TpAvailable((UCHAR)variant, setting) ? 1 : 0;
        }
        Check(count == 2, "limited variants have two settings");
        Check(TpAvailable((UCHAR)variant, TP_SET_SENSITIVITY) &&
              TpAvailable((UCHAR)variant, TP_SET_PRESS_SELECT),
              "limited variants keep sensitivity and press to select");
    }
}

/* The registry of HostValues: three rows set, one out of range, the rest absent. */
static wh_u32 HostGet(void *Ctx, const char *Name, wh_u32 Default)
{
    ++*(unsigned *)Ctx;
    if (!strcmp(Name, "StickSpeed")) return 0x61;
    if (!strcmp(Name, "StickMiddleButton")) return 0;
    if (!strcmp(Name, "StickSkipBack")) return 1;
    if (!strcmp(Name, "StickInertia")) return 0x100;
    return Default;
}

static void HostValues(void)
{
    TP_SETTINGS s;

    memset(&s, 0, sizeof(s));
    TpSetting(&s, TP_SET_SENSITIVITY, TP_NOT_SET, 0);
    TpSetting(&s, TP_SET_PRESS_SELECT, TP_NOT_SET, 0);
    Check(s.Present == 0, "a value not set stays absent");
    TpSetting(&s, TP_SET_SPEED, 256, 0);
    Check(s.Present == 0, "a register value above 255 stays absent");
    TpSetting(&s, TP_SET_SENSITIVITY, 0x80, 0);
    Check(s.Present == TP_PRESENT(TP_SET_SENSITIVITY) && s.Value[TP_SET_SENSITIVITY] == 0x80,
          "a value equal to the default is present");
    TpSetting(&s, TP_SET_PRESS_SELECT, 2, 0);
    Check(!(s.Present & TP_PRESENT(TP_SET_PRESS_SELECT)), "a toggle value above 1 stays absent");
    TpSetting(&s, TP_SET_PRESS_SELECT, 1, 0);
    Check((s.Present & TP_PRESENT(TP_SET_PRESS_SELECT)) && s.Value[TP_SET_PRESS_SELECT] == 1,
          "a toggle value of 1 sets the bit");
    TpSetting(&s, TP_SET_MIDDLE_DISABLE, 1, 1);
    TpSetting(&s, TP_SET_EXTERNAL_DISABLE, 0, 1);
    Check(s.Value[TP_SET_MIDDLE_DISABLE] == 0 && s.Value[TP_SET_EXTERNAL_DISABLE] == 1 &&
          (s.Present & TP_PRESENT(TP_SET_MIDDLE_DISABLE)) &&
          (s.Present & TP_PRESENT(TP_SET_EXTERNAL_DISABLE)), "enable settings invert their toggle");
    TpSetting(&s, TP_SETTING_COUNT, 1, 0);
    Check(!(s.Present & TP_PRESENT(TP_SETTING_COUNT)), "setting range of host values");
    {
        unsigned asked = 0;

        s.Present = 0xFFFF;
        TpHostSettings(&s, HostGet, &asked);
        Check(asked == TP_SETTING_COUNT, "every Stick row is read");
        Check(s.Present == (TP_PRESENT(TP_SET_SPEED) | TP_PRESENT(TP_SET_MIDDLE_DISABLE) |
                            TP_PRESENT(TP_SET_SKIP_BACK)) &&
              s.Value[TP_SET_SPEED] == 0x61 && s.Value[TP_SET_MIDDLE_DISABLE] == 1 &&
              s.Value[TP_SET_SKIP_BACK] == 1, "only the rows set are present, by name");
    }
}

static void Buttons(void)
{
    static const UCHAR Wire[] = { 0xE2, TP_EXT_BTN };
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned variant;

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    m.Reg[TP_EXT_BTN] = 0x32;
    TpReadButtons(&io, &info);
    Check(TRACE(m, Wire) && info.Buttons == 0x32 && m.Writes == 0, "IBM reads the button information");
    Check((info.Start & TP_START_BUTTONS_READ) && !TpHasMiddle(&info), "two buttons, no middle");
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    m.Reg[TP_EXT_BTN] = 0;
    TpReadButtons(&io, &info);
    Check(info.Buttons == TP_BUTTONS_DEFAULT && !(info.Start & TP_START_BUTTONS_READ),
          "zero button information assumes three");
    Check(TpHasMiddle(&info), "three buttons have a middle");
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    TpSetting(&s, TP_SET_SENSITIVITY, 0x2A, 0);
    TpSetting(&s, TP_SET_SPEED, 0x2A, 0);
    {
        UCHAR applied, uncertain;

        m.LoseAt = 4;
        Check(!TpApplyReport(&io, TP_VARIANT_IBM, &s, &applied, &uncertain) && applied == 0 &&
              uncertain == TP_SET_SENSITIVITY + 1, "a lost final acknowledgement makes the write uncertain");
    }
    Check(m.Reg[0x60] == 0x61, "nothing after the uncertain write");

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    m.RefuseButtons = TRUE;
    TpReadButtons(&io, &info);
    Check(info.Buttons == TP_BUTTONS_DEFAULT && !(info.Start & TP_START_BUTTONS_READ),
          "refused button information assumes three");
    for (variant = TP_VARIANT_ALPS; variant <= TP_VARIANT_JYT_NDT; ++variant) {
        Setup(&m, &io, &info, &s, (UCHAR)variant);
        m.Reg[TP_EXT_BTN] = 0x32;
        TpReadButtons(&io, &info);
        Check(m.Sent == 0 && info.Buttons == TP_BUTTONS_DEFAULT,
              "limited variants issue no button query and take 33h");
    }
}

static void StartIbm(void)
{
    static const UCHAR Nothing[] = {
        0xE2, TP_EXT_BTN,
        0xE2, 0x2D, 0xE2, 0x47, 0x2D, 0x01,
        0xE2, 0x20, 0xE2, 0x47, 0x20, 0x80,
        0xE2, 0x23, 0xE2, 0x47, 0x23, 0x01
    };
    static const UCHAR Explicit[] = {
        0xE2, TP_EXT_BTN,
        0xE2, 0x2D, 0xE2, 0x20, 0xE2, 0x23,
        0xE2, 0x81, 0x4A, 0x80,
        0xE2, 0x2C
    };
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned i;

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    Dirty(&m);
    Check(TpStart(&io, &info, &s) && TRACE(m, Nothing), "IBM: button read and safety step only");
    Check(info.Start == TP_START_BUTTONS_READ && m.Resets == 0, "no power-on reset");
    Check(m.Reg[0x4A] == 0x42 && m.Reg[0x60] == 0x10 && m.Reg[0x2C] == 0x01,
          "absent settings leave the device's own values");
    Check(m.Reg[0x20] == 0 && m.Reg[0x2D] == 0x08 && m.Reg[0x23] == 0x02,
          "the safety step clears its three toggles only");

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    TpSetting(&s, TP_SET_SENSITIVITY, 0x80, 0);
    TpSetting(&s, TP_SET_PRESS_SELECT, 0, 0);
    Check(TpStart(&io, &info, &s) && TRACE(m, Explicit),
          "explicit default-equal values are written");
    Check(info.Applied == 1, "a toggle found right is no write");
    Check(m.Writes == 1 && m.Resets == 0, "the register write counted, the toggle already matched");

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    Dirty(&m);
    for (i = 0; i < TP_SETTING_COUNT; ++i) TpSetting(&s, i, i < TP_SET_PRESS_SELECT ? 0x2A : 1, 0);
    TpSetting(&s, TP_SET_MIDDLE_DISABLE, 0, 0);
    TpSetting(&s, TP_SET_TWO_HAND, 1, 0);
    Check(TpStart(&io, &info, &s), "every setting present");
    Check(m.Reg[0x4A] == 0x2A && m.Reg[0x60] == 0x2A && m.Reg[0x5F] == 0x2A && m.Reg[0x2C] == 1,
          "present registers and toggles written");
    Check(m.Reg[0x2D] == 0x09 && (m.Reg[0x23] & 1) == 0, "a set two-handed mode follows the forced default");

    /* replay after a reset of the aux port: the device lost the values */
    Reset(&m, TP_VARIANT_IBM);
    Check(TpStart(&io, &info, &s) && m.Reg[0x4A] == 0x2A && m.Reg[0x2C] == 1 && m.Resets == 0,
          "the settings are written again after a reset");
}

static void StartLimited(void)
{
    static const UCHAR Limited[] = {
        0xE2, 0x81, 0x4A, 0xC0,
        0xE2, 0x2C, 0xE2, 0x47, 0x2C, 0x01
    };
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned variant;

    for (variant = TP_VARIANT_ALPS; variant <= TP_VARIANT_JYT_NDT; ++variant) {
        Setup(&m, &io, &info, &s, (UCHAR)variant);
        Check(TpStart(&io, &info, &s) && m.Sent == 0, "limited variants with nothing set: no bytes");
        TpSetting(&s, TP_SET_SENSITIVITY, 0xC0, 0);
        TpSetting(&s, TP_SET_PRESS_SELECT, 1, 0);
        TpSetting(&s, TP_SET_SPEED, 0x10, 0);
        Check(TpStart(&io, &info, &s) && TRACE(m, Limited), "limited variants: two settings, no safety");
        Check(info.Start == 0 && m.Reg[0x60] == 0x61 && m.Resets == 0, "limited variants keep speed");
    }
}

static void StartFailures(void)
{
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;

    /* a stick that takes nothing any more, and not the reset either */
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    TpSetting(&s, TP_SET_SENSITIVITY, 0x2A, 0);
    TpSetting(&s, TP_SET_SPEED, 0x2A, 0);
    m.LoseFrom = 2 + 6 + 4 + 3;
    Check(!TpStart(&io, &info, &s) && info.Start == (TP_START_BUTTONS_READ | TP_START_FAILED | TP_START_LOST),
          "a stick that stops answering is reported lost");
    Check(info.Applied == 1 && info.Uncertain == 0 && m.Reg[0x4A] == 0x2A,
          "the write before the failure stays and is counted");
    Check(m.Trace[m.Sent - 1] == 0xFF && m.PortResets == 1, "nothing but the reset at the end");
    m.LoseFrom = 0;
    m.Reg[0x4A] = 0x80;
    m.Sent = 0;
    Check(TpStart(&io, &info, &s) && info.Applied == 2 && m.Reg[0x4A] == 0x2A && m.Reg[0x60] == 0x2A,
          "the next reset replays the whole set");

    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    m.RefuseButtons = TRUE;
    TpSetting(&s, TP_SET_SENSITIVITY, 0x2A, 0);
    Check(TpStart(&io, &info, &s) && info.Buttons == TP_BUTTONS_DEFAULT && m.Reg[0x4A] == 0x2A,
          "a refused button query does not stop the set-up");

    /* the read-ID proves nothing here: a reset does, by its self test */
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    TpSetting(&s, TP_SET_SENSITIVITY, 0x2A, 0);
    m.LoseAt = 2 + 6 + 3;
    m.Mute = TRUE;
    Check(TpStart(&io, &info, &s) && m.PortResets == 1 && m.Reg[0x4A] == 0x2A && !(info.Start & TP_START_FAILED),
          "a reset with its self test settles the stick");
    Check(m.Next == m.Ready, "no reply of the reset is left over");
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    TpSetting(&s, TP_SET_SENSITIVITY, 0x2A, 0);
    m.LoseAt = 2 + 6 + 3;
    m.Mute = m.DeadBat = TRUE;
    Check(!TpStart(&io, &info, &s) && (info.Start & TP_START_LOST), "a reset without a self test settles nothing");
    Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
    m.LoseFrom = 1;
    Check(!TpStart(&io, &info, &s) && (info.Start & TP_START_LOST), "a button query cut for good is reported lost");

    memset(&info, 0, sizeof(info));
    info.Variant = TP_VARIANT_IBM;
    Check(!TpStart(NULL, &info, &s) && info.Start == TP_START_FAILED, "set-up without a route");
    Setup(&m, &io, &info, &s, 0);
    Check(!TpStart(&io, &info, &s) && m.Sent == 0, "set-up of an unknown variant");
}

/* Each byte of a whole set-up in turn fails once: refused before the stick
 * took it, or taken with its acknowledgement lost. The set-up must end as an
 * undisturbed one does, with the stick between commands, no other register
 * touched, no PS/2 command given by an argument, and no reset needed. */
static void OneFailure(void)
{
    MODEL m, clean;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned at, length, lost, any, i, value;
    static const UCHAR Values[] = { 0x2A, 0xF4 };

    for (value = 0; value < COUNT(Values); ++value) for (any = 0; any < 2; ++any) {
        length = 1;
        for (at = 0; at <= length; ++at) for (lost = 0; lost < (at ? 2U : 1U); ++lost) {
            char what[80];

            Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
            Dirty(&m);
            m.AnyToggle = (BOOLEAN)any;
            TpSetting(&s, TP_SET_SENSITIVITY, Values[value], 0);
            TpSetting(&s, TP_SET_SPEED, 0x33, 0);
            TpSetting(&s, TP_SET_PRESS_SELECT, 0, 0);
            TpSetting(&s, TP_SET_SKIP_BACK, 0, 0);
            if (lost) m.LoseAt = at; else m.RejectAt = at;
            sprintf(what, "byte %u %s (value %02x, %s toggle)", at, lost ? "unacknowledged" : "refused",
                    Values[value], any ? "any" : "strict");
            /* a cut button query is not asked again */
            Check(TpStart(&io, &info, &s) &&
                  info.Start == (at == 1 || at == 2 ? 0 : TP_START_BUTTONS_READ), what);
            if (!at) {
                clean = m;
                length = m.Sent;
                Check(length > 20 && length < 80 && m.Reg[0x4A] == Values[value], "undisturbed set-up");
                continue;
            }
            for (i = 0; i < 256 && m.Reg[i] == clean.Reg[i]; ++i) {
            }
            if (i < 256) printf("%s: register %02x is %02x\n", what, i, m.Reg[i]);
            Check(i == 256 && m.Phase == IDLE,
                  "a set-up with one failure ends as an undisturbed one");
            Check(m.Orders == 0 && m.PortResets == 0 && m.Resets == 0, "no argument lands as a command");
            Check(info.Applied >= 2 && info.Applied <= 4 && info.Uncertain == 0, "the last attempt is reported");
            Check(m.Next == m.Ready, "no late reply is left over");
        }
    }
}

/* A write cut after its location, on both attempts: the register must not keep
   the byte that ended the command. */
static void LocationLost(void)
{
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    static const UCHAR values[] = { 0x2A, 0xF4 };
    unsigned i;

    for (i = 0; i < COUNT(values); ++i) {
        Setup(&m, &io, &info, &s, TP_VARIANT_IBM);
        TpSetting(&s, TP_SET_SENSITIVITY, values[i], 0);
        m.LoseLocation = TRUE;
        (void)TpStart(&io, &info, &s);
        Check(m.Reg[0x4A] == values[i], "location lost: the register holds the set value");
        Check(m.Phase == IDLE && !m.Orders, "location lost: the stick is left between commands");
    }
}

static void ApplyTable(void)
{
    MODEL m;
    PS2PAD_IO io;
    TP_INFO info;
    TP_SETTINGS s;
    unsigned variant, i;

    for (variant = TP_VARIANT_IBM; variant <= TP_VARIANT_JYT_NDT; ++variant) {
        Setup(&m, &io, &info, &s, (UCHAR)variant);
        for (i = 0; i < TP_SETTING_COUNT; ++i) TpSetting(&s, i, 1, 0);
        Check(TpApply(&io, (UCHAR)variant, &s), "apply succeeds");
        Check(variant == TP_VARIANT_IBM ? m.Reg[0x60] == 1 : m.Reg[0x60] == 0x61,
              "apply follows the availability table");
        Check(m.Reg[0x4A] == 1 && m.Reg[0x2C] == 1, "apply writes the shared settings");
    }
}

int main(void)
{
    Availability();
    HostValues();
    Buttons();
    StartIbm();
    StartLimited();
    StartFailures();
    OneFailure();
    LocationLost();
    ApplyTable();
    printf("RESULT ttpstart %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
