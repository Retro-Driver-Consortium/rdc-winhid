/* SPDX-License-Identifier: GPL-2.0-or-later */

static unsigned inventory_allocations, inventory_fail_at, inventory_live;
static SIZE_T inventory_id_bytes, inventory_failed_bytes;
static int inventory_track_ids, inventory_id_terminated;

HGLOBAL WINAPI inventory_alloc(UINT flags, SIZE_T bytes)
{
    HGLOBAL block;
    if (inventory_track_ids) {
        block = GlobalAlloc(flags, bytes);
        if (block) {
            inventory_id_bytes = bytes;
            memset(block, 'x', bytes);
        }
        return block;
    }
    if (!inventory_fail_at) return GlobalAlloc(flags, bytes);
    if (++inventory_allocations == inventory_fail_at) {
        inventory_failed_bytes = bytes;
        return NULL;
    }
    block = GlobalAlloc(flags, bytes);
    if (block) ++inventory_live;
    return block;
}

HGLOBAL WINAPI inventory_free(HGLOBAL block)
{
    if (inventory_track_ids && block)
        inventory_id_terminated = !((const char *)block)[inventory_id_bytes - 1];
    if (inventory_fail_at && block) --inventory_live;
    return GlobalFree(block);
}
