/*
 * usb-mtouch: a USB HID multitouch touch screen (or pen digitizer) for TOUCHWIN's QEMU tests.
 *
 * A Windows 8 style touch screen: two contacts per report (Tip Switch, Confidence, In Range,
 * Contact Identifier, X, Y, Width, Height), Scan Time and Contact Count (hybrid mode: a frame
 * of more contacts comes in several reports, the count in the first), the Contact Count
 * Maximum feature, and a Device Configuration collection whose Device Mode feature switches
 * the device between mouse mode (0: an absolute mouse, report 4) and multi-input mode (2).
 * The variant "pen" is a pen digitizer (tip, barrel, eraser, in range, pressure).
 *
 * The device plays gestures written to its QOM property "script" at run time
 * (qom-set /machine/peripheral/<id> script "..."), commands separated by ';':
 *   d <id> <x> <y>      a finger (contact id) down, or moved; x, y 0 - 32767
 *   u <id>              the finger up
 *   p <flags> <x> <y>   the pen (variant pen): flags 1 tip, 2 in range, 4 barrel, 8 eraser
 *   s                   send a frame (the current contacts)
 *   w <ms>              wait
 *   l <id> <x> <y> <steps> <ms>   move finger id from where it is to x, y in steps, a frame each
 *   z <id1> <id2> <d> <steps> <ms>  move two fingers apart (d > 0) or together (d < 0) along X
 *   m <id1> <id2> <dx> <dy> <steps> <ms>  move two fingers together by dx, dy
 * Properties: variant (mt, pen), mode (Device Mode at reset, default 0 = mouse mode), maxc
 * (Contact Count Maximum, default 5), rate (ms: frames repeated while a finger is down, 0 off),
 * trace (log the requests and reports on stderr).
 *
 * Copyright (C) 2026 ages2001. Part of TOUCHWIN; QEMU code under GPL-2.0-only.
 */
#include "qemu/osdep.h"
#include "hw/usb.h"
#include "desc.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "hw/qdev-properties.h"
#include "qom/object.h"
#include "qom/object_interfaces.h"

/* BEGIN MTOUCH DESC */
static const uint8_t mt_report_desc[] = {
    0x05, 0x0D,             /* Usage Page (Digitizers) */
    0x09, 0x04,             /* Usage (Touch Screen) */
    0xA1, 0x01,             /* Collection (Application) */
    0x85, 0x01,             /*   Report ID (1) */
    /* finger 1 */
    0x09, 0x22,             /*   Usage (Finger) */
    0xA1, 0x02,             /*   Collection (Logical) */
    0x05, 0x0D,             /*     Usage Page (Digitizers) */
    0x09, 0x42,             /*     Usage (Tip Switch) */
    0x09, 0x47,             /*     Usage (Confidence) */
    0x09, 0x32,             /*     Usage (In Range) */
    0x15, 0x00,             /*     Logical Minimum (0) */
    0x25, 0x01,             /*     Logical Maximum (1) */
    0x75, 0x01,             /*     Report Size (1) */
    0x95, 0x03,             /*     Report Count (3) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x95, 0x05,             /*     Report Count (5) */
    0x81, 0x03,             /*     Input (Const) */
    0x09, 0x51,             /*     Usage (Contact Identifier) */
    0x25, 0x7F,             /*     Logical Maximum (127) */
    0x75, 0x08,             /*     Report Size (8) */
    0x95, 0x01,             /*     Report Count (1) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x05, 0x01,             /*     Usage Page (Generic Desktop) */
    0x26, 0xFF, 0x7F,       /*     Logical Maximum (32767) */
    0x75, 0x10,             /*     Report Size (16) */
    0x55, 0x0E,             /*     Unit Exponent (-2) */
    0x65, 0x11,             /*     Unit (cm) */
    0x35, 0x00,             /*     Physical Minimum (0) */
    0x46, 0xB5, 0x04,       /*     Physical Maximum (1205) */
    0x09, 0x30,             /*     Usage (X) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x46, 0x8A, 0x03,       /*     Physical Maximum (906) */
    0x09, 0x31,             /*     Usage (Y) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x05, 0x0D,             /*     Usage Page (Digitizers) */
    0x09, 0x48,             /*     Usage (Width) */
    0x09, 0x49,             /*     Usage (Height) */
    0x95, 0x02,             /*     Report Count (2) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0xC0,                   /*   End Collection */
    /* finger 2 */
    0x09, 0x22, 0xA1, 0x02, 0x05, 0x0D, 0x09, 0x42, 0x09, 0x47, 0x09, 0x32, 0x15, 0x00,
    0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02, 0x95, 0x05, 0x81, 0x03, 0x09, 0x51,
    0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, 0x05, 0x01, 0x26, 0xFF, 0x7F, 0x75,
    0x10, 0x55, 0x0E, 0x65, 0x11, 0x35, 0x00, 0x46, 0xB5, 0x04, 0x09, 0x30, 0x81, 0x02,
    0x46, 0x8A, 0x03, 0x09, 0x31, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x48, 0x09, 0x49, 0x95,
    0x02, 0x81, 0x02, 0xC0,
    0x05, 0x0D,             /*   Usage Page (Digitizers) */
    0x55, 0x0C,             /*   Unit Exponent (-4) */
    0x66, 0x01, 0x10,       /*   Unit (seconds) */
    0x47, 0xFF, 0xFF, 0x00, 0x00, /* Physical Maximum (65535) */
    0x27, 0xFF, 0xFF, 0x00, 0x00, /* Logical Maximum (65535) */
    0x75, 0x10,             /*   Report Size (16) */
    0x95, 0x01,             /*   Report Count (1) */
    0x09, 0x56,             /*   Usage (Scan Time) */
    0x81, 0x02,             /*   Input (Data, Var, Abs) */
    0x09, 0x54,             /*   Usage (Contact Count) */
    0x25, 0x7F,             /*   Logical Maximum (127) */
    0x75, 0x08,             /*   Report Size (8) */
    0x81, 0x02,             /*   Input (Data, Var, Abs) */
    0x85, 0x02,             /*   Report ID (2) */
    0x09, 0x55,             /*   Usage (Contact Count Maximum) */
    0x25, 0x0A,             /*   Logical Maximum (10) */
    0xB1, 0x02,             /*   Feature (Data, Var, Abs) */
    0xC0,                   /* End Collection */
    0x09, 0x0E,             /* Usage (Device Configuration) */
    0xA1, 0x01,             /* Collection (Application) */
    0x85, 0x03,             /*   Report ID (3) */
    0x09, 0x23,             /*   Usage (Device Settings) */
    0xA1, 0x02,             /*   Collection (Logical) */
    0x09, 0x52,             /*     Usage (Device Mode) */
    0x09, 0x53,             /*     Usage (Device Identifier) */
    0x15, 0x00,             /*     Logical Minimum (0) */
    0x25, 0x0A,             /*     Logical Maximum (10) */
    0x75, 0x08,             /*     Report Size (8) */
    0x95, 0x02,             /*     Report Count (2) */
    0xB1, 0x02,             /*     Feature (Data, Var, Abs) */
    0xC0,                   /*   End Collection */
    0xC0,                   /* End Collection */
    0x05, 0x01,             /* Usage Page (Generic Desktop) */
    0x09, 0x02,             /* Usage (Mouse) */
    0xA1, 0x01,             /* Collection (Application) */
    0x85, 0x04,             /*   Report ID (4) */
    0x09, 0x01,             /*   Usage (Pointer) */
    0xA1, 0x00,             /*   Collection (Physical) */
    0x05, 0x09,             /*     Usage Page (Button) */
    0x19, 0x01,             /*     Usage Minimum (1) */
    0x29, 0x02,             /*     Usage Maximum (2) */
    0x15, 0x00,             /*     Logical Minimum (0) */
    0x25, 0x01,             /*     Logical Maximum (1) */
    0x75, 0x01,             /*     Report Size (1) */
    0x95, 0x02,             /*     Report Count (2) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x95, 0x06,             /*     Report Count (6) */
    0x81, 0x03,             /*     Input (Const) */
    0x05, 0x01,             /*     Usage Page (Generic Desktop) */
    0x26, 0xFF, 0x7F,       /*     Logical Maximum (32767) */
    0x75, 0x10,             /*     Report Size (16) */
    0x95, 0x02,             /*     Report Count (2) */
    0x09, 0x30,             /*     Usage (X) */
    0x09, 0x31,             /*     Usage (Y) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0xC0,                   /*   End Collection */
    0xC0,                   /* End Collection */
};

static const uint8_t pen_report_desc[] = {
    0x05, 0x0D,             /* Usage Page (Digitizers) */
    0x09, 0x02,             /* Usage (Pen) */
    0xA1, 0x01,             /* Collection (Application) */
    0x85, 0x05,             /*   Report ID (5) */
    0x09, 0x20,             /*   Usage (Stylus) */
    0xA1, 0x00,             /*   Collection (Physical) */
    0x09, 0x42,             /*     Usage (Tip Switch) */
    0x09, 0x44,             /*     Usage (Barrel Switch) */
    0x09, 0x45,             /*     Usage (Eraser) */
    0x09, 0x3C,             /*     Usage (Invert) */
    0x09, 0x32,             /*     Usage (In Range) */
    0x15, 0x00,             /*     Logical Minimum (0) */
    0x25, 0x01,             /*     Logical Maximum (1) */
    0x75, 0x01,             /*     Report Size (1) */
    0x95, 0x05,             /*     Report Count (5) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x95, 0x03,             /*     Report Count (3) */
    0x81, 0x03,             /*     Input (Const) */
    0x05, 0x01,             /*     Usage Page (Generic Desktop) */
    0x26, 0xFF, 0x7F,       /*     Logical Maximum (32767) */
    0x75, 0x10,             /*     Report Size (16) */
    0x95, 0x01,             /*     Report Count (1) */
    0x09, 0x30,             /*     Usage (X) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x09, 0x31,             /*     Usage (Y) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0x05, 0x0D,             /*     Usage Page (Digitizers) */
    0x26, 0xFF, 0x03,       /*     Logical Maximum (1023) */
    0x09, 0x30,             /*     Usage (Tip Pressure) */
    0x81, 0x02,             /*     Input (Data, Var, Abs) */
    0xC0,                   /*   End Collection */
    0xC0,                   /* End Collection */
};
/* END MTOUCH DESC */

#define MT_REPORT_LEN   (1 + 2 * 10 + 2 + 1)    /* id, 2 contacts, scan time, count */
#define MT_QUEUE        64
#define MT_MAXF         10
#define MT_MAXCMD       512

typedef struct MTCmd {
    char op;
    int32_t a[6];
} MTCmd;

struct USBMTouchState {
    USBDevice dev;
    USBEndpoint *intr;
    char *variant;
    uint32_t mode_start, maxc, rate;
    bool trace;
    int pen;
    uint8_t mode;
    /* contacts */
    struct { int used, id; int32_t x, y; } f[MT_MAXF];
    uint8_t penflags;
    int32_t penx, peny;
    uint16_t scan;
    /* the report queue */
    uint8_t q[MT_QUEUE][32];
    uint8_t qlen[MT_QUEUE];
    int qh, qt;
    /* the script */
    MTCmd *cmd;
    int ncmd, pc;
    int sub;                /* step of an l / z command */
    QEMUTimer *timer, *rtimer;
};

#define TYPE_USB_MTOUCH "usb-mtouch"
OBJECT_DECLARE_SIMPLE_TYPE(USBMTouchState, USB_MTOUCH)

enum { STR_MANUFACTURER = 1, STR_PRODUCT, STR_SERIAL, STR_PRODUCT_PEN };

static const USBDescStrings desc_strings = {
    [STR_MANUFACTURER] = "TOUCHWIN",
    [STR_PRODUCT]      = "TOUCHWIN Test Touch Screen",
    [STR_SERIAL]       = "TW0001",
    [STR_PRODUCT_PEN]  = "TOUCHWIN Test Pen",
};

static USBDescIface desc_iface_mt = {
    .bInterfaceNumber   = 0,
    .bNumEndpoints      = 1,
    .bInterfaceClass    = USB_CLASS_HID,
    .bInterfaceSubClass = 0,
    .bInterfaceProtocol = 0,
    .ndesc              = 1,
    .descs = (USBDescOther[]) {
        {
            .data = (uint8_t[]) {
                0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22,
                sizeof(mt_report_desc) & 0xFF, sizeof(mt_report_desc) >> 8,
            },
        },
    },
    .eps = (USBDescEndpoint[]) {
        {
            .bEndpointAddress = USB_DIR_IN | 0x01,
            .bmAttributes     = USB_ENDPOINT_XFER_INT,
            .wMaxPacketSize   = 64,
            .bInterval        = 4,
        },
    },
};

static USBDescIface desc_iface_pen = {
    .bInterfaceNumber   = 0,
    .bNumEndpoints      = 1,
    .bInterfaceClass    = USB_CLASS_HID,
    .ndesc              = 1,
    .descs = (USBDescOther[]) {
        {
            .data = (uint8_t[]) {
                0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22,
                sizeof(pen_report_desc) & 0xFF, sizeof(pen_report_desc) >> 8,
            },
        },
    },
    .eps = (USBDescEndpoint[]) {
        {
            .bEndpointAddress = USB_DIR_IN | 0x01,
            .bmAttributes     = USB_ENDPOINT_XFER_INT,
            .wMaxPacketSize   = 16,
            .bInterval        = 4,
        },
    },
};

static const USBDescDevice desc_device_mt = {
    .bcdUSB = 0x0200, .bMaxPacketSize0 = 64, .bNumConfigurations = 1,
    .confs = (USBDescConfig[]) {
        {
            .bNumInterfaces = 1, .bConfigurationValue = 1,
            .bmAttributes = USB_CFG_ATT_ONE, .bMaxPower = 50,
            .nif = 1, .ifs = &desc_iface_mt,
        },
    },
};

static const USBDescDevice desc_device_pen = {
    .bcdUSB = 0x0200, .bMaxPacketSize0 = 64, .bNumConfigurations = 1,
    .confs = (USBDescConfig[]) {
        {
            .bNumInterfaces = 1, .bConfigurationValue = 1,
            .bmAttributes = USB_CFG_ATT_ONE, .bMaxPower = 50,
            .nif = 1, .ifs = &desc_iface_pen,
        },
    },
};

/* pid.codes test PIDs (1209:0001 - 1209:000F are set aside for tests) */
static const USBDesc desc_mt = {
    .id = { .idVendor = 0x1209, .idProduct = 0x0005, .bcdDevice = 0x0100,
            .iManufacturer = STR_MANUFACTURER, .iProduct = STR_PRODUCT, .iSerialNumber = STR_SERIAL },
    .full = &desc_device_mt, .high = &desc_device_mt, .str = desc_strings,
};

static const USBDesc desc_pen = {
    .id = { .idVendor = 0x1209, .idProduct = 0x0006, .bcdDevice = 0x0100,
            .iManufacturer = STR_MANUFACTURER, .iProduct = STR_PRODUCT_PEN, .iSerialNumber = STR_SERIAL },
    .full = &desc_device_pen, .high = &desc_device_pen, .str = desc_strings,
};

static void mt_push(USBMTouchState *s, const uint8_t *r, int len)
{
    int n = (s->qh + 1) % MT_QUEUE;
    if (n == s->qt) {
        return;                         /* full: the report is lost */
    }
    memcpy(s->q[s->qh], r, len);
    s->qlen[s->qh] = len;
    s->qh = n;
    if (s->trace) {
        int i;
        fprintf(stderr, "mtouch: report");
        for (i = 0; i < len; i++) {
            fprintf(stderr, " %02x", r[i]);
        }
        fprintf(stderr, "\n");
    }
    usb_wakeup(s->intr, 0);
}

static void mt_put16(uint8_t *p, int v)
{
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
}

/* a frame: multi-input mode, the contacts two per report (hybrid); mouse mode, the first one */
static void mt_frame(USBMTouchState *s)
{
    uint8_t r[32];
    int idx[MT_MAXF], n = 0, i, k;
    s->scan += 100;                     /* 10 ms in 100 us units */
    if (s->pen) {
        memset(r, 0, sizeof(r));
        r[0] = 5;
        r[1] = (s->penflags & 1) | ((s->penflags & 4) ? 2 : 0) | ((s->penflags & 8) ? 4 : 0) |
               ((s->penflags & 3) ? 16 : 0);
        mt_put16(r + 2, s->penx);
        mt_put16(r + 4, s->peny);
        mt_put16(r + 6, (s->penflags & 1) ? 600 : 0);
        mt_push(s, r, 8);
        return;
    }
    for (i = 0; i < MT_MAXF; i++) {
        if (s->f[i].used) {
            idx[n++] = i;
        }
    }
    if (s->mode != 2) {
        memset(r, 0, sizeof(r));
        r[0] = 4;
        for (i = 0; i < MT_MAXF && s->f[i].used != 1; i++) {
            ;
        }
        if (i < MT_MAXF) {
            r[1] = 1;
        } else {
            /* lifted: the last place, no button */
            for (i = 0; i < MT_MAXF && !(s->f[i].used == 2); i++) {
                ;
            }
        }
        if (i < MT_MAXF) {
            mt_put16(r + 2, s->f[i].x);
            mt_put16(r + 4, s->f[i].y);
        }
        mt_push(s, r, 6);
        for (i = 0; i < MT_MAXF; i++) {
            if (s->f[i].used == 2) {
                s->f[i].used = 0;
            }
        }
        return;
    }
    /* lifted contacts are reported once more with the tip off (used == 2) */
    k = 0;
    do {
        memset(r, 0, sizeof(r));
        r[0] = 1;
        for (i = 0; i < 2 && k < n; i++, k++) {
            uint8_t *c = r + 1 + i * 10;
            int f = idx[k];
            c[0] = (s->f[f].used == 1 ? 1 : 0) | 2 | 4;
            c[1] = s->f[f].id;
            mt_put16(c + 2, s->f[f].x);
            mt_put16(c + 4, s->f[f].y);
            mt_put16(c + 6, 600);
            mt_put16(c + 8, 600);
        }
        mt_put16(r + 21, s->scan);
        r[23] = (k <= 2) ? n : 0;       /* the count in the first report of the frame */
        mt_push(s, r, MT_REPORT_LEN);
    } while (k < n);
    for (i = 0; i < MT_MAXF; i++) {
        if (s->f[i].used == 2) {
            s->f[i].used = 0;
        }
    }
}

static int mt_find(USBMTouchState *s, int id, int add)
{
    int i;
    for (i = 0; i < MT_MAXF; i++) {
        if (s->f[i].used && s->f[i].id == id) {
            return i;
        }
    }
    if (!add) {
        return -1;
    }
    for (i = 0; i < MT_MAXF; i++) {
        if (!s->f[i].used) {
            s->f[i].used = 1;
            s->f[i].id = id;
            return i;
        }
    }
    return -1;
}

static int mt_any_down(USBMTouchState *s)
{
    int i;
    if (s->pen) {
        return s->penflags & 1;
    }
    for (i = 0; i < MT_MAXF; i++) {
        if (s->f[i].used == 1) {
            return 1;
        }
    }
    return 0;
}

static void mt_rate_arm(USBMTouchState *s)
{
    if (s->rate && mt_any_down(s)) {
        timer_mod(s->rtimer, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + s->rate);
    }
}

static void mt_rate_cb(void *opaque)
{
    USBMTouchState *s = opaque;
    if (mt_any_down(s)) {
        mt_frame(s);
        mt_rate_arm(s);
    }
}

/* runs the script until a wait */
static void mt_run(void *opaque)
{
    USBMTouchState *s = opaque;
    while (s->pc < s->ncmd) {
        MTCmd *c = &s->cmd[s->pc];
        int f, g;
        switch (c->op) {
        case 'd':
            f = mt_find(s, c->a[0], 1);
            if (f >= 0) {
                s->f[f].used = 1;
                s->f[f].x = c->a[1];
                s->f[f].y = c->a[2];
            }
            break;
        case 'u':
            f = mt_find(s, c->a[0], 0);
            if (f >= 0) {
                s->f[f].used = 2;
            }
            break;
        case 'p':
            s->penflags = c->a[0];
            s->penx = c->a[1];
            s->peny = c->a[2];
            break;
        case 's':
            mt_frame(s);
            mt_rate_arm(s);
            break;
        case 'w':
            s->pc++;
            timer_mod(s->timer, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + c->a[0]);
            return;
        case 'l':
        case 'z':
        case 'm': {
            int si = c->op == 'm' ? 4 : 3;
            int steps = c->a[si] > 0 ? c->a[si] : 1;
            int ms = c->a[si + 1];
            if (c->op == 'm') {
                f = mt_find(s, c->a[0], 0);
                g = mt_find(s, c->a[1], 0);
                if (f >= 0 && g >= 0) {
                    s->f[f].x += c->a[2] / steps;
                    s->f[g].x += c->a[2] / steps;
                    s->f[f].y += c->a[3] / steps;
                    s->f[g].y += c->a[3] / steps;
                }
            } else if (c->op == 'l') {
                f = mt_find(s, c->a[0], 0);
                if (f >= 0) {
                    int left = steps - s->sub;
                    s->f[f].x += (c->a[1] - s->f[f].x) / left;
                    s->f[f].y += (c->a[2] - s->f[f].y) / left;
                }
            } else {
                f = mt_find(s, c->a[0], 0);
                g = mt_find(s, c->a[1], 0);
                if (f >= 0 && g >= 0) {
                    int d = c->a[2] / steps / 2;
                    if (s->f[f].x <= s->f[g].x) {
                        s->f[f].x -= d;
                        s->f[g].x += d;
                    } else {
                        s->f[f].x += d;
                        s->f[g].x -= d;
                    }
                }
            }
            mt_frame(s);
            if (++s->sub < steps) {
                timer_mod(s->timer, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL) + (ms / steps ? ms / steps : 1));
                return;
            }
            s->sub = 0;
            break;
        }
        }
        s->pc++;
    }
    mt_rate_arm(s);
}

static char *mt_get_script(Object *obj, Error **errp)
{
    return g_strdup("");
}

static void mt_set_script(Object *obj, const char *value, Error **errp)
{
    USBMTouchState *s = USB_MTOUCH(obj);
    const char *p = value;
    int n = 0;
    g_free(s->cmd);
    s->cmd = g_new0(MTCmd, MT_MAXCMD);
    while (*p && n < MT_MAXCMD) {
        MTCmd *c = &s->cmd[n];
        int k = 0;
        while (*p == ' ' || *p == ';' || *p == '\n') {
            p++;
        }
        if (!*p) {
            break;
        }
        c->op = *p++;
        while (*p && *p != ';' && k < 6) {
            char *e;
            long v;
            while (*p == ' ') {
                p++;
            }
            if (*p == ';' || !*p) {
                break;
            }
            v = strtol(p, &e, 0);
            if (e == p) {
                break;
            }
            c->a[k++] = v;
            p = e;
        }
        while (*p && *p != ';') {
            p++;
        }
        n++;
    }
    s->ncmd = n;
    s->pc = 0;
    s->sub = 0;
    if (s->trace) {
        fprintf(stderr, "mtouch: script of %d commands\n", n);
    }
    if (s->timer) {
        timer_mod(s->timer, qemu_clock_get_ms(QEMU_CLOCK_VIRTUAL));
    }
}

static void mt_handle_reset(USBDevice *dev)
{
    USBMTouchState *s = USB_MTOUCH(dev);
    s->mode = s->mode_start;
    s->qh = s->qt = 0;
}

static void mt_handle_control(USBDevice *dev, USBPacket *p, int request, int value,
                              int index, int length, uint8_t *data)
{
    USBMTouchState *s = USB_MTOUCH(dev);
    int ret = usb_desc_handle_control(dev, p, request, value, index, length, data);
    if (ret >= 0) {
        return;
    }
    switch (request) {
    case InterfaceRequest | USB_REQ_GET_DESCRIPTOR:
        if ((value >> 8) == 0x22) {
            const uint8_t *d = s->pen ? pen_report_desc : mt_report_desc;
            int n = s->pen ? sizeof(pen_report_desc) : sizeof(mt_report_desc);
            if (n > length) {
                n = length;
            }
            memcpy(data, d, n);
            p->actual_length = n;
            if (s->trace) {
                fprintf(stderr, "mtouch: report descriptor read\n");
            }
            return;
        }
        break;
    case ClassInterfaceRequest | 0x01:         /* GET_REPORT */
        if (s->trace) {
            fprintf(stderr, "mtouch: GET_REPORT %04x\n", value);
        }
        if ((value >> 8) == 3 && (value & 0xFF) == 2 && !s->pen) {
            data[0] = 2;
            data[1] = s->maxc;
            p->actual_length = MIN(length, 2);
            return;
        }
        if ((value >> 8) == 3 && (value & 0xFF) == 3 && !s->pen) {
            data[0] = 3;
            data[1] = s->mode;
            data[2] = 0;
            p->actual_length = MIN(length, 3);
            return;
        }
        if ((value >> 8) == 1) {
            p->actual_length = 0;
            return;
        }
        break;
    case ClassInterfaceOutRequest | 0x09:      /* SET_REPORT */
        if ((value >> 8) == 3 && (value & 0xFF) == 3 && !s->pen && length >= 2) {
            s->mode = data[1];
            fprintf(stderr, "mtouch: device mode %u%s\n", s->mode,
                    s->mode == 2 ? " (multi-input)" : s->mode == 0 ? " (mouse)" : "");
            return;
        }
        if (s->trace) {
            fprintf(stderr, "mtouch: SET_REPORT %04x len %d (ignored)\n", value, length);
        }
        return;
    case ClassInterfaceOutRequest | 0x0A:      /* SET_IDLE */
    case ClassInterfaceOutRequest | 0x0B:      /* SET_PROTOCOL */
        return;
    case ClassInterfaceRequest | 0x02:         /* GET_IDLE */
        data[0] = 0;
        p->actual_length = 1;
        return;
    }
    p->status = USB_RET_STALL;
}

static void mt_handle_data(USBDevice *dev, USBPacket *p)
{
    USBMTouchState *s = USB_MTOUCH(dev);
    if (p->pid != USB_TOKEN_IN || p->ep->nr != 1) {
        p->status = USB_RET_STALL;
        return;
    }
    if (s->qt == s->qh) {
        p->status = USB_RET_NAK;
        return;
    }
    usb_packet_copy(p, s->q[s->qt], MIN(s->qlen[s->qt], p->iov.size));
    s->qt = (s->qt + 1) % MT_QUEUE;
}

static void mt_realize(USBDevice *dev, Error **errp)
{
    USBMTouchState *s = USB_MTOUCH(dev);
    int i;
    s->pen = s->variant && !strcmp(s->variant, "pen");
    dev->usb_desc = s->pen ? &desc_pen : &desc_mt;
    usb_desc_create_serial(dev);
    usb_desc_init(dev);
    s->intr = usb_ep_get(dev, USB_TOKEN_IN, 1);
    s->mode = s->mode_start;
    for (i = 0; i < MT_MAXF; i++) {
        s->f[i].id = -1;
    }
    s->timer = timer_new_ms(QEMU_CLOCK_VIRTUAL, mt_run, s);
    s->rtimer = timer_new_ms(QEMU_CLOCK_VIRTUAL, mt_rate_cb, s);
}

static void mt_unrealize(USBDevice *dev)
{
    USBMTouchState *s = USB_MTOUCH(dev);
    timer_free(s->timer);
    timer_free(s->rtimer);
    s->timer = s->rtimer = NULL;
    g_free(s->cmd);
    s->cmd = NULL;
}

static Property mt_properties[] = {
    DEFINE_PROP_STRING("variant", USBMTouchState, variant),
    DEFINE_PROP_UINT32("mode", USBMTouchState, mode_start, 0),
    DEFINE_PROP_UINT32("maxc", USBMTouchState, maxc, 5),
    DEFINE_PROP_UINT32("rate", USBMTouchState, rate, 0),
    DEFINE_PROP_BOOL("trace", USBMTouchState, trace, false),
    DEFINE_PROP_END_OF_LIST(),
};

static void mt_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    USBDeviceClass *uc = USB_DEVICE_CLASS(klass);
    uc->realize = mt_realize;
    uc->unrealize = mt_unrealize;
    uc->product_desc = "TOUCHWIN Test Touch Screen";
    uc->handle_reset = mt_handle_reset;
    uc->handle_control = mt_handle_control;
    uc->handle_data = mt_handle_data;
    uc->handle_attach = usb_desc_attach;
    device_class_set_props(dc, mt_properties);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
    object_class_property_add_str(klass, "script", mt_get_script, mt_set_script);
}

static const TypeInfo mt_info = {
    .name          = TYPE_USB_MTOUCH,
    .parent        = TYPE_USB_DEVICE,
    .instance_size = sizeof(USBMTouchState),
    .class_init    = mt_class_init,
};

static void mt_register_types(void)
{
    type_register_static(&mt_info);
}

type_init(mt_register_types)
