/* SPDX-License-Identifier: GPL-2.0-or-later */
/* HID report descriptor walker, split from nt/hidparse.c. */

#include "hidwalk.h"

#define MAX_USAGES      32
#define MAX_STACK       8

void HidFill(void *Dst, wh_u8 Value, hid_u32 Count)
{
    wh_u8 *bytes = Dst;

    while (Count--) {
        *bytes++ = Value;
    }
}

static hid_s32 SignExtend(hid_u32 v, int size)
{
    if (size == 1) return (hid_s32)(wh_s8)(wh_u8)v;
    if (size == 2) return (hid_s32)(wh_s16)(wh_u16)v;
    return (hid_s32)v;
}

hid_u32 UsageAt(const HP_ITEM *It, hid_u32 k)
{
    if (It->HasRange) {
        hid_u32 u = It->UMin + k;
        if (u < It->UMin) return It->UMax;
        return u > It->UMax ? It->UMax : u;
    }
    if (It->NUsages != 0) {
        return It->Usages[k < It->NUsages ? k : It->NUsages - 1];
    }
    return 0;
}

/* walks the descriptor; returns the report table so callers can get the
   total size of a report */
static int Walk(const wh_u8 *Desc, hid_u32 Len, HP_CALLBACK Cb, void *Ctx,
                HP_REPORT *Reps, int *NReps, wh_u8 *UsesIds, int bounded)
{
    HP_GLOBAL g;
    HP_GLOBAL stack[MAX_STACK];
    unsigned sp = 0;
    hid_u32 skippedPushes = 0;
    hid_u32 usages[MAX_USAGES];
    hid_u32 nusages = 0;
    hid_u32 umin = 0, umax = 0;
    int hasMin = 0, hasMax = 0;
    hid_u32 appUsage = 0;
    hid_u32 collStack[8];
    wh_u8 logical = 0;
    hid_u32 depth = 0, appDepth = 0;
    int appExplicit = 0;
    unsigned appNo = 0;
    int keyboardSeen = 0, firstKeyboard = 0;
    int nids = 1, result = HID_PARSE_OK;
    hid_u32 pos = 0;
    int i;

    HidFill(&g, 0, sizeof(g));
    HidFill(Reps, 0, sizeof(HP_REPORT) * HID_WALK_REPORTS);
    *UsesIds = 0;
    *NReps = 0;
    collStack[0] = 0;

    while (pos < Len) {
        wh_u8 prefix = Desc[pos];
        hid_u32 size, type, tag;
        hid_u32 data = 0;

        if (prefix == 0xFE) {
            if (Len - pos < 3) {
                if (bounded) return HID_PARSE_TRUNCATED;
                break;
            }
            if ((hid_u32)Desc[pos + 1] > Len - pos - 3) {
                if (bounded) return HID_PARSE_TRUNCATED;
                break;
            }
            pos += 3 + Desc[pos + 1];
            continue;
        }
        size = prefix & 3;
        if (size == 3) {
            size = 4;
        }
        type = (prefix >> 2) & 3;
        tag = prefix >> 4;
        if (size > Len - pos - 1) {
            if (bounded) return HID_PARSE_TRUNCATED;
            break;
        }
        for (i = 0; i < (int)size; i++) {
            data |= (hid_u32)Desc[pos + 1 + i] << (8 * i);
        }
        pos += 1 + size;

        if (type == 1) {
            switch (tag) {
            case 0x0: g.UsagePage = data; break;
            case 0x1: g.LogMin = SignExtend(data, (int)size); break;
            case 0x2: g.LogMaxRaw = data; g.LogMaxSize = (wh_u8)size; g.LogMax = SignExtend(data, (int)size); break;
            case 0x7:
                if (!bounded && data > 0xFFFFUL) {
                    *NReps = nids;
                    return HID_PARSE_INVALID;
                }
                g.ReportSize = data;
                break;
            case 0x8:
                if (data == 0 || data > 0xFF) {
                    *NReps = nids;
                    return HID_PARSE_INVALID;
                }
                g.ReportId = (wh_u8)data;
                *UsesIds = 1;
                break;
            case 0x9: g.ReportCount = data; break;
            case 0xA:
                if (sp < MAX_STACK) {
                    stack[sp++] = g;
                } else {
                    skippedPushes++;
                }
                break;
            case 0xB:
                if (skippedPushes) skippedPushes--;
                else if (sp > 0) g = stack[--sp];
                else if (bounded) return HID_PARSE_INVALID;
                break;
            default: break;
            }
            if (g.LogMin >= 0 && g.LogMaxSize != 0) {
                g.LogMax = (hid_s32)g.LogMaxRaw;
            }
            continue;
        }
        if (type == 2) {
            hid_u32 full = (size == 4) ? data : ((g.UsagePage << 16) | data);
            switch (tag) {
            case 0x0:
                if (nusages < MAX_USAGES) usages[nusages++] = full;
                break;
            case 0x1: umin = full; hasMin = 1; break;
            case 0x2: umax = full; hasMax = 1; break;
            default: break;
            }
            continue;
        }
        if (type != 0) {
            continue;
        }

        /* main item */
        if (tag == 0xA) {
            hid_u32 u = nusages ? usages[0] : (hasMin ? umin : 0);
            if (depth == 0) {
                logical = 0;
                appNo++;
            } else if (data == 2) {
                logical++;
            }
            depth++;
            if (appDepth == 0 && data == 1) {
                appUsage = u;
                appExplicit = nusages != 0;
                appDepth = depth;
                if (depth > 1) appNo++;
                firstKeyboard = appUsage == 0x00010006 && !keyboardSeen;
                if (firstKeyboard) keyboardSeen = 1;
            }
            if (depth < 8) {
                collStack[depth] = u;
            }
        } else if (tag == 0xC) {
            if (bounded && depth == 0) return HID_PARSE_INVALID;
            if (depth == appDepth) {
                appDepth = 0;
                firstKeyboard = 0;
                appUsage = 0;
                appExplicit = 0;
                if (depth > 1) appNo++;
            }
            if (depth > 0) depth--;
        } else if (tag == 0x8 || tag == 0x9 || tag == 0xB) {
            int slot;
            int kind = (tag == 0x8) ? 0 : (tag == 0x9) ? 1 : 2;
            HP_ITEM it;

            if (bounded && (g.ReportSize == 0 || g.ReportCount == 0)) {
                nusages = 0;
                hasMin = hasMax = 0;
                continue;
            }
            for (slot = 0; slot < nids; slot++) {
                if (Reps[slot].Id == g.ReportId) {
                    break;
                }
            }
            if (slot == nids) {
                if (nids == HID_WALK_REPORTS) {
                    result = HID_WALK_ID_OVERFLOW;
                    /* Let the keyboard identify its keys even without an offset. */
                    if (!bounded || !firstKeyboard || kind != 0) {
                        nusages = 0;
                        hasMin = hasMax = 0;
                        continue;
                    }
                } else {
                    Reps[nids++].Id = g.ReportId;
                }
            }
            it.AppUsage = appUsage;
            it.AppExplicit = appExplicit;
            it.CollUsage = collStack[depth < 8 ? depth : 7];
            it.Main = (wh_u8)tag;
            it.LogicalNo = logical;
            it.Flags = data;
            it.G = &g;
            it.BitOff = slot < nids ? Reps[slot].Bits[kind] : 0;
            it.Count = bounded && g.ReportCount > 65535UL ? 65535UL : g.ReportCount;
            it.Size = g.ReportSize;
            it.Usages = usages;
            it.NUsages = nusages;
            it.UMin = umin;
            it.UMax = umax;
            it.HasRange = hasMin && hasMax;
            it.HasMin = hasMin;
            it.AppNo = depth ? appNo : 0;
            it.FirstKeyboard = (wh_u8)firstKeyboard;
            if (Cb != 0 && g.ReportSize != 0) {
                Cb(Ctx, &it);
            }
            if (slot < nids) {
                if (bounded && g.ReportCount > (65535UL - it.BitOff) / g.ReportSize) {
                    Reps[slot].TooLong |= (wh_u8)(1 << kind);
                    Reps[slot].Bits[kind] = 65535U;
                } else {
                    Reps[slot].Bits[kind] = (wh_u16)(it.BitOff + g.ReportCount * g.ReportSize);
                }
            }
        }
        nusages = 0;
        hasMin = 0;
        hasMax = 0;
    }
    if (bounded && (depth != 0 || sp != 0 || skippedPushes != 0)) {
        return HID_PARSE_INVALID;
    }
    *NReps = nids;
    return result;
}

int HidWalk(const wh_u8 *Desc, hid_u32 Len, HP_CALLBACK Cb, void *Ctx,
            HP_REPORT *Reps, int *NReps, wh_u8 *UsesIds)
{
    return Walk(Desc, Len, Cb, Ctx, Reps, NReps, UsesIds, 0);
}

int HidWalkBounded(const wh_u8 *Desc, hid_u32 Len, HP_CALLBACK Cb, void *Ctx,
                   HP_REPORT *Reps, int *NReps, wh_u8 *UsesIds)
{
    return Walk(Desc, Len, Cb, Ctx, Reps, NReps, UsesIds, 1);
}

void SetField(HID_FIELD *f, const HP_ITEM *It, hid_u32 k, wh_u8 Count)
{
    f->Valid = 1;
    f->ReportId = It->G->ReportId;
    f->Size = (wh_u8)It->Size;
    f->Count = Count;
    f->Offset = (wh_u16)(It->BitOff + k * It->Size);
    f->Min = It->G->LogMin;
    f->Max = It->G->LogMax;
    f->Signed = (wh_u8)(It->G->LogMin < 0);
    f->Relative = (wh_u8)((It->Flags & 4) ? 1 : 0);
}

hid_u32 GetBits(const wh_u8 *Rep, hid_u32 Len, hid_u32 Bit, hid_u32 Size)
{
    hid_u32 v = 0, i;

    if (Size > 32) Size = 32;
    if (Size == 0 || Bit > (hid_u32)-1 - (Size - 1) ||
        ((Bit + (Size - 1)) >> 3) >= Len) {
        return 0;
    }
    for (i = 0; i < Size; i++) {
        hid_u32 b = Bit + i;
        if (Rep[b >> 3] & (1 << (b & 7))) {
            v |= 1UL << i;
        }
    }
    return v;
}

hid_s32 HidGetField(const wh_u8 *Report, hid_u32 Len, const HID_FIELD *F, hid_u32 Index)
{
    hid_u32 bit = F->Offset + Index * F->Size;
    hid_u32 v;

    if (!F->Valid || F->Size == 0 || bit + F->Size > Len * 8) {
        return 0;
    }
    v = GetBits(Report, Len, bit, F->Size);
    if (F->Signed && F->Size < 32 && (v & (1UL << (F->Size - 1)))) {
        v |= ~0UL << F->Size;
    }
    return (hid_s32)v;
}
