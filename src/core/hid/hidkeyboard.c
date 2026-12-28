/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Keyboard layout split from nt/hidparse.c. The set 1 map, key diff,
 * typematic and LED indicator conversion came from nt/hidin.c, which
 * copied the following ranges of WINUSB 1.4's usbhid.c.
 *
 *   MapUsage                      100-115
 *   AddKey                        117-125
 *   InReport                      127-137
 *   KbdReport (key diff)          139-229
 *   HidTick (typematic)           998-1018
 *   HidSetTypematic               1026-1034
 */

#include "hidkeyboard.h"

static void AddRole(HID_KBD_RESULT *L, wh_u8 Id, wh_u8 Flag)
{
    unsigned i;

    for (i = 0; i < L->RoleCount; i++) {
        if (L->Roles[i].ReportId == Id) {
            L->Roles[i].Flags |= Flag;
            return;
        }
    }
    /* The walker supplies at most this many distinct IDs. */
    if (i < HID_WALK_REPORTS) {
        L->Roles[i].ReportId = Id;
        L->Roles[i].Flags = Flag;
        L->RoleCount++;
    }
}

static void BindKeys(HID_KBD_RESULT *Result, wh_u8 Id)
{
    if (!Result->Layout.Found) {
        Result->Layout.Found = 1;
        Result->Layout.ReportId = Id;
        AddRole(Result, Id, HID_KBD_ROLE_KEYS);
    }
}

static void KbdItem(void *Ctx, const HP_ITEM *It)
{
    HID_KBD_RESULT *result = (HID_KBD_RESULT *)Ctx;
    HID_KBD_LAYOUT *l = &result->Layout;
    hid_u32 k;

    if (It->Size > 32) return;
    if (It->Flags & 1) {
        return;
    }
    if (It->Main == 8 && It->AppUsage == 0x000C0001) {
        AddRole(result, It->G->ReportId, HID_KBD_ROLE_CONSUMER);
    }
    if (It->Main == 8 && It->AppUsage == 0x00010080) {
        AddRole(result, It->G->ReportId, HID_KBD_ROLE_SYSTEM);
    }
    if (!It->FirstKeyboard) {
        return;
    }
    if (It->Main == 9 && It->Size == 1) {
        /* LEDs: num, caps, scroll lock */
        for (k = 0; k < It->Count; k++) {
            hid_u32 u = UsageAt(It, k);
            if (u >= 0x00080001 && u <= 0x00080003) {
                if (!l->LedValid) {
                    l->LedValid = 1;
                    l->LedId = It->G->ReportId;
                }
                if (It->G->ReportId == l->LedId) {
                    l->LedOff[u - 0x00080001] = (wh_u16)(It->BitOff + k + 1);
                }
            }
        }
        return;
    }
    if (It->Main != 8) {
        return;
    }
    if (l->Found && It->G->ReportId != l->ReportId) {
        return;
    }
    if (It->Flags & 2) {
        if (It->Size != 1) return;
        /* A variable item here describes modifier bits or a key bitmap. */
        for (k = 0; k < It->Count; k++) {
            hid_u32 u = UsageAt(It, k);
            if ((u >> 16) != 0x07) {
                continue;
            }
            u &= 0xFFFF;
            if (u >= 0xE0 && u <= 0xE7) {
                l->ModOff[u - 0xE0] = (wh_u16)(It->BitOff + k + 1);
            } else if (u < 0xE0 && !l->Bmp) {
                l->Bmp = 1;
                l->BmpOff = (wh_u16)(It->BitOff + k);
                l->BmpMin = (wh_u8)u;
                l->BmpCount = (wh_u8)((It->Count - k) > 0xE0 - u ? 0xE0 - u : It->Count - k);
                BindKeys(result, It->G->ReportId);
                break;
            } else {
                continue;
            }
            BindKeys(result, It->G->ReportId);
        }
        return;
    }
    /* array of key codes */
    if (!l->Arr && It->Count && It->Size >= 8 && It->Size <= 16 &&
        (It->HasRange ? (It->UMin >> 16) == 0x07 : (It->NUsages && (It->Usages[0] >> 16) == 0x07) ||
         (It->NUsages == 0 && It->G->UsagePage == 0x07))) {
        l->Arr = 1;
        l->ArrOff = (wh_u16)It->BitOff;
        l->ArrSize = (wh_u8)It->Size;
        l->ArrCount = (wh_u8)(It->Count > 16 ? 16 : It->Count);
        l->ArrMin = It->HasRange ? (wh_u8)(It->UMin & 0xFF) : 0;
        l->ArrLogMin = It->G->LogMin;
        BindKeys(result, It->G->ReportId);
    }
}

int HidParseKeyboardLayout(const wh_u8 *Desc, hid_u32 Len, HID_KBD_RESULT *Out)
{
    HID_KBD_LAYOUT *l = &Out->Layout;
    HP_REPORT reps[HID_WALK_REPORTS];
    int nreps, i, rc;
    wh_u8 ids;

    HidFill(Out, 0, sizeof(*Out));
    rc = HidWalkBounded(Desc, Len, KbdItem, Out, reps, &nreps, &ids);
    if (rc < HID_PARSE_OK) {
        HidFill(Out, 0, sizeof(*Out));
        return rc;
    }
    l->UsesIds = ids;
    for (i = 0; i < nreps; i++) {
        if (l->Found && reps[i].Id == l->ReportId) {
            if (reps[i].TooLong & 1) goto bounds;
            l->ReportBits = reps[i].Bits[0];
        }
        if (l->LedValid && reps[i].Id == l->LedId) {
            if (reps[i].TooLong & 2) goto bounds;
            l->LedBits = reps[i].Bits[1];
        }
    }
    if (l->Found && l->ReportBits == 0) goto bounds;
    if (l->LedValid) {
        AddRole(Out, l->LedId, HID_KBD_ROLE_LEDS);
    }
    if (!l->Found || (!l->Arr && !l->Bmp)) {
        l->Found = 0;
        return HID_KBD_NO_KEYS;
    }
    return HID_PARSE_OK;

bounds:
    HidFill(Out, 0, sizeof(*Out));
    return HID_PARSE_BOUNDS;
}

int HidParseKeyboard(const wh_u8 *Desc, hid_u32 Len, HID_KBD_LAYOUT *Out)
{
    HID_KBD_RESULT result;
    int rc = HidParseKeyboardLayout(Desc, Len, &result);

    *Out = result.Layout;
    return rc;
}

static hid_u32 ReportBytes(wh_u16 Bits, wh_u8 UsesIds)
{
    return Bits ? (Bits + 7UL) / 8 + UsesIds : 0;
}

/* Missing high bits are zero, including the tail of a split array entry. */
static hid_u32 KbdArrayBits(const wh_u8 *Rep, hid_u32 Len, hid_u32 Bit, hid_u32 Size)
{
    hid_u32 bits = Len * 8;

    if (Bit >= bits) return 0;
    if (Size > bits - Bit) Size = bits - Bit;
    return GetBits(Rep, Len, Bit, Size);
}

wh_u8 HidKbdToBootCounted(const HID_KBD_LAYOUT *L, const wh_u8 *Rep, hid_u32 Len,
                         wh_u8 *Boot, hid_u32 *ShortReports)
{
    hid_u32 bytes = ReportBytes(L->ReportBits, L->UsesIds);
    hid_u32 i, n = 2;

    if (!L->Found || bytes == 0 || Len == 0 ||
        (L->UsesIds && Rep[0] != L->ReportId)) {
        return 0;
    }
    if (Len > bytes) Len = bytes;
    if (Len < bytes && ShortReports) ++*ShortReports;
    if (L->UsesIds) {
        Rep++;
        Len--;
    }
    HidFill(Boot, 0, 8);
    for (i = 0; i < 8; i++) {
        if (L->ModOff[i] && GetBits(Rep, Len, L->ModOff[i] - 1, 1)) {
            Boot[0] |= (wh_u8)(1 << i);
        }
    }
    if (L->Arr) {
        for (i = 0; i < L->ArrCount; i++) {
            hid_s32 v = (hid_s32)KbdArrayBits(Rep, Len, L->ArrOff + i * L->ArrSize, L->ArrSize);
            hid_u32 u = (hid_u32)v - (hid_u32)L->ArrLogMin + L->ArrMin;
            if (v == 0 && L->ArrLogMin == 0 && L->ArrMin == 0) {
                continue;
            }
            if (u == 0 || u >= 0xE0) {
                if (u >= 0xE0 && u <= 0xE7) {
                    Boot[0] |= (wh_u8)(1 << (u - 0xE0));
                }
                continue;
            }
            if (u == 1) {                           /* roll over: hand it on */
                HidFill(Boot + 2, 1, 6);
                return 1;
            }
            if (n < 8) {
                Boot[n++] = (wh_u8)u;
            }
        }
    }
    if (L->Bmp) {
        for (i = 0; i < L->BmpCount; i++) {
            if (GetBits(Rep, Len, L->BmpOff + i, 1)) {
                hid_u32 u = L->BmpMin + i;
                if (u < 4) {
                    continue;
                }
                if (n < 8) {
                    Boot[n++] = (wh_u8)u;
                } else {
                    HidFill(Boot + 2, 1, 6);
                    return 1;
                }
            }
        }
    }
    return 1;
}

wh_u8 HidKbdToBoot(const HID_KBD_LAYOUT *L, const wh_u8 *Rep, hid_u32 Len, wh_u8 *Boot)
{
    return HidKbdToBootCounted(L, Rep, Len, Boot, 0);
}

/* builds the LED output report (report id byte first when the device uses
   ids); returns its length */
hid_u32 HidKbdLedReport(const HID_KBD_LAYOUT *L, wh_u8 HidLeds, wh_u8 *Out, hid_u32 Max)
{
    hid_u32 bytes = ReportBytes(L->LedBits, L->UsesIds);
    hid_u32 i, o = L->UsesIds;

    if (!L->LedValid || bytes == 0 || bytes > Max) {
        return 0;
    }
    HidFill(Out, 0, bytes);
    if (o) {
        Out[0] = L->LedId;
    }
    for (i = 0; i < 3; i++) {
        if (L->LedOff[i] && (HidLeds & (1 << i))) {
            hid_u32 b = L->LedOff[i] - 1;
            Out[o + (b >> 3)] |= (wh_u8)(1 << (b & 7));
        }
    }
    return bytes;
}

/* USB usage (page 7) to scan code set 1; 0x100 marks an E0 prefix */
static const wh_u16 KeyMap[0x74] = {
    0, 0, 0, 0,
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26,     /* 04 a..l */
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D,     /* 10 m..x */
    0x15, 0x2C,                                                                 /* 1c y z */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,                 /* 1e 1..0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27,     /* 28 */
    0x28, 0x29, 0x33, 0x34, 0x35, 0x3A,                                         /* 34 */
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58,     /* 3a F1..F12 */
    0x137, 0x46, 0x45,                                                          /* 46 prtsc scroll pause */
    0x152, 0x147, 0x149, 0x153, 0x14F, 0x151, 0x14D, 0x14B, 0x150, 0x148,       /* 49 ins..up */
    0x45, 0x135, 0x37, 0x4A, 0x4E, 0x11C, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D,   /* 53 numlock.. */
    0x47, 0x48, 0x49, 0x52, 0x53,                                               /* 5f kp7..kp. */
    0x56, 0x15D, 0x15E, 0x59,                                                   /* 64 */
    0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x76      /* 68 F13..F24 */
};

static const wh_u16 ModMap[8] = { 0x1D, 0x2A, 0x38, 0x15B, 0x11D, 0x36, 0x138, 0x15C };

static wh_u16 MapUsage(wh_u8 u)
{
    if (u < 0x74) {
        return KeyMap[u];
    }
    switch (u) {
    case 0x85: return 0x7E;
    case 0x87: return 0x73;
    case 0x88: return 0x70;
    case 0x89: return 0x7D;
    case 0x8A: return 0x79;
    case 0x8B: return 0x7B;
    case 0x8C: return 0x5C;
    default:   return 0;
    }
}

static wh_u16 KbdCode(wh_u8 Key, wh_u8 Mods)
{
    if (Key == 0x46 && (Mods & 0x44)) { /* either Alt selects SysRq */
        return 0x54;
    }
    return MapUsage(Key);
}

static void SetKey(USB_KEY_EVENT *Event, wh_u16 Code, wh_u16 Flags)
{
    Event->MakeCode = (wh_u16)(Code & 0xFF);
    Event->Flags = (wh_u16)(Flags | ((Code & 0x100) ? UKEY_E0 : 0));
}

/* A sink accepts a complete transition group or stops the walk. */
typedef int (*KBD_SINK)(void *Ctx, const USB_KEY_EVENT *Events, unsigned Count);

static int EmitKey(KBD_SINK Sink, void *Ctx, int FramePrint,
                   wh_u8 Key, wh_u16 Code, wh_u16 Flags, wh_u8 Mods)
{
    USB_KEY_EVENT events[4];
    unsigned n = 0;

    if (Key == 0x48) {
        if (Flags == UKEY_BREAK) {
            return 1; /* the make group already includes the release */
        }
        if (Mods & 0x11) {
            SetKey(&events[n++], 0x146, UKEY_MAKE);
            SetKey(&events[n++], 0x146, UKEY_BREAK);
        } else {
            SetKey(&events[n++], 0x1D, UKEY_MAKE | UKEY_E1);
            SetKey(&events[n++], 0x45, UKEY_MAKE);
            SetKey(&events[n++], 0x1D, UKEY_BREAK | UKEY_E1);
            SetKey(&events[n++], 0x45, UKEY_BREAK);
        }
    } else {
        if (Code == 0) {
            return 1;
        }
        /* The byte stream needs the fake shift. NT takes the key event. */
        FramePrint = FramePrint && Key == 0x46 && Code == 0x137 &&
                     !(Mods & 0x33);
        if (FramePrint && Flags == UKEY_MAKE) {
            SetKey(&events[n++], 0x12A, UKEY_MAKE);
        }
        SetKey(&events[n++], Code, Flags);
        if (FramePrint && Flags == UKEY_BREAK) {
            SetKey(&events[n++], 0x12A, UKEY_BREAK);
        }
    }
    return Sink(Ctx, events, n);
}

static wh_u8 InReport(const wh_u8 *Rep, wh_u8 Key)
{
    int i;

    for (i = 2; i < 8; i++) {
        if (Rep[i] == Key) {
            return 1;
        }
    }
    return 0;
}

static int IsRollover(const wh_u8 *Boot)
{
    return Boot[2] == 1 || Boot[3] == 1;
}

static int ModifierTransitions(wh_u8 *Prev, wh_u8 Mods, unsigned Select,
                               KBD_SINK Sink, void *Ctx)
{
    unsigned i;
    unsigned changed = (Mods ^ *Prev) & Select;

    for (i = 0; i < 8; i++) {
        unsigned mask = 1U << i;
        if (changed & mask) {
            wh_u16 flags = (wh_u16)((Mods & mask) ? UKEY_MAKE : UKEY_BREAK);
            if (!EmitKey(Sink, Ctx, 0, 0, ModMap[i], flags, Mods)) {
                return 0;
            }
            *Prev ^= (wh_u8)mask;
        }
    }
    return 1;
}

/* NT sends modifiers in bit order before the key array and keeps duplicate
   array entries. The ring sends key breaks first and splits the modifier
   changes into breaks and makes. It saves each accepted group for retries. */
static int Transitions(wh_u8 *Prev, const wh_u8 *Cur, wh_u8 *PrintMods,
                       KBD_SINK Sink, void *Ctx, HID_KBD_CHANGES *Changes)
{
    unsigned i, slot = 2;
    int ring = PrintMods != 0;
    int rollover = IsRollover(Cur);

    if (!ring && !ModifierTransitions(Prev, Cur[0], 0xFF, Sink, Ctx)) {
        return 0;
    }
    if (!rollover) {
        Changes->Normal = 1;
        for (i = 2; i < 8; i++) {
            wh_u8 k = Prev[i];
            wh_u8 mods;
            if (k <= 3 || InReport(Cur, k)) {
                continue;
            }
            mods = ring && k == 0x46 ? *PrintMods : Cur[0];
            if (!EmitKey(Sink, Ctx, ring, k, KbdCode(k, mods), UKEY_BREAK, mods)) {
                return 0;
            }
            Changes->Released[Changes->NReleased++] = k;
            if (ring) {
                Prev[i] = 0;
            }
        }
    }
    if (ring &&
        (!ModifierTransitions(Prev, Cur[0], (wh_u8)~Cur[0], Sink, Ctx) ||
         !ModifierTransitions(Prev, Cur[0], Cur[0], Sink, Ctx))) {
        return 0;
    }
    if (rollover) {
        return 1;
    }

    for (i = 2; i < 8; i++) {
        wh_u8 k = Cur[i];
        wh_u16 code;
        if (k <= 3 || InReport(Prev, k)) {
            continue;
        }
        code = KbdCode(k, Cur[0]);
        if (code == 0) {
            continue;
        }
        if (!EmitKey(Sink, Ctx, ring, k, code, UKEY_MAKE, Cur[0])) {
            return 0;
        }
        if (ring) {
            if (k == 0x46) {
                *PrintMods = Cur[0];
            }
            /* Breaks have freed a slot for every missing key. */
            while (Prev[slot] != 0) {
                slot++;
            }
            Prev[slot++] = k;
        }
        if (k != 0x48) {
            Changes->Codes[Changes->NPressed] = code;
            Changes->Pressed[Changes->NPressed++] = k;
        }
    }
    /* Keep the report order for the next set of releases. */
    for (i = 0; i < 8; i++) {
        Prev[i] = Cur[i];
    }
    return 1;
}

typedef struct {
    USB_KEY_EVENT *Events;
    hid_u32 Count;
} KBD_BATCH;

static int BatchKeys(void *Ctx, const USB_KEY_EVENT *Events, unsigned Count)
{
    KBD_BATCH *batch = Ctx;

    while (Count && batch->Count < HID_KBD_EVENTS) {
        batch->Events[batch->Count++] = *Events++;
        Count--;
    }
    return 1;
}

hid_u32 HidKbdDiff(HID_KBD_STATE *State, const wh_u8 *Rep, hid_u32 Len,
                   USB_KEY_EVENT *Events, HID_KBD_CHANGES *Changes)
{
    KBD_BATCH batch;
    wh_u8 cur[HID_KBD_BOOT_BYTES];
    unsigned i;

    Changes->Normal = 0;
    Changes->NReleased = 0;
    Changes->NPressed = 0;
    if (Len < 3) {
        return 0;
    }
    if (Len < HID_KBD_BOOT_BYTES) State->ShortReports++;
    for (i = 0; i < HID_KBD_BOOT_BYTES; i++) {
        cur[i] = (hid_u32)i < Len ? Rep[i] : 0;
    }
    batch.Events = Events;
    batch.Count = 0;
    Transitions(State->Prev, cur, 0, BatchKeys, &batch, Changes);
    return batch.Count;
}

void HidKbdRepeatStop(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source)
{
    Source->Active = 0;
    if (Timer->Owner == Source) {
        Timer->Owner = 0;
    }
}

void HidKbdRepeatRelease(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source, wh_u8 Usage)
{
    if (Source && Source->Active && Source->Usage == Usage) {
        HidKbdRepeatStop(Timer, Source);
    }
}

void HidKbdRepeatStart(HID_TYPEMATIC *Timer, HID_KBD_REPEAT *Source,
                       wh_u8 Usage, wh_u16 Code, hid_u32 Now)
{
    Source->Active = 1;
    Source->Usage = Usage;
    Source->Code = Code;
    Source->Next = Now + Timer->Delay;
    Timer->Owner = Source;
}

static int RepeatDue(HID_TYPEMATIC *Timer, hid_u32 Now)
{
    HID_KBD_REPEAT *source = Timer->Owner;

    if (!source || (hid_s32)(Now - source->Next) < 0) {
        return 0;
    }
    source->Next = Now + (Timer->Rate ? 1000 / Timer->Rate : 33);
    return 1;
}

int HidKbdRepeat(HID_TYPEMATIC *Timer, hid_u32 Now, USB_KEY_EVENT *Event)
{
    if (!RepeatDue(Timer, Now)) {
        return 0;
    }
    SetKey(Event, Timer->Owner->Code, UKEY_MAKE);
    return 1;
}

void HidKbdTypematic(HID_TYPEMATIC *Repeat, hid_u32 DelayMs, hid_u32 RateCps)
{
    if (DelayMs >= 100 && DelayMs <= 2000) {
        Repeat->Delay = DelayMs;
    }
    if (RateCps >= 2 && RateCps <= 50) {
        Repeat->Rate = RateCps;
    }
}

wh_u8 HidKbdLedState(hid_u32 Indicators)
{
    return (wh_u8)(((Indicators & ULED_NUM) ? 1 : 0) |
                   ((Indicators & ULED_CAPS) ? 2 : 0) |
                   ((Indicators & ULED_SCROLL) ? 4 : 0));
}

int HidKbdLedService(HID_KBD_LEDS *State, wh_u8 Mask, HID_KBD_LED_WRITE Write, void *Ctx)
{
    if (State->Wanted != Mask) {
        State->Wanted = Mask;
        State->Attempts = 0;
    }
    if (State->Sent == Mask || State->Attempts >= HID_KBD_LED_ATTEMPTS) {
        return 0;
    }
    ++State->Attempts;
    State->Status = Write(Ctx, Mask);
    if (State->Status == 0) {
        State->Sent = Mask;
        return 0;
    }
    return State->Attempts < HID_KBD_LED_ATTEMPTS;
}

typedef struct {
    HID_KBD_EMIT Emit;
    void *Ctx;
} KBD_RING_SINK;

static int RingKeys(void *Ctx, const USB_KEY_EVENT *Events, unsigned Count)
{
    KBD_RING_SINK *ring = Ctx;
    wh_u8 bytes[6];
    unsigned n = 0, i;

    for (i = 0; i < Count; i++) {
        if (Events[i].Flags & UKEY_E0) {
            bytes[n++] = 0xE0;
        }
        if (Events[i].Flags & UKEY_E1) {
            bytes[n++] = 0xE1;
        }
        bytes[n++] = (wh_u8)(Events[i].MakeCode |
                            ((Events[i].Flags & UKEY_BREAK) ? 0x80 : 0));
    }
    return ring->Emit(ring->Ctx, bytes, n);
}

void hidkbd_ring_init(HID_KBD_RING *State, hid_u32 DelayMs, hid_u32 RateCps)
{
    static const HID_TYPEMATIC defaults = HID_TYPEMATIC_DEFAULT;

    HidFill(State, 0, sizeof(*State));
    State->Timer = defaults;
    HidKbdTypematic(&State->Timer, DelayMs, RateCps);
}

void hidkbd_ring_retry(HID_KBD_RING *State, HID_KBD_EMIT Emit, void *Ctx)
{
    KBD_RING_SINK sink;
    HID_KBD_CHANGES changes;
    unsigned i;

    sink.Emit = Emit;
    sink.Ctx = Ctx;
    changes.NReleased = 0;
    changes.NPressed = 0;
    State->Dirty = (wh_u8)!Transitions(State->Delivered, State->Current,
                                       &State->PrintMods,
                                       RingKeys, &sink, &changes);
    for (i = 0; i < changes.NReleased; i++) {
        HidKbdRepeatRelease(&State->Timer, &State->Repeat, changes.Released[i]);
    }
    for (i = 0; i < changes.NPressed; i++) {
        HidKbdRepeatStart(&State->Timer, &State->Repeat, changes.Pressed[i], changes.Codes[i], 0);
        State->RepeatNeedsClock = 1;
    }
}

static void RingRepeatClock(HID_KBD_RING *State, hid_u32 Now)
{
    if (!State->Dirty && State->RepeatNeedsClock) {
        State->Repeat.Next = Now + State->Timer.Delay;
        State->RepeatNeedsClock = 0;
    }
}

int hidkbd_ring_report(HID_KBD_RING *State, const HID_KBD_LAYOUT *Layout,
                       const wh_u8 *Rep, hid_u32 Len, hid_u32 Now,
                       HID_KBD_EMIT Emit, void *Ctx)
{
    wh_u8 converted[HID_KBD_BOOT_BYTES];
    const wh_u8 *Boot = Rep;
    unsigned i;

    if (Layout != 0) {
        if (!HidKbdToBootCounted(Layout, Rep, Len, converted, &State->ShortReports)) {
            return 0;
        }
        Boot = converted;
    } else if (Len < HID_KBD_BOOT_BYTES) {
        if (Len < 3) return 0;
        State->ShortReports++;
        for (i = 0; i < HID_KBD_BOOT_BYTES; i++) {
            converted[i] = (hid_u32)i < Len ? Rep[i] : 0;
        }
        Boot = converted;
    }
    State->Current[0] = Boot[0];
    if (!IsRollover(Boot)) {
        HidFill(State->Current + 2, 0, 6);
        for (i = 2; i < 8; i++) {
            wh_u8 key = Boot[i];
            if (MapUsage(key) && !InReport(State->Current, key)) {
                State->Current[i] = key;
            }
        }
    }
    hidkbd_ring_retry(State, Emit, Ctx);
    RingRepeatClock(State, Now);
    return 1;
}

void hidkbd_ring_reset(HID_KBD_RING *State, HID_KBD_EMIT Emit, void *Ctx)
{
    HidFill(State->Current, 0, sizeof(State->Current));
    HidKbdRepeatStop(&State->Timer, &State->Repeat);
    State->RepeatNeedsClock = 0;
    hidkbd_ring_retry(State, Emit, Ctx);
}

void hidkbd_ring_tick(HID_KBD_RING *State, hid_u32 Now, HID_KBD_EMIT Emit, void *Ctx)
{
    if (State->Dirty) {
        hidkbd_ring_retry(State, Emit, Ctx);
        RingRepeatClock(State, Now);
        return;
    }
    RingRepeatClock(State, Now);
    if (RepeatDue(&State->Timer, Now)) {
        KBD_RING_SINK sink;
        wh_u8 key = State->Repeat.Usage;
        wh_u8 mods = key == 0x46 ? State->PrintMods : State->Delivered[0];

        sink.Emit = Emit;
        sink.Ctx = Ctx;
        State->Dirty = (wh_u8)!EmitKey(RingKeys, &sink, 1, key,
                                       KbdCode(key, mods), UKEY_MAKE, mods);
    }
}
