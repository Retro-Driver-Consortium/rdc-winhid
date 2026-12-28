/* SPDX-License-Identifier: GPL-2.0-only */
/* TrackPoint wire fixtures follow Linux v6.12 drivers/input/mouse/trackpoint.c
 * and trackpoint.h (record 0001, sections 19.2, 19.3 and 19.8), with
 * TP_VARIANT_JYT_NDT from Linux commit ce8010f1.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../ps2.h"
#include "../tpoint.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

enum phase { IDLE, COMMAND, WRITE_LOC, WRITE_VALUE, TOGGLE_LOC, TOGGLE_MASK };

typedef struct _MODEL {
    UCHAR Reg[256], Trace[128], Response[2], Id, Firmware, Location;
    unsigned Sent, Reads, Ready, Next, RejectAt;
    BOOLEAN AckId;
    enum phase Phase;
} MODEL;

static void Reset(MODEL *M, UCHAR Id)
{
    memset(M, 0, sizeof(*M));
    M->Id = Id;
    M->Firmware = 0x0B;
    M->AckId = TRUE;
    M->Reg[TP_REG_SENSITIVITY] = TP_DEF_SENSITIVITY;
    M->Reg[TP_REG_INERTIA] = TP_DEF_INERTIA;
    M->Reg[TP_REG_SPEED] = TP_DEF_SPEED;
    M->Reg[TP_REG_REACH] = TP_DEF_REACH;
    M->Reg[TP_REG_DRAG_HYST] = TP_DEF_DRAG_HYST;
    M->Reg[TP_REG_MIN_DRAG] = TP_DEF_MIN_DRAG;
    M->Reg[TP_REG_THRESHOLD] = TP_DEF_THRESHOLD;
    M->Reg[TP_REG_UP_THRESHOLD] = TP_DEF_UP_THRESHOLD;
    M->Reg[TP_REG_PRESS_SHARPNESS] = TP_DEF_PRESS_SHARPNESS;
    M->Reg[TP_REG_JENKS] = TP_DEF_JENKS;
    M->Reg[TP_REG_DRIFT_TIME] = TP_DEF_DRIFT_TIME;
    M->Reg[TP_TOGGLE_PRESS_SELECT] = TP_DEF_PRESS_SELECT;
    M->Reg[TP_TOGGLE_SOURCE_TAG] = TP_DEF_SOURCE_TAG;
    M->Reg[TP_TOGGLE_MIDDLE_DISABLE] = TP_DEF_MIDDLE_DISABLE | TP_DEF_EXTERNAL_DISABLE;
    M->Reg[TP_TOGGLE_TWO_HAND] = TP_DEF_TWO_HAND | TP_DEF_SKIP_BACK;
}

static BOOLEAN Send(void *Ctx, UCHAR Byte)
{
    MODEL *m = (MODEL *)Ctx;

    if (m->Sent == COUNT(m->Trace)) return FALSE;
    m->Trace[m->Sent++] = Byte;
    if (m->Sent == m->RejectAt) return FALSE;  /* final FE or FC */
    switch (m->Phase) {
    case IDLE:
        if (Byte == 0xE1) {
            if (!m->AckId) return FALSE;  /* a plain mouse answers FE */
            m->Response[0] = m->Id;
            m->Response[1] = m->Firmware;
            m->Next = 0;
            m->Ready = 2;
        } else if (Byte == 0xE2) {
            m->Phase = COMMAND;
        } else {
            return FALSE;
        }
        break;
    case COMMAND:
        if (Byte == 0x81) {
            m->Phase = WRITE_LOC;
        } else if (Byte == 0x47) {
            m->Phase = TOGGLE_LOC;
        } else if (Byte == 0x7F || Byte == 0x80) {
            return FALSE;
        } else {
            m->Response[0] = m->Reg[Byte];
            m->Next = 0;
            m->Ready = 1;
            m->Phase = IDLE;
        }
        break;
    case WRITE_LOC:
        m->Location = Byte;
        m->Phase = WRITE_VALUE;
        break;
    case WRITE_VALUE:
        m->Reg[m->Location] = Byte;
        m->Phase = IDLE;
        break;
    case TOGGLE_LOC:
        if (Byte < 0x20 || Byte > 0x2E) return FALSE;
        m->Location = Byte;
        m->Phase = TOGGLE_MASK;
        break;
    case TOGGLE_MASK:
        m->Reg[m->Location] ^= Byte;
        m->Phase = IDLE;
        break;
    }
    return TRUE;
}

static int Read(void *Ctx, ULONG Ms)
{
    MODEL *m = (MODEL *)Ctx;

    ++m->Reads;
    if (!Ms || m->Next == m->Ready) return -1;
    return m->Response[m->Next++];
}

static void InitIo(PS2PAD_IO *Io, MODEL *M)
{
    Io->Ctx = M;
    Io->Send = Send;
    Io->Read = Read;
}

static int Timeout(void *Ctx, ULONG Ms)
{
    MODEL *m = (MODEL *)Ctx;

    (void)Ms;
    ++m->Reads;
    return -1;
}

static int FirmwareTimeout(void *Ctx, ULONG Ms)
{
    MODEL *m = (MODEL *)Ctx;

    return m->Reads ? Timeout(Ctx, Ms) : Read(Ctx, Ms);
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

static void Check(int Result, unsigned Line, const char *Expression)
{
    ++Checks;
    if (!Result) {
        ++Failures;
        printf("FAIL line %u: %s\n", Line, Expression);
    }
}

#define CHECK(expression) Check((expression) != 0, __LINE__, #expression)
#define TRACE(model, bytes) \
    CHECK((model).Sent == sizeof(bytes) && !memcmp((model).Trace, (bytes), sizeof(bytes)))

static void Detect(void)
{
    static const char * const Names[] = {
        "IBM", "ALPS", "ELAN", "NXP", "JYT Synaptics", "Synaptics", "JYT NDT"
    };
    static const UCHAR Invalid[] = { 0x00, 0x08, 0xFC, 0xFE };
    static const UCHAR IdWire[] = { 0xE1 };
    MODEL m, guest;
    PS2PAD_IO io;
    PS2PAD_IO pass;
    TP_INFO info;
    char line[64], expected[64], shortLine[6];
    unsigned i;

    InitIo(&io, &m);
    InitIo(&pass, &guest);
    for (i = 0; i < COUNT(Names); ++i) {
        Reset(&m, (UCHAR)(i + 1));
        CHECK(TpDetect(&io, &info) == i + 1);
        CHECK(info.Variant == i + 1 && info.Firmware == 0x0B);
        TRACE(m, IdWire);
        CHECK(m.Reads == 2);
        TpDescribe(&info, line, sizeof(line));
        sprintf(expected, "TrackPoint, variant %s, firmware 0b", Names[i]);
        CHECK(!strcmp(line, expected));
    }
    memset(shortLine, '!', sizeof(shortLine));
    TpDescribe(&info, shortLine, 5);
    CHECK(!strcmp(shortLine, "Trac") && shortLine[5] == '!');
    TpDescribe(&info, shortLine, 0);
    CHECK(!strcmp(shortLine, "Trac"));

    for (i = 0; i < COUNT(Invalid); ++i) {
        Reset(&m, Invalid[i]);
        CHECK(TpDetect(&io, &info) == 0 && info.Variant == 0 && info.Firmware == 0);
        TRACE(m, IdWire);
    }
    Reset(&m, 0);
    m.AckId = FALSE;
    CHECK(TpDetect(&io, &info) == 0 && m.Reads == 0);
    TRACE(m, IdWire);
    Reset(&m, 1);
    io.Read = Timeout;
    CHECK(TpDetect(&io, &info) == 0 && m.Reads == 1);
    TRACE(m, IdWire);
    Reset(&m, 1);
    io.Read = FirmwareTimeout;
    CHECK(TpDetect(&io, &info) == 0 && m.Reads == 2);
    TRACE(m, IdWire);
    io.Read = Read;

    Reset(&m, 1);
    CHECK(TpSelectIo(TP_DIRECT, &io, &pass) == &io);
    CHECK(TpSelectIo(TP_SYNAPTICS_PASS, &io, NULL) == NULL);
    CHECK(TpSelectIo(TP_ALPS_V2_PASS, &io, NULL) == NULL);
    for (i = TP_SYNAPTICS_PASS; i <= TP_ALPS_V2_PASS; ++i) {
        Reset(&guest, 2);
        CHECK(TpDetect(TpSelectIo((TP_FRAMING)i, &io, &pass), &info) == 2);
        TRACE(guest, IdWire);
    }
    CHECK(m.Sent == 0);
}

static void Framing(void)
{
    static const UCHAR ReadWire[] = { 0xE2, 0x4A };
    static const UCHAR WriteWire[] = { 0xE2, 0x81, 0x4A, 0xFE };
    static const UCHAR ToggleWire[] = { 0xE2, 0x47, 0x2C, 0x01 };
    MODEL m;
    PS2PAD_IO io;
    UCHAR value;
    unsigned i;

    InitIo(&io, &m);
    Reset(&m, 1);
    CHECK(TpReadReg(&io, 0x4A, &value) && value == 0x80 && m.Reads == 1);
    TRACE(m, ReadWire);
    Reset(&m, 1);
    CHECK(TpWriteReg(&io, 0x4A, 0xFE) && m.Reg[0x4A] == 0xFE && m.Reads == 0);
    TRACE(m, WriteWire);
    Reset(&m, 1);
    CHECK(TpToggleBit(&io, 0x2C, 0x01) && m.Reg[0x2C] == 1 && m.Reads == 0);
    TRACE(m, ToggleWire);
    Reset(&m, 1);
    CHECK(!TpToggleBit(&io, 0x1F, 1) && !TpToggleBit(&io, 0x2F, 1));
    CHECK(m.Sent == 0);
    CHECK(TpToggleBit(&io, 0x20, 1) && TpToggleBit(&io, 0x2E, 1));
    for (i = 1; i <= sizeof(WriteWire); ++i) {
        Reset(&m, 1);
        m.RejectAt = i;
        CHECK(!TpWriteReg(&io, 0x4A, 0xFE) && m.Sent == i && m.Reg[0x4A] == 0x80);
        CHECK(!memcmp(m.Trace, WriteWire, i));
    }
    for (i = 1; i <= sizeof(ReadWire); ++i) {
        Reset(&m, 1);
        m.RejectAt = i;
        value = 0xFF;
        CHECK(!TpReadReg(&io, 0x4A, &value) && value == 0xFF && m.Reads == 0);
        CHECK(m.Sent == i && !memcmp(m.Trace, ReadWire, i));
    }
    Reset(&m, 1);
    io.Read = Timeout;
    value = 0xFF;
    CHECK(!TpReadReg(&io, 0x4A, &value) && value == 0xFF && m.Reads == 1);
    TRACE(m, ReadWire);
    io.Read = Read;
    for (i = 1; i <= sizeof(ToggleWire); ++i) {
        Reset(&m, 1);
        m.RejectAt = i;
        CHECK(!TpToggleBit(&io, 0x2C, 0x01) && m.Reg[0x2C] == 0 && m.Reads == 0);
        CHECK(m.Sent == i && !memcmp(m.Trace, ToggleWire, i));
    }
}

static void Apply(void)
{
    static const UCHAR Locations[] = {
        0x4A, 0x4D, 0x60, 0x57, 0x58, 0x59, 0x5C, 0x5A, 0x5E, 0x5D, 0x5F,
        0x2C, 0x23, 0x23, 0x2D, 0x2D
    };
    static const UCHAR Masks[] = { 1, 1, 2, 1, 8 };
    static const UCHAR Partial[] = { 0xE2, 0x81, 0x4A, 0x2A, 0xE2, 0x2C, 0xE2, 0x47, 0x2C, 1 };
    static const UCHAR FailedApply[] = { 0xE2, 0x81, 0x4A, 0x2A, 0xE2, 0x81, 0x4D, 0x2A };
    MODEL m;
    PS2PAD_IO io;
    TP_SETTINGS settings;
    UCHAR expected[256];
    unsigned i, variant;

    InitIo(&io, &m);
    memset(&settings, 0, sizeof(settings));
    Reset(&m, 1);
    CHECK(TpApply(&io, 1, &settings) && m.Sent == 0);
    memset(settings.Value, 0x2A, sizeof(settings.Value));
    for (i = 0; i < COUNT(Locations); ++i) {
        Reset(&m, 1);
        memcpy(expected, m.Reg, sizeof(expected));
        settings.Present = TP_PRESENT(i);
        if (i < TP_SET_PRESS_SELECT) {
            expected[Locations[i]] = 0x2A;
        } else {
            expected[Locations[i]] |= Masks[i - TP_SET_PRESS_SELECT];
        }
        CHECK(TpApply(&io, 1, &settings));
        CHECK(!memcmp(expected, m.Reg, sizeof(expected)));
        CHECK(m.Sent == (i < TP_SET_PRESS_SELECT ? 4U : 6U));
    }

    settings.Present = TP_PRESENT(TP_SET_SENSITIVITY) | TP_PRESENT(TP_SET_PRESS_SELECT);
    Reset(&m, 1);
    m.Reg[0x60] = 0x42;
    CHECK(TpApply(&io, 1, &settings));
    TRACE(m, Partial);
    CHECK(m.Reg[0x4A] == 0x2A && m.Reg[0x2C] == 1 && m.Reg[0x60] == 0x42);
    Reset(&m, 1);
    CHECK(TpApply(&io, 1, &settings));
    TRACE(m, Partial);
    CHECK(m.Reg[0x4A] == 0x2A && m.Reg[0x2C] == 1 && m.Reg[0x60] == 0x61);

    settings.Present = TP_PRESENT(TP_SETTING_COUNT) - 1;
    for (variant = 2; variant <= 7; ++variant) {
        Reset(&m, (UCHAR)variant);
        CHECK(TpApply(&io, (UCHAR)variant, &settings));
        TRACE(m, Partial);
        CHECK(m.Reg[0x4A] == 0x2A && m.Reg[0x2C] == 1 && m.Reg[0x60] == 0x61);
    }

    Reset(&m, 1);
    settings.Present = TP_PRESENT(TP_SET_SENSITIVITY) | TP_PRESENT(TP_SET_INERTIA) |
                       TP_PRESENT(TP_SET_PRESS_SELECT);
    m.RejectAt = sizeof(FailedApply);
    CHECK(!TpApply(&io, 1, &settings));
    TRACE(m, FailedApply);
    CHECK(m.Reg[0x4A] == 0x2A && m.Reg[0x4D] == 0x06 && m.Reg[0x2C] == 0);

    Reset(&m, 1);
    settings.Present = TP_PRESENT(TP_SET_MIDDLE_DISABLE);
    settings.Value[TP_SET_MIDDLE_DISABLE] = 0;
    m.Reg[0x23] = 3;
    CHECK(TpApply(&io, 1, &settings) && m.Reg[0x23] == 2);
    m.Sent = 0;
    CHECK(TpApply(&io, 1, &settings) && m.Reg[0x23] == 2 && m.Sent == 2);
}

static void Safety(void)
{
    static const UCHAR SafetyWire[] = {
        0xE2, 0x2D, 0xE2, 0x47, 0x2D, 1,
        0xE2, 0x20, 0xE2, 0x47, 0x20, 0x80,
        0xE2, 0x23, 0xE2, 0x47, 0x23, 1
    };
    MODEL m;
    PS2PAD_IO io;
    TP_SETTINGS settings;
    UCHAR expected[256];

    InitIo(&io, &m);
    Reset(&m, 1);
    m.Reg[0x20] = 0x82;
    m.Reg[0x23] = 0x83;
    m.Reg[0x2C] = 0x01;
    m.Reg[0x2D] = 0x0D;
    m.Reg[0x4A] = 0x42;
    memcpy(expected, m.Reg, sizeof(expected));
    CHECK(TpSafetyDefaults(&io, 2) && m.Sent == 0 && !memcmp(expected, m.Reg, sizeof(expected)));
    expected[0x20] = 0x02;
    expected[0x23] = 0x82;
    expected[0x2D] = 0x0C;
    CHECK(TpSafetyDefaults(&io, 1));
    TRACE(m, SafetyWire);
    CHECK(!memcmp(expected, m.Reg, sizeof(expected)));
    m.Sent = 0;
    CHECK(TpSafetyDefaults(&io, 1) && m.Sent == 6 && !memcmp(expected, m.Reg, sizeof(expected)));

    memset(&settings, 0, sizeof(settings));
    settings.Present = TP_PRESENT(TP_SET_MIDDLE_DISABLE) | TP_PRESENT(TP_SET_TWO_HAND);
    settings.Value[TP_SET_MIDDLE_DISABLE] = settings.Value[TP_SET_TWO_HAND] = 1;
    CHECK(TpApply(&io, 1, &settings) && m.Reg[0x23] == 0x83 && m.Reg[0x2D] == 0x0D);

    Reset(&m, 1);
    m.Reg[0x2D] = m.Reg[0x23] = 0x01;
    m.Reg[0x20] = 0x80;
    m.RejectAt = 6;
    CHECK(!TpSafetyDefaults(&io, 1));
    CHECK(m.Sent == 6 && !memcmp(m.Trace, SafetyWire, 6));
    CHECK(m.Reg[0x2D] == 0x01 && m.Reg[0x20] == 0x80 && m.Reg[0x23] == 0x01);

    Reset(&m, 1);
    m.Reg[0x2D] = m.Reg[0x23] = 0x01;
    m.Reg[0x20] = 0x80;
    m.RejectAt = 12;
    CHECK(!TpSafetyDefaults(&io, 1));
    CHECK(m.Sent == 12 && !memcmp(m.Trace, SafetyWire, 12));
    CHECK(m.Reg[0x2D] == 0 && m.Reg[0x20] == 0x80 && m.Reg[0x23] == 0x01);
}

static void NullIo(void)
{
    const PS2PAD_IO *io = TpSelectIo(TP_SYNAPTICS_PASS, NULL, NULL);
    TP_INFO info;
    TP_SETTINGS settings;
    UCHAR value = 0xFF;

    memset(&settings, 0, sizeof(settings));
    CHECK(TpDetect(io, &info) == 0);
    CHECK(!TpReadReg(io, 0x4A, &value) && value == 0xFF);
    CHECK(!TpWriteReg(io, 0x4A, 0x2A));
    CHECK(!TpToggleBit(io, 0x2C, 1));
    CHECK(!TpSafetyDefaults(io, TP_VARIANT_IBM));
    CHECK(TpSafetyDefaults(io, TP_VARIANT_JYT_NDT));
    CHECK(!TpApply(io, TP_VARIANT_IBM, &settings));
    settings.Present = TP_PRESENT(TP_SET_SENSITIVITY);
    CHECK(!TpApply(io, TP_VARIANT_IBM, &settings));
}

int main(void)
{
    Detect();
    Framing();
    Apply();
    Safety();
    NullIo();
    printf("RESULT ttpoint %s (%u checks)\n", Failures ? "FAIL" : "PASS", Checks);
    return Failures != 0;
}
