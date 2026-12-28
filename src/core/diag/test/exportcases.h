/* SPDX-License-Identifier: GPL-2.0-or-later */
enum export_case {
    EXPORT_KEYBOARD, EXPORT_I2C_PADDING, EXPORT_I2C_INVALID, EXPORT_STALE_DEVICE, EXPORT_STALE_DRIVER,
    EXPORT_ID_FLAGS, EXPORT_SHORT_HID, EXPORT_SHORT_SEGMENT, EXPORT_BAD_PATH,
    EXPORT_CASES
};

static unsigned export_case_wire(rdch_u8 *wire, unsigned cap, enum export_case test)
{
    struct rdch_snapshot s = {RDCH_DRV_I2CHID, 0, RDCH_FN_I2CHID, 0, RDCH_LEVEL_NORMAL};
    rdch_u8 data[RDCH_SN_INV_ENTRIES + RDCH_SN_INVENTORY_ENTRY + 4 + RDCH_SN_PATH_SIZE] = {0};
    struct rdch_snapshot_block b = {RDCH_SN_IDENTITY, 116, NULL};
    rdch_u8 *acpi = data + RDCH_SN_ID_ROUTE_DATA + 8;
    b.data = data;
    rdch_put32(data, RDCH_ROUTE_PLATFORM_I2C);
    if (test == EXPORT_STALE_DEVICE || test == EXPORT_STALE_DRIVER) s.flags = RDCH_SN_F_ORDINARY;
    if (test == EXPORT_KEYBOARD || (test == EXPORT_I2C_PADDING || test == EXPORT_I2C_INVALID) || test == EXPORT_BAD_PATH || test == EXPORT_STALE_DRIVER) {
        rdch_u8 *entry = data + RDCH_SN_INV_ENTRIES;
        s.index = RDCH_SN_SCOPE_DRIVER;
        s.function = 0;
        b.type = RDCH_SN_INVENTORY;
        b.length = sizeof data - RDCH_SN_PATH_SIZE;
        rdch_put32(data, 1);
        rdch_put32(entry + RDCH_SN_INV_ENTRY_PATH, RDCH_UNKNOWN);
        if (test == EXPORT_KEYBOARD) {
            rdch_put32(entry + RDCH_SN_INV_ENTRY_KIND, 6);
            entry[RDCH_SN_INV_ENTRY_IDENTITY] = 0x1c;
            entry[RDCH_SN_INV_ENTRY_IDENTITY + 1] = 0xf0;
        }
        if (test == EXPORT_I2C_PADDING || test == EXPORT_I2C_INVALID) {
            rdch_put32(entry + RDCH_SN_INV_ENTRY_KIND, 2);
            rdch_put32(entry + RDCH_SN_INV_ENTRY_IDENTITY, test == EXPORT_I2C_INVALID ? 0xffa180a5UL : 0x03020101UL);
            rdch_put32(entry + RDCH_SN_INV_ENTRY_IDENTITY + 4, 0xa5a5a5a5UL);
        }
        if (test == EXPORT_BAD_PATH) {
            b.length = sizeof data;
            rdch_put32(entry + RDCH_SN_INVENTORY_ENTRY, 1);
            entry[RDCH_SN_INVENTORY_ENTRY + 4] = 'X';
        }
    } else if (test == EXPORT_ID_FLAGS) rdch_put32(data + RDCH_SN_ID_FLAGS, 1);
    else if (test == EXPORT_SHORT_HID) {
        unsigned i;
        for (i = 0; i < 5; ++i) acpi[RDCH_SN_ID_ACPI_HID + i] = "A1234"[i];
    }
    else if (test == EXPORT_SHORT_SEGMENT) {
        acpi[RDCH_SN_ID_ACPI_PATH] = '\\';
        acpi[RDCH_SN_ID_ACPI_PATH + 1] = 'A';
    }
    return rdch_snapshot_write(wire, cap, &s, &b, 1);
}

static int export_case_clean(const rdch_u8 *wire, unsigned n, enum export_case test)
{
    const rdch_u8 *id = wire + RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE +
                       RDCH_SN_INV_ENTRIES + RDCH_SN_INV_ENTRY_IDENTITY;
    if (test >= EXPORT_ID_FLAGS) return n == RDCH_SN_SIZE;
    if (n <= RDCH_SN_SIZE || rdch_get32(wire + 24) & RDCH_SN_F_ORDINARY) return 0;
    if (test == EXPORT_I2C_PADDING)
        return rdch_get32(id) == 0x03020101UL && !rdch_get32(id + 4);
    if (test == EXPORT_I2C_INVALID)
        return rdch_get32(id) == 0x1f010000UL && !rdch_get32(id + 4);
    return test != EXPORT_KEYBOARD || (!id[0] && !id[1]);
}
