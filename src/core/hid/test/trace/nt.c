/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "fixture.h"
#include "ptp.h"
#include "hidkeyboard.h"

void TraceWalk(const UCHAR *desc, ULONG len);

static ULONG Now = 1000;
static const UCHAR *FieldReport;

void UsbMemSet(void *dst, int val, ULONG len) { memset(dst, val, len); }
void UsbMemCpy(void *dst, const void *src, ULONG len) { memcpy(dst, src, len); }
int UsbMemCmp(const void *a, const void *b, ULONG len) { return memcmp(a, b, len); }
void *OsAlloc(ULONG len) { return calloc(1, len); }
void OsFree(void *ptr) { free(ptr); }
ULONG OsTimeMs(void) { return Now; }
OS_IRQL OsLock(void) { return 0; }
void OsUnlock(OS_IRQL irql) { (void)irql; }
void OsWakeWorker(void) { puts("wake-worker"); }
ULONG OsGetConfig(const char *key, ULONG fallback) { (void)key; return fallback; }
void UsbLog(ULONG level, const char *fmt, ...) { (void)level; (void)fmt; }

static void Keys(void *ctx, const USB_KEY_EVENT *events, ULONG count)
{
    ULONG i;

    printf("keys clock=%lu context=%d count=%lu", Now, ctx != NULL, count);
    for (i = 0; i < count; i++) printf(" %02x/%02x", events[i].MakeCode, events[i].Flags);
    putchar('\n');
}

void OsKbdInput(const USB_KEY_EVENT *events, ULONG count) { Keys(NULL, events, count); }

void OsMouseInput(const USB_MOUSE_EVENT *e)
{
    printf("mouse-event %u %d %d %u %ld %ld\n",
           e->ButtonFlags, e->Wheel, e->Pan, e->Absolute, e->X, e->Y);
}

static int LedStatus;

static int Leds(void *ctx, UCHAR mask)
{
    printf("led-callback clock=%lu context=%d mask=%u\n", Now, ctx != NULL, mask);
    return LedStatus;
}

static void Keyboard(ULONG len)
{
    HID_KBD_LAYOUT k;
    UCHAR boot[8], payload[64];
    ULONG size, delay, rate;
    unsigned i, indicators;
    char op;
    void *dev;
    int rc = HidParseKeyboard(Descriptor, len, &k);

    printf("keyboard rc=%d found=%u ids=%u id=%u bits=%u\n",
           rc, k.Found, k.UsesIds, k.ReportId, k.ReportBits);
    printf("array valid=%u size=%u count=%u min=%u off=%u logmin=%ld\n",
           k.Arr, k.ArrSize, k.ArrCount, k.ArrMin, k.ArrOff, k.ArrLogMin);
    printf("bitmap valid=%u min=%u count=%u off=%u\n", k.Bmp, k.BmpMin, k.BmpCount, k.BmpOff);
    printf("modifier-offsets");
    for (i = 0; i < 8; i++) printf(" %u", k.ModOff[i]);
    printf("\nled-layout valid=%u id=%u bits=%u offsets=%u,%u,%u\n",
           k.LedValid, k.LedId, k.LedBits, k.LedOff[0], k.LedOff[1], k.LedOff[2]);
    for (i = 0; i < 8; i++) {
        size = HidKbdLedReport(&k, (UCHAR)i, payload, sizeof(payload));
        printf("led-mask %u ", i);
        Bytes("payload", payload, (unsigned)size);
    }
    printf("led-short-buffer %lu\n", HidKbdLedReport(&k, 7, payload, 0));

    dev = HidExtAddKeyboard(Leds, &k);
    printf("add %d\n", dev != NULL);
    if (!dev || rc != USB_OK) exit(2);
#ifdef PLAT_HIDI_WDM
    HidExtSetKbdOutput(dev, Keys, &k);
#endif
    while (scanf(" %c", &op) == 1) {
        switch (op) {
        case 'r':
            size = ReadBytes(Report, sizeof(Report));
            Bytes("report", Report, (unsigned)size);
            memset(boot, 0xcc, sizeof(boot));
            rc = HidKbdToBoot(&k, Report, size, boot);
            printf("to-boot rc=%d ", rc);
            Bytes("boot", boot, sizeof(boot));
            if (rc) HidExtReport(dev, boot, sizeof(boot));
            break;
        case 'b':
            size = ReadBytes(Report, sizeof(Report));
            Bytes("direct-boot", Report, (unsigned)size);
            HidExtReport(dev, Report, size);
            break;
        case 't':
            if (scanf("%lu", &Now) != 1) exit(2);
            printf("tick clock=%lu\n", Now);
            HidTick();
            break;
        case 'y':
            if (scanf("%lu %lu", &delay, &rate) != 2) exit(2);
            printf("typematic delay=%lu rate=%lu\n", delay, rate);
            HidSetTypematic(delay, rate);
            break;
        case 'l':
            if (scanf("%u", &indicators) != 1) exit(2);
            printf("set-leds indicators=%u\n", indicators);
            HidSetLeds(indicators);
            HidService();
            break;
        default:
            exit(2);
        }
    }
    puts("remove");
    HidExtRemove(dev);
}

static void Field(const char *name, const HID_FIELD *f, int decode, ULONG len)
{
    unsigned i;

    printf("field %s %u %u %u %u %u %u %u %ld %ld", name,
           f->Valid, f->ReportId, f->Size, f->Signed, f->Relative,
           f->Count, f->Offset, f->Min, f->Max);
    if (decode && f->Valid) {
        for (i = 0; i < f->Count; i++) printf(" %ld", HidGetField(FieldReport, len, f, i));
    }
    putchar('\n');
}

#define FIELD(layout, name) Field(#name, &(layout)->name, decode, len)

static void Mouse(const HID_MOUSE_LAYOUT *m, int decode, ULONG len)
{
    printf("mouse-layout ids=%u id=%u bits=%u kind=%u first=%u second=%u app=%lx\n",
           m->UsesIds, m->ReportId, m->ReportBits, m->Kind, m->ButtonsFirst, m->Buttons2First, m->App);
    FIELD(m, Buttons); FIELD(m, Buttons2); FIELD(m, X); FIELD(m, Y);
    FIELD(m, Wheel); FIELD(m, Pan); FIELD(m, Tip); FIELD(m, Barrel);
    FIELD(m, InRange); FIELD(m, ContactId); FIELD(m, Conf);
    FIELD(m, Eraser); FIELD(m, Invert); FIELD(m, Barrel2);
}

static void Pad(const HID_PTP_LAYOUT *p, int decode, ULONG len)
{
    unsigned i;

    printf("ptp valid=%u ids=%u id=%u fingers=%u mode=%u,%u,%u,%u,%u\n",
           p->Valid, p->UsesIds, p->ReportId, p->NFingers,
           p->ModeValid, p->ModeId, p->ModeSize, p->ModeOff, p->ModeBits);
    for (i = 0; i < HID_PTP_FINGERS; i++) {
        const HID_PTP_FINGER *finger = &p->F[i];

        printf("finger %u\n", i);
        FIELD(finger, Tip); FIELD(finger, Conf); FIELD(finger, Id);
        FIELD(finger, X); FIELD(finger, Y);
    }
    FIELD(p, Count); FIELD(p, Button);
}

static void PadButtons(const PTP_HID_BUTTONS *buttons, int decode, ULONG len)
{
    FIELD(buttons, Extra[0]); FIELD(buttons, Extra[1]);
    Field("PadType", &buttons->PadType, 0, 0);
    printf("pad-type-bits %u\n", buttons->PadTypeBits);
}

static void Pointer(ULONG len)
{
    HID_MOUSE_LAYOUT mouse, second;
    HID_PTP_LAYOUT ptp, extended;
    PTP_HID_BUTTONS buttons;
    int a, b = USB_ERR_PARAM, c, d;
    char op;

    memset(&second, 0, sizeof(second));
    a = HidParseMouse(Descriptor, len, &mouse);
    if (a == USB_OK) b = HidParseMouse2(Descriptor, len, &mouse, &second);
    printf("mouse rc=%d\n", a);
    Mouse(&mouse, 0, 0);
    printf("mouse2 called=%d rc=%d\n", a == USB_OK, b);
    Mouse(&second, 0, 0);
    c = HidParsePtp(Descriptor, len, &ptp);
    d = PtpParse(Descriptor, len, &extended, &buttons);
    printf("HidParsePtp rc=%d\n", c);
    Pad(&ptp, 0, 0);
    printf("PtpParse rc=%d\n", d);
    Pad(&extended, 0, 0);
    PadButtons(&buttons, 0, 0);
    while (scanf(" %c", &op) == 1) {
        const HID_MOUSE_LAYOUT *m;

        if (op != 'r' && op != 'f') exit(2);
        len = ReadBytes(Report, sizeof(Report));
        Bytes(op == 'r' ? "report" : "feature", Report, (unsigned)len);
        if (op == 'f') {
            if (d == USB_OK && len && Report[0] == buttons.PadType.ReportId) {
                printf("pad-type-value %ld\n", HidGetField(Report + 1, len - 1, &buttons.PadType, 0));
            }
            continue;
        }
        m = a == USB_OK && (!mouse.UsesIds || (len && Report[0] == mouse.ReportId)) ? &mouse : NULL;
        if (b == USB_OK && len && Report[0] == second.ReportId) m = &second;
        if (c == USB_OK && (!ptp.UsesIds || (len && Report[0] == ptp.ReportId))) {
            FieldReport = Report + (ptp.UsesIds != 0);
            Pad(&extended, 1, len - (ptp.UsesIds != 0));
            PadButtons(&buttons, 1, len - (ptp.UsesIds != 0));
        }
        if (m) {
            FieldReport = Report + (m->UsesIds != 0);
            Mouse(m, 1, len - (m->UsesIds != 0));
        }
    }
}

int main(int argc, char **argv)
{
    unsigned len = ReadBytes(Descriptor, sizeof(Descriptor));

    if (argc != 2) return 2;
    TraceWalk(Descriptor, len);
    switch (argv[1][0]) {
    case 'k': Keyboard(len); break;
    case 'p': Pointer(len); break;
    case 'w': break;
    default: return 2;
    }
    return 0;
}
