/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HID over I2C keyboards on Windows 95, 98 and Me (record 0001, sections
 * 8.2 and 8.3). Included by i2c.c.
 *
 * The device reports the set of held keys; the shared unit of record 0012
 * turns it into set 1 scan codes, one whole key at a time, and repeats the
 * last key. plat_key hands them to VKD, which gives them to the keyboard
 * focus VM as it gives the PS/2 keyboard's: the PS/2 keyboard and its port
 * are not touched. Every way a device leaves releases its held keys.
 *
 * No key, scan code or report content is logged.
 */

#define KBD_FAULTS 3        /* consecutive reads that were no report */

struct hi2c_kbd {
    HID_KBD_LAYOUT layout;
    HID_KBD_RING ring;
    HID_KBD_LEDS leds;
    u16 outreg, outlen;     /* HID descriptor wOutputRegister, wMaxOutputLength */
    unsigned faults;
    unsigned empty;         /* a read brought the "no report" answer */
};

static int kbd_emit(void *ctx, const unsigned char *bytes, unsigned count)
{
    (void)ctx;
    /* Refused is not sent: the unit offers the key again. */
    return plat_key_admit(bytes, (int)count);
}

/* 0, also without a keyboard; -1 when there is no memory. */
static int kbd_start(struct hi2c *d, const u8 *rd, int rdlen)
{
    static const HID_KBD_LEDS leds = HID_KBD_LED_INITIAL;
    static HID_KBD_LAYOUT layout;
    struct hi2c_kbd *k;

    d->kbd = NULL;
    if (HidParseKeyboard(rd, (hid_u32)rdlen, &layout) != HID_PARSE_OK) return 0;
#ifdef HID_I2C_MODULE_KBD
    if (!plat_kbd_wanted()) return 0;
#endif
    k = kmalloc(sizeof(*k));
    if (!k) return -1;
    memset(k, 0, sizeof(*k));
    k->layout = layout;
    k->leds = leds;
    k->outreg = le16(d->desc + 12);
    k->outlen = le16(d->desc + 14);
    hidkbd_ring_init(&k->ring, 0, 0);       /* 500 ms, then 30 a second */
    d->kbd = k;
    plat_kbd_bound(1);
    return 0;
}

static void kbd_release(struct hi2c *d)
{
    u32 f = irq_save();

    if (d->kbd) hidkbd_ring_reset(&d->kbd->ring, kbd_emit, NULL);
    irq_restore(f);
}

static void kbd_free(struct hi2c *d)
{
    if (d->kbd) {
        kfree(d->kbd);
        plat_kbd_bound(-1);
    }
    d->kbd = NULL;
}

/* A device that no longer delivers reports must not leave a key repeating. */
static void kbd_fault(struct hi2c *d)
{
    if (d->kbd && ++d->kbd->faults >= KBD_FAULTS) {
        d->kbd->faults = 0;
        kbd_release(d);
#ifdef HID_I2C_MODULE_KBD
        if (!d->waking || plat_ms() - d->reset_started >= WAKING_MS) set_up_again(d);
#endif
    }
}

#ifdef HID_I2C_MODULE_KBD
/* After a RESET its lights are to be written again. */
static void kbd_restart(struct hi2c *d)
{
    static const HID_KBD_LEDS leds = HID_KBD_LED_INITIAL;

    if (d->kbd) d->kbd->leds = leds;
}

/* Whether a key, a modifier among them, is down. */
static int kbd_down(const struct hi2c *d)
{
    unsigned i;

    if (d->kbd)
        for (i = 0; i < sizeof(d->kbd->ring.Delivered); i++)
            if (d->kbd->ring.Delivered[i]) return 1;
    return 0;
}

/* The keyboard was taken and is not wanted any more: the firmware types it. */
static void kbd_wish(struct hi2c *d)
{
    if (d->kbd && !plat_kbd_wanted()) {
        kbd_release(d);
        leave_device(d);
    }
}
#endif

/* Returns whether the report was the keyboard's. */
static int kbd_report(struct hi2c *d, const u8 *report, unsigned length)
{
    u32 f = irq_save();
    int took = 0;

    if (d->kbd && !KBD_GONE(d))
        took = hidkbd_ring_report(&d->kbd->ring, &d->kbd->layout, report, length,
                                  plat_ms(), kbd_emit, NULL);
    irq_restore(f);
    return took;
}

/* HID over I2C 1.0: an output report goes to the output register, or as
   SET_REPORT when the device has none. */
static int kbd_write_leds(void *ctx, wh_u8 mask)
{
    struct hi2c *d = ctx;
    struct hi2c_kbd *k = d->kbd;
    u8 w[2 + 2 + 8], *report = w + 4;
    unsigned n = (unsigned)HidKbdLedReport(&k->layout, mask, report, 8);
    unsigned id;

    if (!n) return 0;
    if (k->outreg && k->outlen >= n + 2) {
        w[0] = (u8)k->outreg;
        w[1] = (u8)(k->outreg >> 8);
        w[2] = (u8)(n + 2);
        w[3] = 0;
        return DEVICE_XFER(d, w, (int)n + 4, NULL, 0);
    }
    id = k->layout.UsesIds ? report[0] : 0;
    return hid_cmd(d, 3, 2, (int)id, report + (id ? 1 : 0), (int)(n - (id ? 1 : 0)));
}

/* Each poll: the repeat when tick says so, then the lock lights. write is 0
   in the input event,
   which leaves a changed light to the Appy poll. Returns whether it did. */
static int kbd_poll(struct hi2c *d, u32 now, int write, int tick)
{
    struct hi2c_kbd *k = d->kbd;
    u8 mask;
    u32 f;

    if (!k || KBD_GONE(d)) return 0;
#ifdef HID_I2C_MODULE_KBD
    if (d->again == AGAIN_ASKED || d->again == AGAIN_RESET) {
        /* No repeat and no lights, but a release the host refused is offered again. */
        f = irq_save();
        HidKbdRepeatStop(&k->ring.Timer, &k->ring.Repeat);
        hidkbd_ring_tick(&k->ring, now, kbd_emit, NULL);
        irq_restore(f);
        return 0;
    }
    {
        u32 delay, rate;

        plat_kbd_typematic(&delay, &rate);
        HidKbdTypematic(&k->ring.Timer, delay, rate);
    }
#endif
    f = irq_save();
    /* A pass held up since it looked at the queue knows nothing of what has
       arrived since: the next one looks again. */
    if (tick && !KBD_GONE(d) && plat_ms() - now < 100)
        hidkbd_ring_tick(&k->ring, now, kbd_emit, NULL);
    irq_restore(f);
    if (!k->layout.LedValid) return 0;
    mask = plat_kbd_leds();
    if (mask == k->leds.Sent ||
        (mask == k->leds.Wanted && k->leds.Attempts >= HID_KBD_LED_ATTEMPTS &&
         k->leds.Status != I2C_XFER_BUSY)) return 0;
    if (!write) return 1;
    /* A bus in use took no part of the write: it is not one of the attempts. */
    if (k->leds.Wanted == mask && k->leds.Status == I2C_XFER_BUSY && k->leds.Attempts)
        k->leds.Attempts--;
    HidKbdLedService(&k->leds, mask, kbd_write_leds, d);
    return 0;
}
