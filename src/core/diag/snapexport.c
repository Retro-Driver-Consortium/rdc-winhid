/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "snapexport.h"

static void copy(rdch_u8 *dst, const rdch_u8 *src, unsigned n)
{
    while (n--) *dst++ = *src++;
}

static int kept(rdch_u32 type, rdch_u32 level)
{
    return level == 2 || (type != RDCH_SN_PS2_PACKETS &&
           type != RDCH_SN_SMB_REPORTS && type != RDCH_SN_HID_REPORTS);
}

#define DROP_FLAGS (RDCH_SN_F_DROPPED | RDCH_SN_F_DROPPED_25 | RDCH_SN_F_DROPPED_13)
#define BLOCK_BIT(type) (1UL << ((type) - 1))

static rdch_u32 drop_flags(const struct rdch_snapshot *s, rdch_u32 seen)
{
    rdch_u32 flags = s->flags & DROP_FLAGS;
    if (!(flags & RDCH_SN_F_DROPPED) || s->index == RDCH_SN_SCOPE_DRIVER) return 0;
    if ((s->level != RDCH_LEVEL_DIAG && !(s->flags & RDCH_SN_F_ORDINARY)) ||
        (seen & BLOCK_BIT(RDCH_SN_HID_REPORTS)))
        flags &= ~RDCH_SN_F_DROPPED_25;
    if (seen & BLOCK_BIT(RDCH_SN_PRESENTED_DESC)) flags &= ~RDCH_SN_F_DROPPED_13;
    return flags == RDCH_SN_F_DROPPED ? 0 : flags;
}

unsigned rdch_sn_fit(struct rdch_snapshot *s, struct rdch_snapshot_block *blocks,
                     unsigned count, unsigned *dropped)
{
    rdch_u32 needed = RDCH_SN_SIZE, reports = 0, presented = 0, size, type;
    unsigned i, kept_count = 0, drop = 0;
    *dropped = 0;
    s->flags &= ~DROP_FLAGS;
    for (i = 0; i < count; ++i) {
        type = blocks[i].type;
        if (!kept(type, s->level)) continue;
        if (needed > RDCH_UNKNOWN - RDCH_SN_BLOCK_SIZE ||
            blocks[i].length > RDCH_UNKNOWN - needed - RDCH_SN_BLOCK_SIZE)
            return RDCH_SN_FIT_ERROR;
        size = blocks[i].length + RDCH_SN_BLOCK_SIZE;
        needed += size;
        if (s->index != RDCH_SN_SCOPE_DRIVER) {
            if (type == RDCH_SN_HID_REPORTS) reports += size;
            if (type == RDCH_SN_PRESENTED_DESC) presented += size;
        }
    }
    if (needed > RDCH_SN_MAX && reports) {
        needed -= reports;
        drop |= RDCH_SN_DROP_REPORTS;
    }
    if (needed > RDCH_SN_MAX && presented) {
        needed -= presented;
        drop |= RDCH_SN_DROP_PRESENTED;
    }
    if (needed > RDCH_SN_MAX) return RDCH_SN_FIT_ERROR;
    for (i = 0; i < count; ++i) {
        type = blocks[i].type;
        if (!kept(type, s->level) ||
            (type == RDCH_SN_HID_REPORTS && (drop & RDCH_SN_DROP_REPORTS)) ||
            (type == RDCH_SN_PRESENTED_DESC && (drop & RDCH_SN_DROP_PRESENTED))) continue;
        blocks[kept_count++] = blocks[i];
    }
    if (drop) s->flags |= RDCH_SN_F_DROPPED;
    if (drop & RDCH_SN_DROP_REPORTS) s->flags |= RDCH_SN_F_DROPPED_25;
    if (drop & RDCH_SN_DROP_PRESENTED) s->flags |= RDCH_SN_F_DROPPED_13;
    *dropped = drop;
    return kept_count;
}

static int eligible_records(const struct rdch_snapshot_block *b, rdch_u32 id,
                            unsigned expected)
{
    unsigned i, length, flags;
    if (!expected || rdch_sn_block_read(b, RDCH_SN_HID_REPORTS) != RDCH_READ_OK)
        return 0;
    for (i = 0; i < b->length; i += RDCH_SN_REPORT_DATA + length) {
        const rdch_u8 *p = b->data + i;
        length = rdch_get16(p + RDCH_SN_REPORT_LENGTH);
        flags = rdch_get16(p + RDCH_SN_REPORT_FLAGS);
        if (!rdch_sn_report_length_valid(length, flags, expected) ||
            (id && p[RDCH_SN_REPORT_DATA] != id)) return 0;
    }
    return 1;
}

struct capture_blocks {
    struct rdch_snapshot_block original, binding, identity, serial;
    unsigned originals, bindings, reports;
    rdch_u32 seen, duplicates;
    int keyboard, keyboard_free, serial_touch;
};

static void capture_block(struct capture_blocks *capture, const struct rdch_snapshot_block *b)
{
    rdch_u32 bit;
    if (b->type >= 1 && b->type <= RDCH_SN_TYPE_LAST) {
        bit = 1UL << (unsigned)(b->type - 1);
        if (capture->seen & bit) capture->duplicates |= bit;
        capture->seen |= bit;
    }
    if (b->type == RDCH_SN_REPORT_DESC) {
        capture->original = *b;
        ++capture->originals;
    } else if (b->type == RDCH_SN_IDENTITY) {
        capture->identity = *b;
    } else if (b->type == RDCH_SN_SERIAL) {
        capture->serial = *b;
    } else if (b->type == RDCH_SN_BINDING) {
        capture->binding = *b;
        ++capture->bindings;
        if (b->length >= RDCH_SN_BIND_FLAGS + 4 && b->data &&
            (rdch_get32(b->data + RDCH_SN_BIND_FLAGS) & RDCH_SN_BIND_KEYBOARD))
            capture->keyboard = 1;
    } else if (b->type == RDCH_SN_HID_REPORTS) ++capture->reports;
}

static unsigned capture_length(struct rdch_hid *hid, const struct rdch_snapshot *s,
                               struct capture_blocks *capture, rdch_u32 *id)
{
    unsigned expected;
    if (s->function == RDCH_FN_SERIAL_TOUCH) {
        capture->serial_touch = !(capture->duplicates & BLOCK_BIT(RDCH_SN_IDENTITY)) &&
            rdch_sn_block_read(&capture->identity, RDCH_SN_IDENTITY) == RDCH_READ_OK &&
            rdch_get32(capture->identity.data + RDCH_SN_ID_ROUTE) == RDCH_ROUTE_SERIAL;
        capture->keyboard_free = capture->serial_touch;
        return 0;
    }
    if (capture->originals != 1 || capture->bindings != 1) return 0;
    expected = rdch_hid_capture_length(hid, &capture->original, &capture->binding, id);
    capture->keyboard_free = !capture->keyboard && hid->original_valid && !hid->keyboard;
    return s->level == 2 && capture->reports == 1 ? expected : 0;
}

static int scope_valid(const struct rdch_snapshot *s)
{
    if (s->index == RDCH_SN_SCOPE_DRIVER) return s->function == 0;
    return s->function >= RDCH_FN_PS2 && s->function <= RDCH_FN_TOUCHPAD;
}

static int exportable(const struct rdch_snapshot_block *b, const struct rdch_snapshot *s,
                      const struct capture_blocks *capture, rdch_u32 id, unsigned expected)
{
    int driver_block;
    if (!b->type || b->type > RDCH_SN_TYPE_LAST ||
        (b->type != RDCH_SN_HID_REPORTS && !kept(b->type, s->level))) return 0;
    driver_block = b->type == RDCH_SN_PLATFORM || b->type == RDCH_SN_DRIVER ||
                   b->type == RDCH_SN_REFUSED_START || b->type == RDCH_SN_INVENTORY;
    if (driver_block != (s->index == RDCH_SN_SCOPE_DRIVER) ||
        (capture->duplicates & (1UL << (unsigned)(b->type - 1)))) return 0;
    if (b->type == RDCH_SN_PS2_PACKETS &&
        (capture->keyboard || s->function != RDCH_FN_PS2)) return 0;
    if (b->type == RDCH_SN_SMB_REPORTS &&
        (capture->keyboard || s->function != RDCH_FN_SMBUS)) return 0;
    if (b->type == RDCH_SN_PROFILE && s->function != RDCH_FN_USB_TOUCH) return 0;
    if (b->type == RDCH_SN_TRANSFER && !capture->keyboard_free) return 0;
    if (b->type == RDCH_SN_HID_REPORTS) {
        if (!capture->serial_touch) return eligible_records(b, id, expected);
        return s->level == 2 && !capture->keyboard &&
            !(capture->duplicates & BLOCK_BIT(RDCH_SN_SERIAL)) &&
            rdch_sn_block_read(&capture->serial, RDCH_SN_SERIAL) == RDCH_READ_OK &&
            rdch_sn_block_read(b, RDCH_SN_HID_REPORTS) == RDCH_READ_OK;
    }
    return rdch_sn_block_read(b, b->type) == RDCH_READ_OK;
}

unsigned rdch_sn_prepare(struct rdch_snapshot *s, struct rdch_snapshot_block *blocks,
                         unsigned count, unsigned *dropped, struct rdch_hid *hid)
{
    struct capture_blocks capture = {0};
    rdch_u32 id = RDCH_UNKNOWN;
    unsigned i, expected, keep = 0;
    *dropped = 0;
    if (!scope_valid(s)) return RDCH_SN_FIT_ERROR;
    for (i = 0; i < count; ++i) capture_block(&capture, &blocks[i]);
    expected = capture_length(hid, s, &capture, &id);
    for (i = 0; i < count; ++i)
        if (exportable(&blocks[i], s, &capture, id, expected)) blocks[keep++] = blocks[i];
    return rdch_sn_fit(s, blocks, keep, dropped);
}

rdch_u32 rdch_sn_reserialize_level(struct rdch_sn_export *work, rdch_u8 *dst,
                             rdch_u32 cap, const rdch_u8 *src, rdch_u32 size, rdch_u32 max_level)
{
    struct rdch_snapshot s;
    struct rdch_snapshot_block b;
    struct capture_blocks capture = {0};
    rdch_u32 id = RDCH_UNKNOWN;
    unsigned expected;
    rdch_u32 end, offset, used, payload;
    unsigned i;
    /* dst and src are distinct buffers. Validate the envelope before writing. */
    if (cap < RDCH_SN_SIZE ||
        rdch_snapshot_read(&s, src, size, &end) != RDCH_READ_OK || end > RDCH_SN_MAX ||
        s.level > RDCH_LEVEL_MAX || !scope_valid(&s))
        return 0;
    /* The ordinary saved header describes the capture policy of its payload. */
    s.flags &= ~RDCH_SN_F_ORDINARY;
    if (s.level > max_level) {
        if (s.level == RDCH_LEVEL_DIAG && max_level == RDCH_LEVEL_NORMAL &&
            s.index != RDCH_SN_SCOPE_DRIVER) s.flags |= RDCH_SN_F_ORDINARY;
        s.level = max_level;
    }
    offset = RDCH_SN_SIZE;
    while (offset < end) {
        if (rdch_snapshot_next(&b, src, end, &offset) != RDCH_READ_OK) return 0;
        if (s.index != RDCH_SN_SCOPE_DRIVER &&
            ((b.type >= RDCH_SN_PS2_ID && b.type < RDCH_SN_PS2_PACKETS &&
              s.function != RDCH_FN_PS2) ||
             (b.type >= RDCH_SN_SMB_RMI && b.type < RDCH_SN_SMB_REPORTS &&
              s.function != RDCH_FN_SMBUS))) return 0;
        capture_block(&capture, &b);
    }
    expected = capture_length(&work->hid, &s, &capture, &id);
    copy(dst, src, RDCH_SN_SIZE);
    used = RDCH_SN_SIZE;
    offset = RDCH_SN_SIZE;
    while (offset < end) {
        if (rdch_snapshot_next(&b, src, end, &offset) != RDCH_READ_OK) return 0;
        if (!exportable(&b, &s, &capture, id, expected)) continue;
        if (cap - used < b.length + RDCH_SN_BLOCK_SIZE) return 0;
        payload = used + RDCH_SN_BLOCK_SIZE;
        copy(dst + used, src + offset - b.length - RDCH_SN_BLOCK_SIZE,
             (unsigned)b.length + RDCH_SN_BLOCK_SIZE);
        used = payload + b.length;
        if (b.type == RDCH_SN_PS2_8042)
            rdch_put32(dst + payload, RDCH_UNKNOWN);
        if (b.type == RDCH_SN_CALIB) {
            rdch_put32(dst + payload + RDCH_SN_CAL_REVISION, 0);
            rdch_put32(dst + payload + RDCH_SN_CAL_CRC, 0);
            if (b.length == RDCH_SN_CAL_STORE_SIZE) {
                rdch_u32 mode = rdch_get32(b.data + RDCH_SN_CAL_MODE);
                unsigned terms = mode == 2 ? 6 : mode == 4 ? 5 : 0;
                for (i = terms; i < RDCH_SN_CAL_TERMS_MAX; ++i)
                    rdch_put32(dst + payload + RDCH_SN_CAL_STORE_TERMS + 4 * i, 0);
            }
        }
        if (b.type == RDCH_SN_INVENTORY) {
            rdch_u32 count = rdch_get32(b.data);
            rdch_u8 *entry = dst + payload + RDCH_SN_INV_ENTRIES;
            while (count--) {
                rdch_u32 kind = rdch_get32(entry + RDCH_SN_INV_ENTRY_KIND);
                if (kind == 2) {
                    rdch_u8 *id = entry + RDCH_SN_INV_ENTRY_IDENTITY;
                    if (id[0] > 5) id[0] = 0;
                    for (i = 1; i < 4; ++i) id[i] &= 0x1f;
                    rdch_put32(id + 4, 0);
                } else if (kind == 6) {
                    rdch_u8 *id = entry + RDCH_SN_INV_ENTRY_IDENTITY;
                    i = rdch_sn_keyboard_id(id) ? 2 : 0;
                    for (; i < 8; ++i) id[i] = 0;
                }
                entry += RDCH_SN_INVENTORY_ENTRY;
            }
        }
        if (b.type == RDCH_SN_DRIVER)
            for (i = RDCH_SN_DRV_PATH; i < b.length; ++i) dst[payload + i] = 0;
    }
    rdch_put32(dst + 8, used);
    rdch_put32(dst + 24, (s.flags & ~DROP_FLAGS) | drop_flags(&s, capture.seen));
    rdch_put32(dst + 28, s.level);
    return used;
}

rdch_u32 rdch_sn_reserialize(struct rdch_sn_export *work, rdch_u8 *dst,
                             rdch_u32 cap, const rdch_u8 *src, rdch_u32 size)
{
    return rdch_sn_reserialize_level(work, dst, cap, src, size, RDCH_LEVEL_MAX);
}
