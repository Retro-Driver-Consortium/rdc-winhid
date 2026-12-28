/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * usb-hid-touch: USB HID digitizer test devices for the rdc-winhid HID tests.
 *
 *   -device usb-hid-touch[,kind=ptp|touch|pen][,input-mode=N][,scan-time=N]
 *
 * kinds:
 *   ptp     a Windows Precision Touchpad: five fingers (tip switch,
 *           confidence, contact id, X/Y), contact count, scan time and a
 *           button on input report 1; a Device Capabilities feature report
 *           (report 2) and an Input Mode feature report (report 3) for the
 *           driver's mode switch.
 *   touch   a multi-touch screen: five fingers (tip switch, confidence,
 *           contact id, X/Y) and a contact count on input report 1.
 *   pen     a pen digitizer: tip / barrel / eraser switches, in-range,
 *           tip pressure and X/Y on input report 1.
 *
 * The fingers come from the monitor, not from the guest's mouse:
 *   qom-set /machine/peripheral/<id> touch "x:y [x:y ...] [b=N] [p=N]"
 * where each x:y is a finger in per mille of the surface (0..1000, y
 * downwards), N is the button mask (ptp/touch: bit 0 the pad/touch click;
 * pen: bit 0 tip, bit 1 barrel, bit 2 eraser) and p is the pen pressure in
 * per mille.  The current frame is served on every interrupt IN poll.
 *
 * The precision touchpad report descriptor is WINUSB 1.4's HID over I2C
 * test device descriptor (test/qemu/i2c_hid_dev.c, rd_ptp and FINGER,
 * lines 101-126), extended with the Scan Time usage and a Device Capabilities
 * feature report; the "touch" frame syntax and its parser follow WINUSB
 * 1.4's tp-ps2pad (test/qemu/tp-ps2pad.patch, set_touch).  See
 * docs/qmodels-hidtouch.md for the line ranges and the SHA-256 of both.
 *
 * This work is licensed under the terms of the GNU GPL, version 2 or later.
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "hw/core/qdev-properties.h"
#include "hw/usb/usb.h"
#include "hw/usb/hid.h"
#include "migration/vmstate.h"
#include "desc.h"
#include "qom/object.h"
#include "qemu/timer.h"
#include "qapi/visitor.h"

#define MAX_SLOTS  5
#define SLOT_SIZE  6

/* input report lengths, including the report id byte */
/* id, five contacts, scan time (16 bits), contact count, button */
#define HID_TOUCH_PTP_LEN   (1 + MAX_SLOTS * SLOT_SIZE + 2 + 1 + 1)
#define HID_TOUCH_MOUSE_LEN 4
#define HID_TOUCH_CERT_LEN  256
#define HID_TOUCH_BUF       (1 + HID_TOUCH_CERT_LEN)
#define HID_TOUCH_TOUCH_LEN (1 + MAX_SLOTS * SLOT_SIZE + 1)
#define HID_TOUCH_PEN_LEN   (1 + 1 + 2 + 4)

enum {
    KIND_PTP = 0,
    KIND_TOUCH,
    KIND_PEN,
};

struct USBHidTouchState {
    USBDevice dev;
    USBEndpoint *intr;
    char *kindstr;
    bool debug;
    int kind;
    const uint8_t *rd;
    unsigned rd_len;
    uint32_t input_mode;        /* Input Mode feature report (ptp: 0 mouse, 3 touchpad) */
    uint32_t scan_time;         /* offset added to the scan time, 100 us units */
    uint32_t caps;              /* Device Capabilities byte: max contacts | button type << 4 */
    int last_x, last_y;         /* mouse mode: previous first-finger position */
    bool last_valid;
    int pending_mode;           /* Input Mode change waiting for its release report, or -1 */
    bool wait_lift;             /* new mode: report no contacts until all are lifted */
    uint32_t reports;           /* input reports served */
    int nfing;                  /* fingers down */
    int x[MAX_SLOTS], y[MAX_SLOTS];
    int buttons;                /* b=N mask */
    int pressure;               /* pen pressure, per mille */
};

#define TYPE_USB_HID_TOUCH "usb-hid-touch"
OBJECT_DECLARE_SIMPLE_TYPE(USBHidTouchState, USB_HID_TOUCH)

#define LOG(s, ...) do { \
        if ((s)->debug) { \
            fprintf(stderr, "hid-touch: " __VA_ARGS__); \
            fflush(stderr); \
        } \
    } while (0)

enum {
    STR_MANUFACTURER = 1,
    STR_PRODUCT_PTP,
    STR_PRODUCT_TOUCH,
    STR_PRODUCT_PEN,
    STR_CONFIG,
    STR_SERIAL,
};

static const USBDescStrings desc_strings = {
    [STR_MANUFACTURER]  = "QEMU",
    [STR_PRODUCT_PTP]   = "QEMU Precision Touchpad",
    [STR_PRODUCT_TOUCH] = "QEMU Multi-touch Screen",
    [STR_PRODUCT_PEN]   = "QEMU USB Pen",
    [STR_CONFIG]        = "HID Touch",
    [STR_SERIAL]        = "42",
};

/* one contact slot: confidence + tip (2 bits, 6 pad bits), contact id (8 bits),
   X and Y (16 bits each, 0..4095) */
#define HID_TOUCH_FINGER \
    0x05, 0x0d, 0x09, 0x22, 0xa1, 0x02, \
    0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, \
    0x95, 0x06, 0x81, 0x03, \
    0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0x09, 0x51, 0x81, 0x02, \
    0x05, 0x01, 0x15, 0x00, 0x26, 0xff, 0x0f, 0x75, 0x10, 0x95, 0x01, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, \
    0xc0

/* the same slot with physical size: X 4.00 in, Y 2.50 in (hundredths of an
   inch), scoped with push and pop so the units do not leak */
#define HID_TOUCH_FINGER_PHYS \
    0x05, 0x0d, 0x09, 0x22, 0xa1, 0x02, \
    0x15, 0x00, 0x25, 0x01, 0x09, 0x47, 0x09, 0x42, 0x95, 0x02, 0x75, 0x01, 0x81, 0x02, \
    0x95, 0x06, 0x81, 0x03, \
    0x25, 0x05, 0x75, 0x08, 0x95, 0x01, 0x09, 0x51, 0x81, 0x02, \
    0x05, 0x01, 0xa4, 0x55, 0x0e, 0x65, 0x13, 0x35, 0x00, \
    0x15, 0x00, 0x26, 0xff, 0x0f, 0x75, 0x10, 0x95, 0x01, \
    0x46, 0x90, 0x01, 0x09, 0x30, 0x81, 0x02, \
    0x46, 0xfa, 0x00, 0x09, 0x31, 0x81, 0x02, 0xb4, \
    0xc0

/* Windows Precision Touchpad: the touchpad collection (report 1, features 2
   and 5), the Input Mode configuration collection (feature 3) and a mouse
   collection (report 4) used while Input Mode is 0 */
static const uint8_t rd_ptp[] = {
    0x05, 0x0d, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01,        /* Digitizers, Touch Pad */
    HID_TOUCH_FINGER_PHYS, HID_TOUCH_FINGER_PHYS, HID_TOUCH_FINGER_PHYS,
    HID_TOUCH_FINGER_PHYS, HID_TOUCH_FINGER_PHYS,
    0x05, 0x0d, 0xa4, 0x55, 0x0c, 0x66, 0x01, 0x10,        /* Scan Time: 16 bits, 100 us */
    0x47, 0xff, 0xff, 0x00, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00,
    0x75, 0x10, 0x95, 0x01, 0x09, 0x56, 0x81, 0x02, 0xb4,
    0x05, 0x0d, 0x09, 0x54, 0x15, 0x00, 0x25, 0x05,        /* Contact Count */
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x09, 0x09, 0x01, 0x15, 0x00, 0x25, 0x01,        /* Button */
    0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03,
    0x05, 0x0d, 0x85, 0x02, 0x09, 0x55, 0x09, 0x59,        /* Device Capabilities (feature 2): */
    0x15, 0x00, 0x25, 0x0f, 0x75, 0x04, 0x95, 0x02, 0xb1, 0x02, /* contact count maximum, button type */
    0x06, 0x00, 0xff, 0x09, 0xc5, 0x85, 0x05,              /* Certification status (feature 5) */
    0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x96, 0x00, 0x01, 0xb1, 0x02,
    0xc0,
    0x05, 0x0d, 0x09, 0x0e, 0xa1, 0x01, 0x85, 0x03,        /* Device Configuration */
    0x09, 0x22, 0xa1, 0x00, 0x09, 0x52, 0x15, 0x00,        /* Input Mode (feature 3) */
    0x25, 0x0a, 0x75, 0x08, 0x95, 0x01, 0xb1, 0x02, 0xc0, 0xc0,
    0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x04,        /* Mouse (report 4) */
    0x09, 0x01, 0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
    0x95, 0x05, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f,
    0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xc0, 0xc0,
};

/* multi-touch screen */
static const uint8_t rd_touch[] = {
    0x05, 0x0d, 0x09, 0x04, 0xa1, 0x01, 0x85, 0x01,        /* Digitizers, Touch Screen */
    HID_TOUCH_FINGER, HID_TOUCH_FINGER, HID_TOUCH_FINGER, HID_TOUCH_FINGER, HID_TOUCH_FINGER,
    0x05, 0x0d, 0x09, 0x54, 0x15, 0x00, 0x25, 0x05,        /* Contact Count */
    0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0xc0,
};

/* pen */
static const uint8_t rd_pen[] = {
    0x05, 0x0d, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x01,        /* Digitizers, Pen */
    0x09, 0x42, 0x09, 0x44, 0x09, 0x45, 0x09, 0x32,        /* Tip, Barrel, Eraser, In Range */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
    0x95, 0x04, 0x81, 0x03,
    0x09, 0x30, 0x15, 0x00, 0x26, 0xff, 0x0f,              /* Tip Pressure */
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x26, 0x10, 0x27,  /* X, Y (0..10000) */
    0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0xc0,
};

#define HID_TOUCH_IFACE(rdlen) \
    { \
        .bInterfaceNumber = 0, \
        .bNumEndpoints = 1, \
        .bInterfaceClass = USB_CLASS_HID, \
        .bInterfaceSubClass = 0x00, \
        .bInterfaceProtocol = 0x00, \
        .ndesc = 1, \
        .descs = (USBDescOther[]) { \
            { \
                .data = (uint8_t[]) { \
                    0x09, \
                    USB_DT_HID, \
                    0x11, 0x01, \
                    0x00, \
                    0x01, \
                    USB_DT_REPORT, \
                    (rdlen) & 0xff, \
                    ((rdlen) >> 8) & 0xff, \
                }, \
            }, \
        }, \
        .eps = (USBDescEndpoint[]) { \
            { \
                .bEndpointAddress = USB_DIR_IN | 0x01, \
                .bmAttributes = USB_ENDPOINT_XFER_INT, \
                .wMaxPacketSize = 64, \
                .bInterval = 0x0a, \
            }, \
        }, \
    }

static const USBDescIface desc_iface_ptp   = HID_TOUCH_IFACE(sizeof(rd_ptp));
static const USBDescIface desc_iface_touch = HID_TOUCH_IFACE(sizeof(rd_touch));
static const USBDescIface desc_iface_pen   = HID_TOUCH_IFACE(sizeof(rd_pen));

#define HID_TOUCH_DEVICE(iface) \
    { \
        .bcdUSB = 0x0200, \
        .bMaxPacketSize0 = 64, \
        .bNumConfigurations = 1, \
        .confs = (USBDescConfig[]) { \
            { \
                .bNumInterfaces = 1, \
                .bConfigurationValue = 1, \
                .iConfiguration = STR_CONFIG, \
                .bmAttributes = USB_CFG_ATT_ONE, \
                .bMaxPower = 50, \
                .nif = 1, \
                .ifs = &(iface), \
            }, \
        }, \
    }

static const USBDescDevice desc_device_ptp   = HID_TOUCH_DEVICE(desc_iface_ptp);
static const USBDescDevice desc_device_touch = HID_TOUCH_DEVICE(desc_iface_touch);
static const USBDescDevice desc_device_pen   = HID_TOUCH_DEVICE(desc_iface_pen);

#define HID_TOUCH_DESC(device, product) \
    { \
        .id = { \
            .idVendor = 0x0627, \
            .idProduct = 0x0002, \
            .bcdDevice = 0, \
            .iManufacturer = STR_MANUFACTURER, \
            .iProduct = (product), \
            .iSerialNumber = STR_SERIAL, \
        }, \
        .full = &(device), \
        .high = &(device), \
        .str = desc_strings, \
    }

static const USBDesc desc_ptp   = HID_TOUCH_DESC(desc_device_ptp, STR_PRODUCT_PTP);
static const USBDesc desc_touch = HID_TOUCH_DESC(desc_device_touch, STR_PRODUCT_TOUCH);
static const USBDesc desc_pen   = HID_TOUCH_DESC(desc_device_pen, STR_PRODUCT_PEN);

static void hid_touch_put_slot(uint8_t *slot, int id, int x, int y)
{
    slot[0] = 0x03;             /* confidence + tip switch */
    slot[1] = id;
    stw_le_p(slot + 2, x * 4095 / 1000);
    stw_le_p(slot + 4, y * 4095 / 1000);
}

/* mouse mode (Input Mode 0): the first finger's movement since the last
   report, relative, and the click as button 1 */
static int hid_touch_build_mouse(USBHidTouchState *s, uint8_t *r)
{
    int dx = 0, dy = 0;

    if (s->nfing >= 1) {
        if (s->last_valid) {
            dx = MAX(-127, MIN(127, s->x[0] - s->last_x));
            dy = MAX(-127, MIN(127, s->y[0] - s->last_y));
        }
        s->last_x = s->x[0];
        s->last_y = s->y[0];
        s->last_valid = true;
    } else {
        s->last_valid = false;
    }
    r[0] = 4;
    r[1] = s->buttons & 1;
    r[2] = (int8_t)dx;
    r[3] = (int8_t)dy;
    return HID_TOUCH_MOUSE_LEN;
}

/* switch Input Mode: contacts and buttons of the old collection are released */
static void hid_touch_set_mode(USBHidTouchState *s, uint32_t mode)
{
    mode = mode == 3 ? 3 : 0;
    if (mode == s->input_mode) {
        s->pending_mode = -1;
    } else {
        /* the next report goes out in the old collection with everything
         * released; only then does the new collection start, after lift */
        s->pending_mode = mode;
    }
}

/* build the current frame; returns the report length including the id */
static int hid_touch_frame(USBHidTouchState *s, uint8_t *r)
{
    int i, n = s->nfing;

    memset(r, 0, HID_TOUCH_PTP_LEN);
    if (n > MAX_SLOTS) {
        n = MAX_SLOTS;
    }

    switch (s->kind) {
    case KIND_PTP:
        if (s->input_mode == 0) {
            return hid_touch_build_mouse(s, r);
        }
        r[0] = 1;
        for (i = 0; i < MAX_SLOTS; i++) {
            if (i < n) {
                hid_touch_put_slot(r + 1 + i * SLOT_SIZE, i + 1, s->x[i], s->y[i]);
            }
        }
        /* scan time: 100 us units, wrapping at 16 bits */
        stw_le_p(r + 1 + MAX_SLOTS * SLOT_SIZE,
                 (uint16_t)(s->scan_time +
                            qemu_clock_get_us(QEMU_CLOCK_VIRTUAL) / 100));
        r[3 + MAX_SLOTS * SLOT_SIZE] = n;                   /* contact count */
        r[4 + MAX_SLOTS * SLOT_SIZE] = (s->buttons & 1) ? 1 : 0;
        return HID_TOUCH_PTP_LEN;
    case KIND_TOUCH:
        r[0] = 1;
        for (i = 0; i < MAX_SLOTS; i++) {
            if (i < n) {
                hid_touch_put_slot(r + 1 + i * SLOT_SIZE, i + 1, s->x[i], s->y[i]);
            }
        }
        r[1 + MAX_SLOTS * SLOT_SIZE] = n;                   /* contact count */
        return HID_TOUCH_TOUCH_LEN;
    case KIND_PEN:
        r[0] = 1;
        if (n >= 1) {
            r[1] = 0x08 | (s->buttons & 0x07);              /* in range + tip/barrel/eraser */
            stw_le_p(r + 2, s->pressure * 4095 / 1000);
            stw_le_p(r + 4, s->x[0] * 10000 / 1000);
            stw_le_p(r + 6, s->y[0] * 10000 / 1000);
        }
        return HID_TOUCH_PEN_LEN;
    default:
        return 0;
    }
}

static int hid_touch_build(USBHidTouchState *s, uint8_t *r)
{
    int sn = s->nfing, sb = s->buttons, len;

    if (s->kind != KIND_PTP) {
        return hid_touch_frame(s, r);
    }
    if (s->pending_mode >= 0) {
        /* old collection: release every contact and the button */
        s->nfing = 0;
        s->buttons = 0;
        len = hid_touch_frame(s, r);
        s->nfing = sn;
        s->buttons = sb;
        s->input_mode = s->pending_mode;
        s->pending_mode = -1;
        s->wait_lift = sn || sb;
        s->last_valid = false;
        return len;
    }
    if (s->wait_lift) {
        if (!sn && !sb) {
            s->wait_lift = false;
        } else {
            s->nfing = 0;
            s->buttons = 0;
            len = hid_touch_frame(s, r);
            s->nfing = sn;
            s->buttons = sb;
            return len;
        }
    }
    return hid_touch_frame(s, r);
}

/* touch "x:y [x:y ...] [b=N] [p=N]" */
static void set_touch(Object *obj, const char *value, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    int x[MAX_SLOTS], y[MAX_SLOTS];
    int n = 0, btn = 0, pr = 0;
    int a, c, i;
    const char *p = value;

    while (*p) {
        while (*p == ' ') {
            p++;
        }
        if (!*p) {
            break;
        }
        if (sscanf(p, "b=%d", &a) == 1) {
            btn = a;
        } else if (sscanf(p, "p=%d", &a) == 1) {
            pr = a;
        } else if (sscanf(p, "%d:%d", &a, &c) == 2 && n < MAX_SLOTS) {
            x[n] = (a < 0) ? 0 : (a > 1000) ? 1000 : a;
            y[n] = (c < 0) ? 0 : (c > 1000) ? 1000 : c;
            n++;
        }
        while (*p && *p != ' ') {
            p++;
        }
    }

    s->nfing = n;
    for (i = 0; i < n; i++) {
        s->x[i] = x[i];
        s->y[i] = y[i];
    }
    s->buttons = btn;
    s->pressure = (pr < 0) ? 0 : (pr > 1000) ? 1000 : pr;

    LOG(s, "touch: %d finger(s), buttons=%d, pressure=%d\n",
        n, s->buttons, s->pressure);
    if (s->intr) {
        usb_wakeup(s->intr, 0);
    }
}

static char *get_touch(Object *obj, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    GString *str = g_string_new(NULL);
    int i;

    for (i = 0; i < s->nfing; i++) {
        g_string_append_printf(str, "%s%d:%d", i ? " " : "", s->x[i], s->y[i]);
    }
    if (s->buttons) {
        g_string_append_printf(str, " b=%d", s->buttons);
    }
    if (s->kind == KIND_PEN && s->pressure) {
        g_string_append_printf(str, " p=%d", s->pressure);
    }
    return g_string_free(str, FALSE);
}

static void hid_touch_handle_reset(USBDevice *dev)
{
    USBHidTouchState *s = USB_HID_TOUCH(dev);

    s->nfing = 0;
    s->buttons = 0;
    s->pressure = 0;
    s->input_mode = 0;
    s->pending_mode = -1;
    s->wait_lift = false;
    s->last_valid = false;
}

static void hid_touch_handle_control(USBDevice *dev, USBPacket *p,
                                     int request, int value, int index,
                                     int length, uint8_t *data)
{
    USBHidTouchState *s = USB_HID_TOUCH(dev);
    int ret;

    ret = usb_desc_handle_control(dev, p, request, value, index, length, data);
    if (ret >= 0) {
        return;
    }

    switch (request) {
    case InterfaceRequest | USB_REQ_GET_DESCRIPTOR:
        if ((value >> 8) == USB_DT_REPORT) {
            memcpy(data, s->rd, s->rd_len);
            p->actual_length = s->rd_len;
            return;
        }
        break;
    case HID_GET_REPORT:
        if ((value >> 8) == 1) {                /* input report */
            bool mouse = s->kind == KIND_PTP && s->input_mode == 0;
            int want = (value & 0xff);

            if (want == (mouse ? 4 : 1)) {
                p->actual_length = hid_touch_build(s, data);
                return;
            }
        }
        if (s->kind == KIND_PTP && (value >> 8) == 3) {
            switch (value & 0xff) {
            case 2:                             /* Device Capabilities */
                data[0] = 2;
                data[1] = s->caps;
                p->actual_length = 2;
                return;
            case 3:                             /* Input Mode */
                data[0] = 3;
                data[1] = s->pending_mode >= 0 ? s->pending_mode : s->input_mode;
                p->actual_length = 2;
                return;
            case 5:                             /* certification status */
                memset(data, 0, HID_TOUCH_BUF);
                data[0] = 5;
                p->actual_length = HID_TOUCH_BUF;
                return;
            }
        }
        break;
    case HID_SET_REPORT:
        if (s->kind == KIND_PTP && (value >> 8) == 3 &&
            (value & 0xff) == 3 && length >= 2) {
            hid_touch_set_mode(s, data[1]);
            LOG(s, "input mode %u\n", s->input_mode);
            return;
        }
        break;
    case HID_GET_IDLE:
        data[0] = 0;
        p->actual_length = 1;
        return;
    case HID_SET_IDLE:
        return;
    default:
        break;
    }
    p->status = USB_RET_STALL;
}

static void hid_touch_handle_data(USBDevice *dev, USBPacket *p)
{
    USBHidTouchState *s = USB_HID_TOUCH(dev);
    uint8_t buf[HID_TOUCH_BUF];
    int len;

    switch (p->pid) {
    case USB_TOKEN_IN:
        if (p->ep->nr == 1) {
            len = hid_touch_build(s, buf);
            usb_packet_copy(p, buf, MIN((size_t)len, p->iov.size));
            s->reports++;
            break;
        }
        /* fall through */
    case USB_TOKEN_OUT:
    default:
        p->status = USB_RET_STALL;
        break;
    }
}

static void hid_touch_realize(USBDevice *dev, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(dev);
    const char *k = s->kindstr ? s->kindstr : "ptp";

    if (!strcmp(k, "ptp")) {
        s->kind = KIND_PTP;
        s->rd = rd_ptp;
        s->rd_len = sizeof(rd_ptp);
        dev->usb_desc = &desc_ptp;
    } else if (!strcmp(k, "touch")) {
        s->kind = KIND_TOUCH;
        s->rd = rd_touch;
        s->rd_len = sizeof(rd_touch);
        dev->usb_desc = &desc_touch;
    } else if (!strcmp(k, "pen")) {
        s->kind = KIND_PEN;
        s->rd = rd_pen;
        s->rd_len = sizeof(rd_pen);
        dev->usb_desc = &desc_pen;
    } else {
        error_setg(errp, "usb-hid-touch: kind must be ptp, touch or pen");
        return;
    }

    usb_desc_create_serial(dev);
    usb_desc_init(dev);
    s->intr = usb_ep_get(dev, USB_TOKEN_IN, 1);
    LOG(s, "%s device ready\n", k);
}

static const VMStateDescription vmstate_hid_touch = {
    .name = "usb-hid-touch",
    .unmigratable = 1,
};

static const Property hid_touch_properties[] = {
    DEFINE_PROP_STRING("kind", USBHidTouchState, kindstr),
    DEFINE_PROP_BOOL("debug", USBHidTouchState, debug, true),
};

static void hid_touch_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    USBDeviceClass *uc = USB_DEVICE_CLASS(klass);

    uc->realize = hid_touch_realize;
    uc->handle_reset = hid_touch_handle_reset;
    uc->handle_control = hid_touch_handle_control;
    uc->handle_data = hid_touch_handle_data;
    uc->handle_attach = usb_desc_attach;
    uc->product_desc = "QEMU USB HID Touch";
    dc->desc = "QEMU USB HID touch/pen digitizer (kind=ptp|touch|pen)";
    dc->vmsd = &vmstate_hid_touch;
    device_class_set_props(dc, hid_touch_properties);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static void prop_get_u32(Object *obj, Visitor *v, const char *name,
                         void *opaque, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    uint32_t val = *(uint32_t *)((char *)s + (size_t)opaque);

    visit_type_uint32(v, name, &val, errp);
}

static void prop_set_mode(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    uint32_t val;

    if (!visit_type_uint32(v, name, &val, errp)) {
        return;
    }
    if (val != 0 && val != 3) {
        error_setg(errp, "input-mode must be 0 (mouse) or 3 (touchpad)");
        return;
    }
    hid_touch_set_mode(s, val);
}

static void prop_set_scan(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    uint32_t val;

    if (!visit_type_uint32(v, name, &val, errp)) {
        return;
    }
    if (val > 0xffff) {
        error_setg(errp, "scan-time is a 16-bit offset in 100 us units");
        return;
    }
    s->scan_time = val;
}

static void prop_set_caps(Object *obj, Visitor *v, const char *name,
                          void *opaque, Error **errp)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);
    uint32_t val;

    if (!visit_type_uint32(v, name, &val, errp)) {
        return;
    }
    if (val > 0xff || (val & 0x0f) < 1 || (val & 0x0f) > MAX_SLOTS ||
        (val >> 4) > 1) {
        error_setg(errp, "caps: low nibble 1..%d contacts, high nibble 0 "
                   "(depressible) or 1 (pressure pad)", MAX_SLOTS);
        return;
    }
    s->caps = val;
}

static void hid_touch_instance_init(Object *obj)
{
    USBHidTouchState *s = USB_HID_TOUCH(obj);

    s->pending_mode = -1;
    s->caps = MAX_SLOTS;                        /* five contacts, clickpad */
    object_property_add_str(obj, "touch", get_touch, set_touch);
    object_property_add(obj, "input-mode", "uint32", prop_get_u32,
                        prop_set_mode, NULL,
                        (void *)offsetof(USBHidTouchState, input_mode));
    object_property_add(obj, "scan-time", "uint32", prop_get_u32,
                        prop_set_scan, NULL,
                        (void *)offsetof(USBHidTouchState, scan_time));
    object_property_add(obj, "caps", "uint32", prop_get_u32,
                        prop_set_caps, NULL,
                        (void *)offsetof(USBHidTouchState, caps));
    object_property_add_uint32_ptr(obj, "reports", &s->reports,
                                   OBJ_PROP_FLAG_READ);
}

static const TypeInfo hid_touch_info = {
    .name = TYPE_USB_HID_TOUCH,
    .parent = TYPE_USB_DEVICE,
    .instance_size = sizeof(USBHidTouchState),
    .instance_init = hid_touch_instance_init,
    .class_init = hid_touch_class_init,
};

static void hid_touch_register_types(void)
{
    type_register_static(&hid_touch_info);
}

type_init(hid_touch_register_types)
