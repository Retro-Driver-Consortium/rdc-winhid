/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../../core/diag/test/p14s.h"
#include "../../core/diag/test/exportcases.h"

static DWORD refused_fixture(BYTE *buf, DWORD size)
{
    struct rdch_snapshot header = {RDCH_DRV_I2CHID, RDCH_SN_SCOPE_DRIVER, 0, RDCH_SN_F_REFUSED, 1};
    BYTE payload[RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + 116] = {0};
    struct rdch_snapshot_block block = {RDCH_SN_REFUSED_START, sizeof payload, NULL};
    block.data = payload;
    rdch_put32(payload + RDCH_SN_REF_STEP, 3);
    rdch_put32(payload + RDCH_SN_REF_REASON, RDCH_REASON_HID_DESC_INVALID);
    rdch_put32(payload + RDCH_SN_REF_UPTIME, 4000);
    rdch_put32(payload + RDCH_SN_REF_BLOCKS, RDCH_SN_IDENTITY);
    rdch_put32(payload + RDCH_SN_REF_BLOCKS + 4, 116);
    rdch_put32(payload + RDCH_SN_REF_BLOCKS + 8, RDCH_ROUTE_PLATFORM_I2C);
    rdch_put16(payload + RDCH_SN_REF_BLOCKS + 16, 0x2c);
    memcpy(payload + RDCH_SN_REF_BLOCKS + 24, "REF0001", 7);
    if (!review_fixture || review_fixture == 6 || review_fixture == 8)
        memcpy(payload + RDCH_SN_REF_BLOCKS + 24 + RDCH_SN_ID_ACPI_PATH,
               "\\_SB_.PCI0.I2C1.TPD0", sizeof "\\_SB_.PCI0.I2C1.TPD0");
    return rdch_snapshot_write(buf, size, &header, &block, 1);
}

static DWORD touch_refused_fixture(BYTE *buf, DWORD size)
{
    struct rdch_snapshot header = {RDCH_DRV_TOUCH, RDCH_SN_SCOPE_DRIVER, 0, RDCH_SN_F_REFUSED, 1};
    BYTE payload[RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + 122] = {0};
    struct rdch_snapshot_block block = {RDCH_SN_REFUSED_START, sizeof payload, NULL};
    BYTE *id = payload + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE;
    block.data = payload;
    rdch_put32(payload + RDCH_SN_REF_STEP, 3);
    rdch_put32(payload + RDCH_SN_REF_REASON, RDCH_REASON_HID_DESC_INVALID);
    rdch_put32(payload + RDCH_SN_REF_UPTIME, 8000);
    rdch_put32(payload + RDCH_SN_REF_BLOCKS, RDCH_SN_IDENTITY);
    rdch_put32(payload + RDCH_SN_REF_BLOCKS + 4, 122);
    rdch_put32(id, RDCH_ROUTE_USB);
    rdch_put16(id + RDCH_SN_ID_ROUTE_DATA, 0x3333);
    rdch_put16(id + RDCH_SN_ID_ROUTE_DATA + 2, 0x5555);
    id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ALTERNATE] = 255;
    id[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_ENDPOINT] = 255;
    return rdch_snapshot_write(buf, size, &header, &block, 1);
}

static void fixture_i2c_refusal(struct rdch_refusal *record, unsigned uptime, rdch_u32 pci)
{
    memset(record, 0, sizeof *record);
    record->id.driver = RDCH_DRV_I2CHID;
    record->id.function = RDCH_FN_I2CHID;
    record->id.pci_loc = pci;
    record->id.bus_addr = 0x2c;
    strcpy(record->id.acpi_path, "\\_SB_.PCI0.I2C1.TPD0");
    strcpy(record->id.pnp_hid, "REF0001");
    record->step = 3;
    record->reason = RDCH_REASON_HID_DESC_INVALID;
    record->uptime_ms = uptime;
}

static unsigned fixture_index(unsigned device)
{
    return shuffled == 2 ? 14 - device : 2 + device;
}

static unsigned fixture_scope(BYTE *buf, unsigned size, unsigned driver)
{
    BYTE identity[RDCH_SN_DRV_PATH + 24] = {0};
    BYTE platform[RDCH_SN_PLATFORM_SIZE] = {0};
    BYTE inventory[8 + 4 * RDCH_SN_INVENTORY_ENTRY] = {0};
    struct rdch_snapshot header = {0, RDCH_SN_SCOPE_DRIVER, 0, 0, 1};
    struct rdch_snapshot_block b[3];
    unsigned i, j;
    BYTE refused[RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + 122];
    BYTE *p;
    header.driver = driver;
    rdch_put32(identity + RDCH_SN_DRV_CODE, driver);
    rdch_put32(identity + RDCH_SN_DRV_BUILD, 0x11223344);
    rdch_put32(identity + RDCH_SN_DRV_UPTIME, 420000);
    memcpy(identity + RDCH_SN_DRV_PATH, "C:\\DOScanary\\driver.sys", 23);
    rdch_put32(platform + RDCH_SN_PLAT_INTERFACE, 2);
    b[0].type = RDCH_SN_DRIVER; b[0].length = sizeof identity; b[0].data = identity;
    b[1].type = RDCH_SN_PLATFORM; b[1].length = sizeof platform; b[1].data = platform;
    if (driver == RDCH_DRV_TOUCH && live_touch_capture) {
        unsigned bytes = touch_refused_fixture(refused, sizeof refused);
        if (!bytes) return 0;
        p = refused + RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE;
        rdch_put32(p + RDCH_SN_REF_DETAIL, 0x1234ABCDUL);
        b[1].type = RDCH_SN_REFUSED_START;
        b[1].length = bytes - RDCH_SN_SIZE - RDCH_SN_BLOCK_SIZE;
        b[1].data = p;
        header.flags = RDCH_SN_F_REFUSED;
        return rdch_snapshot_write(buf, size, &header, b, 2);
    }
    if (driver != RDCH_DRV_SMBUS) return rdch_snapshot_write(buf, size, &header, b, 1);
    rdch_put32(inventory, 4);
    for (i = 0; i < 4; ++i) {
        j = shuffled ? 3 - i : i;
        p = inventory + RDCH_SN_INV_ENTRIES + j * RDCH_SN_INVENTORY_ENTRY;
        rdch_put32(p + RDCH_SN_INV_ENTRY_PATH, RDCH_UNKNOWN);
        rdch_put32(p + RDCH_SN_INV_ENTRY_KIND, i ? i + 2 : 1);
        rdch_put32(p + RDCH_SN_INV_ENTRY_OUTCOME, i == 2 ? 4 : 1);
        if (!i && review_fixture == 1) {
            rdch_put32(p + RDCH_SN_INV_ENTRY_KIND, 6);
            p[RDCH_SN_INV_ENTRY_IDENTITY] = 0x1c;
            p[RDCH_SN_INV_ENTRY_IDENTITY + 1] = 0xf0;
        }
        if (!i && review_fixture != 1) {
            rdch_put32(p + RDCH_SN_INV_ENTRY_KIND, 2);
            p[RDCH_SN_INV_ENTRY_IDENTITY] = 0xa5;
            p[RDCH_SN_INV_ENTRY_IDENTITY + 1] = 0x87;
            p[RDCH_SN_INV_ENTRY_IDENTITY + 2] = 0xe8;
            p[RDCH_SN_INV_ENTRY_IDENTITY + 3] = 0x90;
        }
        if (!i && review_fixture != 1) memcpy(p + RDCH_SN_INV_ENTRY_HID, "LEN2068", 7);
        if (i == 2) rdch_put16(p + RDCH_SN_INV_ENTRY_ADDRESS, 0x2c);
        if (i == 3) p[RDCH_SN_INV_ENTRY_IDENTITY] = 0x03;
    }
    b[2].type = RDCH_SN_INVENTORY; b[2].length = sizeof inventory; b[2].data = inventory;
    return rdch_snapshot_write(buf, size, &header, b, 3);
}

static unsigned profile_fixture;

static unsigned fixture_snapshot(BYTE *buf, unsigned size, unsigned driver, unsigned index)
{
    struct rdch_snapshot header = {0, 0, 0, 0, 2};
    rdch_u8 device[] = {18,1,0,2,0,0,0,64,0,0,0,0,0,1,1,2,3,1};
    rdch_u8 config[] = {34,0,0,0,0,0,0,0,9,2,34,0,1,1,0,128,50,
        9,4,0,0,1,3,0,0,0,9,33,17,1,0,1,34,0,0,7,5,129,3,8,0,4};
    BYTE split_config[8 + sizeof usb_composite_config] = {0};
    BYTE id[122] = {0}, binding[RDCH_SN_BINDING_SIZE] = {0};
    BYTE calibration[92] = {0}, hid[30] = {30,0,0,1};
    BYTE descriptor[RDCH_SN_DESC_DATA + sizeof p14s_descriptor + sizeof cff3_descriptor] = {0};
    BYTE query[] = {3, 2, 0x12, 0, 0x03, 0x11}, xy[32] = {0};
    BYTE keys[RDCH_SN_REPORT_DATA + 4] = {0}, wrong_state[40] = {0};
    BYTE profile[RDCH_SN_PROFILE_SIZE] = {0};
    struct rdch_snapshot_block b[10];
    int p14s = index == fixture_index(0);
    unsigned n = 0, len;
    header.driver = driver;
    header.index = index;
    if (review_fixture == 1 && driver == RDCH_DRV_SMBUS) {
        static const BYTE packet[] = {4, 0xde, 0xfa, 0x12, 0x98};
        header.function = RDCH_FN_SMBUS;
        b[0].type = RDCH_SN_SMB_REPORTS; b[0].length = sizeof packet; b[0].data = packet;
        b[1].type = RDCH_SN_SMB_RMI; b[1].length = sizeof query; b[1].data = query;
        return rdch_snapshot_write(buf, size, &header, b, 2);
    }
    if (review_fixture >= 2 && review_fixture <= 4 && driver == RDCH_DRV_I2CHID) {
        header.function = RDCH_FN_I2CHID;
        if (review_fixture == 2) return rdch_snapshot_write(buf, size, &header, b, 0);
        b[0].type = review_fixture == 3 ? 90 : RDCH_SN_HID_DESC;
        b[0].length = sizeof hid; b[0].data = hid;
        if (review_fixture == 4) header.level = 3;
        return rdch_snapshot_write(buf, size, &header, b, 1);
    }
    if (driver == RDCH_DRV_TOUCH && index == fixture_index(2)) {
        header.function = RDCH_FN_USB_TOUCH;
        b[0].type = 90; b[0].length = 100; b[0].data = id;
        ++fixture_retry;
        return rdch_snapshot_write(buf, RDCH_SN_SIZE, &header, b, 1);
    }
    if (driver == RDCH_DRV_PS2 || driver == RDCH_DRV_SMBUS) {
        header.function = driver == RDCH_DRV_PS2 ? RDCH_FN_PS2 : RDCH_FN_SMBUS;
        b[0].type = driver == RDCH_DRV_PS2 ? RDCH_SN_PS2_QUERY : RDCH_SN_SMB_RMI;
        b[0].length = sizeof query; b[0].data = query;
        return rdch_snapshot_write(buf, size, &header, b, 1);
    }
    len = p14s && driver == RDCH_DRV_TOUCH ? sizeof p14s_descriptor : sizeof cff3_descriptor;
    memcpy(descriptor + RDCH_SN_DESC_DATA,
           p14s && driver == RDCH_DRV_TOUCH ? p14s_descriptor : cff3_descriptor, len);
    rdch_put32(descriptor, len);
    rdch_put32(binding + RDCH_SN_BIND_PAGE, 13);
    rdch_put32(binding + RDCH_SN_BIND_USAGE, 4);
    rdch_put32(binding + RDCH_SN_BIND_ID, p14s ? 1 : 0);
    rdch_put32(binding + RDCH_SN_BIND_READ, p14s ? 128 : 8);
    rdch_put32(binding + RDCH_SN_BIND_SERVED, p14s ? 10 : 1);
    rdch_put32(calibration + RDCH_SN_CAL_REVISION, 0xBAD5EED1);
    rdch_put32(calibration + RDCH_SN_CAL_CRC, 0xBAD5EED2);
    rdch_put32(calibration + RDCH_SN_CAL_FLAGS, RDCH_SN_CAL_CRC_VALID);
    b[n].type = RDCH_SN_REPORT_DESC; b[n].length = RDCH_SN_DESC_DATA + len; b[n++].data = descriptor;
    b[n].type = RDCH_SN_BINDING; b[n].length = sizeof binding; b[n++].data = binding;
    b[n].type = RDCH_SN_CALIB;
    b[n].length = RDCH_SN_CAL_TERMS + 4;
    if (store_fixture && driver == RDCH_DRV_I2CHID) {
        b[n].length = store_fixture == 5 ? 88 : sizeof calibration;
        if (store_fixture != 5) {
            rdch_put32(calibration + RDCH_SN_CAL_STORE_STATE, store_fixture == 6 ? 1 : store_fixture - 1);
            rdch_put32(calibration + RDCH_SN_CAL_MODE, 2);
            rdch_put32(calibration + RDCH_SN_CAL_STORE_TERMS + 6 * 4, 0xBAD5EED3);
            rdch_put32(calibration + RDCH_SN_CAL_REVISION, 0);
            rdch_put32(calibration + RDCH_SN_CAL_CRC, 0);
            if (store_fixture == 6) {
                unsigned term;
                rdch_put32(calibration + RDCH_SN_CAL_MODE, 4);
                for (term = 0; term < 8; ++term)
                    rdch_put16(calibration + RDCH_SN_CAL_STORE_TERMS + term * 2, (rdch_u16)(0x1201 + term));
                rdch_put32(calibration + RDCH_SN_CAL_STORE_TERMS + 16, 0x12345678UL);
            }
        }
        else rdch_put32(calibration + RDCH_SN_CAL_TERMS, 2);
    }
    b[n++].data = calibration;
    if (driver == RDCH_DRV_TOUCH) {
        header.function = RDCH_FN_USB_TOUCH;
        if (!p14s) header.flags = RDCH_SN_F_DROPPED | RDCH_SN_F_DROPPED_13;
        device[8] = p14s ? 0xf3 : 0x30; device[9] = 4;
        device[10] = p14s ? 0x4a : 0x6a; device[11] = p14s ? 0x2d : 5;
        rdch_put16(config + 33, (rdch_u16)len);
        config[39] = p14s ? 64 : 8;
        if (review_fixture == 5) {
            device[8] = 0xf3; device[9] = 4; device[10] = 0x4a; device[11] = 0x2d;
            id[8 + RDCH_SN_ID_USB_INTERFACE] = p14s ? 1 : 2;
        }
        rdch_put32(id, RDCH_ROUTE_USB);
        memcpy(id + 8, device + 8, 6);
        id[15] = 3; id[18] = 1; id[21] = 129;
        b[n].type = RDCH_SN_IDENTITY; b[n].length = sizeof id; b[n++].data = id;
        b[n].type = RDCH_SN_USB_DEVICE; b[n].length = sizeof device; b[n++].data = device;
        b[n].type = RDCH_SN_USB_CONFIG; b[n].length = sizeof config; b[n].data = config;
        if (usb_mode == USB_SPLIT) {
            id[8 + RDCH_SN_ID_USB_INTERFACE] = 1;
            rdch_put32(split_config, sizeof usb_composite_config);
            memcpy(split_config + 8, usb_composite_config, sizeof usb_composite_config);
            b[n].length = sizeof split_config;
            b[n].data = split_config;
        }
        ++n;
        if (profile_fixture && p14s) {
            rdch_put16(profile + RDCH_SN_PROF_VID, 0x1209);
            rdch_put16(profile + RDCH_SN_PROF_PID, 7);
            rdch_put16(profile + RDCH_SN_PROF_MI, profile_fixture == 1 ? 0xFFFF : 0xFFFE);
            rdch_put16(profile + RDCH_SN_PROF_CLASS, profile_fixture == 1 ? 0xFF : 0xFFFF);
            profile[RDCH_SN_PROF_TRANSPORT] = profile_fixture == 1 ? 3 : 1;
            profile[RDCH_SN_PROF_NODE_MI] = profile_fixture == 2 ? 0xFF : 0;
            profile[RDCH_SN_PROF_NODE_CLASS] = profile_fixture == 1 ? 0xFF : 0;
            profile[RDCH_SN_PROF_FLAGS] = profile_fixture == 1 ?
                RDCH_SN_PROF_F_TEST | RDCH_SN_PROF_F_CLASS | RDCH_SN_PROF_F_WHOLE : RDCH_SN_PROF_F_DEFAULT;
            if (profile_fixture == 3) profile[RDCH_SN_PROF_FLAGS] |= RDCH_SN_PROF_F_NODE;
            strcpy((char *)profile + RDCH_SN_PROF_DECODER, profile_fixture == 1 ? "nexio" : "hid");
            strcpy((char *)profile + RDCH_SN_PROF_START, "-");
            strcpy((char *)profile + RDCH_SN_PROF_SOURCE, "test-only row");
            if (profile_fixture == 1) {
                rdch_put32(profile + RDCH_SN_PROF_PACKETS, 21);
                rdch_put32(profile + RDCH_SN_PROF_DROPPED, 22);
                rdch_put32(profile + RDCH_SN_PROF_LOST, 23);
                rdch_put32(profile + RDCH_SN_PROF_ACK_FAILED, 24);
                profile[RDCH_SN_PROF_FIRMWARE] = 1;
                profile[RDCH_SN_PROF_FIRMWARE + 1] = 4;
                profile[RDCH_SN_PROF_FIRMWARE + 2] = 7;
            }
            b[n].type = RDCH_SN_PROFILE; b[n].length = sizeof profile; b[n++].data = profile;
        }
        if (review_fixture == 9) {
            b[n].type = RDCH_SN_PRESENTED_DESC;
            b[n].length = RDCH_SN_DESC_DATA + len;
            b[n++].data = descriptor;
        }
        if (review_fixture == 8 && p14s) {
            b[n].type = RDCH_SN_PS2_STATE;
            b[n].length = sizeof wrong_state;
            b[n++].data = wrong_state;
        }
    } else {
        header.function = RDCH_FN_I2CHID;
        rdch_put32(id, RDCH_ROUTE_PLATFORM_I2C);
        rdch_put16(id + 8, 0x15);
        rdch_put16(id + 14, 0x20);
        rdch_put16(hid + 4, (rdch_u16)len);
        rdch_put32(binding + RDCH_SN_BIND_FLAGS, RDCH_SN_BIND_KEYBOARD);
        rdch_put32(xy, 0xC0DEFACEUL);
        rdch_put16(keys + RDCH_SN_REPORT_LENGTH, 4);
        memcpy(keys + RDCH_SN_REPORT_DATA, "\xde\xfa\x12\x98", 4);
        b[n].type = RDCH_SN_HID_REPORTS; b[n].length = sizeof keys; b[n++].data = keys;
        b[n].type = RDCH_SN_TRANSFER; b[n].length = sizeof xy; b[n++].data = xy;
        b[n].type = RDCH_SN_IDENTITY; b[n].length = 116; b[n++].data = id;
        b[n].type = RDCH_SN_HID_DESC; b[n].length = sizeof hid; b[n++].data = hid;
    }
    return rdch_snapshot_write(buf, size, &header, b, n);
}

static void test_detail_allocations(void)
{
    static const char *const names[] = {
        "Device detail USB decoder allocation failure",
        "Device detail report descriptor decoder allocation failure",
        "Device detail presented descriptor decoder allocation failure"
    };
    BYTE wire[RDCH_SN_MAX];
    struct rdch_evidence item;
    unsigned len, i;
    int ok;
    memset(&item, 0, sizeof item);
    item.index = fixture_index(0);
    item.function = RDCH_FN_USB_TOUCH;
    review_fixture = 9;
    len = fixture_snapshot(wire, sizeof wire, RDCH_DRV_TOUCH, item.index);
    review_fixture = 0;

    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        reset();
        inventory_allocations = inventory_live = 0;
        inventory_fail_at = i + 1;
        ok = cf_device_detail(&out, 1, RDCH_DRV_TOUCH, 0, &item, wire, len, 0, NULL);
        inventory_fail_at = 0;
        check(!ok && inventory_allocations >= i + 1 && !inventory_live &&
              strstr(output, "Presented descriptor"), names[i]);
    }
}

/* Record 0013 section 14: a pad with its stick and a newer driver's kind. */
static int status_kind_fixture;

static BOOL WINAPI fixture_control(HANDLE h, DWORD code, LPVOID input, DWORD insize,
                                   LPVOID output_buf, DWORD size, LPDWORD got,
                                   LPOVERLAPPED overlapped)
{
    struct rdch_evidence ev;
    unsigned driver, count, i, device;
    BYTE *bytes = output_buf;
    (void)insize;
    (void)overlapped;
    driver = (BYTE *)h - control_id;
    *got = 0;
    check(full_fixture && driver >= RDCH_DRV_PS2 && driver <= RDCH_DRV_TOUCH,
          "report uses only a fixture endpoint");
    if (code == RDCHCTL_GET_SNAPSHOT && export_case_active) {
        *got = export_case_wire(bytes, size, export_case_active - 1);
        return *got != 0;
    }
    if (code == RDCHCTL_GET_VERSION && size >= 12) {
        rdch_put32(bytes, 0x0101);
        rdch_put32(bytes + 4, RDCHCAP_VALID | RDCHCAP_LIST_DEVICES | RDCHCAP_GET_SNAPSHOT |
                   RDCHCAP_STATUS | (driver == RDCH_DRV_PS2 ? 0 : RDCHCAP_SNAPSHOT_DETAIL) |
                   (driver == RDCH_DRV_TOUCH ? RDCHCAP_GET_LOG : 0) |
                   (review_fixture == 6 && driver == RDCH_DRV_I2CHID ? RDCHCAP_GET_DIAGNOSTICS : 0));
        rdch_put32(bytes + 8, driver);
        *got = 12;
    } else if (code == RDCHCTL_LIST_DEVICES) {
        count = driver == RDCH_DRV_TOUCH ? 3 :
                driver == RDCH_DRV_I2CHID && review_fixture == 7 ? 2 : 1;
        for (i = 0; i < count; ++i) {
            device = shuffled ? count - 1 - i : i;
            memset(&ev, 0, sizeof ev);
            ev.index = review_fixture == 1 && driver == RDCH_DRV_PS2 ?
                       RDCH_SN_SCOPE_DRIVER : fixture_index(device);
            ev.state = RDCH_STATE_SERVED;
            ev.protocol = driver == RDCH_DRV_PS2 ? RDCH_PROTOCOL_ALPS :
                          driver == RDCH_DRV_SMBUS ? RDCH_PROTOCOL_RMI4_SMBUS :
                          driver == RDCH_DRV_I2CHID ? RDCH_PROTOCOL_I2C_TOUCHSCREEN :
                          RDCH_PROTOCOL_USB_TOUCH;
            ev.route = driver == RDCH_DRV_TOUCH ? RDCH_ROUTE_USB :
                       driver == RDCH_DRV_I2CHID ? RDCH_ROUTE_PLATFORM_I2C :
                       driver == RDCH_DRV_SMBUS ? RDCH_ROUTE_SMBUS : RDCH_ROUTE_PS2;
            ev.function = driver == RDCH_DRV_TOUCH ? RDCH_FN_USB_TOUCH :
                          driver == RDCH_DRV_I2CHID ? RDCH_FN_I2CHID :
                          driver == RDCH_DRV_SMBUS ? RDCH_FN_SMBUS : RDCH_FN_PS2;
            ev.bus_addr = device == 2 ? 0xff : device;
            if (driver == RDCH_DRV_TOUCH)
                ev.fw1 = device == 0 ? 0x2d4a04f3UL :
                         device == 1 ? 0x056a0430UL : RDCH_UNKNOWN;
            strcpy(ev.model, driver == RDCH_DRV_PS2 ? "ALPS v2" :
                             driver == RDCH_DRV_SMBUS ? "RMI4 F03 TrackPoint" :
                             driver == RDCH_DRV_I2CHID ? "I2C screen" :
                             device == 0 ? "P14s" : device == 1 ? "CF-F3" : "Short answer");
            if (review_fixture == 7 && driver == RDCH_DRV_I2CHID) {
                ev.bus_addr = 0x2c;
                ev.pci_loc = device ? 0x0021 : 0x0012;
                strcpy(ev.model, device ? "I2C controller 21" : "I2C controller 12");
            }
            if (review_fixture == 5 && driver == RDCH_DRV_TOUCH && device < 2)
                ev.fw1 = 0x2d4a04f3UL;
            if (driver == RDCH_DRV_TOUCH && device == 2)
                strcpy(ev.model, "USB\\VID_1234&PID_5678\\PRIVUSB");
            rdch_evidence_write(bytes + i * RDCH_EV_SIZE, &ev);
        }
        *got = count * RDCH_EV_SIZE;
    } else if (code == RDCHCTL_GET_SNAPSHOT) {
        DWORD index = *(DWORD *)input;
        check(size == RDCH_SN_MAX, "snapshot asks for the full buffer");
        if (index == RDCH_SN_SCOPE_DRIVER) {
            if (driver == RDCH_DRV_PS2) ++review_sentinel;
            else check(driver != RDCH_DRV_PS2, "bit 13 gates driver scope");
            *got = fixture_scope(bytes, size, driver);
        } else *got = fixture_snapshot(bytes, size, driver, index);
    } else if (code == RDCHCTL_GET_DIAGNOSTICS && review_fixture == 6) {
        struct rdch_refusal record;
        *got = RDCH_LG_SIZE + RDCH_RF_SIZE;
        memset(bytes, 0, *got);
        rdch_put32(bytes + RDCH_LG_MAGIC, RDCH_LG_MAGIC_RHLG);
        rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
        rdch_put32(bytes + RDCH_LG_BYTES, *got);
        rdch_put32(bytes + RDCH_LG_DRIVER, RDCH_DRV_I2CHID);
        rdch_put32(bytes + RDCH_LG_REFUSALS, 1);
        fixture_i2c_refusal(&record, 4000, 0x1234);
        rdch_refusal_write(bytes + RDCH_LG_SIZE, &record);
    } else if (code == RDCHCTL_GET_LOG && size == RDCH_LG_SIZE) {
        *got = RDCH_LG_SIZE;
        memset(bytes, 0, *got);
        rdch_put32(bytes + RDCH_LG_MAGIC, RDCH_LG_MAGIC_RHLG);
        rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
        rdch_put32(bytes + RDCH_LG_BYTES, *got);
        rdch_put32(bytes + RDCH_LG_DRIVER, driver);
        rdch_put32(bytes + RDCH_LG_LEVEL, RDCH_LEVEL_DIAG);
    } else if (code == RDCHCTL_GET_LOG && size >= RDCH_LG_SIZE + 20) {
        static const char normal[] = "Fixture touch log\r\n";
        const char *log = review_fixture == 1 ? "smb: report 2 bytes: 73 8a\r\n" : normal;
        unsigned length = strlen(log);
        *got = RDCH_LG_SIZE + length;
        memset(bytes, 0, *got);
        rdch_put32(bytes + RDCH_LG_MAGIC, RDCH_LG_MAGIC_RHLG);
        rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
        rdch_put32(bytes + RDCH_LG_BYTES, *got);
        rdch_put32(bytes + RDCH_LG_DRIVER, driver);
        rdch_put32(bytes + RDCH_LG_LEVEL, RDCH_LEVEL_DIAG);
        rdch_put32(bytes + RDCH_LG_RING_OFFSET, RDCH_LG_SIZE);
        rdch_put32(bytes + RDCH_LG_RING_BYTES, length);
        memcpy(bytes + RDCH_LG_SIZE, log, length);
    } else if (code == RDCHCTL_STATUS && status_kind_fixture && size >= 88) {
        memset(bytes, 0, 88);
        rdch_put16(bytes, 1); rdch_put16(bytes + 2, 16);
        rdch_put16(bytes + 4, 88); rdch_put16(bytes + 6, 24);
        rdch_put16(bytes + 8, 1); rdch_put16(bytes + 10, 3);
        rdch_put32(bytes + 12, 1);
        rdch_put32(bytes + 16, 1); rdch_put32(bytes + 20, 1);
        rdch_put16(bytes + 24, RDCH_ST_KIND_PAD); rdch_put32(bytes + 28, 3);
        rdch_put32(bytes + 40, 1); rdch_put32(bytes + 44, 1);
        rdch_put16(bytes + 48, RDCH_ST_KIND_STICK); rdch_put32(bytes + 52, 7);
        rdch_put32(bytes + 64, 2); rdch_put32(bytes + 68, 1);
        rdch_put16(bytes + 72, 9); rdch_put32(bytes + 76, 0xffUL);
        bytes[84] = 1;
        *got = 88;
    } else if (code == RDCHCTL_STATUS && size >= 40) {
        memset(bytes, 0, 40);
        rdch_put16(bytes, 1); rdch_put16(bytes + 2, 16);
        rdch_put16(bytes + 4, 40); rdch_put16(bytes + 6, 24);
        rdch_put16(bytes + 8, 5); rdch_put16(bytes + 10, 1);
        rdch_put32(bytes + 12, 1); rdch_put32(bytes + 16, 1);
        rdch_put32(bytes + 20, 1); rdch_put16(bytes + 24, 2);
        rdch_put32(bytes + 28, 3);
        if (review_fixture == 1) rdch_put32(bytes + 32, 1UL << 8);
        *got = 40;
    }
    return *got != 0;
}

static void without_indexes(char *report)
{
    char *in = report, *out = report;
    while (*in) {
        if (!strncmp(in, "Device index: ", 14) || !strncmp(in, " index ", 7)) {
            unsigned prefix = *in == ' ' ? 7 : 14;
            memmove(out, in, prefix);
            out += prefix;
            in += prefix;
            while (*in >= '0' && *in <= '9') ++in;
        } else *out++ = *in++;
    }
    *out = 0;
}

struct detail_probe {
    char text[32768];
    unsigned used;
    int raw_safe;
};

static int keep_detail_probe(void *context, const void *bytes, unsigned size)
{
    struct detail_probe *probe = context;
    if (size > sizeof probe->text - probe->used) return 0;
    memcpy(probe->text + probe->used, bytes, size);
    probe->used += size;
    return 1;
}

static int probe_sidecar(void *context, unsigned number, rdch_u32 driver, rdch_u32 version,
                         const struct rdch_evidence *item, const BYTE *bytes, unsigned size,
                         rdch_u32 needed, const struct cf_usb_route *route)
{
    struct detail_probe *probe = context;
    struct cf_output text = {keep_detail_probe, NULL, 0};
    struct rdch_snapshot_block b;
    if (driver != RDCH_DRV_I2CHID) return 1;
    text.context = context;
    b = snapshot_block(bytes, size, RDCH_SN_CALIB);
    probe->raw_safe = b.data && !rdch_get32(b.data + RDCH_SN_CAL_REVISION) &&
                      !rdch_get32(b.data + RDCH_SN_CAL_CRC) &&
                      !snapshot_block(bytes, size, RDCH_SN_HID_REPORTS).data &&
                      !snapshot_block(bytes, size, RDCH_SN_TRANSFER).data;
    return cf_device_detail(&text, number, driver, version, item, bytes, size, needed, route);
}

static int binding_name_absent(const BYTE *bytes, unsigned size, const char *name)
{
    unsigned i, len = strlen(name);
    for (i = 0; i + len <= size; ++i)
        if (!memcmp(bytes + i, name, len)) return 0;
    return 1;
}

static int census_sidecar(void *context, unsigned number, rdch_u32 driver, rdch_u32 version,
                          const struct rdch_evidence *item, const BYTE *bytes, unsigned size,
                          rdch_u32 needed, const struct cf_usb_route *route)
{
    unsigned *seen = context;
    (void)number;
    (void)driver;
    (void)version;
    (void)item;
    (void)needed;
    (void)route;
    if (size) ++*seen;
    check(binding_name_absent(bytes, size, i2c_name_canary) &&
          binding_name_absent(bytes, size, serial_name_canary) &&
          binding_name_absent(bytes, size, long_name_canary), "raw sidecar withholds private binding names");
    return 1;
}

static int review_sidecar(void *context, unsigned number, rdch_u32 driver, rdch_u32 version,
                          const struct rdch_evidence *item, const BYTE *bytes, unsigned size,
                          rdch_u32 needed, const struct cf_usb_route *route)
{
    (void)context;
    (void)number;
    (void)version;
    (void)item;
    (void)needed;
    (void)route;
    if (driver == RDCH_DRV_SMBUS && review_fixture == 1)
        check(bytes && !snapshot_block(bytes, size, RDCH_SN_SMB_REPORTS).data,
              "ordinary raw sidecar omits level 2 reports");
    if (driver == RDCH_DRV_I2CHID && review_fixture >= 2 && review_fixture <= 4)
        check(!bytes && !size, "invalid extended answer has no raw sidecar");
    return 1;
}

struct report_budget {
    rdch_u32 size;
    int cut, following, footer;
};

static int budget_write(void *context, const void *bytes, unsigned size)
{
    struct report_budget *seen = context;
    seen->size += size;
    if (size == 24 && !memcmp(bytes, "Cut at the size limit.\r\n", size)) seen->cut = 1;
    if (size == 94 && !memcmp(bytes, "Following section content", 25)) seen->following = 1;
    if (size == 12 && !memcmp(bytes, "Incomplete: ", size)) seen->footer = 1;
    return 1;
}

static int budget_flush(void *context)
{
    (void)context;
    return 1;
}

static int budget_part(void *context, enum cf_reader part, struct cf_output *out)
{
    static char buf[4096];
    unsigned i;
    (void)context;
    if (part == CF_READ_SYSTEM) {
        memset(buf, 'x', sizeof buf);
        for (i = 0; i <= RDCH_OUT_REPORT_CAP / sizeof buf; ++i)
            cf_bytes(out, buf, sizeof buf);
    }
    if (part == CF_READ_DEVICES) cf_text(out, "Following section content survives an exhausted earlier section and is kept in the final file.\r\n");
    return 1;
}

static unsigned fixture_version_key(BYTE *p, const char *key)
{
    unsigned i = 6;
    while (*key) {
        rdch_put16(p + i, *key++);
        i += 2;
    }
    return (i + 5) & ~3U;
}

static void fixture_native_image(void)
{
    BYTE *pe = native_image + 64, *optional = pe + 24, *section = optional + 240;
    BYTE *resources = native_image + 512, *version = resources + 128;
    BYTE *strings, *table, *field;
    unsigned at, value, n, i;
    native_image_size = 1024;
    memset(native_image, 0, native_image_size);
    rdch_put16(native_image, 0x5a4d);
    rdch_put32(native_image + 60, 64);
    rdch_put32(pe, 0x4550);
    rdch_put16(pe + 6, 1);
    rdch_put16(pe + 20, 240);
    rdch_put16(optional, 0x20b);
    rdch_put32(optional + 108, 16);
    rdch_put32(optional + 128, 4096);
    rdch_put32(optional + 132, 512);
    rdch_put32(section + 12, 4096);
    rdch_put32(section + 16, 512);
    rdch_put32(section + 20, 512);
    rdch_put16(resources + 14, 1);
    rdch_put32(resources + 16, 16);
    rdch_put32(resources + 20, 0x80000018UL);
    rdch_put16(resources + 38, 1);
    rdch_put32(resources + 40, 1);
    rdch_put32(resources + 44, 0x80000030UL);
    rdch_put16(resources + 62, 1);
    rdch_put32(resources + 64, 0x409);
    rdch_put32(resources + 68, 72);
    rdch_put32(resources + 72, 4096 + 128);
    at = fixture_version_key(version, "VS_VERSION_INFO");
    rdch_put16(version + 2, sizeof(VS_FIXEDFILEINFO));
    rdch_put32(version + at, 0xfeef04bdUL);
    rdch_put32(version + at + 8, 0x00050002UL);
    rdch_put32(version + at + 12, 0x00010007UL);
    strings = version + at + sizeof(VS_FIXEDFILEINFO);
    table = strings + fixture_version_key(strings, "StringFileInfo");
    field = table + fixture_version_key(table, "040904B0");
    value = fixture_version_key(field, "Build");
    for (i = 0; i < 8; ++i) rdch_put16(field + value + i * 2, "87654321"[i]);
    rdch_put16(field + 2, 9);
    rdch_put16(field + 4, 1);
    rdch_put16(field, (rdch_u16)(value + 18));
    rdch_put16(table, (rdch_u16)(field + value + 18 - table));
    rdch_put16(strings, (rdch_u16)(field + value + 18 - strings));
    n = field + value + 18 - version;
    rdch_put16(version, (rdch_u16)n);
    rdch_put32(resources + 76, n);
}

static void test_review_report(void)
{
    static BYTE wire[RDCH_SN_MAX], clean[RDCH_SN_MAX];
    static struct rdch_sn_export work;
    struct rdch_snapshot_block b;
    struct rdch_snapshot header = {RDCH_DRV_TOUCH, 1, RDCH_FN_USB_TOUCH, 0, 2};
    BYTE id[122] = {0};
    static const char canary[] = "USB\\VID_1234&PID_5678\\6&1A2B3C4D&0&7";
    unsigned n;
    const char *start;
    struct report_budget seen = {0};
    struct cf_output budget = {budget_write, NULL, 0};
    budget.context = &seen;

    check(cf_report(&budget, budget_part, budget_flush, NULL) == CF_INCOMPLETE &&
          seen.cut && seen.following && seen.footer && seen.size <= RDCH_OUT_REPORT_CAP,
          "report cap preserves following section content and incomplete footer");
    rdch_put32(id, RDCH_ROUTE_USB);
    b.type = RDCH_SN_IDENTITY; b.length = sizeof id; b.data = id;
    memcpy(id + 22 + RDCH_SN_ID_ACPI_PATH, canary, sizeof canary);
    n = rdch_snapshot_write(wire, sizeof wire, &header, &b, 1);
    check(!n || !snapshot_block(clean, rdch_sn_reserialize(&work, clean, sizeof clean, wire, n),
                                RDCH_SN_IDENTITY).data, "raw typed identity withholds instance suffix");
    n = touch_refused_fixture(wire, sizeof wire);
    b = snapshot_block(wire, n, RDCH_SN_REFUSED_START);
    memcpy((BYTE *)b.data + RDCH_SN_REF_BLOCKS + RDCH_SN_BLOCK_SIZE + 22 + RDCH_SN_ID_ACPI_PATH,
           canary, sizeof canary);
    reset();
    check(!cf_refused_detail(&out, &b) && !strstr(output, "1A2B3C4D"),
          "nested refusal withholds instance suffix");
    {
        struct rdch_refusal record = {0};
        BYTE refusal[RDCH_RF_SIZE + 8];
        BYTE state[40] = {0};
        record.id.driver = RDCH_DRV_TOUCH;
        record.id.function = RDCH_FN_USB_TOUCH;
        record.reason = RDCH_REASON_HID_DESC_INVALID;
        strcpy(record.text, "PRIVATE-USB-INSTANCE");
        rdch_refusal_write(refusal, &record);
        memcpy(refusal + RDCH_RF_VALUES, "UNUSED!!", 8);
        reset();
        check(cf_refusal(&out, refusal, RDCH_RF_SIZE, 1) &&
              !strstr(output, "Record bytes"), "live refusal omits private wire fields");
        memcpy(refusal + RDCH_RF_SIZE, "TRAILING", 8);
        rdch_put32(refusal + RDCH_RF_BYTES, sizeof refusal);
        reset();
        check(cf_refusal(&out, refusal, sizeof refusal, 0) &&
              !strstr(output, "Record bytes"), "saved refusal omits trailing private wire data");
        b.type = RDCH_SN_PS2_STATE; b.length = sizeof state; b.data = state;
        n = rdch_snapshot_write(wire, sizeof wire, &header, &b, 1);
        check(rdch_sn_reserialize(&work, clean, sizeof clean, wire, n) <= RDCH_SN_SIZE,
              "USB snapshot cannot serialize PS/2 state");
    }
    memset(id, 0, sizeof id);
    rdch_put32(id, RDCH_ROUTE_USB);
    memcpy(id + 22, "PNP0C50", 7);
    id[22 + 12] = 0x71;
    b.type = RDCH_SN_IDENTITY; b.length = sizeof id; b.data = id;
    check(rdch_sn_block_read(&b, RDCH_SN_IDENTITY) != RDCH_READ_OK,
          "typed identity rejects private padding bytes");

    {
        struct rdch_evidence item = {0};
        struct rdch_snapshot saved;
        int dropped;
        rdch_u32 total;
        BYTE serial[RDCH_SN_SERIAL_SIZE] = {0}, serial_id[RDCH_SN_ID_ROUTE_DATA + 10 + RDCH_SN_ID_ACPI_SIZE] = {0};
        BYTE report[RDCH_SN_REPORT_DATA + 1] = {0};
        struct rdch_snapshot_block blocks[3] = {
            { RDCH_SN_IDENTITY, sizeof serial_id, NULL },
            { RDCH_SN_SERIAL, sizeof serial, NULL },
            { RDCH_SN_HID_REPORTS, sizeof report, NULL }
        };
        blocks[0].data = serial_id;
        blocks[1].data = serial;
        blocks[2].data = report;
        item.route = RDCH_ROUTE_SERIAL;
        item.function = RDCH_FN_SERIAL_TOUCH;
        item.index = header.index;
        header.driver = RDCH_DRV_TSER;
        header.function = item.function;
        rdch_put32(serial_id, RDCH_ROUTE_SERIAL);
        rdch_put16(report + RDCH_SN_REPORT_LENGTH, 1);
        report[RDCH_SN_REPORT_DATA] = 0xab;
        for (dropped = 0; dropped <= 1; ++dropped) {
            header.flags = dropped ? RDCH_SN_F_DROPPED | RDCH_SN_F_DROPPED_25 : 0;
            n = rdch_snapshot_write(wire, sizeof wire, &header, blocks, dropped ? 2 : 3);
            if (!dropped) {
                unsigned explicit_size = rdch_sn_reserialize(&work, clean, sizeof clean, wire, n);
                check(snapshot_block(clean, explicit_size, RDCH_SN_HID_REPORTS).data != NULL,
                      "sidecar fixture carries eligible level 2 reports");
            }
            n = rdch_sn_reserialize_level(&work, clean, sizeof clean, wire, n, RDCH_LEVEL_NORMAL);
            check(rdch_snapshot_read(&saved, clean, n, &total) == RDCH_READ_OK &&
                  saved.level == RDCH_LEVEL_NORMAL &&
                  !!(saved.flags & RDCH_SN_F_DROPPED_25) == dropped &&
                  !snapshot_block(clean, n, RDCH_SN_HID_REPORTS).data,
                  dropped ? "ordinary raw sidecar preserves producer drop 25 at saved level 1" :
                            "ordinary raw sidecar caps level 2 with reports present");
            reset();
            cf_device_detail(&out, 0, header.driver, 0, &item, clean, n, 0, NULL);
            check(strstr(output, "Reports are not saved in this file.") &&
                  !!strstr(output, "Dropped to fit the answer: the reports.") == dropped,
                  dropped ? "ordinary text sidecar preserves producer drop 25" :
                            "ordinary text sidecar identifies packet export policy");
        }
    }
    {
        enum export_case test;
        struct report_source src = {0};
        DWORD needed, size;
        int kept, scope;
        src.handle = &control_id[RDCH_DRV_I2CHID];
        src.driver = RDCH_DRV_I2CHID;
        src.caps = RDCHCAP_GET_SNAPSHOT | RDCHCAP_SNAPSHOT_DETAIL;
        full_fixture = 1;
        for (test = EXPORT_KEYBOARD; test < EXPORT_CASES; ++test) {
            export_case_active = test + 1;
            scope = test == EXPORT_KEYBOARD || test == EXPORT_I2C_PADDING || test == EXPORT_I2C_INVALID || test == EXPORT_STALE_DRIVER || test == EXPORT_BAD_PATH;
            kept = fetch_snapshot(&src, scope ? RDCH_SN_SCOPE_DRIVER : 0,
                                  scope ? 0 : RDCH_FN_I2CHID, wire, clean, &work,
                                  &size, &needed, CF_EXPORT_ORDINARY);
            check(test >= EXPORT_ID_FLAGS ? !kept && !size :
                  kept && export_case_clean(clean, size, test),
                  "ordinary Win32 raw export enforces the privacy boundary");
        }
        export_case_active = 0;
        full_fixture = 0;
    }
    {
        struct rdch_snapshot sh = {RDCH_DRV_PS2, 0, RDCH_FN_PS2, 0, RDCH_LEVEL_NORMAL};
        BYTE words[12] = {0};
        struct rdch_snapshot_block item = {RDCH_SN_PS2_8042, sizeof words, NULL};
        item.data = words;
        rdch_put32(words, 0xBAD5EED4);
        n = rdch_snapshot_write(wire, sizeof wire, &sh, &item, 1);
        n = rdch_sn_reserialize_level(&work, clean, sizeof clean, wire, n, RDCH_LEVEL_NORMAL);
        b = snapshot_block(clean, n, RDCH_SN_PS2_8042);
        check(b.data && rdch_get32(b.data) == RDCH_UNKNOWN, "raw export clears the reserved 8042 word");
    }
    {
        struct inventory_row row = {NULL, NULL, RDCH_DRV_VXD};
        BYTE entry[RDCH_SN_INVENTORY_ENTRY] = {0};
        row.entry = entry;
        rdch_put32(entry + RDCH_SN_INV_ENTRY_KIND, 6);
        entry[RDCH_SN_INV_ENTRY_IDENTITY] = 0x1c;
        entry[RDCH_SN_INV_ENTRY_IDENTITY + 1] = 0xf0;
        reset();
        inventory_row_text(&out, &row);
        check(strstr(output, "not read") && !strstr(output, "1C F0"),
              "keyboard report renderer rejects a non-ID answer independently");
    }
    full_fixture = fixture_report_output = fixture_file_version = 1;
    setup_error = ERROR_FILE_NOT_FOUND;
    app.os.dwMajorVersion = 5;
    app.os.dwMinorVersion = 1;
    strcpy(app.system, "A:\\WINNT\\System32");
    strcpy(app.windows, "A:\\WINNT");
    strcpy(app.program, "A:\\WINNT");
    for (review_fixture = 1; review_fixture <= 4; ++review_fixture) {
        reset();
        cf_save_report_details("ignored", "Save Report", CREATE_NEW, review_sidecar, NULL);
        if (review_fixture != 1) continue;
        check(!strstr(output, "73 8a"), "ordinary report omits level 2 log packets");
        check(!strstr(output, "DE FA 12 98"), "ordinary report omits level 2 snapshot packets");
        check(!strstr(output, "1C F0"), "keyboard identity rejects interrupted Read ID");
        check(!review_sentinel, "reserved evidence index never reaches a bit 11 driver");
        check(strstr(output, "Status could not be read.") != NULL, "status rejects reason bit 8");
        check(strstr(output, "The saved and in-use calibrations could not be compared.") && !strstr(output, "Revision same"),
              "unknown producer store state reports an unavailable comparison");
        check(strstr(output, "Refused start with no matching refusal record") != NULL, "orphan refusal is labeled");
        start = strstr(output, "File: RDCHCF32.EXE");
        check(start && strstr(start, "File version: 5.1.0.42") &&
              strstr(start, "File build: 55667788"), "helper image reports version and build");
    }
    {
        struct inventory_row_text *rows = NULL, key = {0};
        struct row_text line = {{0}, 8192};
        rdch_u32 memory = 0;
        unsigned i;
        strcpy(key.hardware, "PCI");
        strcpy(key.location, "\\_SB.ZZZZ");
        for (i = 0; i < 140; ++i) keep_row(&rows, &key, &line, &memory);
        strcpy(key.location, "\\_SB.AAAA");
        keep_row(&rows, &key, &line, &memory);
        check(rows && !strcmp(rows->location, key.location) && memory <= 1024UL * 1024UL,
              "capped Windows inventory keeps an earlier ACPI path seen last");
        reset();
        output_rows(&out, rows);
    }
    {
        static const char vendor[] =
            "Profile\r\nVID: 00001209\r\nPID: 00000007\r\nRow interface: whole device\r\n"
            "Row interface class: FF\r\nInterface: whole device\r\nInterface class: FF\r\n"
            "Device sends: Vendor packets on bulk pipes\r\nDecoder: nexio\r\nStart program: -\r\n"
            "Quirks: 00000000\r\nSource: test-only row\r\nA test-only profile row.\r\n"
            "Packets with a frame: 00000015\r\nPackets dropped: 00000016\r\nFrames lost: 00000017\r\n"
            "Failed acknowledgements: 00000018\r\nController firmware: 4.7\r\nUSB descriptors\r\n";
        static const char hid[] =
            "Row interface: any\r\nRow interface class: any\r\nInterface: 255\r\n"
            "Interface class: unknown\r\nDevice sends: HID reports\r\nDecoder: hid\r\nStart program: -\r\n"
            "Quirks: 00000000\r\nSource: test-only row\r\n"
            "No profile row names this device; the default profile is used.\r\nUSB descriptors\r\n";
        profile_fixture = 1;
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        check(strstr(output, vendor) != NULL, "block 26 prints the vendor panel profile and its counters");
        profile_fixture = 2;
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        check(strstr(output, hid) != NULL, "block 26 prints a HID profile without panel counters");
        profile_fixture = 3;
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        check(strstr(output, "\r\nInterface: unknown\r\nInterface class: unknown\r\nDevice sends: HID") != NULL,
              "block 26 names a node whose hardware ids were not read as unknown");
        profile_fixture = 0;
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        check(!strstr(output, "\r\nProfile\r\n"), "a driver without block 26 adds no profile line");
    }
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(strstr(output, "Controller path: not queried") &&
          strstr(output, "_HID source: literal, returned, method") &&
          strstr(output, "_CID source: written") && strstr(output, "_STA source: evaluated"),
          "I2C inventory renders block 24 identity evidence");
    for (store_fixture = 1; store_fixture <= 5; ++store_fixture) {
        static const char heading[] = "Calibration comparison for device: 2\r\n";
        struct rdch_snapshot_block raw_block;
        const char *comparison;
        n = fixture_snapshot(wire, sizeof wire, RDCH_DRV_I2CHID, fixture_index(0));
        check((n = rdch_sn_reserialize(&work, clean, sizeof clean, wire, n)) != 0,
              "calibration snapshot crosses the ordinary read boundary");
        raw_block = snapshot_block(clean, rdch_get32(clean + 8), RDCH_SN_CALIB);
        check(raw_block.data && !rdch_get32(raw_block.data + RDCH_SN_CAL_REVISION) &&
              !rdch_get32(raw_block.data + RDCH_SN_CAL_CRC) &&
              (store_fixture == 5 ? raw_block.length == 88 :
               raw_block.length == 92 && rdch_get32(raw_block.data + 24) == (rdch_u32)(store_fixture - 1)),
              "serialized block 22 retains only the public store state and fit data");
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        comparison = strstr(output, heading);
        if (store_fixture != 5) {
            const char *device = strstr(output, "Device 2: RDCHIDI.SYS");
            unsigned terms = 0;
            if (device) device = strstr(device, "Fit term: ");
            while (device) {
                const char *next = strstr(device, "\r\n");
                ++terms;
                if (!next || strncmp(next + 2, "Fit term: ", 10)) break;
                device = next + 2;
            }
            check(terms == 6 && !strstr(output, "BAD5EED3"),
                  "mode 2 prints six terms and omits unused slots");
        }
        if (store_fixture == 2)
            check(!comparison, "same store revision adds no comparison text");
        else {
            const char *expected = store_fixture == 3 ?
                "The saved calibration is not the one in use." : store_fixture == 4 ?
                "The saved calibration could not be checked." : "The saved and in-use calibrations could not be compared.";
            check(comparison && !strncmp(comparison + sizeof heading - 1, expected, strlen(expected)),
                  "producer store state controls comparison including older block 22");
        }
    }
    {
        static const char fit[] =
            "Fit term: 00001201\r\nFit term: 00001202\r\n"
            "Fit term: 00001203\r\nFit term: 00001204\r\n"
            "Fit term: 00001205\r\nFit term: 00001206\r\n"
            "Fit term: 00001207\r\nFit term: 00001208\r\n"
            "Flags: 12345678\r\n";
        const char *section, *terms;
        store_fixture = 6;
        reset();
        cf_save_report("ignored", "Save Report", CREATE_NEW);
        section = strstr(output, "Device 2: RDCHIDI.SYS");
        if (section) section = strstr(section, "Calibration in force\r\nMode: 4\r\n");
        terms = section ? strstr(section, "Fit term: ") : NULL;
        check(terms && !strncmp(terms, fit, sizeof fit - 1) &&
              strncmp(terms + sizeof fit - 1, "Fit term: ", 10),
              "mode 4 in-force calibration prints eight 16-bit bounds and fit flags");
    }
    store_fixture = 3;
    n = fixture_snapshot(wire, sizeof wire, RDCH_DRV_I2CHID, fixture_index(0));
    n = rdch_sn_reserialize(&work, clean, sizeof clean, wire, n);
    b = snapshot_block(clean, n, RDCH_SN_CALIB);
    check(b.data && !rdch_get32(b.data + RDCH_SN_CAL_STORE_TERMS + 6 * 4),
          "raw calibration zeroes unused term slots");
    store_fixture = 0;
    {
        struct report_context context = {0};
        context.detail_count = 11;
        context.detail[10].has_calibration = 1;
        context.detail[10].store_state = RDCH_SN_CAL_STORE_DIFFERENT;
        reset();
        report_calibration(&out, &context);
        check(strstr(output, "Calibration comparison for device: A\r\n") != NULL,
              "calibration comparison uses the heading's base-36 device number");
    }
    serial_store = 1;
    app.os.dwMajorVersion = 4;
    reset();
    report_calibration(&out, NULL);
    check(strstr(output, "RDCTSER.SYS") && strstr(output, "Saved calibration: valid"),
          "readable RDCTSER census on the legacy service");
    app.os.dwMajorVersion = 5;
    deny_other_store = 1;
    reset();
    report_calibration(&out, NULL);
    check(strstr(output, "RDCHIDI.SYS\r\nCalibration store could not be read.") &&
          strstr(output, "RDCTSER.SYS") && strstr(output, "Saved calibration: valid"),
          "same-kind denied owner is distinct from the readable owner");
    serial_store = deny_other_store = 0;
    bad_terms_store = 1;
    reset();
    report_calibration(&out, NULL);
    check(strstr(output, "Saved calibration: invalid calibration") &&
          strstr(output, "Saved calibration CRC: valid") && !strstr(output, "Saved calibration CRC: not valid") &&
          !strstr(output, "BAD5EED"), "valid seal CRC survives invalid fit terms");
    bad_terms_store = 0;
    denied_store = 1;
    reset();
    report_calibration(&out, NULL);
    check(strstr(output, "Saved calibration: <unreadable>") &&
          strstr(output, "CRC: <unreadable>") && !strstr(output, "CRC not valid"),
          "denied canonical read leaves seal CRC unreadable");
    denied_store = 0;
    for (backup_fixture = 1; backup_fixture <= 3; ++backup_fixture) {
        reset();
        check(!report_calibration(&out, NULL) && strstr(output, "Saved calibration: valid") &&
              strstr(output, backup_fixture == 1 ? "Backup calibration: damaged (check value)" :
                             backup_fixture == 2 ? "Backup calibration: <unreadable>" : "Backup calibration: invalid calibration"),
              "a readable canonical cannot hide backup damage or a denied read");
    }
    backup_fixture = 0;
    store_format = 1;
    reset();
    check(!report_calibration(&out, NULL) && strstr(output, "Saved calibration: damaged (format)") &&
          strstr(output, "Saved calibration CRC: unavailable"), "frame damage has no CRC outcome");
    store_format = 2;
    reset();
    check(report_calibration(&out, NULL) && strstr(output, "Saved calibration: valid") &&
          strstr(output, "Saved calibration CRC: unavailable"), "legacy unsealed canonical is readable");
    backup_fixture = 1;
    reset();
    check(!report_calibration(&out, NULL) && strstr(output, "Backup calibration: damaged (format)"),
          "an unsealed backup is rejected");
    backup_fixture = 0;
    store_format = 3;
    reset();
    check(!report_calibration(&out, NULL) && strstr(output, "damaged value (type or size)"),
          "store rejects the wrong registry type");
    store_format = 0;
    damaged_store = 1;
    reset();
    check(!report_calibration(&out, NULL) && strstr(output, "Saved calibration CRC: not valid") &&
          strstr(output, "Fit from the backup calibration.\r\nMode: 0\r\nPoints: 0"),
          "CRC damage is distinct and the backup fit is labeled");
    damaged_store = 0;
    serial_view_fixture = 1;
    serial_view_opens = 0;
    reset();
    check(report_calibration(&out, NULL) && serial_view_opens == 2 &&
          strstr(output, "Serial touch store\r\n") && !strstr(output, "CANARY"),
          "the serial store and binding both use the native registry view");
    serial_view_fixture = 0;
    {
        struct report_context context = {0};
        unsigned shown = 0;
        context.refusal_next = &context.refusals;
        denied_touch_key = 1;
        reset();
        check(!touch_registry_refusals(&out, &context, &shown) && !shown &&
              !strstr(output, "0001"), "denied device class key makes refusals incomplete");
        denied_touch_key = 0;
        class_properties_key = 1;
        reset();
        check(touch_registry_refusals(&out, &context, &shown),
              "a class's closed Properties key is not a failed refusal read");
        class_properties_key = 0;
        while (context.refusals) {
            struct report_refusal *row = context.refusals;
            context.refusals = row->next;
            GlobalFree(row);
        }
        context.refusal_next = &context.refusals;
        shown = 0;
        empty_capture = 1;
        reset();
        check(registry_capture((HKEY)&touch_key, wire, RDCH_DRV_TOUCH, &b) == 0,
              "a zero-byte refusal capture is absent");
        empty_capture = 0;
        check(registry_capture((HKEY)&touch_key, wire, RDCH_DRV_I2CHID, &b) < 0,
              "registry refusal capture must belong to the requested driver");
        saved_touch_mismatch = 1;
        reset();
        check(touch_registry_refusals(&out, &context, &shown) && context.refusals &&
              context.refusals->next && !context.refusals->next->owner,
              "saved USB capture with a mismatched refusal stays independent");
        render_refusals(&out, &context, cf_refusal, &shown);
        saved_touch_mismatch = 0;
    }
    {
        struct report_context context = {0};
        app.vxd = 1;
        app.os.dwMajorVersion = 4;
        app.os.dwMinorVersion = 10;
        for (image9x_fixture = 1; image9x_fixture <= 2; ++image9x_fixture) {
            const char *image;
            reset();
            image9x_touch[0] = image9x_vxd[0] = 0;
            legacy_images(&out, &context);
            image = strstr(output, "File: RDCTOUCH.SYS");
            check(!strcmp(image9x_touch, "A:\\WINNT\\active\\rdctouch.sys") &&
                  image && strstr(image, "SHA-256: BA7816BF") && !strstr(output, "PRIVATE"),
                  "9x hashes the active touch image regardless of class order");
            check(!strcmp(image9x_vxd, "A:\\WINNT\\active\\rdchid.vxd") &&
                  strstr(output, "SHA-256: BA7816BF") == strstr(output, "SHA-256:") &&
                  image && strstr(output, "SHA-256:") < image,
                  "9x hashes the active VxD image regardless of stale class order");
        }
        image9x_fixture = ini_vxd_fixture = 1;
        image9x_vxd[0] = 0;
        reset();
        legacy_images(&out, &context);
        check(!strcmp(image9x_vxd, "A:\\WINNT\\active\\rdchid.vxd"),
              "SYSTEM.INI VxD registration cannot be masked by a stale class key");
        static_vxd_fixture = 1;
        reset();
        legacy_images(&out, &context);
        check(!stricmp(image9x_vxd, "A:\\WINNT\\registered\\rdchid.vxd"),
              "StaticVxD takes precedence over SYSTEM.INI and live DevLoader");
        static_vxd_fixture = 0;
        second_live_touch = 1;
        image9x_touch[0] = 0;
        reset();
        legacy_images(&out, &context);
        check(!image9x_touch[0], "different live 9x image paths are ambiguous");
        second_live_touch = 0;
        non_usb_touch = 1;
        image9x_touch[0] = 0;
        reset();
        legacy_images(&out, &context);
        check(!image9x_touch[0], "touch image must belong to a USB or HID devnode");
        non_usb_touch = 0;
        bare_touch = 1;
        strcpy(app.system, "A:\\WINNT\\SYSTEM");
        reset();
        legacy_images(&out, &context);
        check(!stricmp(image9x_touch, "A:\\WINNT\\System32\\drivers\\RDCTOUCH.SYS"),
              "98 resolves the bare INF touch driver name through NTKERN's directory");
        app.os.dwMinorVersion = 0;
        reset();
        legacy_images(&out, &context);
        check(!stricmp(image9x_touch, "A:\\WINNT\\System32\\drivers\\RDCTOUCH.SYS"),
              "95 looks for the bare touch image in SYSTEM32 first");
        missing_primary_touch = 1;
        reset();
        legacy_images(&out, &context);
        check(!stricmp(image9x_touch, "A:\\WINNT\\SYSTEM\\RDCTOUCH.SYS"),
              "95 falls back to SYSTEM when the SYSTEM32 touch image is absent");
        missing_primary_touch = bare_touch = 0;
        app.os.dwMinorVersion = 10;
        strcpy(app.system, "A:\\WINNT\\System32");
        ini_vxd_fixture = image9x_fixture = app.vxd = 0;
        app.os.dwMajorVersion = 5;
        app.os.dwMinorVersion = 1;
    }
    {
        struct report_context context = {0};
        context.origin = "Save Report";
        app.vxd = 1;
        app.os.dwMajorVersion = 4;
        app.os.dwMinorVersion = 10;
        app.caps = RDCHCAP_GET_LOG;
        first_log_level = later_log_level = RDCH_LEVEL_NORMAL;
        reset();
        system_part(&out, &context);
        check(strstr(output, "RDCHID.VXD log level: 1") &&
              strstr(output, "RDCTOUCH.SYS log level: 2") && strstr(output, test_log_warning),
              "9x System reads both live log levels");
        close_sources(&context);
        memset(&context, 0, sizeof context);
        context.origin = "Save Report";
        app.vxd = app.caps = 0;
        app.os.dwMajorVersion = 5;
        app.os.dwMinorVersion = 1;
        mock_nt_levels = 1;
        nt_test_level = 1;
        reset();
        system_part(&out, &context);
        check(strstr(output, "RDCTOUCH.SYS log level: 2") && strstr(output, test_log_warning) &&
              !strstr(output, "RDCTOUCH.SYS log level: 1"),
              "NT System prefers the running level to configured DebugLevel");
        close_sources(&context);
        mock_nt_levels = 0;
    }
    damaged_store = 1;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(strstr(output, "Saved calibration: damaged") && strstr(output, "Backup calibration: valid") &&
          strstr(output, "The saved and in-use calibrations could not be compared.") && !strstr(output, "Revision same"),
          "a valid backup is never compared after canonical damage");
    damaged_store = 0;
    review_fixture = 5;
    shuffled = 2;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    start = strstr(output, "P14s");
    check(start && strstr(start, "CF-F3"), "same-model USB Devices order uses interface before index");
    shuffled = 0;
    {
        struct rdch_refusal older = {0};
        n = refused_fixture(wire, sizeof wire);
        b = snapshot_block(wire, n, RDCH_SN_REFUSED_START);
        older.id.function = RDCH_FN_I2CHID;
        older.id.bus_addr = 0x2c;
        older.uptime_ms = 3999;
        older.step = 3;
        older.reason = RDCH_REASON_HID_DESC_INVALID;
        check(!refused_match(&b, &older), "successive I2C refusals do not share a capture");
    }
    review_fixture = 6;
    {
        struct report_refusal first = {0}, second = {0};
        first.size = 1;
        first.live = first.current = 1;
        fixture_i2c_refusal(&first.record, 4000, 0x1234);
        n = refused_fixture(wire, sizeof wire);
        b = snapshot_block(wire, n, RDCH_SN_REFUSED_START);
        check(capture_owner(&first, &b, RDCH_DRV_I2CHID, 1) == &first,
              "a unique current I2C refusal owns its matching capture");
        first.current = 0;
        check(!capture_owner(&first, &b, RDCH_DRV_I2CHID, 1), "stale I2C refusal cannot own a live capture");
        first.current = 1;
        second = first;
        first.next = &second;
        check(!capture_owner(&first, &b, RDCH_DRV_I2CHID, 1), "ambiguous I2C capture stays unmatched");
        first.next = NULL;
        first.record.detail = 1;
        check(!refused_match(&b, &first.record), "I2C refusal detail must match");
        first.record.detail = 0;
        --first.record.uptime_ms;
        check(!refused_match(&b, &first.record), "I2C refusal uptime must match");
        first.record = second.record;
        first.record.id.pci_loc = second.record.id.pci_loc = RDCH_UNKNOWN;
        check(!same_refusal(&first.record, &second.record), "unknown controller cannot coalesce");
        n = touch_refused_fixture(wire, sizeof wire);
        b = snapshot_block(wire, n, RDCH_SN_REFUSED_START);
        first.record.id.driver = RDCH_DRV_TOUCH;
        first.record.id.function = RDCH_FN_USB_TOUCH;
        first.record.hid_ids = 0x55553333UL;
        first.record.uptime_ms = 8000;
        check(refused_match(&b, &first.record) && !capture_owner(&first, &b, RDCH_DRV_TOUCH, 1),
              "live USB capture has no instance association");
        check(!same_refusal(&first.record, &first.record), "USB refusals cannot coalesce");
    }
    live_touch_capture = 1;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    {
        const char *older = strstr(output, "Uptime (ms): 3999");
        const char *newer = strstr(output, "Uptime (ms): 4000");
        const char *first = strstr(output, "Detail: AB010001");
        const char *second = strstr(output, "Detail: AB020002");
        const char *first_capture = strstr(output, "Detail: FD010001");
        const char *second_capture = strstr(output, "Detail: FD020002");
        const char *capture = strstr(output, "Detail: 00000000\r\nDetail 2: 00000000\r\nUptime (ms): 4000");
        check(older && newer && older < newer && capture,
              "persisted I2C history does not suppress a later live refusal");
        check(first && second && first_capture && second_capture &&
              ((first < first_capture && first_capture < second && second < second_capture) ||
               (second < second_capture && second_capture < first && first < first_capture)) &&
              strstr(output, "Refused start with no matching refusal record\r\nRDCTOUCH.SYS"),
              "same-model USB captures stay with their keys and an ambiguous live capture is labeled");
    }
    review_fixture = 0;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(strstr(output, "Refused start with no matching refusal record\r\nRDCTOUCH.SYS") != NULL,
          "one stale same-model USB key cannot own a live capture");
    live_touch_capture = 0;
    {
        struct report_context context = {0};
        struct rdch_refusal record;
        struct report_refusal *saved, *live;
        BYTE raw[RDCH_RF_SIZE];
        unsigned shown = 0;
        context.refusal_next = &context.refusals;
        fixture_i2c_refusal(&record, 4000, 0x1234);
        rdch_refusal_write(raw, &record);
        saved = remember_refusal(&context, raw, sizeof raw, 0, 0);
        live = remember_refusal(&context, raw, sizeof raw, 1, 1);
        check(saved && live == saved && live->current, "same I2C owner and event coalesce");
        fixture_i2c_refusal(&record, 4000, 0x5678);
        rdch_refusal_write(raw, &record);
        check(remember_refusal(&context, raw, sizeof raw, 1, 1) != saved,
              "I2C refusals on different controllers remain independent");
        reset();
        render_refusals(&out, &context, cf_refusal, &shown);
    }
    {
        struct report_context context = {0};
        struct rdch_refusal record;
        BYTE raw[RDCH_RF_SIZE];
        unsigned shown = 0;
        review_fixture = 6;
        context.refusal_next = &context.refusals;
        n = refused_fixture(wire, sizeof wire);
        fixture_i2c_refusal(&record, 4000, 0x1234);
        record.id.driver = RDCH_DRV_VXD;
        rdch_refusal_write(raw, &record);
        remember_refusal(&context, raw, sizeof raw, 1, 1);
        context.source[0].driver = RDCH_DRV_VXD;
        context.source[0].scope = wire;
        context.source[0].scope_size = n;
        reset();
        render_refusals(&out, &context, cf_refusal, &shown);
        check(strstr(output, "Refused start") && !strstr(output, "Refused start with no matching refusal record"),
              "current live-only VxD I2C refusal owns its capture");
        memset(&context, 0, sizeof context);
        context.sources_open = 1;
        context.refusal_next = &context.refusals;
        review_fixture = 8;
        registry_refusals(&out, (HKEY)&control_id[RDCH_DRV_I2CHID], cf_refusal, &shown,
                          &context, RDCH_DRV_I2CHID);
        fixture_i2c_refusal(&record, 4000, 0x1234);
        rdch_refusal_write(raw, &record);
        remember_refusal(&context, raw, sizeof raw, 1, 1);
        rdch_put32(wire + RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_REF_BLOCKS +
                   RDCH_SN_BLOCK_SIZE + RDCH_SN_ID_ROUTE_DATA + 8 + RDCH_SN_ID_ACPI_STA, 0xf);
        context.source[3].driver = RDCH_DRV_I2CHID;
        context.source[3].scope = wire;
        context.source[3].scope_size = n;
        reset();
        render_refusals(&out, &context, cf_refusal, &shown);
        {
            const char *capture = strstr(output, "Refused start");
            check(capture && !strstr(capture + 1, "Refused start") &&
                  strstr(capture, "ACPI state: 0000000F") && !strstr(output, "Refused start with no matching refusal record"),
                  "same-owner RDCHIDI live capture replaces its registry capture");
        }
    }
    review_fixture = 7;
    shuffled = 2;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    start = strstr(output, "I2C controller 12");
    check(start && strstr(start, "I2C controller 21"), "I2C address tie uses controller location before index");
    shuffled = 0;
    review_fixture = full_fixture = fixture_report_output = fixture_file_version = 0;
    mock_driver_key = fixture_file_version = wow_fixture = wow_bad_revert = 1;
    reset();
    version_path[0] = 0;
    check(driver_service_image(&out, "platps2", NULL, 1, NULL) < 0 && !version_path[0] &&
          !strstr(output, "Service state"), "failed redirection restoration aborts image processing");
    wow_disabled = 0;
    full_fixture = fixture_report_output = 1;
    abort_step = 1;
    report_deleted = report_exited = 0;
    reset();
    check(cf_save_report("ignored", "Save Report", CREATE_NEW) == CF_FAILED &&
          report_deleted == 2 && report_exited == 3, "failed WOW64 restore deletes the partial report before exit");
    abort_step = full_fixture = fixture_report_output = wow_bad_revert = 0;
    native_image_fixture = 1;
    fixture_native_image();
    version_path[0] = 0;
    reset();
    driver_service_image(&out, "platps2", NULL, 1, NULL);
    check(strstr(output, "File version: 5.2.1.7") && strstr(output, "File build: 87654321") &&
          !version_path[0] && !wow_disabled, "XP x64 reads version and Build from the hashed image handle");
    reset();
    driver_service_image(&out, "platps2", NULL, 0, NULL);
    check(strstr(output, "File version: 5.2.1.7") && !strstr(output, "SHA-256:") &&
          !version_path[0], "XP x64 reads the platform version from its native handle without hashing");
    {
        struct image_metadata meta = {0};
        BYTE node[32] = {0};
        struct version_node part;
        rdch_put16(node, 32);
        check(!version_node(node, 0, 16, 2, &part), "version node cannot exceed its parent");
        rdch_put32(native_image + 64 + 24 + 132, 80);
        pe_version(&image_id, &meta);
        check(!meta.valid, "resource directory cannot leave its resource extent");
        fixture_native_image();
        rdch_put32(native_image + 512 + 76, 65536);
        native_image_size = sizeof native_image;
        rdch_put32(native_image + 64 + 24 + 240 + 16, sizeof native_image - 512);
        pe_version(&image_id, &meta);
        check(!meta.valid, "an oversized version resource is refused");
        fixture_native_image();
        memset(native_image + 64, 0, native_image_size - 64);
        rdch_put16(native_image + 64, IMAGE_VXD_SIGNATURE);
        rdch_put32(native_image + 64 + 0xb8, 512);
        rdch_put32(native_image + 64 + 0xbc, 84);
        native_image[512] = native_image[515] = 0xff;
        rdch_put16(native_image + 513, 16);
        rdch_put16(native_image + 516, 1);
        rdch_put32(native_image + 520, 72);
        rdch_put16(native_image + 524, 72);
        rdch_put16(native_image + 526, 52);
        memcpy(native_image + 528, "VS_VERSION_INFO", sizeof "VS_VERSION_INFO");
        rdch_put32(native_image + 544, 0xfeef04bdUL);
        rdch_put32(native_image + 552, 0x00050001UL);
        rdch_put32(native_image + 556, 42);
        memset(&meta, 0, sizeof meta);
        pe_version(&image_id, &meta);
        check(meta.valid && meta.ms == 0x00050001UL && meta.ls == 42,
              "legacy VxD version is read from its opened resource");
        memset(&meta, 0, sizeof meta);
        rdch_put32(native_image + 64 + 0xbc, 83);
        pe_version(&image_id, &meta);
        check(!meta.valid, "VxD resource data cannot run past the declared extent");
        rdch_put32(native_image + 64 + 0xbc, 0);
        pe_version(&image_id, &meta);
        check(!meta.valid, "an empty VxD resource extent has no version");
        rdch_put32(native_image + 64 + 0xbc, 84);
        {
            /* RDCHID.VXD's version resource as its compiler writes it. */
            static const BYTE stamped[] = {
                0xa8, 0, 0x34, 0, 'V','S','_','V','E','R','S','I','O','N','_','I','N','F','O', 0,
                0xbd, 4, 0xef, 0xfe, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0,
                0, 0, 0, 0, 0, 0, 1, 0, 0x3f, 0, 0, 0, 0, 0, 0, 0,
                1, 0, 1, 0, 5, 0, 0, 0, 0x42, 0x6d, 0, 0, 0, 0, 0, 0,
                0x43, 0xbf, 0x30, 0x6b,
                0x3c, 0, 0, 0, 'S','t','r','i','n','g','F','i','l','e','I','n','f','o', 0, 0,
                0x28, 0, 0, 0, '0','4','0','9','0','4','e','4', 0, 0, 0, 0,
                0x18, 0, 0x0a, 0, 'B','u','i','l','d','I','D', 0,
                'A','F','A','1','A','8','4','7', 0, 0, 0, 0,
                0x24, 0, 0, 0, 'V','a','r','F','i','l','e','I','n','f','o', 0,
                0x14, 0, 4, 0, 'T','r','a','n','s','l','a','t','i','o','n', 0, 9, 4, 0xe4, 4
            };
            unsigned char kept[12 + sizeof stamped];
            DWORD length = native_image_size;

            native_image_size = sizeof native_image;
            memcpy(kept, native_image + 512, sizeof kept);
            rdch_put32(native_image + 520, sizeof stamped);
            memcpy(native_image + 524, stamped, sizeof stamped);
            rdch_put32(native_image + 64 + 0xbc, sizeof kept);
            memset(&meta, 0, sizeof meta);
            pe_version(&image_id, &meta);
            check(meta.valid && meta.has_build && meta.build == 0xafa1a847UL,
                  "the VxD's BuildID is read as its build");
            memcpy(native_image + 512, kept, sizeof kept);
            rdch_put32(native_image + 64 + 0xbc, 84);
            native_image_size = length;
            memset(&meta, 0, sizeof meta);
        }
        native_image[512] = 0;
        pe_version(&image_id, &meta);
        check(!meta.valid, "VxD version requires the ordinal type marker");
        native_image[512] = 0xff;
        native_image[515] = 0;
        pe_version(&image_id, &meta);
        check(!meta.valid, "VxD version requires the ordinal name marker");
        fixture_native_image();
    }
    native_image_fixture = 0;
    reset();
    driver_service_image(&out, "platps2", NULL, 1, NULL);
    check(!version_path[0] && strstr(output, "File version: <unreadable>"),
          "WOW64 cannot substitute a version read from a redirected pathname");
    native_image_fixture = 1;
    wow_fixture = 0;
    full_fixture = 1;
    version_path[0] = 0;
    reset();
    driver_service_image(&out, "platps2", NULL, 1, NULL);
    check(strstr(output, "File version: 5.2.1.7") && !version_path[0],
          "32-bit XP uses the hashed PE handle instead of reopening a replacement");
    full_fixture = 0;
    native_image_fixture = 0;
    wow_disabled = wow_fixture = wow_bad_revert = mock_driver_key = fixture_file_version = 0;
    app.os.dwMajorVersion = 4;
    {
        hosted_store = full_fixture = 1;
        reset();
        check(report_calibration(&out, NULL) && strstr(output, "RDCTOUCH.SYS\r\nbinding 1") &&
              !strstr(output, "CANARY"), "NT reads the hosted store without exposing its binding");
        app.vxd = bare_touch = image9x_fixture = 1;
        hosted_store = 2;
        app.os.dwMinorVersion = 0;
        reset();
        check(report_calibration(&out, NULL) && strstr(output, "RDCTOUCH.SYS\r\nbinding 1") &&
              !strstr(output, "CANARY"), "95 reads the live hosted store without exposing its binding");
        second_live_touch = 1;
        reset();
        check(report_calibration(&out, NULL) && strstr(output, "RDCTOUCH.SYS\r\nbinding 2") &&
              !strstr(output, "CANARY"), "95 lists both live hosted store candidates");
        shared_touch_class = 1;
        hosted_store_opens = 0;
        reset();
        {
            static const char census[] = "RDCTOUCH.SYS\r\nbinding 1";
            const char *first;
            int ok = report_calibration(&out, NULL);
            first = strstr(output, census);
            check(ok && hosted_store_opens == 1 && first &&
                  !strstr(first + sizeof census - 1, census),
                  "95 reads a shared hosted calibration class key once");
        }
        second_live_touch = shared_touch_class = 0;
        hosted_store = 0;
        for (app.os.dwMinorVersion = 10; app.os.dwMinorVersion <= 90; app.os.dwMinorVersion += 80) {
            machine_store = 1;
            machine_usb_open = machine_usb_reads = machine_usb_closes = 0;
            machine_reads = obsolete_reads = 0;
            reset();
            check(!report_calibration(&out, NULL) && machine_reads == 1 && !obsolete_reads &&
                  strstr(output, "RDCHID.VXD and RDCTOUCH.SYS") &&
                  strstr(output, "unrecognized binding 1\r\nunrecognized binding 2\r\n") &&
                  strstr(output, "binding 3\r\nI2C binding\r\n") &&
                  strstr(output, "binding 4\r\nSerial binding\r\n") &&
                  strstr(output, "binding 5\r\nUSB binding\r\nSaved calibration: valid\r\n"
                                 "Saved calibration CRC: valid\r\nBackup calibration: valid\r\n") &&
                  machine_usb_open == 1 && machine_usb_reads == 4 && machine_usb_closes == 1 &&
                  !strstr(output, "USB_04f3") && !strstr(output, i2c_name_canary) &&
                  !strstr(output, serial_name_canary) && !strstr(output, long_name_canary),
                  "98 and Me read the shared store once and withhold private binding names");
            {
                unsigned seen = 0;
                reset();
                fixture_report_output = 1;
                cf_save_report_details("ignored", "Save Report", CREATE_NEW, census_sidecar, &seen);
                fixture_report_output = 0;
                check(seen != 0, "98 and Me census privacy fixture emits raw sidecars");
            }
        }
        app.os.dwMinorVersion = 10;
        for (machine_usb_race = 1; machine_usb_race <= 4; ++machine_usb_race) {
            machine_usb_open = machine_usb_reads = machine_usb_closes = 0;
            machine_enum_starts = 0;
            reset();
            check(!report_calibration(&out, NULL) &&
                  strstr(output, "binding 1\r\nUSB binding\r\nchanged while read\r\n") &&
                  machine_usb_open == (machine_usb_race == 3) &&
                  machine_usb_closes == machine_usb_open &&
                  machine_usb_reads == (machine_usb_race == 3 ? 4 : 0),
                  machine_usb_race == 1 ? "USB binding open failure is reported" :
                  machine_usb_race == 2 ? "USB spelling substituted before value reads" :
                  machine_usb_race == 3 ? "USB spelling substituted during value reads" :
                  "USB case-only variant conflicts with the exact name");
        }
        machine_usb_race = 5;
        machine_enum_starts = machine_usb_open = machine_usb_reads = machine_usb_closes = 0;
        reset();
        check(report_calibration(&out, NULL) &&
              strstr(output, "USB binding\r\nSaved calibration: valid\r\n") &&
              !strstr(output, "in use") && !strstr(output, "BINDING-CANARY") &&
              machine_enums_at_open == 2 && machine_enum_starts >= 3 && machine_usb_reads == 4 && machine_usb_closes == 1,
              "exact parent spellings permit a read-only census of a substituted handle");
        machine_usb_race = 6;
        machine_enum_starts = machine_usb_open = machine_usb_reads = machine_usb_closes = 0;
        reset();
        check(report_calibration(&out, NULL) &&
              strstr(output, "binding 1\r\nUSB binding\r\nSaved calibration: valid\r\n") &&
              !strstr(output, "unrecognized binding") && !strstr(output, "LATE-BINDING-CANARY") &&
              machine_enum_starts == 3 && machine_usb_reads == 4 && machine_usb_closes == 1,
              "census ordinals come from the enumeration before value reads");
        machine_usb_race = 0;
        machine_store = full_fixture = app.vxd = bare_touch = image9x_fixture = 0;
    }
    {
        struct report_context context = {0};
        app.vxd = full_fixture = ini_vxd_fixture = 1;
        app.program[0] = 0;
        reset();
        check(!legacy_images(&out, &context) && strstr(output, "SHA-256: BA7816BF") &&
              strstr(output, "File version: <unreadable>"),
              "9x file version failure marks the hashed legacy image incomplete");
        app.vxd = full_fixture = ini_vxd_fixture = 0;
    }
    app.program[0] = app.system[0] = app.windows[0] = 0;
    memset(&app.os, 0, sizeof app.os);
}

static void *usb_split_context(const struct cf_readers *r, struct cf_output *o,
                               struct cf_read_budget *budget)
{
    static struct report_context context;
    struct report_device *d = &context.detail[0];
    memset(&context, 0, sizeof context);
    context.source[0].driver = RDCH_DRV_TOUCH;
    context.detail_count = 2;
    d->item.route = RDCH_ROUTE_USB;
    d->item.state = RDCH_STATE_SERVED;
    d->item.index = usb_mode == USB_SPLIT_TIE_REVERSED || usb_mode == USB_COMBINED_REVERSED
                  ? 11 : fixture_index(1);
    d->item.function = RDCH_FN_USB_TOUCH;
    d->address[0] = 0x0430;
    d->address[1] = 0x056a;
    d->address[2] = 1;
    d->revision = 0x0100;
    if (usb_mode == USB_SPLIT_PARENT_STACK) context.detail_count = 1;
    context.detail[1] = *d;
    context.detail[1].item.index = d->item.index != 11 ? 11 : fixture_index(1);
    if (usb_mode != USB_SPLIT_TIE && usb_mode != USB_SPLIT_TIE_REVERSED && !usb_combined())
        context.detail[1].address[2] = 0;
    context.readers = *r;
    context.readers.pnp.property = usb_r1_property;
    context.pnp_index = *r->index;
    /* The fixture lends its present index. The ownership join must derive
     * the physical association before the detail sort. */
    context.readers.index = &context.pnp_index;
    context.pnp_index.ancestry = NULL;
    context.pnp_index.ancestors = 0;
    report_usb_routes(&context);
    check(d->node_known == (usb_mode == USB_SPLIT || usb_mode == USB_UNGIVEN || usb_mode == USB_SPLIT_LIVE_OWNER ||
                            usb_mode == USB_SPLIT_LIVE_OPTIONAL || usb_mode == USB_SPLIT_LIVE_NODE || usb_mode == USB_SPLIT_STACK ||
                            usb_mode == USB_SPLIT_PARENT_STACK || usb_mode == USB_SPLIT_LIVE_MISSING) &&
          (!d->node_known || d->node == 35), "split link comes from the production PnP association");
    if (context.pnp_index.ancestry) GlobalFree(context.pnp_index.ancestry);
    check(sort_devices(&context) &&
          ((usb_mode != USB_SPLIT_TIE && usb_mode != USB_SPLIT_TIE_REVERSED && !usb_combined()) ||
           (context.detail[0].tied && context.detail[1].tied)),
          "public detail keys mark the slot-only tie before the hub reads");
    if (usb_combined()) {
        struct cf_readers hid = *r;
        struct cf_hid_fact facts[4];
        unsigned count;
        *budget = context.budget;
        hid_topology = 1;
        hid_reverse = usb_mode == USB_COMBINED_REVERSED;
        hid_opened = hid_closed = hid_freed = hid_destroyed = 0;
        hid.pnp.next_interface = hid_interface;
        hid.pnp.detail = hid_detail;
        hid.pnp.property = hid_property;
        hid.hid.guid = hid_get_guid;
        hid.hid.attributes = hid_attributes;
        hid.hid.preparsed = hid_preparsed;
        hid.hid.free_preparsed = hid_free;
        hid.hid.caps = hid_caps;
        hid.hid.links = hid_links;
        hid.hid.values = hid_values;
        hid.hid.buttons = hid_buttons;
        hid.io.open = hid_open;
        hid.io.close = hid_close;
        check(cf_hid_report(o, &hid, budget, facts, &count, report_hid_owner, &context) &&
              count == 4 && hid_opened == hid_closed && hid_freed == hid_closed,
              "the combined hub topology also runs the HID class reader");
        hid_topology = hid_reverse = 0;
    }
    if (usb_mode == USB_SPLIT) {
        BYTE wire[RDCH_SN_MAX];
        unsigned len = fixture_snapshot(wire, sizeof wire, RDCH_DRV_TOUCH, fixture_index(1));
        cf_device_detail(&out, 1, RDCH_DRV_TOUCH, 0, &context.detail[1].item,
                         wire, len, len, NULL);
        check(strstr(output, "USB descriptors") && strstr(output, "USB configuration 1, total length 52, interfaces 2") &&
              strstr(output, "0430"), "served split device retains the same configuration in Device detail");
    }
    return &context;
}

static void test_hid_ownership(void)
{
    struct report_context context;
    struct cf_hid_fact fact;
    struct report_device *d = &context.detail[0];
    unsigned ordinal;
    memset(&context, 0, sizeof context);
    memset(&fact, 0, sizeof fact);
    context.source[0].driver = RDCH_DRV_TOUCH;
    context.detail_count = 2;
    d->item.route = RDCH_ROUTE_USB;
    d->item.state = RDCH_STATE_SERVED;
    d->address[0] = 0x04f3;
    d->address[1] = 0x2d4a;
    d->address[2] = 2;
    d->node = 20;
    d->node_known = 1;
    d->revision = 0x0100;
    context.detail[1] = *d;
    context.detail[1].node = 21;
    fact.vid = 0x04f3;
    fact.pid = 0x2d4a;
    fact.attributes = 1;
    fact.revision = 0x0100;
    fact.interface_number = 2;
    fact.interface_known = 1;
    fact.physical_known = 1;
    fact.physical = 21;
    check(report_hid_owner(&context, &fact, "", "RDCTOUCH", &ordinal) && ordinal == 1,
          "same-model RDC rows use the physical association");
    context.detail[1].tied = 1;
    check(report_hid_owner(&context, &fact, "", "RDCTOUCH", &ordinal) && ordinal == (unsigned)-1,
          "slot-only tie suppresses the individual reference");
    check(!report_hid_owner(&context, &fact, "", "HidUsb", &ordinal),
          "identical Windows-owned collection keeps its details");
    fact.interface_number = 1;
    check(!report_hid_owner(&context, &fact, "", "RDCTOUCH", &ordinal),
          "another interface of the same composite device keeps its details");
    {
        struct rdch_snapshot header = {RDCH_DRV_I2CHID, 1, RDCH_FN_I2CHID, 0, 2};
        BYTE descriptor[30] = {30, 0, 0, 1};
        BYTE snapshot[128];
        struct rdch_snapshot_block hid = {RDCH_SN_HID_DESC, sizeof descriptor, NULL};
        rdch_put16(descriptor + 20, fact.vid);
        rdch_put16(descriptor + 22, fact.pid);
        rdch_put16(descriptor + 24, fact.revision);
        hid.data = descriptor;
        context.detail_count = 1;
        context.source[0].driver = RDCH_DRV_I2CHID;
        d->item.route = RDCH_ROUTE_PLATFORM_I2C;
        d->snapshot = snapshot;
        d->size = rdch_snapshot_write(snapshot, sizeof snapshot, &header, &hid, 1);
        fact.physical_known = 0;
        check(report_hid_owner(&context, &fact, "", "RDCHIDI", &ordinal) &&
              ordinal == (unsigned)-1,
              "verified I2C service and descriptor model preserve ownership without a private link");
        {
            struct cf_hid_fact peers[2];
            fact.classified = 1;
            fact.page = 13;
            fact.usage = 4;
            fact.i2c_owner = 1;
            peers[0] = peers[1] = fact;
            peers[1].node = fact.node + 1;
            context.hid_facts = peers;
            context.hid_count = 1;
            check(report_hid_owner(&context, &peers[0], "", "RDCHIDI", &ordinal) && ordinal == 0,
                  "a complete unique non-USB association links to its Device entry");
            context.hid_count = 2;
            check(report_hid_owner(&context, &peers[0], "", "RDCHIDI", &ordinal) && ordinal == (unsigned)-1,
                  "two verified collections cannot link to the same non-USB Device entry");
            d->usage_known = 1;
            d->usage_page = fact.page;
            d->usage = fact.usage;
            peers[1].usage = 5;
            check(report_hid_owner(&context, &peers[0], "", "RDCHIDI", &ordinal) && ordinal == 0,
                  "bound usage separates non-USB collections of the same model");
            context.detail[1] = *d;
            context.detail_count = 2;
            check(report_hid_owner(&context, &peers[0], "", "RDCHIDI", &ordinal) && ordinal == (unsigned)-1,
                  "two matching non-USB Device entries withhold the individual reference");
            context.hid_facts = NULL;
            context.hid_count = 0;
        }
        ++fact.revision;
        check(!report_hid_owner(&context, &fact, "", "RDCHIDI", &ordinal),
              "verified I2C service cannot join a conflicting descriptor revision");
    }
}

static void test_report_pending(void)
{
    struct cf_readers readers;
    struct cf_read_budget budget;
    BYTE data[16] = {0};
    DWORD got, error;
    unsigned opened = hid_opened;
    const char *timeout;
    r4_fake_init(&readers);
    memset(&budget, 0, sizeof budget);
    data[15] = 7;
    check(cf_r4_request(&readers, &budget, &report_pending, (HANDLE)1,
                        CF_USB_DESCRIPTOR_FROM_CONNECTION, data, sizeof data, data,
                        sizeof data, 4, "report descriptor", &got, &error) == CF_R4_TIMEOUT,
          "report fixture leaves a request pending");
    reset();
    check(cf_save_report("ignored", "Save Report", CREATE_NEW) == CF_INCOMPLETE,
          "a save with a pending R4 request is incomplete");
    timeout = strstr(output, "USB request stage: report descriptor\r\nDescriptor read status: timed out");
    check(timeout && strstr(timeout + 1, "Descriptor read status: timed out") &&
          strstr(output, "Platform inventory\r\n") && strstr(output, "End of the report.") &&
          r4_waits == 2 && r4_submits == 1 && opened == hid_opened,
          "both skipped views report the stage and later parts still run");
    r4_signalled = 1;
    check(cf_r4_poll(&report_pending) && r4_closes == 1, "report request reaped after completion");
}

struct stopped_report_fixture {
    struct report_context report;
    enum cf_reader stop_at;
    int reject, stopped;
};

static int stopped_report_write(void *context, const void *bytes, unsigned size)
{
    struct stopped_report_fixture *f = context;
    (void)bytes;
    (void)size;
    return !f->stopped || !f->reject;
}

static int stopped_report_read(void *context, enum cf_reader reader, struct cf_output *o)
{
    static const char pad[] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\r\n";
    struct stopped_report_fixture *f = context;
    unsigned opens;
    int result;
    if (reader != f->stop_at)
        return reader == CF_READ_DEVICES ? read_part(&f->report, reader, o) : 1;
    if (!f->reject) {
        while (cf_output_room(o) > 2 * sizeof pad) cf_text(o, pad);
        if (reader == CF_READ_DEVICES)
            while (cf_output_room(o) > sizeof(RDCH_OUT_CUT_NOTE) + 3) cf_text(o, "x");
    }
    opens = hid_opened;
    f->stopped = 1;
    result = read_part(&f->report, reader, o);
    check(!result && !cf_output_room(o) && hid_opened == opens && !f->report.hid_facts &&
          (reader != CF_READ_DEVICES || !f->report.r4_ready),
          "a capped or failed Devices or Detail prefix starts no remaining R4 reads");
    return result;
}

static void test_stopped_report(void)
{
    static struct stopped_report_fixture f;
    struct cf_output dest = {stopped_report_write, &f, 0};
    unsigned reject;
    enum cf_reader part;
    for (part = CF_READ_DEVICES; part <= CF_READ_DETAIL; ++part)
        for (reject = 0; reject < 2; ++reject) {
            memset(&f, 0, sizeof f);
            dest.failed = 0;
            f.stop_at = part;
            f.reject = reject;
            f.report.origin = "Save Report";
            check(cf_report(&dest, stopped_report_read, hid_capped_flush, &f) ==
                  (reject ? CF_FAILED : CF_INCOMPLETE), "fatal writes and part cuts have distinct outcomes");
            close_sources(&f.report);
        }
}

struct busy_report_fixture {
    struct report_context report;
    int exhaust;
};

static int busy_report_read(void *context, enum cf_reader reader, struct cf_output *o)
{
    struct busy_report_fixture *f = context;
    if (reader == CF_READ_DEVICES) f->report.budget.calls = CF_READ_RESERVE - 3;
    if (reader == CF_READ_OTHER_USB) {
        check(f->report.budget.calls == CF_READ_RESERVE && f->report.pnp_index.paused &&
              hid_busy_usb_reads == 2 && !hid_busy_hid_reads,
              "early report work stops inside the USB enumerator before consuming the reserve");
        if (f->exhaust) f->report.budget.calls = CF_READ_CALLS - 1;
    }
    return read_part(&f->report, reader, o);
}

static void test_busy_report(void)
{
    static struct busy_report_fixture f;
    static const char limit[] = "Stopped at the read limit.\r\n";
    unsigned exhaust;
    hid_busy_extra = 24;
    for (exhaust = 0; exhaust < 2; ++exhaust) {
        const char *devices, *detail, *hub, *inventory, *line;
        memset(&f, 0, sizeof f);
        f.report.origin = "Save Report";
        f.exhaust = exhaust;
        hid_busy_usb_reads = hid_busy_hid_reads = usb_reports = hid_cf3_services = 0;
        reset();
        check(cf_report(&out, busy_report_read, hid_capped_flush, &f) == CF_INCOMPLETE,
              "busy present enumerators mark the whole report incomplete");
        devices = strstr(output, "\r\nDevices\r\n");
        detail = strstr(output, "\r\nDevice detail\r\n");
        hub = strstr(output, "\r\nUSB devices winhid does not serve\r\n");
        inventory = strstr(output, "\r\nPlatform inventory\r\n");
        line = devices ? strstr(devices, limit) : NULL;
        check(detail && hub && inventory && line && line < detail &&
              (line = strstr(line + sizeof limit - 1, limit)) && line < hub && line > detail &&
              strstr(output, "End of the report.\r\n"), "both early sections print their read limit");
        line = hub ? strstr(hub, limit) : NULL;
        if (exhaust)
            check(f.report.budget.calls == CF_READ_CALLS && hid_busy_usb_reads == 3 &&
                  !hid_busy_hid_reads && !usb_reports && line && inventory && line < inventory &&
                  !strstr(line + sizeof limit - 1, limit) &&
                  strstr(output, "Incomplete: System, Devices, Device detail, USB devices winhid does not serve"),
                  "reserve exhaustion prints one hub limit and still writes later parts");
        else
            check(f.report.pnp_index.complete && hid_busy_usb_reads == hid_busy_extra + 4 &&
                  hid_busy_hid_reads == hid_busy_extra + 2 && usb_reports == 1 &&
                  hid_cf3_services >= 2 && !line && hub && strstr(hub, "VID: 0430"),
                  "the resumed USB and HID index proves CF-F3 within the hub reserve");
        close_sources(&f.report);
    }
    hid_busy_extra = 0;
}

static void test_status_kinds(void)
{
    struct report_source src = {0};
    src.handle = &control_id[RDCH_DRV_PS2];
    src.driver = RDCH_DRV_PS2;
    src.caps = RDCHCAP_STATUS;
    full_fixture = status_kind_fixture = 1;
    reset();
    check(status_source(&out, &src) && !out.failed && !strstr(output, "Type: ") &&
          strstr(output, "Kind: stick\r\n") && strstr(output, "Kind: unknown 9\r\n"),
          "report keeps the wire tokens without labels");
    full_fixture = status_kind_fixture = 0;
}

/* The Devices list of the window: a device's line and its driver's. */
static void view_device(const char *name, const char *cls, const char *service,
                        const char *provider, const char *filters, int state)
{
    struct cf_seen seen;
    seen.name = name;
    seen.cls = cls;
    seen.service = service;
    seen.provider = provider;
    seen.filters = filters;
    seen.loader = seen.minidriver = "";
    seen.keyed = 1;
    seen.state = state;
    view_seen(&seen);
}

/* A device as Windows 95 to Me give it: no service, no provider. */
static void view_9x(const char *name, const char *loader, const char *minidriver, int state)
{
    struct cf_seen seen = { 0 };
    seen.name = name;
    seen.cls = "Mouse";
    seen.service = seen.provider = seen.filters = "";
    seen.loader = loader;
    seen.minidriver = minidriver;
    seen.keyed = 1;
    seen.state = state;
    view_seen(&seen);
}

static const char *view_text(void)
{
    unsigned i;
    for (i = 0; i <= RDCH_ST_KIND_LAST; ++i) cf_devices_row[i] = -1;
    reset();
    view_join();
    view_write(&out);
    return output;
}

static void view_one_row(unsigned source, unsigned kind, unsigned state)
{
    static struct cal_status status;
    cf_zero(&status, sizeof status);
    status.count = 1;
    status.rows[0].id = 1;
    status.rows[0].kind = kind;
    status.rows[0].state = state;
    view_status(&status, (enum cal_source)source);
}

/* A type's switch goes to the first device of that type (record 0013, section
 * 14). Run by itself over the altered copies of winreport.c as well. */
static void test_devices_type_rows(void)
{
    static struct view view;
    OSVERSIONINFOA os = app.os;
    int vxd = app.vxd;

    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    viewing = &view;
    cf_zero(&view, sizeof view);
    view_device("PS/2 Compatible Mouse", "Mouse", "i8042prt", "Microsoft", "rdcps2\0", CF_WORKING);
    view_one_row(CAL_PS2, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    view_one_row(CAL_I2C, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    view_text();
    check(view.devices == 2 && cf_devices_row[RDCH_ST_KIND_PAD] == 0 &&
          cf_devices_row[RDCH_ST_KIND_STICK] == -1,
          "Devices list: of two pads the switch finds the first one's line");
    app.vxd = vxd;
    app.os = os;
}

static void test_devices_view(void)
{
    static struct view view;
    OSVERSIONINFOA os = app.os;
    int vxd = app.vxd;
    const char *text;
    char long_name[101];
    unsigned i;

    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    viewing = &view;
    cf_zero(&view, sizeof view);
    view_device("Standard 101/102-Key Keyboard", "Keyboard", "i8042prt", "Microsoft", "kbdclass\0",
                CF_WORKING);
    view_device("PS/2 Compatible Mouse", "Mouse", "i8042prt", "Microsoft", "rdcps2\0mouclass\0",
                CF_WORKING);
    view_device("Vendor pad", "Mouse", "vendor", "Vendor Inc.", "\0", 10);
    view_device("I2C HID touch pad", "HIDClass", "rdchidi", "Retro Driver Consortium", "\0",
                CF_STATE_UNKNOWN);
    view_one_row(CAL_PS2, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    text = view_text();
    check(!strcmp(text, "Standard 101/102-Key Keyboard\r\n     Windows driver, working\r\n"
                        "PS/2 Compatible Mouse\r\n     RDC WinHID driver, working\r\n"
                        "Vendor pad\r\n     Other driver, not working (problem 10)\r\n"
                        "I2C HID touch pad\r\n     RDC WinHID driver\r\n"),
          "Devices list: two lines a device, plain words, no Status part with nothing to do");
    check(cf_devices_row[RDCH_ST_KIND_PAD] == 2 && cf_devices_row[RDCH_ST_KIND_PEN] == -1,
          "Devices list: a type's switch finds its device's line");
    /* The driver's own Status outranks a clean Windows state. */
    cf_zero(&view, sizeof view);
    view_device("PS/2 Compatible Mouse", "Mouse", "i8042prt", "Microsoft", "rdcps2\0", CF_WORKING);
    view_device("Keyboard", "Keyboard", "rdcps2", "", "\0", CF_WORKING);
    view_one_row(CAL_PS2, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    text = view_text();
    check(strstr(text, "Mouse\r\n     RDC WinHID driver, not working\r\n") &&
          strstr(text, "Keyboard\r\n     RDC WinHID driver, working\r\n"),
          "Devices list: a device its driver faults is not working");
    cf_zero(&view, sizeof view);
    view_device("PS/2 Compatible Mouse", "Mouse", "i8042prt", "Microsoft", "rdcps2\0", CF_WORKING);
    view_one_row(CAL_PS2, RDCH_ST_KIND_REFUSAL, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    check(!strcmp(view_text(), "PS/2 Compatible Mouse\r\n     RDC WinHID driver, working\r\n"
                               "Status\r\nA device: refused by the driver\r\n"),
          "Devices list: a refusal names no device and no driver");
    /* The PS/2 pad's own row: a setting switched its input off. */
    cf_zero(&view, sizeof view);
    view_device("PS/2 Compatible Mouse", "Mouse", "i8042prt", "Microsoft", "rdcps2\0", CF_WORKING);
    view_one_row(CAL_PS2, RDCH_ST_KIND_PAD, RDCH_ST_S_PRESENT);
    view.row[0].row.reason = RDCH_ST_R_MANUAL_OFF;
    check(!strcmp(view_text(), "PS/2 Compatible Mouse\r\n     RDC WinHID driver, switched off\r\n"),
          "Devices list: input switched off by a setting is said so");
    /* Nothing tells the driver: the state alone, on the second line. */
    cf_zero(&view, sizeof view);
    view_device("Unread one", "HIDClass", "vendorsvc", "", "\0", CF_WORKING);
    view_device("", "", "", "", "\0", CF_STATE_UNKNOWN);
    check(!strcmp(view_text(), "Unread one\r\n     working\r\nDevice\r\n     \r\n"),
          "Devices list: no driver is named where none is read, and each has two lines");
    /* The real names. A row of a screen's driver is not tied to a node. */
    cf_zero(&view, sizeof view);
    view_device("Screen", "HIDClass", "rdctouch", "", "\0", CF_WORKING);
    view_device("Pad", "Mouse", "RDCUTPAD", "", "\0", CF_WORKING);
    view_9x("Game pad", "*ntkern", "RDCUPAD.SYS", CF_STATE_UNKNOWN);
    view_device("Other", "HIDClass", "rdctouchx", "Vendor Inc.", "\0", CF_WORKING);
    view_one_row(CAL_USB, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    check(!strcmp(view_text(), "Screen\r\n     RDC WinHID driver\r\n"
                               "Pad\r\n     RDC WinHID driver, working\r\n"
                               "Game pad\r\n     RDC WinHID driver\r\n"
                               "Other\r\n     Other driver, working\r\n"
                               "Status\r\nTouch screen: not working\r\n"),
          "Devices list: a fault no device is tied to goes to the Status part");
    app.vxd = 1;
    cf_zero(&view, sizeof view);
    view_9x("Ours", "RDCHID.VXD", "", CF_WORKING);
    view_9x("Built in", "*vmouse", "", CF_WORKING);
    view_9x("Stock", "*ntkern", "hidusb.sys", CF_WORKING);
    view_9x("Foreign", "vendor.vxd", "", 10);
    view_9x("Foreign mini", "*ntkern", "vendor.sys", CF_WORKING);
    view_9x("Nothing", "", "", 28);
    text = view_text();
    check(strstr(text, "Ours\r\n     RDC WinHID driver, working\r\n") &&
          strstr(text, "Built in\r\n     Windows driver, working\r\n") &&
          strstr(text, "Stock\r\n     Windows driver, working\r\n") &&
          strstr(text, "Foreign\r\n     Other driver, not working (problem 10)\r\n") &&
          strstr(text, "Foreign mini\r\n     Other driver, working\r\n") &&
          strstr(text, "Nothing\r\n     No driver, not working (problem 28)\r\n"),
          "Devices list: on 95 to Me a loader Windows does not bring is another maker's");
    app.vxd = 0;
    /* NT 4.0 with I2C or serial alone: the ports stay with Windows. */
    app.os.dwMajorVersion = 4;
    cf_zero(&view, sizeof view);
    view_device("Pointing device", "Mouse", "i8042prt", "", "\0", CF_WORKING);
    view_device("Keyboard", "Keyboard", "i8042prt", "", "\0", CF_WORKING);
    text = view_text();
    check(strstr(text, "Pointing device\r\n     Windows driver, working\r\n") &&
          strstr(text, "Keyboard\r\n     Windows driver, working\r\n"),
          "Devices list: an NT 4.0 port left with i8042prt is Windows'");
    cf_zero(&view, sizeof view);
    view_device("Keyboard", "Keyboard", "RDCPS2", "", "\0", CF_WORKING);
    check(strstr(view_text(), "Keyboard\r\n     RDC WinHID driver, working\r\n") != NULL,
          "Devices list: an NT 4.0 keyboard port RDCPS2 took is ours");
    app.os.dwMajorVersion = 5;
    /* Two screens Windows does not list: a row's fault stays with its own. */
    cf_zero(&view, sizeof view);
    view_one_row(CAL_USB, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    view_one_row(CAL_USB, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    view.row[1].row.id = 2;
    check(!strcmp(view_text(), "Touch screen (1)\r\n     RDC WinHID driver, working\r\n"
                               "Touch screen (2)\r\n     RDC WinHID driver, not working\r\n"),
          "Devices list: a fault is not moved to another row's device");
    /* Our provider alone names no driver; an unknown "*" loader does not
     * pass for Windows'; a key that cannot be read is not "No driver". */
    app.vxd = 1;
    cf_zero(&view, sizeof view);
    view_device("Ours by name", "HIDClass", "", "Retro Driver Consortium", "\0", CF_WORKING);
    view_9x("Starred", "*vendor", "", CF_WORKING);
    {
        struct cf_seen seen = { 0 };
        seen.name = "Unread";
        seen.cls = "Mouse";
        seen.service = seen.provider = seen.filters = "";
        seen.keyed = -1;
        seen.state = CF_STATE_UNKNOWN;
        view_seen(&seen);
    }
    check(!strcmp(view_text(), "Ours by name\r\n     working\r\n"
                               "Starred\r\n     Other driver, working\r\n"
                               "Unread\r\n     \r\n"),
          "Devices list: provider, starred loader and unread key claim what they tell");
    app.vxd = 0;
    /* Two screens and one fault that names neither; a pad beside them. */
    cf_zero(&view, sizeof view);
    view_device("Screen one", "HIDClass", "rdctouch", "", "\0", CF_WORKING);
    view_device("Screen two", "HIDClass", "rdctouch", "", "\0", CF_WORKING);
    view_device("Pad", "Mouse", "rdcps2", "", "\0", CF_WORKING);
    view_one_row(CAL_USB, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    check(!strcmp(view_text(), "Screen one\r\n     RDC WinHID driver\r\n"
                               "Screen two\r\n     RDC WinHID driver\r\n"
                               "Pad\r\n     RDC WinHID driver, working\r\n"
                               "Status\r\nTouch screen: not working\r\n"),
          "Devices list: no device a fault could be about is said to work");
    /* NT 4.0: a refusal of RDCPS2 does not make i8042prt's pointer ours. */
    app.os.dwMajorVersion = 4;
    cf_zero(&view, sizeof view);
    view_device("Pointing device", "Mouse", "i8042prt", "", "", CF_WORKING);
    view_device("Pointing device", "Mouse", "sermouse", "", "", CF_WORKING);
    view_one_row(CAL_PS2, RDCH_ST_KIND_REFUSAL, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED);
    check(!strcmp(view_text(), "Pointing device (1)\r\n     Windows driver, working\r\n"
                               "Pointing device (2)\r\n     Windows driver, working\r\n"
                               "Status\r\nA device: refused by the driver\r\n"),
          "Devices list: NT 4.0 takes a driver's name from the port alone");
    app.os.dwMajorVersion = 5;
    /* Names: numbered, cut and never blank. */
    for (i = 0; i < 100; ++i) long_name[i] = 'n';
    long_name[100] = 0;
    cf_zero(&view, sizeof view);
    view_device("HID-compliant mouse", "Mouse", "mouhid", "Microsoft", "\0", CF_WORKING);
    view_device("HID-compliant mouse", "Mouse", "mouhid", "Microsoft", "\0", CF_WORKING);
    view_device(long_name, "Mouse", "mouhid", "Microsoft", "\0", CF_WORKING);
    view_device("  ", "HIDClass", "", "", "\0", 28);
    text = view_text();
    long_name[57] = 0;
    check(strstr(text, "HID-compliant mouse (1)\r\n") && strstr(text, "HID-compliant mouse (2)\r\n"),
          "Devices list: two of one name are numbered");
    check(strstr(text, long_name) && strstr(text, "nnn...\r\n") &&
          strstr(text, "HIDClass\r\n     No driver, not working (problem 28)\r\n"),
          "Devices list: a name has 60 characters at most and blanks are none");
    /* The serial screen has no device of Windows. */
    cf_zero(&view, sizeof view);
    view_one_row(CAL_SERIAL, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED);
    view.row[0].calibrate = 1;
    text = view_text();
    check(!strcmp(text, "Touch screen\r\n     RDC WinHID driver, working\r\n"
                        "Status\r\nTouch screen: needs calibration\r\n"),
          "Devices list: a screen with no Windows device, and what is left to do");
    /* NT 3.x names no provider and tells no state. */
    app.os.dwMajorVersion = 3;
    cf_zero(&view, sizeof view);
    view_device("Pointing device", "Mouse", "i8042prt", "", "", CF_STATE_UNKNOWN);
    view_device("Pointing device", "Mouse", "vendorms", "", "", CF_STATE_UNKNOWN);
    check(!strcmp(view_text(), "Pointing device (1)\r\n     Windows driver\r\n"
                               "Pointing device (2)\r\n     Other driver\r\n"),
          "Devices list: NT 3.x claims no state");
    viewing = NULL;
    app.os = os;
    app.vxd = vxd;
}

static void test_serial_status(void)
{
    OSVERSIONINFOA os = app.os;
    int vxd = app.vxd, unread = 0;

    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    serial_closes = 0;
    reset();
    check(serial_status(&out, &unread) && !unread && !used,
          "no serial reader adds nothing to the report");
    serial_reads = 1;
    reset();
    check(serial_status(&out, &unread) && !unread && serial_closes == 1 &&
          strstr(output, "RDCHMON.EXE\r\n") && strstr(output, "Kind: screen\r\n"),
          "report lists the serial screen of the RDCHMON reader");
    check(!serial_open_checks, "a serial row's fit check runs after the reader's connection closes");
    serial_reads = 0;
    serial_open_error = ERROR_ACCESS_DENIED;
    unread = 0;
    reset();
    check(!serial_status(&out, &unread) && unread,
          "an unreadable serial reader leaves the report's Devices part incomplete");
    serial_open_error = 0;
    serial_reads = 0;
    app.os = os;
    app.vxd = vxd;
}

static void test_full_report(void)
{
    static char golden[sizeof output];
    static struct detail_probe probe;
    const char *goldpath = getenv("RDCH_REPORT_GOLDEN");
    const char *partialpath = getenv("RDCH_REPORT_PARTIAL_GOLDEN");
    FILE *file;
    unsigned n, i, col;
    int rc;
    full_fixture = fixture_report_output = 1;
    usb_report_fixture = 1;
    usb_aliases = usb_configs = usb_reports = usb_ports = usb_join_reads = 0;
    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    app.os.dwMinorVersion = 1;
    setup_error = ERROR_FILE_NOT_FOUND;
    fixture_file_version = 1;
    strcpy(app.system, "A:\\WINNT\\System32");
    strcpy(app.windows, "A:\\WINNT");
    reset();
    hid_cf3_keys = hid_cf3_services = 0;
    rc = cf_save_report_details("ignored", "Save Report", CREATE_NEW, probe_sidecar, &probe);
    check(hid_cf3_keys >= 2 && hid_cf3_services >= 2 && usb_reports == 1,
          "full report acquires and rechecks the distinct CF-F3 node and its hidusb interface");
    {
        const char *detail = strstr(output, "Device 2: RDCHIDI.SYS");
        check(detail && probe.used && !memcmp(detail, probe.text, probe.used),
              "snapshot sidecar equals report device detail");
        check(probe.raw_safe, "raw export clears fit metadata and keyboard activity");
    }
    check(strstr(output, "Hardware ID: HID\\VID_04F3&PID_2D4A\r\nsee Device 4\r\n") &&
          strstr(output, "Port path: 3\r\nParent hub: Root hub\r\n") &&
          strstr(output, "PCI location: 00000019\r\n"), "RDC ownership, ordinal and verified public route");
    check(usb_aliases == 10 && usb_configs == 4 && usb_reports == 1 && usb_join_reads == 4 &&
          !usb_files && strstr(output, "VID: 0430\r\nPID: 056A\r\nbcdDevice: 0100\r\nPort path: 1\r\n"
                  "Parent hub: Root hub\r\nHost controller: 1234:5678\r\nController service: usbehci\r\n"
                  "Windows USB location: Port_#0001.Hub_#0001\r\nPCI location: 00000019\r\n"
                  "USB speed: high speed\r\nInterface: 2\r\nUSB descriptors") &&
          strstr(output, "the interrupt IN endpoint carries 4:") &&
          !strstr(output, "PRIVATE_"), "part 4 acquires CF-F3 and links the RDC-owned P14s");
    check(rc == CF_INCOMPLETE && fixture_retry == 2, "short answer retried once and kept");
    check(strstr(output, "Input report 01h is 116 bytes; the interrupt IN endpoint carries 64: one report takes 2 transfers.") != NULL,
          "P14s F1");
    check(strstr(output, "The driver reads 128 bytes (2 packets) for input report 01h of 116 bytes.") != NULL,
          "P14s F2");
    {
        const char *log = strstr(output, "Fixture touch log");
        check(log && !strstr(log + 1, "Fixture touch log"), "NT source log is decoded once");
    }
    check(strstr(output, "Kind: screen") && strstr(output, "Present, Enabled"), "status decodes kind and state");
    check(strstr(output, "Refused start\r\n") && strstr(output, "REF0001"),
          "RDCHIDI registry refusal detail survives unload");
    {
        const char *usb = strstr(output, "VID: 00003333");
        const char *after_inventory = strstr(output, "Refusal records\r\n");
        check(usb && after_inventory && usb > after_inventory,
              "RDCTOUCH reads the refusal capture from the device's driver key");
    }
    check(!strstr(output, "BAD5EED") && !strstr(output, "DOScanary") &&
          !strstr(output, "C0DEFACE") && !strstr(output, "DE FA 12 98") &&
          !strstr(output, "PRIVATE-USB-SERIAL") && !strstr(output, "BINDING-CANARY") &&
          !strstr(output, "PRIVUSB"), "detail keeps calibration, folder and typing canaries private");
    check(strstr(output, "Dropped to fit the answer: the presented descriptor.") != NULL, "report names a dropped block");
    check(strstr(output, "The running driver is build 11223344; the file is build 55667788.") &&
          strstr(output, "SHA-256: ") && !strstr(output, "SHA-256: <unreadable>"),
          "hashed image version and build comparison");
    check(strstr(output, "Saved calibration: valid") && strstr(output, "The saved and in-use calibrations could not be compared."),
          "store reads its validated record without showing its binding or revision");
    for (i = 0, col = 0; i < used; ++i) {
        if (output[i] == '\r') {
            if (col > 120 || output[i + 1] != '\n') break;
            col = 0;
            ++i;
        } else ++col;
    }
    check(i == used, "report uses CRLF and 120-character lines");
    if (!goldpath) goldpath = "../../../src/win32/test/golden/report-full.txt";
    file = fopen(goldpath, "rb");
    n = file ? fread(golden, 1, sizeof golden, file) : 0;
    if (file) fclose(file);
    check(n == used && !memcmp(golden, output, used), "full report matches golden bytes");
    memcpy(golden, output, used + 1);
    n = used;
    shuffled = 1;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(n == used && !memcmp(golden, output, used), "shuffled device and inventory enumeration");
    shuffled = 2;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    without_indexes(golden);
    without_indexes(output);
    check(!strcmp(golden, output), "renumbering changes only the printed device indexes");
    shuffled = 0;
    hid_mode = 1;
    usb_report_fixture = 2;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(strstr(output, "HID collection status: changed while read") &&
          strstr(output, "End of the report.") && strstr(output, "Incomplete: System, Devices, Device detail"),
          "vanished HID path leaves later report parts and marks detail incomplete");
    if (!partialpath) partialpath = "../../../src/win32/test/golden/report-r4-partial.txt";
    file = fopen(partialpath, "rb");
    n = file ? fread(golden, 1, sizeof golden, file) : 0;
    if (file) fclose(file);
    check(n == used && !memcmp(golden, output, used), "partial R4 report matches golden bytes");
    hid_mode = 0;
    usb_report_fixture = 1;
    usb_mode = 7;
    usb_aliases = usb_configs = usb_reports = usb_ports = usb_join_reads = 0;
    usb_waits = usb_cancels = r4_signalled = 0;
    reset();
    check(cf_save_report("ignored", "Save Report", CREATE_NEW) == CF_INCOMPLETE &&
          usb_reports == 1 && usb_waits == 1 && usb_cancels == 1 && !usb_files &&
          strstr(output, "USB request stage: report descriptor\r\nPort path: 1\r\n"
                         "Interface: 2\r\nDescriptor read status: timed out\r\n") &&
          strstr(output, "Platform inventory\r\n") && strstr(output, "End of the report."),
          "part four itself times out and later report parts are still written");
    r4_signalled = 1;
    check(cf_r4_poll(&report_pending), "whole-report deadline retains the request until completion");
    usb_mode = 0;
    {
        static const BYTE systems[][3] = {{1, 4, 0}, {0, 3, 10}, {0, 3, 50}, {0, 4, 0}, {0, 6, 2}};
        unsigned system, opens;
        for (system = 0; system < sizeof systems / sizeof systems[0]; ++system) {
            app.vxd = systems[system][0];
            app.os.dwMajorVersion = systems[system][1];
            app.os.dwMinorVersion = systems[system][2];
            opens = hid_opened;
            hid_loads = hid_resolved = usb_ports = usb_join_reads = 0;
            usb_aliases = usb_reports = usb_configs = 0;
            reset();
            cf_save_report("ignored", "Save Report", CREATE_NEW);
            check(opens == hid_opened && !hid_loads && !hid_resolved && !usb_ports && !usb_join_reads &&
                  !usb_aliases && !usb_reports && !usb_configs &&
                  strstr(output, "HID devices Windows serves\r\nnot read on this system") &&
                  strstr(output, "USB devices winhid does not serve\r\nnot read on this system") &&
                  strstr(output, "End of the report.\r\n"), "an unsupported whole report starts neither reader");
        }
        app.vxd = 0;
    }
    app.os.dwMajorVersion = 5;
    app.os.dwMinorVersion = 1;
    test_stopped_report();
    test_busy_report();
    usb_report_fixture = 0;
    test_report_pending();
    changing_store = 1;
    store_reads = 0;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(store_reads == 3 && strstr(output, "changed while read") &&
          !strstr(output, "Saved calibration: valid"), "calibration reports a second concurrent change");
    changing_store = 0;
    touch_unloaded = 1;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    check(strstr(output, "VID: 00003333") && !strstr(output, "Device 3: RDCTOUCH.SYS"),
          "RDCTOUCH registry refusal detail remains after image unload");
    touch_unloaded = 0;
    live_touch_capture = 1;
    reset();
    cf_save_report("ignored", "Save Report", CREATE_NEW);
    {
        const char *usb = strstr(output, "VID: 00003333");
        check(strstr(output, "Detail: 1234ABCD") && usb && strstr(usb + 1, "VID: 00003333"),
              "live capture without an instance remains independent of the persisted capture");
    }
    live_touch_capture = 0;
    full_fixture = fixture_report_output = fixture_file_version = 0;
    app.system[0] = app.windows[0] = 0;
    wow_opens = wow_reads = 0;
    memset(&app.os, 0, sizeof app.os);
    wow_fixture = 1;
    reset();
    {
        int native = 0;
        HANDLE h;
        ordinary_pe = 0;
        check((h = open_image("A:\\WINNT\\System32\\drivers\\r.sys", &native)) != INVALID_HANDLE_VALUE &&
              image_hash(&out, h) && mock_close_file(h) && native &&
              wow_opens == 1 && wow_reads == 2 && !wow_disabled &&
              strstr(output, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"),
              "WOW64 native file SHA-256");
        wow_fail = 1;
        reset();
        check(!report_image(&out, "A:\\WINNT\\System32\\drivers\\r.sys", NULL, 1, 1) &&
              wow_opens == 1 && strstr(output, "<unreadable>"), "WOW64 failed Disable skips open");
    }
    wow_fixture = wow_fail = 0;
}
