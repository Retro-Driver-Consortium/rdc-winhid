/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include "fakestore.h"

#define VALUE_KEY(value) (FAKE_CHAINS + (unsigned)(value))

#if UINT_MAX == 0xffffU
typedef char fake_store_fits_segment[sizeof(FakeStore) < 64000U ? 1 : -1];
#endif


static int valid_path(const char *path)
{
    unsigned base = 0, ext = 0, length = 0;
    int dot = 0;
    char c;

    if (!path || !*path)
        return 0;
    for (; (c = *path) != 0; ++path) {
        if (++length > FAKE_PATH_MAX)
            return 0;
        if (c == '/') {
            if (!base || (dot && !ext))
                return 0;
            base = ext = 0;
            dot = 0;
        } else if (c == '.') {
            if (!base || dot)
                return 0;
            dot = 1;
        } else {
            if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  strchr("!#$%&'()-@^_`{}~", c)))
                return 0;
            if (dot ? ++ext > 3 : ++base > 8)
                return 0;
        }
    }
    return base != 0 && (!dot || ext != 0);
}

static int find(const FakeImage *image, const char *path)
{
    unsigned i;

    for (i = 0; i < FAKE_ENTRIES; ++i)
        if (image->entry[i].path[0] &&
            strcmp(image->entry[i].path, path) == 0)
            return (int)i;
    return -1;
}

static int free_entry(const FakeImage *image)
{
    unsigned i;

    for (i = 0; i < FAKE_ENTRIES; ++i)
        if (!image->entry[i].path[0])
            return (int)i;
    return -1;
}

static const char *basename_of(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash ? slash + 1 : path;
}

static int parent_exists(const FakeImage *image, const char *path)
{
    char parent[FAKE_PATH_MAX + 1];
    const char *base = basename_of(path);
    int entry;

    if (base == path)
        return 1;
    memcpy(parent, path, (size_t)(base - path - 1));
    parent[base - path - 1] = 0;
    entry = find(image, parent);
    return entry >= 0 && image->entry[entry].directory;
}

static FakeResult destination(const FakeImage *image, const char *name)
{
    if (!valid_path(name))
        return FAKE_INVALID;
    if (!parent_exists(image, name))
        return FAKE_MISSING;
    if (find(image, name) >= 0)
        return FAKE_EXISTS;
    return FAKE_OK;
}

static FakeResult file_entry(const FakeImage *image, const char *path,
                             int *entry)
{
    if (!valid_path(path))
        return FAKE_INVALID;
    *entry = find(image, path);
    if (*entry < 0)
        return FAKE_MISSING;
    return image->entry[*entry].directory ? FAKE_INVALID : FAKE_OK;
}

static FakeResult file_chain(const FakeImage *image, const char *path,
                             unsigned *chain)
{
    int entry;
    FakeResult result = file_entry(image, path, &entry);

    if (result != FAKE_OK)
        return result;
    *chain = image->entry[entry].chain;
    return image->chain[*chain].present ? FAKE_OK : FAKE_IO;
}

static int at_cut(const FakeStore *store)
{
    return store->armed && store->edges == store->cut;
}

static FakeResult finish(FakeStore *store, FakeResult result)
{
    if (at_cut(store)) {
        store->crashed = 1;
        return FAKE_CRASHED;
    }
    return result;
}

static FakeResult begin(FakeStore *store, FakeOperation op, int edge)
{
    if (store->crashed)
        return FAKE_CRASHED;
    if (edge)
        ++store->edges;
    if (store->fail_count && store->fail_op == op &&
        --store->fail_count == 0)
        return edge ? finish(store, store->failure) : store->failure;
    return FAKE_OK;
}

static void clear_injection(FakeStore *store)
{
    store->crashed = store->armed = store->limited = 0;
    store->edges = store->fail_count = 0;
    store->rename_from.path[0] = 0;
}

void fake_init(FakeStore *store)
{
    memset(store, 0, sizeof(*store));
}

void fake_restart(FakeStore *store)
{
    store->working = store->durable;
    clear_injection(store);
}

rdch_u32 fake_edges(const FakeStore *store)
{
    return store->edges;
}

void fake_arm_cut(FakeStore *store, rdch_u32 edge, FakeFault fault)
{
    store->edges = 0;
    store->cut = edge;
    store->fault = fault;
    store->armed = 1;
    (void)finish(store, FAKE_OK);
}

void fake_fail(FakeStore *store, FakeOperation op, rdch_u32 occurrence,
               FakeResult result)
{
    store->fail_op = op;
    store->fail_count = occurrence;
    store->failure = result;
}

void fake_disk_limit(FakeStore *store, rdch_u32 bytes)
{
    store->limited = 1;
    store->disk_left = bytes;
}

static int used_chain(const FakeImage *image, unsigned chain)
{
    unsigned i;

    if (image->chain[chain].present)
        return 1;
    /* A released alias must never acquire the contents of a new file. */
    for (i = 0; i < FAKE_ENTRIES; ++i)
        if (image->entry[i].path[0] && !image->entry[i].directory &&
            image->entry[i].chain == chain)
            return 1;
    return 0;
}

static FakeResult add_entry(FakeStore *store, const char *path,
                            FakeOperation op, const char *source)
{
    FakeImage *image = &store->working;
    FakeResult result = begin(store, op, 1);
    unsigned chain = 0;
    int slot;

    if (result != FAKE_OK)
        return result;
    result = destination(image, path);
    if (result != FAKE_OK)
        return finish(store, result);
    slot = free_entry(image);
    if (slot < 0)
        return finish(store, FAKE_FULL);
    if (op == FAKE_OP_LINK) {
        result = file_chain(image, source, &chain);
        if (result != FAKE_OK)
            return finish(store, result);
    } else if (op == FAKE_OP_CREATE) {
        /* Do not reuse storage whose deletion has yet to reach media. */
        while (chain < FAKE_CHAINS &&
               (used_chain(image, chain) || used_chain(&store->durable, chain)))
            ++chain;
        if (chain == FAKE_CHAINS)
            return finish(store, FAKE_FULL);
        image->chain[chain].present = 1;
        image->chain[chain].length = 0;
    }
    strcpy(image->entry[slot].path, path);
    image->entry[slot].directory = op == FAKE_OP_MKDIR;
    image->entry[slot].chain = chain;
    store->rename_from.path[0] = 0;
    return finish(store, FAKE_OK);
}

FakeResult fake_create(FakeStore *store, const char *path)
{
    return add_entry(store, path, FAKE_OP_CREATE, 0);
}

FakeResult fake_mkdir(FakeStore *store, const char *path)
{
    return add_entry(store, path, FAKE_OP_MKDIR, 0);
}

FakeResult fake_link(FakeStore *store, const char *from, const char *to)
{
    return add_entry(store, to, FAKE_OP_LINK, from);
}

static FakeData *record(FakeImage *image, unsigned key)
{
    return key < FAKE_CHAINS ? &image->chain[key] :
                              &image->value[key - FAKE_CHAINS];
}

static const FakeData *view(const FakeImage *image, unsigned key)
{
    return key < FAKE_CHAINS ? &image->chain[key] :
                              &image->value[key - FAKE_CHAINS];
}

static unsigned find_block(const FakeImage *image, unsigned key,
                           unsigned block)
{
    unsigned i;

    for (i = 0; i < image->clusters_used; ++i)
        if (image->cluster[i].owner == key + 1 &&
            image->cluster[i].block == block)
            return i;
    return FAKE_CLUSTERS;
}

static unsigned free_block(const FakeImage *image)
{
    unsigned i;

    for (i = 0; i < FAKE_CLUSTERS; ++i)
        if (!image->cluster[i].owner)
            break;
    return i;
}

static rdch_u8 *write_block(FakeImage *image, unsigned key, unsigned block)
{
    unsigned slot;

    if (!block)
        return record(image, key)->bytes;
    slot = find_block(image, key, block);
    if (slot == FAKE_CLUSTERS) {
        slot = free_block(image);
        if (slot == FAKE_CLUSTERS)
            return 0;
        if (slot >= image->clusters_used)
            image->clusters_used = slot + 1;
        image->cluster[slot].owner = key + 1;
        image->cluster[slot].block = block;
        memset(image->cluster[slot].bytes, 0, FAKE_CLUSTER_BYTES);
    }
    return image->cluster[slot].bytes;
}

static const rdch_u8 *read_block(const FakeImage *image, unsigned key,
                                 unsigned block)
{
    static const rdch_u8 zeros[FAKE_CLUSTER_BYTES] = { 0 };
    unsigned slot;

    if (!block)
        return view(image, key)->bytes;
    slot = find_block(image, key, block);
    return slot == FAKE_CLUSTERS ? zeros : image->cluster[slot].bytes;
}

static void truncate_data(FakeImage *image, unsigned key, rdch_u32 length)
{
    FakeData *file = record(image, key);
    unsigned i, block = (unsigned)(length / FAKE_CLUSTER_BYTES);
    unsigned tail = (unsigned)(length % FAKE_CLUSTER_BYTES);

    if (!block)
        memset(file->bytes + tail, 0, FAKE_CLUSTER_BYTES - tail);
    for (i = 0; i < image->clusters_used; ++i) {
        if (image->cluster[i].owner != key + 1)
            continue;
        if (image->cluster[i].block == block && tail)
            memset(image->cluster[i].bytes + tail, 0,
                   FAKE_CLUSTER_BYTES - tail);
        else if (image->cluster[i].block >= block)
            image->cluster[i].owner = 0;
    }
    file->length = length;
}

static void release_data(FakeImage *image, unsigned key)
{
    truncate_data(image, key, 0);
    record(image, key)->present = 0;
}

static unsigned block_room(rdch_u32 offset, rdch_u32 remaining)
{
    unsigned room = FAKE_CLUSTER_BYTES - (unsigned)(offset % FAKE_CLUSTER_BYTES);

    return remaining < room ? (unsigned)remaining : room;
}

static void read_bytes(const FakeImage *image, unsigned key, rdch_u32 offset,
                       void *data, rdch_u32 length)
{
    rdch_u8 *dest = data;
    unsigned count;
    const rdch_u8 *block;

    while (length) {
        count = block_room(offset, length);
        block = read_block(image, key, (unsigned)(offset / FAKE_CLUSTER_BYTES));
        memcpy(dest, block + offset % FAKE_CLUSTER_BYTES, count);
        dest += count;
        offset += count;
        length -= count;
    }
}

static rdch_u32 write_bytes(FakeImage *image, unsigned key, rdch_u32 offset,
                            const void *data, rdch_u32 length, int mixed)
{
    FakeData *file = record(image, key);
    const rdch_u8 *src = data;
    rdch_u32 done = 0;
    unsigned count, i;
    rdch_u8 *dest;

    while (done < length) {
        count = block_room(offset, length - done);
        dest = write_block(image, key, (unsigned)(offset / FAKE_CLUSTER_BYTES));
        if (!dest)
            break;
        dest += offset % FAKE_CLUSTER_BYTES;
        if (mixed) {
            for (i = (unsigned)(done & 1); i < count; i += 2)
                dest[i] = src[i];
        } else {
            memcpy(dest, src, count);
        }
        src += count;
        offset += count;
        done += count;
    }
    if (done && offset > file->length)
        file->length = offset;
    return done;
}

static unsigned owned_blocks(const FakeImage *image, unsigned first,
                             unsigned last)
{
    /* Owner 0 is nobody: the clusters never taken count too. */
    unsigned i, count = first ? 0 : FAKE_CLUSTERS - image->clusters_used;

    for (i = 0; i < image->clusters_used; ++i)
        if (image->cluster[i].owner >= first &&
            image->cluster[i].owner <= last)
            ++count;
    return count;
}

/* Copying a barrier's data must leave other chains and names intact. */
static void copy_data(FakeImage *dest, const FakeImage *src, unsigned key)
{
    unsigned i;
    rdch_u8 *bytes;

    truncate_data(dest, key, 0);
    *record(dest, key) = *view(src, key);
    for (i = 0; i < src->clusters_used; ++i) {
        if (src->cluster[i].owner != key + 1)
            continue;
        bytes = write_block(dest, key, src->cluster[i].block);
        memcpy(bytes, src->cluster[i].bytes, FAKE_CLUSTER_BYTES);
    }
}

static void persist_damaged(FakeStore *store, unsigned key, rdch_u32 offset,
                            const rdch_u8 *data, rdch_u32 length)
{
    FakeImage *disk = &store->durable;
    FakeData *file = record(disk, key);
    rdch_u32 done = 0, copied;
    unsigned count;
    rdch_u8 buf[FAKE_CLUSTER_BYTES];
    const rdch_u8 *src;

    file->present = 1;
    if (store->fault == FAKE_PREFIX)
        length /= 2;
    else if (store->fault == FAKE_SHORT)
        length /= 4;
    while (done < length) {
        count = block_room(done, length - done);
        if (data) {
            src = data + done;
        } else {
            read_bytes(&store->working, key, done, buf, count);
            src = buf;
        }
        copied = write_bytes(disk, key, offset + done, src, count,
                             store->fault == FAKE_MIXED);
        done += copied;
        if (copied != count)
            break;
    }
    if (store->fault == FAKE_SHORT && offset + done < file->length)
        truncate_data(disk, key, offset + done);
}

static int data_cut(const FakeStore *store)
{
    return at_cut(store) && (store->fault == FAKE_PREFIX ||
                            store->fault == FAKE_MIXED ||
                            store->fault == FAKE_SHORT);
}

FakeResult fake_write(FakeStore *store, const char *path, rdch_u32 offset,
                      const void *data, rdch_u32 length)
{
    unsigned chain;
    rdch_u32 count;
    FakeResult result = begin(store, FAKE_OP_WRITE, 1);

    if (result == FAKE_OK)
        result = file_chain(&store->working, path, &chain);
    if (result != FAKE_OK)
        return finish(store, result);
    if (offset > FAKE_DATA_MAX || (length && !data))
        return finish(store, FAKE_INVALID);
    count = FAKE_DATA_MAX - offset;
    if (count > length)
        count = length;
    if (store->limited) {
        if (count > store->disk_left)
            count = store->disk_left;
    }
    count = write_bytes(&store->working, chain, offset, data, count, 0);
    if (store->limited)
        store->disk_left -= count;
    if (data_cut(store))
        persist_damaged(store, chain, offset, data, count);
    return finish(store, count == length ? FAKE_OK : FAKE_FULL);
}

FakeResult fake_flush_data(FakeStore *store, const char *path)
{
    unsigned chain;
    FakeResult result = begin(store, FAKE_OP_FLUSH_DATA, 1);

    if (result == FAKE_OK)
        result = file_chain(&store->working, path, &chain);
    if (result != FAKE_OK)
        return finish(store, result);
    if (data_cut(store)) {
        persist_damaged(store, chain, 0, 0, store->working.chain[chain].length);
    } else if (!at_cut(store) || store->fault != FAKE_DROP) {
        if (owned_blocks(&store->working, chain + 1, chain + 1) >
            owned_blocks(&store->durable, 0, 0) +
            owned_blocks(&store->durable, chain + 1, chain + 1))
            return finish(store, FAKE_FULL);
        copy_data(&store->durable, &store->working, chain);
    }
    return finish(store, FAKE_OK);
}

FakeResult fake_close(FakeStore *store, const char *path)
{
    unsigned chain;
    FakeResult result = begin(store, FAKE_OP_CLOSE, 1);

    if (result == FAKE_OK)
        result = file_chain(&store->working, path, &chain);
    return finish(store, result);
}

static void persist_entry(FakeStore *store, const FakeEntry *entry)
{
    FakeImage *image = &store->durable;
    int slot = find(image, entry->path);

    if (!parent_exists(image, entry->path))
        return;
    if (slot < 0)
        slot = free_entry(image);
    if (slot >= 0) {
        image->entry[slot] = *entry;
        if (!image->chain[entry->chain].present) {
            image->chain[entry->chain].present = 1;
            image->chain[entry->chain].length = 0;
        }
    }
}

static int rename_cut(FakeStore *store)
{
    int old;

    if (!at_cut(store) || !store->rename_from.path[0])
        return 0;
    switch (store->fault) {
    case FAKE_DIR_TEAR:
        persist_entry(store, &store->rename_from);
        persist_entry(store, &store->rename_to);
        return 1;
    case FAKE_DIR_LOSS:
    case FAKE_PUBLISH_RENAME:
        old = find(&store->durable, store->rename_from.path);
        if (old >= 0)
            store->durable.entry[old].path[0] = 0;
        if (store->fault == FAKE_PUBLISH_RENAME)
            persist_entry(store, &store->rename_to);
        return 1;
    default:
        return 0;
    }
}

FakeResult fake_rename(FakeStore *store, const char *from, const char *to)
{
    FakeImage *image = &store->working;
    int slot;
    FakeResult result = begin(store, FAKE_OP_RENAME, 1);

    if (result == FAKE_OK)
        result = file_entry(image, from, &slot);
    if (result == FAKE_OK)
        result = destination(image, to);
    if (result != FAKE_OK)
        return finish(store, result);
    store->rename_from = image->entry[slot];
    strcpy(image->entry[slot].path, to);
    store->rename_to = image->entry[slot];
    (void)rename_cut(store);
    return finish(store, FAKE_OK);
}

FakeResult fake_delete(FakeStore *store, const char *path)
{
    FakeImage *image = &store->working;
    int slot;
    FakeResult result = begin(store, FAKE_OP_DELETE, 1);

    if (result == FAKE_OK)
        result = file_entry(image, path, &slot);
    if (result != FAKE_OK)
        return finish(store, result);
    /* A FAT deletion releases the chain even if a torn rename left an alias. */
    release_data(image, image->entry[slot].chain);
    image->entry[slot].path[0] = 0;
    store->rename_from.path[0] = 0;
    return finish(store, FAKE_OK);
}

FakeResult fake_namespace(FakeStore *store)
{
    unsigned i;
    FakeData *disk;
    FakeResult result = begin(store, FAKE_OP_NAMESPACE, 1);

    if (result != FAKE_OK)
        return result;
    if (!rename_cut(store) && (!at_cut(store) || store->fault != FAKE_DROP)) {
        memcpy(store->durable.entry, store->working.entry,
               sizeof(store->durable.entry));
        for (i = 0; i < FAKE_CHAINS; ++i) {
            disk = &store->durable.chain[i];
            if (!store->working.chain[i].present)
                release_data(&store->durable, i);
            else
                disk->present = 1;
        }
    }
    store->rename_from.path[0] = 0;
    return finish(store, FAKE_OK);
}

static FakeResult begin_read(FakeStore *store, FakeOperation op)
{
    FakeResult result = begin(store, op, store->count_reads);

    return store->count_reads ? finish(store, result) : result;
}

FakeResult fake_image_read(const FakeImage *image, const char *path,
                           rdch_u32 offset, void *data, rdch_u32 length)
{
    unsigned chain;
    FakeResult result = file_chain(image, path, &chain);

    if (result != FAKE_OK)
        return result;
    if (offset > image->chain[chain].length ||
        length > image->chain[chain].length - offset)
        return FAKE_INCOMPLETE;
    read_bytes(image, chain, offset, data, length);
    return FAKE_OK;
}

FakeResult fake_read(FakeStore *store, const char *path, rdch_u32 offset,
                     void *data, rdch_u32 length)
{
    FakeResult result = begin_read(store, FAKE_OP_READ);

    if (result != FAKE_OK)
        return result;
    return fake_image_read(&store->working, path, offset, data, length);
}

FakeResult fake_image_size(const FakeImage *image, const char *path,
                           rdch_u32 *size)
{
    unsigned chain;
    FakeResult result = file_chain(image, path, &chain);

    if (result == FAKE_OK)
        *size = image->chain[chain].length;
    return result;
}

FakeResult fake_size(FakeStore *store, const char *path, rdch_u32 *size)
{
    FakeResult result = begin_read(store, FAKE_OP_SIZE);

    if (result != FAKE_OK)
        return result;
    return fake_image_size(&store->working, path, size);
}

static int exact_bytes(const FakeImage *image, unsigned left, unsigned right,
                       const rdch_u8 *bytes, rdch_u32 length)
{
    rdch_u32 offset = 0;
    unsigned block = 0, count;
    const rdch_u8 *other;

    if (image->chain[left].length != length)
        return 0;
    while (offset < length) {
        count = block_room(offset, length - offset);
        other = bytes ? bytes + offset : read_block(image, right, block);
        if (memcmp(read_block(image, left, block), other, count) != 0)
            return 0;
        ++block;
        offset += count;
    }
    return 1;
}

FakeResult fake_compare(FakeStore *store, const char *left, const char *right,
                        int *equal)
{
    unsigned a, b;
    FakeResult result = begin_read(store, FAKE_OP_COMPARE);

    if (result == FAKE_OK)
        result = file_chain(&store->working, left, &a);
    if (result == FAKE_OK)
        result = file_chain(&store->working, right, &b);
    if (result == FAKE_OK)
        *equal = exact_bytes(&store->working, a, b, 0,
                             store->working.chain[b].length);
    return result;
}

FakeResult fake_matches(FakeStore *store, const char *path, const void *data,
                        rdch_u32 length, int *equal)
{
    unsigned chain;
    FakeResult result = begin_read(store, FAKE_OP_COMPARE);

    if (result == FAKE_OK)
        result = file_chain(&store->working, path, &chain);
    if (result == FAKE_OK)
        *equal = exact_bytes(&store->working, chain, chain, data, length);
    return result;
}

const FakeImage *fake_image(const FakeStore *store, int durable)
{
    return durable ? &store->durable : &store->working;
}

FakeResult fake_list(const FakeImage *image, const char *dir,
                     unsigned *cursor, char name[FAKE_PATH_MAX + 1],
                     int *directory)
{
    const FakeEntry *entry;
    const char *base;
    size_t length = strlen(dir);
    int slot;

    if (length) {
        if (!valid_path(dir))
            return FAKE_INVALID;
        slot = find(image, dir);
        if (slot < 0)
            return FAKE_MISSING;
        if (!image->entry[slot].directory)
            return FAKE_INVALID;
    }
    while (*cursor < FAKE_ENTRIES) {
        entry = &image->entry[(*cursor)++];
        if (!entry->path[0])
            continue;
        base = basename_of(entry->path);
        if (length ? (size_t)(base - entry->path) != length + 1 ||
            strncmp(dir, entry->path, length) != 0 : base != entry->path)
            continue;
        strcpy(name, base);
        *directory = entry->directory;
        return FAKE_OK;
    }
    return FAKE_MISSING;
}

static int valid_value(FakeValue value)
{
    return value == FAKE_C || value == FAKE_B;
}

FakeResult fake_reg_set(FakeStore *store, FakeValue value, const void *data,
                        rdch_u32 length)
{
    unsigned key, blocks;
    FakeResult result = begin(store, FAKE_OP_REG_SET, 1);

    if (result != FAKE_OK)
        return result;
    if (!valid_value(value) || length > FAKE_DATA_MAX || (length && !data))
        return finish(store, FAKE_INVALID);
    key = VALUE_KEY(value);
    blocks = length ? (unsigned)((length - 1) / FAKE_CLUSTER_BYTES) : 0;
    if (blocks > owned_blocks(&store->working, 0, 0) +
                 owned_blocks(&store->working, key + 1, key + 1))
        return finish(store, FAKE_FULL);
    truncate_data(&store->working, key, 0);
    (void)write_bytes(&store->working, key, 0, data, length, 0);
    store->working.value[value].present = 1;
    return finish(store, FAKE_OK);
}

FakeResult fake_reg_delete(FakeStore *store, FakeValue value)
{
    FakeResult result = begin(store, FAKE_OP_REG_DELETE, 1);

    if (result != FAKE_OK)
        return result;
    if (!valid_value(value))
        return finish(store, FAKE_INVALID);
    if (!store->working.value[value].present)
        return finish(store, FAKE_MISSING);
    release_data(&store->working, VALUE_KEY(value));
    return finish(store, FAKE_OK);
}

FakeResult fake_reg_read(FakeStore *store, FakeValue value, void *data,
                         rdch_u32 capacity, rdch_u32 *length)
{
    const FakeData *record;
    FakeResult result = begin_read(store, FAKE_OP_REG_READ);

    if (result != FAKE_OK)
        return result;
    if (!valid_value(value))
        return FAKE_INVALID;
    record = &store->working.value[value];
    if (!record->present)
        return FAKE_MISSING;
    *length = record->length;
    if (capacity < record->length)
        return FAKE_INCOMPLETE;
    read_bytes(&store->working, VALUE_KEY(value), 0, data, record->length);
    return FAKE_OK;
}

FakeResult fake_reg_flush(FakeStore *store)
{
    FakeResult result = begin(store, FAKE_OP_REG_FLUSH, 1);

    if (result != FAKE_OK)
        return result;
    if (!at_cut(store) || store->fault != FAKE_DROP) {
        if (owned_blocks(&store->working, FAKE_CHAINS + 1, FAKE_CHAINS + 2) >
            owned_blocks(&store->durable, 0, 0) +
            owned_blocks(&store->durable, FAKE_CHAINS + 1, FAKE_CHAINS + 2))
            return finish(store, FAKE_FULL);
        release_data(&store->durable, VALUE_KEY(FAKE_C));
        release_data(&store->durable, VALUE_KEY(FAKE_B));
        copy_data(&store->durable, &store->working, VALUE_KEY(FAKE_C));
        copy_data(&store->durable, &store->working, VALUE_KEY(FAKE_B));
    }
    return finish(store, FAKE_OK);
}
