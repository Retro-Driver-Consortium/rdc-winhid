/*
 * hidparse.c - small HID report descriptor parser.
 *
 * HidParseMouse finds the buttons, X, Y, wheel and horizontal pan fields of
 * a mouse or pointer report; when the device has no mouse collection it
 * falls back to a touch screen / pen (absolute, tip switch = left button)
 * or a touch pad (absolute finger position turned into relative motion).
 */

#include "ptp.h"
#include "hidwalk.h"

/* ---- mouse ---------------------------------------------------------- */

typedef struct _MOUSE_CTX {
    HID_MOUSE_LAYOUT Mouse;         /* mouse / pointer collection */
    HID_MOUSE_LAYOUT Digi[2];       /* touch screen, pen, tablet or touch pad (two: pen + touch) */
    ULONG DigiApp[2];
    UCHAR DigiId[2];                /* report id of each digitizer */
} MOUSE_CTX;

static void MouseItem(void *Ctx, const HP_ITEM *It)
{
    MOUSE_CTX *c = (MOUSE_CTX *)Ctx;
    HID_MOUSE_LAYOUT *l;
    BOOLEAN digi = FALSE;
    ULONG k;

    if (It->Size > 32) return;
    if (It->Main != 8 || (It->Flags & 1) || !(It->Flags & 2)) {
        return;                                     /* input, variable, not constant */
    }
    if (It->AppUsage == 0x00010002 || It->AppUsage == 0x00010001) {
        l = &c->Mouse;
    } else if (It->AppUsage == 0x000D0004 || It->AppUsage == 0x000D0002 || It->AppUsage == 0x000D0001 ||
               It->AppUsage == 0x000D0005) {
        int d;
        if (It->LogicalNo > 1) {
            return;                                 /* only the first contact of a report */
        }
        /* up to two digitizers, each in reports of its own (a pen and a touch screen) */
        for (d = 0; d < 2; d++) {
            if (c->DigiApp[d] == 0 ||
                (c->DigiApp[d] == It->AppUsage && c->DigiId[d] == It->G->ReportId)) {
                break;
            }
        }
        if (d == 2) {
            return;
        }
        c->DigiApp[d] = It->AppUsage;
        c->DigiId[d] = It->G->ReportId;
        l = &c->Digi[d];
        l->App = It->AppUsage;
        digi = TRUE;
    } else {
        return;
    }
    for (k = 0; k < It->Count; k++) {
        ULONG u = UsageAt(It, k);
        if ((u >> 16) == 0x09) {
            /* buttons: a mouse may report 1-3 in one field and 4, 5 in another */
            UCHAR n = (UCHAR)(It->Count - k > 8 ? 8 : It->Count - k);
            UCHAR first = (UCHAR)((u & 0xFFFF) == 0 || (u & 0xFFFF) > 8 ? 1 : (u & 0xFFFF));
            if (!l->Buttons.Valid) {
                SetField(&l->Buttons, It, k, n);
                l->ButtonsFirst = first;
            } else if (!l->Buttons2.Valid && It->G->ReportId == l->Buttons.ReportId &&
                       first > l->ButtonsFirst && first <= 5) {
                SetField(&l->Buttons2, It, k, n);
                l->Buttons2First = first;
            }
            break;
        }
        if (u == 0x00010030 && !l->X.Valid) {
            SetField(&l->X, It, k, 1);
        } else if (u == 0x00010031 && !l->Y.Valid) {
            SetField(&l->Y, It, k, 1);
        } else if (u == 0x00010038 && !l->Wheel.Valid) {
            SetField(&l->Wheel, It, k, 1);
        } else if (u == 0x000C0238 && !l->Pan.Valid) {
            SetField(&l->Pan, It, k, 1);
        } else if (digi && u == 0x000D0042 && !l->Tip.Valid) {
            SetField(&l->Tip, It, k, 1);
        } else if (digi && u == 0x000D0044 && !l->Barrel.Valid) {
            SetField(&l->Barrel, It, k, 1);
        } else if (digi && u == 0x000D0032 && !l->InRange.Valid) {
            SetField(&l->InRange, It, k, 1);
        } else if (digi && u == 0x000D0051 && !l->ContactId.Valid) {
            SetField(&l->ContactId, It, k, 1);
        } else if (digi && u == 0x000D0047 && !l->Conf.Valid) {
            SetField(&l->Conf, It, k, 1);
        } else if (digi && u == 0x000D0045 && !l->Eraser.Valid) {
            SetField(&l->Eraser, It, k, 1);
        } else if (digi && u == 0x000D003C && !l->Invert.Valid) {
            SetField(&l->Invert, It, k, 1);
        } else if (digi && u == 0x000D005A && !l->Barrel2.Valid) {
            SetField(&l->Barrel2, It, k, 1);
        }
    }
}

static int Finish(HID_MOUSE_LAYOUT *l, const HP_REPORT *Reps, int NReps, UCHAR UsesIds)
{
    int i;

    if (!l->X.Valid || !l->Y.Valid || l->X.ReportId != l->Y.ReportId) {
        return USB_ERR_PARAM;
    }
    l->UsesIds = UsesIds;
    l->ReportId = l->X.ReportId;
    if (l->Buttons.Valid && l->Buttons.ReportId != l->ReportId) l->Buttons.Valid = 0;
    if (l->Buttons2.Valid && l->Buttons2.ReportId != l->ReportId) l->Buttons2.Valid = 0;
    if (l->Wheel.Valid && l->Wheel.ReportId != l->ReportId) l->Wheel.Valid = 0;
    if (l->Pan.Valid && l->Pan.ReportId != l->ReportId) l->Pan.Valid = 0;
    if (l->Tip.Valid && l->Tip.ReportId != l->ReportId) l->Tip.Valid = 0;
    if (l->Barrel.Valid && l->Barrel.ReportId != l->ReportId) l->Barrel.Valid = 0;
    if (l->InRange.Valid && l->InRange.ReportId != l->ReportId) l->InRange.Valid = 0;
    if (l->ContactId.Valid && l->ContactId.ReportId != l->ReportId) l->ContactId.Valid = 0;
    if (l->Conf.Valid && l->Conf.ReportId != l->ReportId) l->Conf.Valid = 0;
    if (l->Eraser.Valid && l->Eraser.ReportId != l->ReportId) l->Eraser.Valid = 0;
    if (l->Invert.Valid && l->Invert.ReportId != l->ReportId) l->Invert.Valid = 0;
    if (l->Barrel2.Valid && l->Barrel2.ReportId != l->ReportId) l->Barrel2.Valid = 0;
    for (i = 0; i < NReps; i++) {
        if (Reps[i].Id == l->ReportId) {
            l->ReportBits = Reps[i].Bits[0];
        }
    }
    return USB_OK;
}

static int DigiLayout(MOUSE_CTX *c, int d, const HP_REPORT *reps, int nreps, UCHAR ids, HID_MOUSE_LAYOUT *Out)
{
    if (c->DigiApp[d] == 0 || Finish(&c->Digi[d], reps, nreps, ids) != USB_OK || c->Digi[d].X.Relative) {
        return USB_ERR_PARAM;
    }
    *Out = c->Digi[d];
    Out->Kind = (c->DigiApp[d] == 0x000D0005) ? HID_PTR_TOUCHPAD : HID_PTR_DIGITIZER;
    if (Out->Kind == HID_PTR_DIGITIZER) {
        /* the tip switch is the left button, the barrel switch the right one; a
           pen's buttons in the button page (some tablets) stay */
        if (Out->App == 0x000D0004) {
            Out->Buttons.Valid = 0;
        }
        Out->Buttons2.Valid = 0;
    }
    return USB_OK;
}

int HidParseMouse(const UCHAR *Desc, ULONG Len, HID_MOUSE_LAYOUT *Out)
{
    MOUSE_CTX c;
    HP_REPORT reps[HID_WALK_REPORTS];
    int nreps;
    UCHAR ids;

    UsbMemSet(&c, 0, sizeof(c));
    UsbMemSet(Out, 0, sizeof(*Out));
    HidWalk(Desc, Len, MouseItem, &c, reps, &nreps, &ids);
    if (Finish(&c.Mouse, reps, nreps, ids) == USB_OK) {
        c.Mouse.Tip.Valid = 0;
        *Out = c.Mouse;
        return USB_OK;
    }
    return DigiLayout(&c, 0, reps, nreps, ids, Out);
}

/* A distinct digitizer report alongside the primary pointer report. */
int HidParseMouse2(const UCHAR *Desc, ULONG Len, const HID_MOUSE_LAYOUT *First, HID_MOUSE_LAYOUT *Out)
{
    MOUSE_CTX c;
    HP_REPORT reps[HID_WALK_REPORTS];
    int nreps, d;
    UCHAR ids;

    UsbMemSet(&c, 0, sizeof(c));
    UsbMemSet(Out, 0, sizeof(*Out));
    if (First == NULL || (First->Kind != HID_PTR_DIGITIZER && First->Kind != HID_PTR_MOUSE)) {
        return USB_ERR_PARAM;
    }
    HidWalk(Desc, Len, MouseItem, &c, reps, &nreps, &ids);
    d = First->Kind == HID_PTR_MOUSE ? 0 : 1;
    if (!ids || DigiLayout(&c, d, reps, nreps, ids, Out) != USB_OK || Out->ReportId == First->ReportId ||
        (First->Kind == HID_PTR_MOUSE && Out->Kind != HID_PTR_DIGITIZER)) {
        UsbMemSet(Out, 0, sizeof(*Out));
        return USB_ERR_PARAM;
    }
    return USB_OK;
}

/* ---- precision touch pad -------------------------------------------- */

typedef struct {
    HID_PTP_LAYOUT *Layout;
    PTP_HID_BUTTONS *Buttons;
} HP_PTP;

static void PtpItem(void *Ctx, const HP_ITEM *It)
{
    HP_PTP *ptp = (HP_PTP *)Ctx;
    HID_PTP_LAYOUT *l = ptp->Layout;
    ULONG k;

    if (It->Size > 32) return;
    if (It->Main == 0xB && (It->Flags & 2) && !(It->Flags & 1)) {
        /* Input Mode (0x52) in the configuration collection */
        for (k = 0; k < It->Count; k++) {
            if (UsageAt(It, k) == 0x000D0052 && !l->ModeValid) {
                l->ModeValid = 1;
                l->ModeId = It->G->ReportId;
                l->ModeOff = (USHORT)(It->BitOff + k * It->Size);
                l->ModeSize = (UCHAR)It->Size;
            } else if (UsageAt(It, k) == 0x000D0059 && It->AppUsage == 0x000D0005 &&
                       ptp->Buttons != NULL && !ptp->Buttons->PadType.Valid) {
                SetField(&ptp->Buttons->PadType, It, k, 1);
            }
        }
        return;
    }
    if (It->Main != 8 || It->AppUsage != 0x000D0005 || (It->Flags & 1) || !(It->Flags & 2)) {
        return;
    }
    if (l->Valid && It->G->ReportId != l->ReportId) {
        return;                                     /* another report (diagnostics, ...) */
    }
    for (k = 0; k < It->Count; k++) {
        ULONG u = UsageAt(It, k);
        HID_FIELD *f = NULL;
        if (It->LogicalNo >= 1 && It->LogicalNo <= HID_PTP_FINGERS) {
            HID_PTP_FINGER *fg = &l->F[It->LogicalNo - 1];
            if (u == 0x000D0042) f = &fg->Tip;
            else if (u == 0x000D0047) f = &fg->Conf;
            else if (u == 0x000D0051) f = &fg->Id;
            else if (u == 0x00010030) f = &fg->X;
            else if (u == 0x00010031) f = &fg->Y;
            if (f != NULL && It->LogicalNo > l->NFingers) {
                l->NFingers = (UCHAR)It->LogicalNo;
            }
        }
        if (f == NULL && u == 0x000D0054) f = &l->Count;
        if (f == NULL && u == 0x00090001) f = &l->Button;
        if (f == NULL && ptp->Buttons != NULL && u >= 0x00090002 && u <= 0x00090003) {
            f = &ptp->Buttons->Extra[u - 0x00090002];
        }
        if (f != NULL && !f->Valid) {
            SetField(f, It, k, 1);
            f->Relative = 0;
            if (!l->Valid) {
                l->Valid = 1;
                l->ReportId = It->G->ReportId;
            }
        }
    }
}

int PtpParse(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out, PTP_HID_BUTTONS *Buttons)
{
    HP_PTP ptp;
    HP_REPORT reps[HID_WALK_REPORTS];
    int nreps, i;
    UCHAR ids;

    UsbMemSet(Out, 0, sizeof(*Out));
    ptp.Layout = Out;
    ptp.Buttons = Buttons;
    if (Buttons != NULL) UsbMemSet(Buttons, 0, sizeof(*Buttons));
    HidWalk(Desc, Len, PtpItem, &ptp, reps, &nreps, &ids);
    Out->UsesIds = ids;
    if (!Out->Valid || Out->NFingers == 0 || !Out->F[0].X.Valid || !Out->F[0].Y.Valid || !Out->F[0].Tip.Valid) {
        Out->Valid = 0;
        return USB_ERR_PARAM;
    }
    for (i = 0; i < nreps; i++) {
        if (Out->ModeValid && reps[i].Id == Out->ModeId) {
            Out->ModeBits = reps[i].Bits[2];
        }
        if (Buttons != NULL && Buttons->PadType.Valid && reps[i].Id == Buttons->PadType.ReportId) {
            Buttons->PadTypeBits = reps[i].Bits[2];
        }
    }
    return USB_OK;
}

int HidParsePtp(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out)
{
    return PtpParse(Desc, Len, Out, NULL);
}
