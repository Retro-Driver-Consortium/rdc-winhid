/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "winstore.h"
#include "rdchcrc.h"

static int handles[8], opens, closes, flushes, moves, resets, fail_flush;
static unsigned open_error, waited, delay_ms, value_type;
static int fail_close;
static int stage_exists, held_reader, rotation_denied;
static rdch_u32 reader_share;
static int fail_reset_at;
static void *stage_handle;
static char stage_data[16];
static int archive_fixture, archive_live, archive_batch, archive_target;
static int archive_read;
static const char *redirect_directory;
static int reparse_directory, mkdir_calls, old_directory, short_batch;
static rdch_u32 archive_pos;
static rdch_u32 stage_pos, stage_size;
static int oversized, oversized_ini, ini_handle, ini_reads;
static rdch_u32 key_access;
static unsigned major = 4;
static int win9x, native64, valid_mutex = 1;
static char last_path[260], mutex_name[32], last_value[32];
static rdch_u32 access, share, disposition;
static const char *suite = "tErMiNaL sErVeR\0";
static rdch_u32 suite_size = sizeof("tErMiNaL sErVeR\0");
static rdch_u8 receipt_bytes[2][257];
static rdch_u32 receipt_length[2];

static int volume_opens;

static unsigned file_open(const char *path, rdch_u32 a, rdch_u32 s,
                          rdch_u32 d, void **out)
{
    strcpy(last_path, path);
    if (!strncmp(path, "\\\\?\\Volume{", 11))
        ++volume_opens;
    access = a;
    share = s;
    disposition = d;
    if (open_error)
        return open_error;
    if (oversized_ini && a == RDCH_WIN_READ && strstr(path, "RDCHID.INI")) {
        *out = &ini_handle;
        ++opens;
        return 0;
    }
    if ((archive_fixture || oversized_ini) && a == RDCH_WIN_READ &&
        strstr(path, "RDCHID.GAT"))
        return RDCH_WIN_SHARING;
    if (archive_fixture && strstr(path, "RDCHID.B02") &&
        (strstr(path, "RDCHXAR") || strstr(path, "RDCOLD"))) {
        if (strstr(path, "RDCOLD") && !archive_batch)
            return RDCH_WIN_PATH_NOT_FOUND;
        if (!(strstr(path, "RDCOLD") ? archive_target : archive_live))
            return RDCH_WIN_NOT_FOUND;
        *out = &archive_read;
        ++opens;
        archive_pos = 0;
        return 0;
    }
    if (held_reader && strstr(path, "RDCHID.INI")) {
        if (a == RDCH_WIN_READ) {
            reader_share = s;
            return RDCH_WIN_NOT_FOUND;
        }
        if (!(reader_share & (RDCH_WIN_SHARE_RW ^ RDCH_WIN_SHARE_READ)))
            return RDCH_WIN_SHARING;
    }
    if (strstr(path, "RDCHID.NEW") && d == RDCH_WIN_CREATE_NEW) {
        assert(a == (RDCH_WIN_READ | RDCH_WIN_WRITE) && !s);
        assert(!stage_exists);
        stage_exists = 1;
        stage_pos = stage_size = 0;
        stage_handle = &handles[opens % 8];
    } else if (a == RDCH_WIN_READ && d == RDCH_WIN_OPEN_EXISTING &&
               !strstr(path, "RDCHID.GAT")) {
        assert(!strstr(path, "RDCHID.NEW") || !stage_exists);
        return RDCH_WIN_NOT_FOUND;
    }
    *out = &handles[opens++ % 8];
    return 0;
}

static unsigned close_handle(void *handle)
{
    assert(handle);
    ++closes;
    return fail_close ? RDCH_WIN_DENIED : 0;
}

static unsigned seek_file(void *handle, int end, rdch_u32 offset,
                          rdch_u32 *position)
{
    rdch_u32 length = handle == &archive_read ? 70001UL : stage_size;
    rdch_u32 pos = end ? length : offset;

    if (handle == &ini_handle) {
        assert(end);
        return RDCH_WIN_TOO_LARGE;
    }
    assert(handle == stage_handle || handle == &archive_read);
    if (oversized && end)
        return RDCH_WIN_TOO_LARGE;
    if (handle == &archive_read)
        archive_pos = pos;
    else
        stage_pos = pos;
    if (position)
        *position = pos;
    return 0;
}

static unsigned read_file(void *handle, void *buf, rdch_u32 cap, rdch_u32 *got)
{
    rdch_u32 i;

    if (handle == &ini_handle) {
        ++ini_reads;
        return RDCH_WIN_DENIED;
    }
    if (handle == &archive_read) {
        *got = archive_pos >= 70001UL ? 0 : 70001UL - archive_pos;
        if (*got > cap)
            *got = cap;
        for (i = 0; i < *got; ++i)
            ((char *)buf)[i] = (char)((archive_pos + i) >> 16);
        archive_pos += *got;
        return 0;
    }
    assert(handle == stage_handle);
    *got = cap < stage_size - stage_pos ? cap : stage_size - stage_pos;
    if (*got > 1)
        *got = 1;
    memcpy(buf, stage_data + stage_pos, *got);
    stage_pos += *got;
    return 0;
}

static unsigned write_file(void *handle, const void *buf, rdch_u32 len,
                           rdch_u32 *written)
{
    assert(handle == stage_handle && stage_pos + len <= sizeof(stage_data));
    memcpy(stage_data + stage_pos, buf, len);
    stage_pos += len;
    stage_size = stage_pos;
    *written = len;
    return 0;
}

static unsigned flush(void *handle)
{
    assert(handle);
    ++flushes;
    return fail_flush ? RDCH_WIN_DENIED : 0;
}

static unsigned move(const char *from, const char *to)
{
    if (redirect_directory) {
        ++moves;
        return 0;
    }
    if (archive_fixture) {
        assert(!strcmp(from, "C:\\HID\\RDCHXAR\\RDCHID.B02"));
        assert(!strcmp(to, "C:\\HID\\RDCOLD\\X9999999\\RDCHID.B02"));
        if (archive_target)
            return RDCH_WIN_EXISTS;
        assert(archive_batch && archive_live);
        archive_target = 1;
        archive_live = 0;
        return 0;
    }
    if (held_reader) {
        assert(strstr(from, "RDCHID.INI") && strstr(to, "RDCHID.BAK"));
        ++rotation_denied;
        return reader_share == RDCH_WIN_SHARE_RW ? RDCH_WIN_SHARING : 0;
    }
    assert(!strcmp(from, "C:\\HID\\RDCHID.NEW"));
    assert(!strcmp(to, "C:\\HID\\RDCHID.RDY"));
    ++moves;
    return 0;
}

static unsigned reset(unsigned drive)
{
    assert(drive == 3);
    ++resets;
    return resets == fail_reset_at ? RDCH_WIN_DENIED : 0;
}

static unsigned mkdir_batch_fixture(const char *path)
{
    ++mkdir_calls;
    if (redirect_directory)
        return 0;
    if (!strcmp(path, "C:\\HID\\RDCOLD")) {
        old_directory = 1;
        return 0;
    }
    if (archive_fixture) {
        assert(!strcmp(path, "C:\\HID\\RDCOLD\\X9999999"));
        if (archive_batch)
            return RDCH_WIN_EXISTS;
        archive_batch = 1;
        return 0;
    }
    assert(resets == 1 && !strcmp(path, "C:\\HID\\RDCOLD\\X0000123"));
    short_batch = 1;
    return 0;
}

static unsigned attributes(const char *path, rdch_u32 *flags)
{
    if (redirect_directory && !strcmp(path, redirect_directory)) {
        *flags = RDCH_WIN_DIRECTORY | (reparse_directory ? RDCH_WIN_REPARSE_POINT : 0);
        return 0;
    }
    if ((!strcmp(path, "C:\\HID\\RDCOLD") && !old_directory) ||
        (!strcmp(path, "C:\\HID\\RDCOLD\\X0000123") && !short_batch) ||
        (!strcmp(path, "C:\\HID\\RDCOLD\\X9999999") && !archive_batch))
        return RDCH_WIN_PATH_NOT_FOUND;
    *flags = RDCH_WIN_DIRECTORY;
    return 0;
}

static void delay(unsigned ms)
{
    delay_ms = ms;
}

static int version(int *nine, unsigned *out)
{
    *nine = win9x;
    *out = major;
    return 1;
}

static int refuse_volume, volume_queries;

static unsigned backing_volume(const char *directory, char *result, unsigned cap)
{
    static const char volume[] = "\\\\?\\Volume{11111111-2222-3333-4444-555555555555}";
    if (redirect_directory && !reparse_directory &&
        !strcmp(directory, redirect_directory)) {
        strcpy(result, volume);
        result[11] = '2';
        return 0;
    }
    assert(cap >= sizeof volume);
    ++volume_queries;
    if (refuse_volume)
        return RDCH_WIN_DENIED;
    strcpy(result, volume);
    return 0;
}

static int native(void)
{
    return native64;
}

static unsigned key_open(const char *path, rdch_u32 a, void **out)
{
    strcpy(last_path, path);
    if (!strncmp(path, "\\\\?\\Volume{", 11))
        ++volume_opens;
    key_access = a;
    *out = &handles[0];
    return 0;
}

static unsigned receipt_index(const char *name)
{
    assert(!strcmp(name, RDCH_RECEIPT_SLOT0) || !strcmp(name, RDCH_RECEIPT_SLOT1));
    return !strcmp(name, RDCH_RECEIPT_SLOT1);
}

static unsigned query(void *key, const char *name, rdch_u32 *type,
                      void *buf, rdch_u32 *size)
{
    assert(key);
    strcpy(last_value, name);
    if (!strcmp(name, "ProductSuite")) {
        *type = RDCH_WIN_MULTI;
        assert(*size >= suite_size);
        memcpy(buf, suite, suite_size);
        *size = suite_size;
    } else if (!strncmp(name, "CALRCPT", 7)) {
        unsigned slot = receipt_index(name);

        if (!receipt_length[slot])
            return RDCH_WIN_NOT_FOUND;
        *type = RDCH_WIN_BINARY;
        if (*size < receipt_length[slot]) {
            memset(buf, 0, *size);
            *size = receipt_length[slot];
            return RDCH_WIN_MORE_DATA;
        }
        *size = receipt_length[slot];
        memcpy(buf, receipt_bytes[slot], *size);
    } else {
        *type = value_type;
        *size = 0;
    }
    return 0;
}

static unsigned set(void *key, const char *name, rdch_u32 type,
                    const void *buf, rdch_u32 size)
{
    assert(key && type == RDCH_WIN_BINARY && buf);
    if (!strncmp(name, "CALRCPT", 7)) {
        unsigned slot = receipt_index(name);

        assert(size == RDCH_RECEIPT_SIZE);
        memcpy(receipt_bytes[slot], buf, size);
        receipt_length[slot] = size;
    } else {
        assert(size == 1);
    }
    strcpy(last_value, name);
    return 0;
}

static unsigned delete_value(void *key, const char *name)
{
    unsigned slot = receipt_index(name);

    assert(key);
    if (!receipt_length[slot])
        return RDCH_WIN_NOT_FOUND;
    receipt_length[slot] = 0;
    return 0;
}

static unsigned mutex_open(const char *name, int nt, void **handle)
{
    assert(nt == !win9x);
    strcpy(mutex_name, name);
    *handle = &handles[0];
    return 0;
}

static int mutex_validate(void *handle)
{
    assert(handle);
    return valid_mutex;
}

static rdch_u32 wait(void *handle, unsigned ms)
{
    assert(handle && !ms);
    ++waited;
    return RDCH_WIN_WAIT_ABANDONED;
}

static void release(void *handle)
{
    assert(handle);
}

static void file_tests(const struct rdch_winapi *api)
{
    struct rdch_winfile f;
    struct rdch_store_probe p;
    int opened, closed;
    char bytes[4];
    rdch_u32 length;

    assert(!rdch_winfile_init(&f, api, "\\\\server\\share\\RDCHID.INI",
                              0));
    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI",
                             0));
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    assert(!strcmp(last_path, "C:\\HID\\RDCHID.GAT"));
    assert(access == (RDCH_WIN_READ | RDCH_WIN_WRITE) && !share &&
           disposition == RDCH_WIN_OPEN_ALWAYS);
    open_error = RDCH_WIN_SHARING;
    p = rdch_winfile_ops.probe_gat(&f);
    assert(p.sharing && p.error == RDCH_WIN_SHARING);
    assert(access == RDCH_WIN_READ && share == RDCH_WIN_SHARE_RW &&
           disposition == RDCH_WIN_OPEN_EXISTING);
    open_error = RDCH_WIN_DENIED;
    p = rdch_winfile_ops.probe_gat(&f);
    assert(!p.sharing && p.error == RDCH_WIN_DENIED);
    open_error = 0;
    p = rdch_winfile_ops.probe_gat(&f);
    assert(!p.error && rdch_winfile_ops.close_probe(&f) == RDCH_IO_OK);
    open_error = RDCH_WIN_SHARING;
    p = rdch_winfile_ops.probe_gat(&f);
    assert(p.sharing);
    open_error = 0;
    assert(rdch_winfile_ops.rename(&f, RDCH_NEW, RDCH_RDY) != RDCH_IO_OK);
    fail_flush = 1;
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_UNCERTAIN);
    assert(!strcmp(last_path, "\\\\.\\C:"));
    assert(access == RDCH_WIN_WRITE && share == RDCH_WIN_SHARE_RW &&
           disposition == RDCH_WIN_OPEN_EXISTING);
    assert(f.error == RDCH_WIN_DENIED);
    assert(rdch_winfile_ops.rename(&f, RDCH_NEW, RDCH_RDY) != RDCH_IO_OK);
    fail_flush = 0;
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    assert(rdch_winfile_ops.create_new(&f) == RDCH_IO_OK);
    assert(rdch_winfile_ops.write_new(&f, "data", 4) == RDCH_IO_OK);
    assert(rdch_winfile_ops.read(&f, RDCH_NEW, bytes, 3, &length) == RDCH_IO_LIMIT);
    assert(rdch_winfile_ops.read(&f, RDCH_NEW, bytes, 4, &length) == RDCH_IO_OK);
    assert(length == 4 && !memcmp(bytes, "data", length));
    opened = opens;
    closed = closes;
    assert(rdch_winfile_ops.size(&f, RDCH_NEW, RDCH_STORE_LIVE,
                                 &length) == RDCH_IO_OK && length == 4);
    assert(rdch_winfile_ops.read_at(&f, RDCH_NEW, RDCH_STORE_LIVE, 1,
                                    bytes, 3) == RDCH_IO_OK);
    assert(!memcmp(bytes, "ata", 3) && opens == opened && closes == closed);
    assert(rdch_winfile_ops.flush(&f, RDCH_NEW) == RDCH_IO_OK);
    assert(rdch_winfile_ops.close_new(&f) == RDCH_IO_OK);
    assert(rdch_winfile_ops.rename(&f, RDCH_NEW, RDCH_RDY) == RDCH_IO_OK);
    assert(moves == 1);
    rdch_winfile_ops.delay(&f, 100);
    assert(delay_ms == 100);
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK && closes == opens);

    win9x = 1;
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    open_error = RDCH_WIN_SHARING;
    p = rdch_winfile_ops.probe_gat(&f);
    open_error = 0;
    assert(p.sharing && rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    assert(resets == 1 && rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK);
    assert(closes == opens);
    win9x = 0;
}

static void mounted_volume(const struct rdch_winapi *api)
{
    struct rdch_winfile f;

    major = 5;
    assert(rdch_winfile_init(&f, api, "C:\\MOUNT\\HID\\RDCHID.INI", 0));
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    open_error = RDCH_WIN_SHARING;
    assert(rdch_winfile_ops.probe_gat(&f).sharing);
    open_error = 0;
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    assert(!strcmp(last_path, "\\\\?\\Volume{11111111-2222-3333-4444-555555555555}"));
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    assert(volume_queries == 1 && volume_opens == 1);
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK);
    assert(rdch_winfile_receipts.flush_slot(&f, 0));
    assert(volume_queries == 2 && volume_opens == 2);
    refuse_volume = 1;
    assert(!rdch_winfile_receipts.flush_slot(&f, 0));
    assert(volume_queries == 3 && volume_opens == 2);
    refuse_volume = 0;
    major = 4;
}

static void registry_tests(const struct rdch_winapi *api)
{
    struct rdch_reg_os os;
    struct rdch_reg_gate gate;
    struct rdch_reg_path path;
    rdch_u8 byte = 0;
    rdch_u32 size;

    assert(rdch_winreg_os(api, &os) && os.terminal_server == 1);
    assert(rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)api, &os) ==
           RDCH_REG_CURRENT);
    assert(!strcmp(mutex_name, "Global\\RdcHidCalStore") && waited == 1);
    rdch_reg_release(&gate);
    valid_mutex = 0;
    assert(rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)api, &os) ==
           RDCH_REG_UNAVAILABLE && waited == 1);
    suite_size--;
    assert(rdch_winreg_os(api, &os) && os.terminal_server == -1);
    assert(rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)api, &os) ==
           RDCH_REG_UNAVAILABLE && waited == 1);

    path.key = "\\Registry\\Machine\\Software\\RDC\\Hosted";
    path.route = RDCH_REG_HOSTED;
    path.view = RDCH_REG_DEFAULT;
    assert(rdch_winreg_ops.read((void *)api, &path, RDCH_REG_CANON,
                                &byte, 1, &size) == RDCH_REG_BAD);
    assert(!strcmp(last_path, "Software\\RDC\\Hosted"));
    assert(!strcmp(last_value, "TouchCalData"));
    value_type = RDCH_WIN_BINARY;
    assert(rdch_winreg_ops.read((void *)api, &path, RDCH_REG_CANON,
                                &byte, 1, &size) == RDCH_REG_OK);
    assert(rdch_winreg_ops.set((void *)api, &path, RDCH_REG_BACKUP,
                               &byte, 1) == RDCH_REG_OK);
    assert(!strcmp(last_value, "TouchCalBackup"));
    assert(rdch_winreg_ops.flush((void *)api, &path) == RDCH_REG_OK);
    path.key = "Software\\RDC\\Serial";
    path.route = RDCH_REG_SERIAL;
    path.view = RDCH_REG_NATIVE64;
    assert(rdch_winreg_ops.flush((void *)api, &path) == RDCH_REG_IO_ERROR);
    native64 = 1;
    assert(rdch_winreg_ops.flush((void *)api, &path) == RDCH_REG_OK);
    assert(key_access & RDCH_REG_NATIVE64);

    valid_mutex = 1;
    major = 3;
    assert(rdch_winreg_os(api, &os));
    assert(rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)api, &os) ==
           RDCH_REG_CURRENT);
    assert(!strcmp(mutex_name, "RdcHidCalStore"));
    rdch_reg_release(&gate);
    major = 4;
    win9x = 1;
    valid_mutex = 0;
    assert(rdch_winreg_os(api, &os));
    assert(rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)api, &os) ==
           RDCH_REG_CURRENT);
    assert(!strcmp(mutex_name, "RdcHidCalStore"));
    rdch_reg_release(&gate);
}

static void registry_receipts(const struct rdch_winapi *api)
{
    const struct rdch_receipt_io *ops = &rdch_winreg_receipts;
    struct rdch_winreg_receipt ctx;
    struct rdch_receipt_key key;
    struct rdch_receipt record;
    rdch_u8 buf[RDCH_RECEIPT_SIZE], claimed[RDCH_RECEIPT_SIZE], future[40];
    unsigned len;

    ctx.api = api;
    ctx.path.key = "Software\\RDC\\Installed";
    ctx.path.route = RDCH_REG_KERNEL;
    ctx.path.view = RDCH_REG_DEFAULT;
    key.generation = 1;
    key.attempt = 2;
    assert(rdch_receipt_claim(ops, &ctx, &key, buf) == RDCH_RECEIPT_OK);
    assert(rdch_receipt_result(ops, &ctx, &key, 4, 1, buf) == RDCH_RECEIPT_OK);
    assert(rdch_receipt_lookup(ops, &ctx, &key, buf, &record) ==
           RDCH_RECEIPT_RESULT);
    assert(record.outcome == 4 && record.restart_boundary == 1);
    assert(rdch_receipt_finish(ops, &ctx, &key, 1, 0, 0, buf) ==
           RDCH_RECEIPT_OK);
    assert(!receipt_length[0] && !receipt_length[1]);

    assert(rdch_receipt_claim(ops, &ctx, &key, buf) == RDCH_RECEIPT_OK);
    assert(rdch_receipt_result(ops, &ctx, &key, 4, 1, buf) == RDCH_RECEIPT_OK);
    memcpy(claimed, receipt_bytes[0], sizeof(claimed));
    memcpy(future, receipt_bytes[1], RDCH_RECEIPT_SIZE);
    memset(future + RDCH_RECEIPT_SIZE, 0xA5,
           sizeof(future) - RDCH_RECEIPT_SIZE);
    future[0] = 2;
    future[2] = sizeof(future);
    memcpy(receipt_bytes[1], future, sizeof(future));
    receipt_length[1] = sizeof(future);
    assert(rdch_receipt_finish(ops, &ctx, &key, 1, 0, 0, buf) ==
           RDCH_RECEIPT_INCOMPATIBLE);
    assert(receipt_length[0] == sizeof(claimed) &&
           !memcmp(receipt_bytes[0], claimed, sizeof(claimed)));
    assert(receipt_length[1] == sizeof(future) &&
           !memcmp(receipt_bytes[1], future, sizeof(future)));
    assert(ops->read_slot(&ctx, 1, buf, &len) == RDCH_RECEIPT_PRESENT);
    assert(len == sizeof(future) && !memcmp(buf, future, sizeof(buf)));

    receipt_length[1] = sizeof(receipt_bytes[1]) - 1;
    assert(ops->read_slot(&ctx, 1, buf, &len) == RDCH_RECEIPT_PRESENT);
    assert(len == 256 && !memcmp(buf, future, sizeof(buf)));
    receipt_length[1] = sizeof(receipt_bytes[1]);
    assert(ops->read_slot(&ctx, 1, buf, &len) == RDCH_RECEIPT_UNREADABLE);
}

static void file_regressions(const struct rdch_winapi *api, const char *which)
{
    struct rdch_winfile f;
    char bytes[4];
    rdch_u32 length;
    int before = resets;

    win9x = 1;
    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI",
                            0));
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    open_error = RDCH_WIN_SHARING;
    assert(rdch_winfile_ops.probe_gat(&f).sharing);
    open_error = 0;
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    if (!which || !strcmp(which, "reader")) {
        held_reader = 1;
        assert(rdch_winfile_ops.read(&f, RDCH_INI, bytes, sizeof(bytes),
                                     &length) == RDCH_IO_MISSING);
        assert(rdch_winfile_ops.flush(&f, RDCH_INI) == RDCH_IO_OK);
        assert(rdch_winfile_ops.rename(&f, RDCH_INI, RDCH_BAK) == RDCH_IO_BUSY);
        assert(rotation_denied == 1);
        held_reader = 0;
    }
    if (!which || !strcmp(which, "mkdir")) {
        resets = 0;
        assert(rdch_winfile_ops.mkdir_batch(&f, 1, 123) == RDCH_IO_OK);
        assert(resets == 2);
        resets = short_batch = 0;
        fail_reset_at = 2;
        assert(rdch_winfile_ops.mkdir_batch(&f, 1, 123) == RDCH_IO_UNCERTAIN);
        assert(resets == 2 && f.error == RDCH_WIN_DENIED);
        fail_reset_at = 0;
    }
    if (!which || !strcmp(which, "stream")) {
        assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
        archive_fixture = archive_live = 1;
        assert(rdch_winfile_ops.size(&f, RDCH_X02, RDCH_STORE_LIVE,
                                     &length) == RDCH_IO_OK && length == 70001UL);
        assert(rdch_winfile_ops.read_at(&f, RDCH_X02, RDCH_STORE_LIVE, 65534UL,
                                        bytes, sizeof bytes) == RDCH_IO_OK);
        assert(!memcmp(bytes, "\0\0\1\1", sizeof bytes));
        oversized = 1;
        assert(rdch_winfile_ops.size(&f, RDCH_X02, RDCH_STORE_LIVE,
                                     &length) == RDCH_IO_LIMIT);
        oversized = 0;
        assert(rdch_winfile_ops.read_at(&f, RDCH_X02, RDCH_STORE_LIVE, length - 1,
                                        bytes, sizeof bytes) == RDCH_IO_ERROR);
        assert(rdch_winfile_ops.batch_status(&f, 1, 9999999UL) == RDCH_IO_MISSING);
        assert(rdch_winfile_ops.size(&f, RDCH_X02, 9999999UL,
                                     &length) == RDCH_IO_MISSING);
        resets = 0;
        assert(rdch_winfile_ops.mkdir_batch(&f, 1, 9999999UL) == RDCH_IO_OK);
        assert(resets == 2);
        assert(rdch_winfile_ops.batch_status(&f, 1, 9999999UL) == RDCH_IO_OK);
        assert(rdch_winfile_ops.move_batch(&f, RDCH_X02, 9999999UL) == RDCH_IO_OK);
        assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK && resets == 3);
        assert(rdch_winfile_ops.read_at(&f, RDCH_X02, 9999999UL, 65534UL,
                                        bytes, sizeof bytes) == RDCH_IO_OK);
        assert(!memcmp(bytes, "\0\0\1\1", sizeof bytes));
        archive_live = 1;
        assert(rdch_winfile_ops.move_batch(&f, RDCH_X02, 9999999UL) != RDCH_IO_OK);
        assert(archive_live && archive_target);
        archive_fixture = 0;
        assert(rdch_winfile_apply_result(6) == RDCH_STORE_APPLY_STALE);
        assert(rdch_winfile_apply_result(7) == RDCH_STORE_APPLY_EXPIRED);
    }
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK);
    win9x = 0;
    resets = before;
}

static void oversized_canonical(const struct rdch_winapi *api)
{
    struct rdch_winfile f;
    struct rdch_storeio store;
    char scratch[128], image[128];
    int moved = moves;

    oversized_ini = 1;
    ini_reads = 0;
    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI", 0));
    rdch_storeio_init(&store, &rdch_winfile_ops, &f, scratch, sizeof scratch,
                      image, sizeof image);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_TOO_LARGE);
    assert(!ini_reads && moves == moved);
    oversized_ini = 0;
}

static int archive_confirmed(const void *context, unsigned slot,
                             rdch_u32 offset, char *bytes, unsigned count)
{
    unsigned i;

    (void)context;
    if (slot != 2 || offset > 70001UL || count > 70001UL - offset)
        return 0;
    for (i = 0; i < count; ++i)
        bytes[i] = (char)((offset + i) >> 16);
    return 1;
}

static void archive_digest(const struct rdch_winapi *api)
{
    struct rdch_winfile f;
    struct rdch_storeio store;
    struct rdch_store_archive_plan plan = {0};
    char scratch[128], image[128], chunk[256] = {0};
    rdch_u32 offset;
    int before = resets;

    archive_fixture = archive_live = win9x = 1;
    archive_target = archive_batch = 0;
    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI", 0));
    rdch_storeio_init(&store, &rdch_winfile_ops, &f, scratch, sizeof scratch,
                      image, sizeof image);
    plan.batch = 9999999UL;
    plan.cross = 1;
    plan.confirmed_read = archive_confirmed;
    plan.source[2].present = 1;
    plan.source[2].size = 70001UL;
    plan.source[2].fnv1a = RDCH_STORE_FNV1A_INIT;
    for (offset = 0; offset < 65536UL; offset += sizeof chunk) {
        plan.source[2].crc = rdch_crc32(plan.source[2].crc, chunk, sizeof chunk);
        plan.source[2].fnv1a = rdch_store_fnv1a(plan.source[2].fnv1a,
                                               chunk, sizeof chunk);
    }
    assert(rdch_store_move_archives(&store, 0, &plan) == RDCH_STORE_UNCONFIRMED);
    assert(archive_live && !archive_target && !archive_batch);
    memset(chunk, 1, sizeof chunk);
    while (offset < plan.source[2].size) {
        rdch_u32 remaining = plan.source[2].size - offset;
        unsigned take = remaining > sizeof chunk ? sizeof chunk : (unsigned)remaining;
        plan.source[2].crc = rdch_crc32(plan.source[2].crc, chunk, take);
        plan.source[2].fnv1a = rdch_store_fnv1a(plan.source[2].fnv1a, chunk, take);
        offset += take;
    }
    assert(rdch_store_move_archives(&store, 0, &plan) == RDCH_STORE_SAVED);
    assert(!archive_live && archive_target && archive_batch && store.shared_warning);

    archive_live = 1;
    plan.resume = 1;
    plan.destination[2] = plan.source[2];
    assert(rdch_store_move_archives(&store, 0, &plan) == RDCH_STORE_UNRESOLVED);
    assert(archive_live && archive_target && store.shared_warning);
    archive_fixture = win9x = 0;
    resets = before;
}

static void redirected_archives(const struct rdch_winapi *api)
{
    struct rdch_winfile f;
    int before = mkdir_calls, moved = moves;

    major = 5;
    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI", 0));
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    open_error = RDCH_WIN_SHARING;
    assert(rdch_winfile_ops.probe_gat(&f).sharing);
    open_error = 0;
    assert(rdch_winfile_ops.barrier(&f) == RDCH_IO_OK);
    redirect_directory = "C:\\HID\\RDCHXAR";
    reparse_directory = 1;
    assert(rdch_winfile_ops.mkdir_xar(&f) != RDCH_IO_OK);
    assert(rdch_winfile_ops.rename(&f, RDCH_BAD, RDCH_X02) != RDCH_IO_OK);
    old_directory = archive_batch = 1;
    assert(rdch_winfile_ops.move_batch(&f, RDCH_X02, 9999999UL) != RDCH_IO_OK);
    archive_batch = 0;
    redirect_directory = "C:\\HID\\RDCOLD";
    assert(rdch_winfile_ops.mkdir_batch(&f, 1, 9999999UL) != RDCH_IO_OK);
    assert(rdch_winfile_ops.move_batch(&f, RDCH_X02, 9999999UL) != RDCH_IO_OK);
    reparse_directory = 0;
    redirect_directory = "C:\\HID\\RDCOLD\\X9999999";
    assert(rdch_winfile_ops.mkdir_batch(&f, 1, 9999999UL) != RDCH_IO_OK);
    assert(rdch_winfile_ops.move_batch(&f, RDCH_X02, 9999999UL) != RDCH_IO_OK);
    assert(mkdir_calls == before && moves == moved);
    redirect_directory = 0;
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK);
    major = 4;
}

static void retained_win32_gat(const struct rdch_winapi *api)
{
    struct rdch_winfile f;
    int before;

    assert(rdch_winfile_init(&f, api, "C:\\HID\\RDCHID.INI", 0));
    assert(rdch_winfile_ops.open_gat(&f) == RDCH_IO_OK);
    fail_close = 1;
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_UNCERTAIN);
    assert(f.gat);
    fail_close = 0;
    before = closes;
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK && !f.gat);
    assert(rdch_winfile_ops.close_gat(&f) == RDCH_IO_OK && closes == before + 1);
}

int main(int argc, char **argv)
{
    struct rdch_winapi api;

    memset(&api, 0, sizeof(api));
    api.open_file = file_open;
    api.close = close_handle;
    api.seek_file = seek_file;
    api.read_file = read_file;
    api.write_file = write_file;
    api.flush_file = flush;
    api.move_file = move;
    api.mkdir = mkdir_batch_fixture;
    api.attributes = attributes;
    api.reset_drive = reset;
    api.sleep = delay;
    api.version = version;
    api.native64 = native;
    api.backing_volume = backing_volume;
    if (argc > 1 && !strcmp(argv[1], "redirect")) {
        redirected_archives(&api);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "close")) {
        retained_win32_gat(&api);
        return 0;
    }
    api.open_key = key_open;
    api.query_value = query;
    api.set_value = set;
    api.delete_value = delete_value;
    api.flush_key = flush;
    api.close_key = close_handle;
    api.open_mutex = mutex_open;
    api.validate_mutex = mutex_validate;
    api.wait = wait;
    api.release = release;
    if (argc > 1 && !strcmp(argv[1], "mount")) {
        mounted_volume(&api);
        return 0;
    }
    file_regressions(&api, argc > 1 ? argv[1] : 0);
    if (argc == 1 || !strcmp(argv[1], "stream"))
        archive_digest(&api);
    if (argc > 1)
        return 0;
    file_tests(&api);
    mounted_volume(&api);
    oversized_canonical(&api);
    redirected_archives(&api);
    retained_win32_gat(&api);
    registry_tests(&api);
    registry_receipts(&api);
    puts("PASS Win32 file and registry adapters");
    return 0;
}
