/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Record 0013 for an I2C HID screen RDCHID.VXD serves through the touch
 * host: the binding of section 7.4 and the capture and fit hooks. The unit
 * is the device's Status slot. */

/* The report cache of each unit's device, for a capture to drop, by the
 * unit's place among the I2C slots. */
static struct {
    void *host;
    int evidence;
} i2c_cal_units[HID_STATUS_I2C_SLOTS];

static void i2c_cal_release(void *ctx)
{
    unsigned i;

    TouchHostRelease(ctx);
    /* No report kept from before stays readable (record 0013, section 5.3). */
    for (i = 0; i < HID_STATUS_I2C_SLOTS; ++i)
        if (i2c_cal_units[i].host == ctx)
            hid_snap_i2c_deliver(i2c_cal_units[i].evidence, NULL, 0, 1);
}

static int i2c_cal_fit(void *ctx, const struct rdch_cal_record *record)
{
    return TouchHostSetFit(ctx, record);
}

static int i2c_cal_gate(void *ctx, const struct tw_frame *frame)
{
    return vxdcal_frame((unsigned)((char *)ctx - (char *)0) - 1U, frame);
}

/* The controller path comes from the platform's ACPI identity query, keyed
 * by the one candidate that names the started target. No query, no match or
 * an uncertain path leaves the device unidentified. Task context. */
static int i2c_cal_controller(const struct acpi_hidi2c *a, unsigned address,
                              plat_u32 owner, char *path, unsigned capacity)
{
    static struct i2c_inventory_entry entry;
    static PLAT_ACPI_IDENT ident;
    const struct i2c_bus_if_v3 *v3 = (const struct i2c_bus_if_v3 *)hid_bus_if;
    plat_u32 cookie = 0, evidence;
    plat_u16 index, total = 1;
    plat_u8 complete, fallback;
    unsigned i, j, found, n = 0, length;
    int ambiguous = 0, result;
    plat_u32 held = 0;

    /* Also during the replay of a registration, when the platform already
     * counts the client. */
    if (!hid_bus_if || hid_bus_if->size < sizeof(*v3) ||
        !v3->v2.target_inventory || !v3->acpi_identity) return 0;
    path[0] = 0;
    /* One firmware record can stand in several candidate rows, one per route:
     * those of this owner that name the started target must agree. */
    for (index = 0; index < total && !ambiguous; ++index) {
        result = v3->v2.target_inventory(&hid_client, &cookie, index, &entry, &evidence,
                                         &total, &complete, &fallback);
        /* A failed call returns no cookie: keep it for the release, and
         * trust nothing found before. */
        if (cookie) held = cookie;
        if (result) {
            ambiguous = 1;
            break;
        }
        if (entry.probed || entry.owner != owner ||
            memcmp(entry.device.seg, a->seg, sizeof(a->seg))) continue;
        found = 0;
        for (i = 0; i < entry.device.nresource && i < 4; ++i) {
            if (entry.device.resource[i].addr != address) continue;
            for (j = 0; j < a->nresource && j < 4; ++j) {
                if (a->resource[j].addr == address &&
                    !memcmp(a->resource[j].path, entry.device.resource[i].path,
                            strlen(a->resource[j].path) + 1)) found = 1;
            }
        }
        if (!found) continue;
        memset(&ident, 0, sizeof(ident));
        ident.Size = sizeof(ident);
        if (v3->acpi_identity(&hid_client, NULL, cookie, index, &ident) ||
            !(ident.Flags & PLAT_ACPI_CONTROLLER) ||
            (ident.Flags & (PLAT_ACPI_CONTROLLER_AMBIGUOUS | PLAT_ACPI_CONTROLLER_TRUNCATED))) {
            ambiguous = 1;
            break;
        }
        for (length = 0; length < sizeof(ident.ControllerPath) && ident.ControllerPath[length];
             ++length) {}
        if (length + 1 > capacity) ambiguous = 1;
        else if (!n) {
            memcpy(path, ident.ControllerPath, length);
            path[length] = 0;
            n = length;
        } else if (length != n || memcmp(path, ident.ControllerPath, n)) ambiguous = 1;
    }
    if (ambiguous) n = 0;
    path[n] = 0;
    /* A null request releases the snapshot. */
    if (held)
        v3->v2.target_inventory(&hid_client, &held, 0, NULL, NULL, NULL, NULL, NULL);
    return (int)n;
}

/* The device still holds the Status slot it was given. */
static struct {
    const struct hi2c *device;
    unsigned slot;
} i2c_cal_starting;

static int i2c_cal_current(void *ctx)
{
    (void)ctx;
    return !i2c_cal_starting.device->closing &&
           i2c_cal_starting.device->status_slot == i2c_cal_starting.slot;
}

/* After the Status slot is assigned, with interrupts on. */
static void i2c_cal_start(struct hi2c *d, const struct acpi_hidi2c *a, unsigned slot)
{
    static const struct vxdcal_ops ops = {i2c_cal_release, i2c_cal_fit, NULL};
    static char binding[193], controller[129];
    struct vxdcal_start start = {0};
    int length;

    if (TouchHostScreenContacts(d->touch)) start.kinds |= 1U << RDCH_ST_KIND_SCREEN;
    if (TouchHostHasPen(d->touch)) start.kinds |= 1U << RDCH_ST_KIND_PEN;
    if (a) {
        length = i2c_cal_controller(a, d->addr, d->owner->id, controller, sizeof(controller));
        /* HID over I2C 1.0, section 5.1.1: wVendorID and wProductID. */
        if (length && rdch_bind_i2c(binding, sizeof(binding), le16(d->desc + 20),
                                    le16(d->desc + 22), d->addr, 0, controller,
                                    (unsigned)length))
            start.binding = binding;
    }
    start.ops = &ops;
    start.ctx = d->touch;
    start.current = i2c_cal_current;
    i2c_cal_starting.device = d;
    i2c_cal_starting.slot = slot;
    if (HID_STATUS_I2C_LOCAL(slot) >= HID_STATUS_I2C_SLOTS) return;
    i2c_cal_units[HID_STATUS_I2C_LOCAL(slot)].host = d->touch;
    i2c_cal_units[HID_STATUS_I2C_LOCAL(slot)].evidence = d->evidence;
    /* The gate first: it passes every frame until the unit is live. */
    TouchHostSetGate(d->touch, i2c_cal_gate, (char *)0 + slot);
    vxdcal_start(slot - 1, &start);
}

/* Before the Status slot is given up. */
static void i2c_cal_stop(struct hi2c *d)
{
    if (!d->status_slot) return;
    vxdcal_stop(d->status_slot - 1);
    if (HID_STATUS_I2C_LOCAL(d->status_slot) < HID_STATUS_I2C_SLOTS)
        i2c_cal_units[HID_STATUS_I2C_LOCAL(d->status_slot)].host = NULL;
    if (d->touch) TouchHostSetGate(d->touch, NULL, NULL);
}
