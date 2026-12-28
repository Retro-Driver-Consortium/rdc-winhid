/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * usb-vtouch: a vendor packet USB touch panel for the rdc-winhid tests (record 0030,
 * section 11.2), 1209:0007 of pid.codes' test range.
 *
 *   -device usb-vtouch,id=vt[,family=egalax|mtouch|gunze|nexio][,debug=on|off]
 *
 * The device has one vendor interface (class FFh) and no HID descriptor. The packet formats
 * and the start requests it answers are those Linux v6.12
 * drivers/input/touchscreen/usbtouchscreen.c reads and sends (egalax_read_data, egalax_init,
 * mtouch_read_data, mtouch_init, gunze_read_data, nexio_read_data, nexio_init); no code of it
 * is copied. bcdDevice is 01.00 for egalax, 01.01 mtouch, 01.02 gunze and 01.03 nexio.
 *
 *   egalax  interrupt IN; silent until the "check active" vendor request, which it answers
 *           with a diagnostic packet; 5-byte reports
 *   mtouch  interrupt IN; silent until asynchronous reports are switched on, which a reset
 *           switches off again; the controller id has firmware 4.7; 11-byte reports
 *   gunze   interrupt IN; needs no start; 4-byte reports
 *   nexio   bulk IN and OUT; empty reads until the init command; three replies to the init command; a touch packet is followed by
 *           no other until its acknowledgement arrives
 *
 * The finger comes from the monitor, in per mille of the panel, or none for a lift:
 *   qom-set /machine/peripheral/vt touch "500:250"
 *   qom-set /machine/peripheral/vt touch ""
 * Each set gives one packet. Read-only properties: "started" (the start was complete),
 * "requests" (vendor requests), "packets" (touch packets taken by the host), "acks" (NEXIO
 * acknowledgements of a packet), "waiting" (packets not yet taken) and "faults" (start steps
 * missing or out of order, and acknowledgements nothing was owed).
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "hw/core/qdev-properties.h"
#include "hw/usb/usb.h"
#include "migration/vmstate.h"
#include "desc.h"
#include "qom/object.h"
#include "qemu/timer.h"

#define VT_PACKET 64
#define VT_QUEUE  64
#define NEXIO_X   40            /* IR sensors on each axis */
#define NEXIO_Y   10

enum { VT_EGALAX, VT_MTOUCH, VT_GUNZE, VT_NEXIO };

struct USBVTouchState {
    USBDevice dev;
    USBEndpoint *in;
    char *family_name;
    bool debug;
    int family;
    bool started;
    bool inited;                /* nexio: the init command came once */
    bool ack_owed;              /* nexio: a touch packet waits for its acknowledgement */
    int x, y;                   /* per mille of the last finger */
    uint32_t requests, packets, acks, faults, head, count;
    unsigned step;               /* start steps taken in order */
    int64_t reset_ns;            /* mtouch: when the reset came */
    struct {
        uint8_t data[VT_PACKET];
        uint8_t len;
        bool touch;
    } queue[VT_QUEUE];
};

#define TYPE_USB_VTOUCH "usb-vtouch"
OBJECT_DECLARE_SIMPLE_TYPE(USBVTouchState, USB_VTOUCH)

#define LOG(s, ...) do { \
        if ((s)->debug) { \
            fprintf(stderr, "vtouch: " __VA_ARGS__); \
            fflush(stderr); \
        } \
    } while (0)

enum { STR_MANUFACTURER = 1, STR_PRODUCT };

static const USBDescStrings desc_strings = {
    [STR_MANUFACTURER] = "QEMU",
    [STR_PRODUCT]      = "QEMU Vendor Packet Touch Panel",
};

static const USBDescIface desc_iface_intr = {
    .bInterfaceNumber   = 0,
    .bNumEndpoints      = 1,
    .bInterfaceClass    = 0xff,
    .eps = (USBDescEndpoint[]) {
        {
            .bEndpointAddress = USB_DIR_IN | 0x01,
            .bmAttributes     = USB_ENDPOINT_XFER_INT,
            .wMaxPacketSize   = 16,
            .bInterval        = 0x0a,
        },
    },
};

static const USBDescIface desc_iface_bulk = {
    .bInterfaceNumber   = 0,
    .bNumEndpoints      = 2,
    .bInterfaceClass    = 0xff,
    .eps = (USBDescEndpoint[]) {
        {
            .bEndpointAddress = USB_DIR_IN | 0x01,
            .bmAttributes     = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize   = 64,
        }, {
            .bEndpointAddress = USB_DIR_OUT | 0x02,
            .bmAttributes     = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize   = 64,
        },
    },
};

#define VT_DEVICE(iface) \
    { \
        .bcdUSB = 0x0110, \
        .bMaxPacketSize0 = 8, \
        .bNumConfigurations = 1, \
        .confs = (USBDescConfig[]) { \
            { \
                .bNumInterfaces = 1, \
                .bConfigurationValue = 1, \
                .bmAttributes = USB_CFG_ATT_ONE, \
                .bMaxPower = 50, \
                .nif = 1, \
                .ifs = &(iface), \
            }, \
        }, \
    }

static const USBDescDevice desc_device_intr = VT_DEVICE(desc_iface_intr);
static const USBDescDevice desc_device_bulk = VT_DEVICE(desc_iface_bulk);

/* The profile table tells the families apart by bcdDevice: 01.00 and one more for each. */
#define VT_DESC(device, bcd) \
    { \
        .id = { \
            .idVendor = 0x1209, \
            .idProduct = 0x0007, \
            .bcdDevice = (bcd), \
            .iManufacturer = STR_MANUFACTURER, \
            .iProduct = STR_PRODUCT, \
        }, \
        .full = &(device), \
        .str = desc_strings, \
    }

static const USBDesc vt_desc[] = {
    [VT_EGALAX] = VT_DESC(desc_device_intr, 0x0100),
    [VT_MTOUCH] = VT_DESC(desc_device_intr, 0x0101),
    [VT_GUNZE]  = VT_DESC(desc_device_intr, 0x0102),
    [VT_NEXIO]  = VT_DESC(desc_device_bulk, 0x0103),
};

static void vt_queue(USBVTouchState *s, const uint8_t *data, unsigned len, bool touch)
{
    unsigned at = (s->head + s->count) % VT_QUEUE;

    if (s->count == VT_QUEUE) {
        LOG(s, "queue full, packet lost\n");
        return;
    }
    assert(len <= VT_PACKET);
    memcpy(s->queue[at].data, data, len);
    s->queue[at].len = len;
    s->queue[at].touch = touch;
    s->count++;
    if (s->in) {
        usb_wakeup(s->in, 0);
    }
}

static void vt_clear(USBVTouchState *s)
{
    s->head = s->count = 0;
    s->started = s->family == VT_GUNZE;
    s->step = 0;
    s->ack_owed = false;
}

/* something the panel's driver should not have done */
static void vt_fault(USBVTouchState *s, const char *what)
{
    s->faults++;
    LOG(s, "FAULT %s\n", what);
}

/* a finger at s->x, s->y, or its lift there */
static void vt_touch_packet(USBVTouchState *s, bool down)
{
    uint8_t p[VT_PACKET] = { 0 };
    unsigned x, y, len;

    switch (s->family) {
    case VT_EGALAX:                             /* 0 to 7FFh */
        x = s->x * 0x7ff / 1000;
        y = s->y * 0x7ff / 1000;
        p[0] = 0x80 | (down ? 1 : 0);
        p[1] = y >> 7;
        p[2] = y & 0x7f;
        p[3] = x >> 7;
        p[4] = x & 0x7f;
        len = 5;
        break;
    case VT_MTOUCH:                             /* 0 to 4000h, bytes 7 to 10 */
        x = s->x * 0x4000 / 1000;
        y = s->y * 0x4000 / 1000;
        p[0] = 2;
        p[2] = down ? 0x40 : 0;
        stw_le_p(p + 7, x);
        stw_le_p(p + 9, y);
        len = 11;
        break;
    case VT_GUNZE:                              /* 0 to FFFh */
        x = s->x * 0xfff / 1000;
        y = s->y * 0xfff / 1000;
        p[0] = 0x80 | (down ? 0x20 : 0) | (x >> 7);
        p[1] = y >> 7;
        p[2] = x & 0x7f;
        p[3] = y & 0x7f;
        len = 4;
        break;
    default:                                    /* the sensors the finger shades */
        x = 1 + s->x * (NEXIO_X - 3) / 1000;
        y = 1 + s->y * (NEXIO_Y - 3) / 1000;
        p[0] = 0xe0 | (down ? 1 : 0);
        stw_be_p(p + 1, NEXIO_X + NEXIO_Y);
        stw_be_p(p + 3, NEXIO_X);
        stw_be_p(p + 5, NEXIO_Y);
        p[7 + x] = 90;
        p[7 + NEXIO_X + y] = 90;
        len = 7 + NEXIO_X + NEXIO_Y;
        break;
    }
    vt_queue(s, p, len, true);
}

static void vt_handle_reset(USBDevice *dev)
{
    USBVTouchState *s = USB_VTOUCH(dev);

    vt_clear(s);
    s->inited = false;                          /* the next start is a whole one */
}

static void vt_handle_control(USBDevice *dev, USBPacket *p, int request, int value,
                              int index, int length, uint8_t *data)
{
    USBVTouchState *s = USB_VTOUCH(dev);

    if (request == (DeviceOutRequest | USB_REQ_SET_CONFIGURATION)) {
        vt_clear(s);                            /* a new start, as after a bus reset */
    }
    if (usb_desc_handle_control(dev, p, request, value, index, length, data) >= 0) {
        return;
    }
    s->requests++;
    LOG(s, "request %04x value %04x index %04x length %d\n", request, value, index, length);
    if (s->family == VT_EGALAX && request == VendorDeviceOutRequest) {
        static const uint8_t reply[] = { 0x0a, 0x01, 'A' };

        if (length == 3 && !memcmp(data, reply, 3)) {
            s->started = true;
            vt_queue(s, reply, sizeof(reply), false);
            return;
        }
    }
    if (s->family == VT_MTOUCH) {
        switch (request) {
        case VendorDeviceRequest | 0x0a:        /* controller id */
            memset(data, 0, 16);
            data[3] = 4;
            data[4] = 7;
            s->step = 1;
            p->actual_length = MIN(length, 16);
            return;
        case VendorDeviceOutRequest | 0x07:     /* reset */
            if (value == 1) {
                if (s->step != 1) {
                    vt_fault(s, "reset without the controller id read before it");
                }
                vt_clear(s);
                s->step = 2;
                s->reset_ns = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
                return;
            }
            break;
        case VendorDeviceOutRequest | 0x01:     /* asynchronous reports */
            if (value == 1 && index == 1) {
                if (s->step != 2) {
                    vt_fault(s, "asynchronous reports without the reset before them");
                } else if (qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) - s->reset_ns < 100 * SCALE_MS) {
                    vt_fault(s, "asynchronous reports less than 100 ms after the reset");
                }
                s->step = 0;
                s->started = true;
                return;
            }
            break;
        }
    }
    p->status = USB_RET_STALL;
}

static void vt_bulk_out(USBVTouchState *s, USBPacket *p)
{
    static const uint8_t init[] = { 0x82, 0x04, 0x0a, 0x0f }, ack[] = { 0xaa, 0x02 };
    static const uint8_t version[] = { 0x83, 0x06, '1', '.', '0', 0 };
    static const uint8_t name[] = { 0x84, 0x07, 'Q', 'E', 'M', 'U', 0 };
    uint8_t buf[VT_PACKET];
    size_t len = MIN(p->iov.size, sizeof(buf));

    usb_packet_copy(p, buf, len);
    if (len == sizeof(init) && !memcmp(buf, init, len)) {
        LOG(s, "nexio init\n");
        /* A driver may send only the command when it starts a panel again. */
        if (!s->inited && s->step != 2) {
            vt_fault(s, "init command without the two reads before it");
        }
        vt_clear(s);            /* a second init starts the panel again */
        s->started = s->inited = true;
        vt_queue(s, version, sizeof(version), false);
        vt_queue(s, name, sizeof(name), false);
        vt_queue(s, version, sizeof(version), false);
    } else if (len == sizeof(ack) && !memcmp(buf, ack, len)) {
        if (s->ack_owed) {
            s->acks++;
        } else {
            vt_fault(s, "acknowledgement with no packet waiting for it");
        }
        s->ack_owed = false;
        if (s->count) {
            usb_wakeup(s->in, 0);
        }
    } else {
        LOG(s, "unknown bulk command of %u bytes\n", (unsigned)len);
        p->status = USB_RET_STALL;
    }
}

static void vt_handle_data(USBDevice *dev, USBPacket *p)
{
    USBVTouchState *s = USB_VTOUCH(dev);

    if (p->pid == USB_TOKEN_IN && p->ep->nr == 1) {
        if (s->family == VT_NEXIO && !s->started && !s->count) {
            s->step++;                          /* nexio_init's two empty reads */
            return;
        }
        if (!s->count || (s->queue[s->head].touch && s->ack_owed)) {
            p->status = USB_RET_NAK;
            return;
        }
        if (p->iov.size < s->queue[s->head].len) {
            LOG(s, "read of %u bytes is shorter than a packet\n", (unsigned)p->iov.size);
            p->status = USB_RET_BABBLE;
            return;
        }
        usb_packet_copy(p, s->queue[s->head].data, s->queue[s->head].len);
        if (s->queue[s->head].touch) {
            s->packets++;
            s->ack_owed = s->family == VT_NEXIO;
        }
        s->head = (s->head + 1) % VT_QUEUE;
        s->count--;
        return;
    }
    if (p->pid == USB_TOKEN_OUT && p->ep->nr == 2 && s->family == VT_NEXIO) {
        vt_bulk_out(s, p);
        return;
    }
    p->status = USB_RET_STALL;
}

static void vt_set_touch(Object *obj, const char *value, Error **errp)
{
    USBVTouchState *s = USB_VTOUCH(obj);
    int x, y;
    bool down = *value != 0;

    if (down) {
        if (sscanf(value, "%d:%d", &x, &y) != 2 || x < 0 || x > 1000 || y < 0 || y > 1000) {
            error_setg(errp, "touch is \"x:y\" in per mille, or empty for a lift");
            return;
        }
        s->x = x;
        s->y = y;
    }
    if (!s->started) {
        LOG(s, "touch before the start: no packet\n");
        return;
    }
    vt_touch_packet(s, down);
}

static bool vt_get_started(Object *obj, Error **errp)
{
    return USB_VTOUCH(obj)->started;
}

static void vt_realize(USBDevice *dev, Error **errp)
{
    static const char *const names[] = { "egalax", "mtouch", "gunze", "nexio" };
    USBVTouchState *s = USB_VTOUCH(dev);
    const char *name = s->family_name ? s->family_name : "egalax";
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(names) && strcmp(name, names[i]); i++) {
    }
    if (i == ARRAY_SIZE(names)) {
        error_setg(errp, "usb-vtouch: family must be egalax, mtouch, gunze or nexio");
        return;
    }
    s->family = i;
    dev->usb_desc = &vt_desc[i];
    usb_desc_init(dev);
    s->in = usb_ep_get(dev, USB_TOKEN_IN, 1);
    vt_clear(s);
}

static const VMStateDescription vmstate_vtouch = {
    .name = "usb-vtouch",
    .unmigratable = 1,
};

static const Property vtouch_properties[] = {
    DEFINE_PROP_STRING("family", USBVTouchState, family_name),
    DEFINE_PROP_BOOL("debug", USBVTouchState, debug, true),
};

static void vtouch_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    USBDeviceClass *uc = USB_DEVICE_CLASS(klass);

    uc->realize = vt_realize;
    uc->handle_reset = vt_handle_reset;
    uc->handle_control = vt_handle_control;
    uc->handle_data = vt_handle_data;
    uc->handle_attach = usb_desc_attach;
    uc->product_desc = "QEMU Vendor Packet Touch Panel";
    dc->desc = "QEMU USB vendor packet touch panel (family=egalax|mtouch|gunze|nexio)";
    dc->vmsd = &vmstate_vtouch;
    device_class_set_props(dc, vtouch_properties);
    set_bit(DEVICE_CATEGORY_INPUT, dc->categories);
}

static void vtouch_instance_init(Object *obj)
{
    USBVTouchState *s = USB_VTOUCH(obj);

    object_property_add_str(obj, "touch", NULL, vt_set_touch);
    object_property_add_bool(obj, "started", vt_get_started, NULL);
    object_property_add_uint32_ptr(obj, "requests", &s->requests, OBJ_PROP_FLAG_READ);
    object_property_add_uint32_ptr(obj, "packets", &s->packets, OBJ_PROP_FLAG_READ);
    object_property_add_uint32_ptr(obj, "acks", &s->acks, OBJ_PROP_FLAG_READ);
    object_property_add_uint32_ptr(obj, "faults", &s->faults, OBJ_PROP_FLAG_READ);
    object_property_add_uint32_ptr(obj, "waiting", &s->count, OBJ_PROP_FLAG_READ);
}

static const TypeInfo vtouch_info = {
    .name = TYPE_USB_VTOUCH,
    .parent = TYPE_USB_DEVICE,
    .instance_size = sizeof(USBVTouchState),
    .instance_init = vtouch_instance_init,
    .class_init = vtouch_class_init,
};

static void vtouch_register_types(void)
{
    type_register_static(&vtouch_info);
}

type_init(vtouch_register_types)
