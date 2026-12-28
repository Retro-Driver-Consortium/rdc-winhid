/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdchdiag.h"

/* A zero expected length checks the stored representation alone. */
int rdch_sn_report_length_valid(unsigned length, unsigned flags, unsigned expected)
{
    if (flags == RDCH_SN_REPORT_CUT)
        return length == RDCH_SN_REPORT_MAX && (!expected || expected > RDCH_SN_REPORT_MAX);
    return !flags && length && length <= RDCH_SN_REPORT_MAX &&
           (!expected || length == expected);
}

static int records(const rdch_u8 *p, rdch_u32 n, unsigned header,
                   unsigned limit, unsigned count_limit, unsigned type)
{
    unsigned count = 0, length, flags, usage;
    while (n) {
        if (n < header || count == count_limit) return 0;
        switch (type) {
        case RDCH_SN_HID_REPORTS:
            length = rdch_get16(p + RDCH_SN_REPORT_LENGTH);
            flags = rdch_get16(p + RDCH_SN_REPORT_FLAGS);
            if (!rdch_sn_report_length_valid(length, flags, 0)) return 0;
            break;
        case RDCH_SN_FEATURES:
            length = p[RDCH_SN_FEAT_LENGTH];
            usage = rdch_get16(p + RDCH_SN_FEAT_USAGE);
            if (rdch_get16(p + RDCH_SN_FEAT_PAGE) != 13 ||
                rdch_get16(p + RDCH_SN_FEAT_RESERVED) ||
                (usage != 0x52 && usage != 0x55 && usage != 0x57 &&
                 usage != 0x58 && usage != 0x59 && usage != 0x60)) return 0;
            break;
        default:
            length = p[header == 4 ? 1 : 0];
            break;
        }
        if (length > limit || length > n - header) return 0;
        p += header + length;
        n -= header + length;
        ++count;
    }
    return 1;
}

static int letter(unsigned ch)
{
    return ch >= 'A' && ch <= 'Z';
}

static int digit(unsigned ch)
{
    return ch >= '0' && ch <= '9';
}

int rdch_sn_model_id(const rdch_u8 *p, unsigned width)
{
    unsigned n = 0, i;
    while (n < width && p[n]) ++n;
    for (i = n; i < width; ++i) if (p[i]) return 0;
    if (!n) return 1;
    if (n != 7 && n != 8) return 0;
    for (i = 0; i < n - 4; ++i)
        if (!letter(p[i]) && (n == 7 || !digit(p[i]))) return 0;
    for (; i < n; ++i)
        if (!digit(p[i]) && (p[i] < 'A' || p[i] > 'F')) return 0;
    return 1;
}

int rdch_sn_namespace_path(const rdch_u8 *p, unsigned width)
{
    unsigned i = 0, count = 0;
    if (p[0]) {
        if (p[i++] != '\\') return 0;
        while (i < width && p[i]) {
            if (count == 4) {
                if (p[i++] != '.') return 0;
                count = 0;
                continue;
            }
            if (!letter(p[i]) && p[i] != '_' && (!count || !digit(p[i]))) return 0;
            ++i;
            ++count;
        }
        if (count != 4) return 0;
    }
    for (; i < width; ++i) if (p[i]) return 0;
    return 1;
}

int rdch_sn_keyboard_id(const rdch_u8 *p)
{
    return p[0] == 0xab && ((p[1] >= 0x83 && p[1] <= 0x86) ||
                           p[1] == 0x41 || p[1] == 0xc1);
}

static int identity(const rdch_u8 *p, rdch_u32 n)
{
    unsigned route_bytes;
    if (n < RDCH_SN_ID_ROUTE_DATA) return 0;
    switch (rdch_get32(p + RDCH_SN_ID_ROUTE)) {
    case RDCH_ROUTE_USB: route_bytes = RDCH_SN_ID_USB_SIZE; break;
    case RDCH_ROUTE_PLATFORM_I2C: route_bytes = 8; break;
    case RDCH_ROUTE_SMBUS:
    case RDCH_ROUTE_PS2_TO_SMBUS: route_bytes = 6; break;
    case RDCH_ROUTE_SERIAL: route_bytes = 10; break;
    case RDCH_ROUTE_PS2:
        /* The original identity layout carried no PS/2 route fields. */
        route_bytes = n == RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_ACPI_SIZE ?
                      0 : RDCH_SN_ID_PS2_SIZE;
        break;
    default: return 0;
    }
    if (n != RDCH_SN_ID_ROUTE_DATA + route_bytes + RDCH_SN_ID_ACPI_SIZE ||
        rdch_get32(p + RDCH_SN_ID_FLAGS)) return 0;
    p += RDCH_SN_ID_ROUTE_DATA + route_bytes;
    return rdch_sn_model_id(p + RDCH_SN_ID_ACPI_HID, 16) &&
           rdch_sn_model_id(p + RDCH_SN_ID_ACPI_CID, 16) &&
           rdch_sn_model_id(p + RDCH_SN_ID_ACPI_CID + 16, 16) &&
           rdch_sn_namespace_path(p + RDCH_SN_ID_ACPI_PATH, RDCH_SN_PATH_SIZE);
}

static int inventory(const rdch_u8 *p, rdch_u32 n)
{
    rdch_u32 entries, paths, index;
    unsigned i;
    const rdch_u8 *table;
    if (n < 8) return 0;
    entries = rdch_get32(p + RDCH_SN_INV_COUNT);
    if (entries > RDCH_SN_INVENTORY_COUNT ||
        n < 8 + entries * RDCH_SN_INVENTORY_ENTRY) return 0;
    p += RDCH_SN_INV_ENTRIES;
    paths = rdch_get32(p + entries * RDCH_SN_INVENTORY_ENTRY);
    if (paths > RDCH_SN_PATH_COUNT ||
        n != 8 + entries * RDCH_SN_INVENTORY_ENTRY + paths * RDCH_SN_PATH_SIZE)
        return 0;
    table = p + entries * RDCH_SN_INVENTORY_ENTRY + 4;
    for (i = 0; i < paths; ++i)
        if (!rdch_sn_namespace_path(table + i * RDCH_SN_PATH_SIZE, RDCH_SN_PATH_SIZE)) return 0;
    for (i = 0; i < entries; ++i, p += RDCH_SN_INVENTORY_ENTRY) {
        if (!rdch_sn_model_id(p + RDCH_SN_INV_ENTRY_HID, 16) ||
            !rdch_sn_model_id(p + RDCH_SN_INV_ENTRY_CID, 16) ||
            !rdch_sn_model_id(p + RDCH_SN_INV_ENTRY_CID + 16, 16)) return 0;
        index = rdch_get32(p + RDCH_SN_INV_ENTRY_PATH);
        if (index != RDCH_UNKNOWN && index >= paths) return 0;
    }
    return 1;
}

/* USB 2.0, sections 9.6.1 and 9.6.3. */
int rdch_usb_device_valid(const rdch_u8 *p, unsigned length)
{
    return length == 18 && p[0] == 18 && p[1] == 1;
}

int rdch_usb_config_valid(const rdch_u8 *p, unsigned length, rdch_u32 declared,
                         unsigned flags, unsigned *complete)
{
    unsigned off = 9, n, type;
    *complete = 0;
    if (length < 9 || p[0] != 9 || p[1] != 2 || rdch_get16(p + 2) != declared ||
        length > declared || (flags & ~RDCH_SN_CFG_CUT)) return 0;
    if (flags && (length != RDCH_SN_CONFIG_MAX || length == declared)) return 0;
    while (off < length) {
        n = p[off];
        if (n < 2 || n > declared - off) return 0;
        if (length - off >= 2) {
            type = p[off + 1];
            /* A string child could disclose a unit's serial number. */
            if (type == 3 || (type == 4 && n != 9) ||
                (type == 5 && n != 7 && n != 9) || (type == 0x0b && n != 8))
                return 0;
        }
        if (n > length - off) break;
        off += n;
    }
    *complete = off;
    return 1;
}

static int descriptor(const rdch_u8 *p, rdch_u32 n)
{
    rdch_u32 kept, declared, flags;
    if (n < RDCH_SN_DESC_DATA) return 0;
    kept = n - RDCH_SN_DESC_DATA;
    declared = rdch_get32(p + RDCH_SN_DESC_DECLARED);
    flags = rdch_get32(p + RDCH_SN_DESC_FLAGS);
    if (kept > RDCH_SN_REPORT_DESC_MAX || kept > declared ||
        (flags & ~(rdch_u32)(RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED | RDCH_SN_DESC_NOW)))
        return 0;
    if (rdch_get32(p + RDCH_SN_DESC_STATUS) && !(flags & RDCH_SN_DESC_FAILED))
        return 0;
    if (flags & RDCH_SN_DESC_CUT)
        return kept == RDCH_SN_REPORT_DESC_MAX && kept < declared;
    return 1;
}

/* Printable ASCII, then NUL to the end of the field: at least one. */
static int padded_text(const rdch_u8 *p, unsigned size)
{
    unsigned i = 0;
    while (i < size && p[i] >= 0x20 && p[i] < 0x7F) ++i;
    if (i == size) return 0;
    for (; i < size; ++i)
        if (p[i]) return 0;
    return 1;
}

static int valid_payload(rdch_u32 type, const rdch_u8 *p, rdch_u32 n)
{
    unsigned complete;
    switch (type) {
    case RDCH_SN_PS2_ID: return n == 4;
    case RDCH_SN_PS2_STATE: return n == 40;
    case RDCH_SN_PS2_8042:
    case RDCH_SN_SMB_HOST: return n == 12;
    case RDCH_SN_PS2_QUERY:
    case RDCH_SN_SMB_RMI:
    case RDCH_SN_SMB_ELAN:
        return n <= 2048 && records(p, n, 4, 255, 512, (unsigned)type);
    case RDCH_SN_PS2_PACKETS:
    case RDCH_SN_SMB_REPORTS:
        return n && records(p, n, 1, 96, 16, (unsigned)type);
    case RDCH_SN_IDENTITY: return identity(p, n);
    case RDCH_SN_HID_DESC: return n == RDCH_SN_HID_DESC_SIZE;
    case RDCH_SN_REPORT_DESC:
    case RDCH_SN_PRESENTED_DESC:
        return descriptor(p, n);
    case RDCH_SN_USB_DEVICE:
        return n == RDCH_SN_USB_DEVICE_SIZE && rdch_usb_device_valid(p, (unsigned)n);
    case RDCH_SN_USB_CONFIG:
        return n >= RDCH_SN_CFG_DATA && n <= RDCH_SN_CFG_DATA + RDCH_SN_CONFIG_MAX &&
            !(rdch_get32(p + RDCH_SN_CFG_FLAGS) & ~(rdch_u32)RDCH_SN_CFG_CUT) &&
            rdch_usb_config_valid(p + RDCH_SN_CFG_DATA, (unsigned)(n - RDCH_SN_CFG_DATA),
                rdch_get32(p + RDCH_SN_CFG_DECLARED),
                (unsigned)rdch_get32(p + RDCH_SN_CFG_FLAGS), &complete);
    case RDCH_SN_FEATURES:
        return n && records(p, n, RDCH_SN_FEAT_DATA, RDCH_SN_FEATURE_MAX,
                            RDCH_SN_FEATURE_COUNT, (unsigned)type);
    case RDCH_SN_BINDING: return n == RDCH_SN_BINDING_SIZE;
    case RDCH_SN_PROFILE:
        return n == RDCH_SN_PROFILE_SIZE &&
               p[RDCH_SN_PROF_TRANSPORT] >= 1 && p[RDCH_SN_PROF_TRANSPORT] <= 3 &&
               (rdch_get16(p + RDCH_SN_PROF_MI) <= 0xFF || rdch_get16(p + RDCH_SN_PROF_MI) >= 0xFFFE) &&
               (rdch_get16(p + RDCH_SN_PROF_CLASS) <= 0xFF ||
                rdch_get16(p + RDCH_SN_PROF_CLASS) == 0xFFFF) &&
               !(p[RDCH_SN_PROF_FLAGS] & ~(RDCH_SN_PROF_F_DEFAULT | RDCH_SN_PROF_F_TEST |
                                           RDCH_SN_PROF_F_CLASS | RDCH_SN_PROF_F_WHOLE |
                                           RDCH_SN_PROF_F_NODE)) &&
               (p[RDCH_SN_PROF_FLAGS] & (RDCH_SN_PROF_F_WHOLE | RDCH_SN_PROF_F_NODE)) !=
                   (RDCH_SN_PROF_F_WHOLE | RDCH_SN_PROF_F_NODE) &&
               (!(p[RDCH_SN_PROF_FLAGS] & (RDCH_SN_PROF_F_WHOLE | RDCH_SN_PROF_F_NODE)) ||
                !p[RDCH_SN_PROF_NODE_MI]) &&
               ((p[RDCH_SN_PROF_FLAGS] & RDCH_SN_PROF_F_CLASS) || !p[RDCH_SN_PROF_NODE_CLASS]) &&
               padded_text(p + RDCH_SN_PROF_DECODER, RDCH_SN_PROF_TEXT) &&
               padded_text(p + RDCH_SN_PROF_START, RDCH_SN_PROF_TEXT) &&
               padded_text(p + RDCH_SN_PROF_SOURCE, RDCH_SN_PROF_SOURCE_MAX) &&
               p[RDCH_SN_PROF_FIRMWARE] <= 1 && !p[RDCH_SN_PROF_FIRMWARE + 3] &&
               (p[RDCH_SN_PROF_FIRMWARE] ||
                (!p[RDCH_SN_PROF_FIRMWARE + 1] && !p[RDCH_SN_PROF_FIRMWARE + 2]));
    case RDCH_SN_TRANSFER: return n == RDCH_SN_TRANSFER_SIZE;
    case RDCH_SN_SERIAL: return n == RDCH_SN_SERIAL_SIZE;
    case RDCH_SN_PLATFORM: return n == RDCH_SN_PLATFORM_SIZE;
    case RDCH_SN_DRIVER:
        return n >= RDCH_SN_DRV_PATH && n <= RDCH_SN_DRV_PATH + RDCH_SN_DOS_PATH_MAX;
    case RDCH_SN_CALIB:
        return (n == RDCH_SN_CAL_STORE_SIZE &&
                !rdch_get32(p + RDCH_SN_CAL_REVISION) &&
                !rdch_get32(p + RDCH_SN_CAL_CRC) &&
                rdch_get32(p + RDCH_SN_CAL_STORE_STATE) <= RDCH_SN_CAL_STORE_DAMAGED) ||
               (n >= RDCH_SN_CAL_TERMS && n <= RDCH_SN_CAL_TERMS + 4 * RDCH_SN_CAL_TERMS_MAX &&
               (n - RDCH_SN_CAL_TERMS) % 4 == 0);
    case RDCH_SN_INVENTORY: return inventory(p, n);
    case RDCH_SN_HID_REPORTS:
        return n && records(p, n, RDCH_SN_REPORT_DATA, RDCH_SN_REPORT_MAX,
                            RDCH_SN_REPORT_COUNT, (unsigned)type);
    default: return 0;
    }
}

static int refused(const rdch_u8 *p, rdch_u32 n)
{
    rdch_u32 type, length;
    unsigned seen = 0, bit;
    if (n < RDCH_SN_REF_BLOCKS || n > RDCH_SN_REFUSED_MAX) return 0;
    p += RDCH_SN_REF_BLOCKS;
    n -= RDCH_SN_REF_BLOCKS;
    while (n) {
        if (n < RDCH_SN_BLOCK_SIZE) return 0;
        type = rdch_get32(p);
        length = rdch_get32(p + 4);
        if (type != RDCH_SN_IDENTITY && type != RDCH_SN_HID_DESC &&
            type != RDCH_SN_REPORT_DESC && type != RDCH_SN_USB_DEVICE &&
            type != RDCH_SN_USB_CONFIG) return 0;
        bit = 1U << (unsigned)(type - RDCH_SN_IDENTITY);
        p += RDCH_SN_BLOCK_SIZE;
        n -= RDCH_SN_BLOCK_SIZE;
        if ((seen & bit) || length > n || !valid_payload(type, p, length)) return 0;
        seen |= bit;
        p += length;
        n -= length;
    }
    return 1;
}

enum rdch_read_result rdch_sn_block_read(const struct rdch_snapshot_block *b,
                                        rdch_u32 expected)
{
    int valid;
    if (!b || expected != b->type || (b->length && !b->data))
        return RDCH_READ_INVALID;
    valid = expected == RDCH_SN_REFUSED_START ? refused(b->data, b->length) :
            valid_payload(expected, b->data, b->length);
    return valid ? RDCH_READ_OK : RDCH_READ_INVALID;
}

static void copy(rdch_u8 *dst, const rdch_u8 *src, unsigned n)
{
    while (n--) *dst++ = *src++;
}

unsigned rdch_sn_block_write(rdch_u8 *dst, unsigned size,
                              const struct rdch_snapshot_block *b)
{
    if (!b || size < RDCH_SN_BLOCK_SIZE || b->length > size - RDCH_SN_BLOCK_SIZE ||
        rdch_sn_block_read(b, b->type) != RDCH_READ_OK) return 0;
    rdch_put32(dst, b->type);
    rdch_put32(dst + 4, b->length);
    copy(dst + RDCH_SN_BLOCK_SIZE, b->data, (unsigned)b->length);
    return RDCH_SN_BLOCK_SIZE + (unsigned)b->length;
}

unsigned rdch_sn_report_write(rdch_u8 *dst, unsigned size, const rdch_u8 *p,
                              unsigned n, unsigned flags)
{
    unsigned length = n;
    if (length > RDCH_SN_REPORT_MAX) {
        length = RDCH_SN_REPORT_MAX;
        flags |= RDCH_SN_REPORT_CUT;
    }
    if (!p || !rdch_sn_report_length_valid(length, flags, n) ||
        size < RDCH_SN_REPORT_DATA + length) return 0;
    rdch_put16(dst + RDCH_SN_REPORT_LENGTH, (rdch_u16)length);
    rdch_put16(dst + RDCH_SN_REPORT_FLAGS, (rdch_u16)flags);
    copy(dst + RDCH_SN_REPORT_DATA, p, length);
    return RDCH_SN_REPORT_DATA + length;
}
