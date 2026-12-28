/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "calstore.h"
#include "calsetup.h"
#include "fakestore.h"

#define ID "USB_1234_5678_I00"
#define SERIAL_ID "SER_COM1_ELO"
#define SERIAL_ROOT "Software\\RDC\\WinHid\\Serial\\Parameters"
#define INI "RDCHID.INI"

struct file_handle {
    int used;
    rdch_u32 pos;
    char path[FAKE_PATH_MAX + 1];
};

static struct file_handle handles[8];
static FakeStore medium;
static int gat, mutex, abandoned, win9x, unreadable;
static unsigned missing_key, missing_root;
static enum { CANON_FLUSH_NORMAL, CANON_FLUSH_AFTER_SET, CANON_FLUSH_BEFORE_QUERY }
    canon_flush_fault;
static const char *expected_root;
static int deny_identity, deny_authority, conflict;
static unsigned authorizations, ended, flag_seen;
static rdch_u32 live, baud;
static unsigned port_protocol = 1;
static const char *expected_key = "Software\\RDC\\WinHid\\Calibration\\" ID;
static struct cal_store a, b;
static char scratch_a[RDCH_INI_MAX], image_a[RDCH_INI_MAX];
static char scratch_b[RDCH_INI_MAX], image_b[RDCH_INI_MAX];

static const char *relative(const char *path)
{
    assert(!strncmp(path, "C:\\", 3));
    return path + 3;
}

static unsigned error(FakeResult r)
{
    if (r == FAKE_OK)
        return 0;
    if (r == FAKE_MISSING)
        return RDCH_WIN_NOT_FOUND;
    if (r == FAKE_EXISTS)
        return RDCH_WIN_EXISTS;
    return RDCH_WIN_DENIED;
}

static unsigned open_file(const char *path, rdch_u32 access, rdch_u32 share,
                          rdch_u32 disposition, void **out)
{
    const char *name = relative(path);
    unsigned i;
    rdch_u32 size;
    FakeResult result;

    (void)access;
    (void)share;
    if (!strcmp(name, "RDCHID.GAT")) {
        if (gat)
            return RDCH_WIN_SHARING;
        assert(disposition == RDCH_WIN_OPEN_ALWAYS && share == 0);
        gat = 1;
        *out = &gat;
        return 0;
    }
    if (strchr(name, '\\'))
        return RDCH_WIN_PATH_NOT_FOUND;
    if (unreadable && !strcmp(name, INI))
        return RDCH_WIN_DENIED;
    if (disposition == RDCH_WIN_CREATE_NEW)
        result = fake_create(&medium, name);
    else {
        assert(disposition == RDCH_WIN_OPEN_EXISTING);
        result = fake_size(&medium, name, &size);
    }
    if (result != FAKE_OK)
        return error(result);
    for (i = 0; i < sizeof handles / sizeof handles[0]; ++i) {
        if (!handles[i].used) {
            handles[i].used = 1;
            handles[i].pos = 0;
            strcpy(handles[i].path, name);
            *out = &handles[i];
            return 0;
        }
    }
    assert(0);
    return RDCH_WIN_DENIED;
}

static unsigned close_handle(void *handle)
{
    struct file_handle *f = handle;

    if (handle == &gat)
        gat = 0;
    else if (handle != &mutex) {
        assert(f->used);
        f->used = 0;
        return error(fake_close(&medium, f->path));
    }
    return 0;
}

static unsigned read_file(void *handle, void *bytes, rdch_u32 cap, rdch_u32 *n)
{
    struct file_handle *f = handle;
    rdch_u32 size;
    FakeResult r = fake_size(&medium, f->path, &size);

    if (r != FAKE_OK)
        return error(r);
    *n = f->pos < size ? size - f->pos : 0;
    if (*n > cap)
        *n = cap;
    if (!*n)
        return 0;
    r = fake_read(&medium, f->path, f->pos, bytes, *n);
    f->pos += *n;
    return error(r);
}

static unsigned seek_file(void *handle, int end, rdch_u32 offset, rdch_u32 *n)
{
    struct file_handle *f = handle;
    rdch_u32 base = 0;
    FakeResult r = end ? fake_size(&medium, f->path, &base) : FAKE_OK;

    f->pos = base + offset;
    if (n)
        *n = f->pos;
    return error(r);
}

static unsigned write_file(void *handle, const void *bytes, rdch_u32 n, rdch_u32 *done)
{
    struct file_handle *f = handle;
    FakeResult r = fake_write(&medium, f->path, f->pos, bytes, n);

    *done = r == FAKE_OK ? n : 0;
    f->pos += *done;
    return error(r);
}

static unsigned flush_file(void *handle)
{
    struct file_handle *f = handle;

    return error(fake_flush_data(&medium, f->path));
}

static unsigned move_file(const char *from, const char *to)
{
    return error(fake_rename(&medium, relative(from), relative(to)));
}

static unsigned delete_file(const char *name)
{
    return error(fake_delete(&medium, relative(name)));
}

static unsigned attributes(const char *path, rdch_u32 *flags)
{
    if (!strcmp(path, "C:\\") || !strcmp(path, "C:")) {
        *flags = RDCH_WIN_DIRECTORY;
        return 0;
    }
    return RDCH_WIN_NOT_FOUND;
}

static unsigned barrier(unsigned drive)
{
    assert(drive == 3);
    return error(fake_namespace(&medium));
}

static int version(int *nine, unsigned *major)
{
    *nine = win9x;
    *major = win9x ? 4 : 5;
    return 1;
}

static int native64(void)
{
    return 1;
}

static unsigned open_key(const char *key, rdch_u32 access, void **out)
{
    rdch_u32 view = expected_root && !strcmp(expected_root, SERIAL_ROOT) ?
                    RDCH_REG_NATIVE64 : 0;

    assert(mutex);
    assert((access & RDCH_REG_NATIVE64) == view);
    if (expected_root && !strcmp(key, expected_root)) {
        assert(access == (RDCH_WIN_QUERY | view));
        if (missing_root) return missing_root;
        *out = &medium;
        return 0;
    }
    assert(!strcmp(key, expected_key));
    if (missing_key) return missing_key;
    *out = &medium;
    return 0;
}

static unsigned close_key(void *key)
{
    assert(key == &medium);
    return 0;
}

static FakeValue value(const char *name)
{
    if (!strcmp(name, "TouchCalBackup"))
        return FAKE_B;
    assert(!strcmp(name, "TouchCalData"));
    return FAKE_C;
}

static unsigned query(void *key, const char *name, rdch_u32 *type, void *bytes,
                      rdch_u32 *n)
{
    FakeResult r;

    assert(key == &medium);
    if (canon_flush_fault == CANON_FLUSH_BEFORE_QUERY)
        canon_flush_fault = CANON_FLUSH_NORMAL;
    if (unreadable && value(name) == FAKE_C)
        return RDCH_WIN_DENIED;
    *type = RDCH_WIN_BINARY;
    r = fake_reg_read(&medium, value(name), bytes, *n, n);
    return r == FAKE_FULL ? RDCH_WIN_MORE_DATA : error(r);
}

static unsigned set(void *key, const char *name, rdch_u32 type,
                    const void *bytes, rdch_u32 n)
{
    FakeResult result;
    FakeValue which = value(name);

    assert(key == &medium && type == RDCH_WIN_BINARY);
    result = fake_reg_set(&medium, which, bytes, n);
    if (result == FAKE_OK && which == FAKE_C && canon_flush_fault == CANON_FLUSH_AFTER_SET)
        canon_flush_fault = CANON_FLUSH_BEFORE_QUERY;
    return error(result);
}

static unsigned flush_key(void *key)
{
    assert(key == &medium);
    if (canon_flush_fault == CANON_FLUSH_BEFORE_QUERY) {
        canon_flush_fault = CANON_FLUSH_NORMAL;
        fake_fail(&medium, FAKE_OP_REG_FLUSH, 1, FAKE_IO);
    }
    return error(fake_reg_flush(&medium));
}

static unsigned open_mutex(const char *name, int nt, void **out)
{
    assert(nt == !win9x);
    assert(!strcmp(name, win9x ? "RdcHidCalStore" : "Global\\RdcHidCalStore"));
    *out = &mutex;
    return 0;
}

static int validate(void *handle)
{
    return handle == &mutex;
}

static rdch_u32 wait_mutex(void *handle, unsigned timeout)
{
    assert(handle == &mutex && timeout == 0);
    if (mutex)
        return RDCH_WIN_WAIT_TIMEOUT;
    mutex = 1;
    if (abandoned) {
        abandoned = 0;
        return RDCH_WIN_WAIT_ABANDONED;
    }
    return 0;
}

static void release_mutex(void *handle)
{
    assert(handle == &mutex && mutex);
    mutex = 0;
}

static const struct rdch_winapi api = {
    open_file, close_handle, read_file, seek_file, write_file, flush_file,
    move_file, delete_file, 0, attributes, barrier, 0, version, native64,
    open_key, query, set, 0, flush_key, close_key,
    open_mutex, validate, wait_mutex, release_mutex, 0
};

static enum rdch_reg_auth identity(void *context, const char *binding, rdch_u32 *rev)
{
    (void)context;
    assert((!strcmp(binding, ID) || !strcmp(binding, "COM1") ||
            !strcmp(binding, SERIAL_ID)) && (mutex || gat));
    if (deny_identity) return RDCH_REG_AUTH_DENIED;
    *rev = live;
    return RDCH_REG_AUTH_OK;
}

static enum rdch_reg_auth authorize(void *context, unsigned flag,
                                    const rdch_u8 *record, rdch_u32 *token)
{
    struct rdch_cal_record decoded;

    (void)context;
    assert(mutex || gat);
    assert(rdch_cal_decode(&decoded, record, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID);
    flag_seen = flag;
    if (deny_authority) return RDCH_REG_AUTH_DENIED;
    *token = ++authorizations;
    return RDCH_REG_AUTH_OK;
}

static void end(void *context, rdch_u32 token)
{
    (void)context;
    assert(token && (mutex || gat));
    ++ended;
}

static void fixture_with_inventory(enum cal_store_kind kind, int sole_binding)
{
    struct cal_store_location loc = {
        "C:\\RDCHID.INI", "Software\\RDC\\WinHid", 0, identity, authorize, end, 0, 0, 0, 0, 0, 0
    };

    loc.sole_ini_binding = sole_binding;
    fake_init(&medium);
    assert(!gat && !mutex);
    abandoned = unreadable = 0;
    missing_key = missing_root = 0;
    expected_root = NULL;
    deny_identity = deny_authority = conflict = 0;
    live = authorizations = ended = 0;
    win9x = kind == CAL_STORE_INI;
    assert(cal_store_open(&a, ID, kind, NULL, &api, &loc, scratch_a, image_a) == CAL_STORE_OK);
    assert(cal_store_open(&b, ID, kind, NULL, &api, &loc, scratch_b, image_b) == CAL_STORE_OK);
}

static void fixture(enum cal_store_kind kind)
{
    fixture_with_inventory(kind, 0);
}

static struct rdch_cal_record record(rdch_u32 rev)
{
    struct rdch_cal_record r = {0};

    r.revision = rev;
    return r;
}

static void seed(FakeValue v, rdch_u32 rev, int bad)
{
    struct rdch_cal_record r = record(rev);
    rdch_u8 bytes[RDCH_SEAL_BYTES];

    if (bad == 2) {
        r.mode = 2;
        r.points = 4;
        r.q[0] = r.q[4] = 8192;
    }
    assert(rdch_cal_encode(bytes, sizeof bytes, &r));
    if (bad == 1)
        bytes[72] ^= 1;
    assert(fake_reg_set(&medium, v, bytes, sizeof bytes) == FAKE_OK);
}

static void ordinary(enum cal_store_kind kind)
{
    struct cal_store_snapshot base, after;
    struct rdch_cal_record r = record(0);

    fixture(kind);
    abandoned = kind != CAL_STORE_INI;
    assert(cal_store_snapshot(&a, &base, 1) == CAL_STORE_OK && !base.present);
    assert(!abandoned);
    assert(cal_store_snapshot(&b, &after, 0) == CAL_STORE_BUSY);
    assert(cal_store_release(&a) == CAL_STORE_OK);

    live = 0xffffffffUL;
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(a.token && flag_seen == 0 && a.attempted.revision == 1);
    assert(cal_store_snapshot(&b, &after, 0) == CAL_STORE_BUSY);
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_MATCHING);
    assert(cal_store_release(&a) == CAL_STORE_OK && ended == 1);
    assert(cal_store_reset(&b, &base) == CAL_STORE_STALE);
    assert(cal_store_snapshot(&b, &after, 0) == CAL_STORE_OK);
    assert(after.present && after.revision == 1);
    assert(cal_store_reset(&b, &after) == CAL_STORE_OK);
    assert(flag_seen == 1 && b.attempted.revision == 2);
    assert(cal_store_release(&b) == CAL_STORE_OK);
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_NEWER);
    assert(cal_store_release(&a) == CAL_STORE_OK);
}

static enum cal_store_outcome create_first_key(void *context, const char *key)
{
    (void)context;
    assert(mutex && authorizations == 1);
    assert(missing_key == RDCH_WIN_NOT_FOUND || missing_key == RDCH_WIN_PATH_NOT_FOUND);
    assert(!strcmp(key, expected_key));
    missing_key = 0;
    return CAL_STORE_OK;
}

static void first_9x_save(unsigned flag)
{
    struct cal_store_snapshot baseline;
    struct rdch_cal_record candidate = record(1);
    unsigned absent = flag ? RDCH_WIN_PATH_NOT_FOUND : RDCH_WIN_NOT_FOUND;

    fixture(CAL_STORE_9X);
    win9x = 1;
    missing_key = absent;
    a.location.create_binding = create_first_key;
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(!baseline.present && baseline.revision == 0 && !mutex);
    assert(missing_key == absent && !authorizations && !fake_edges(&medium));
    missing_key = RDCH_WIN_DENIED;
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_UNAVAILABLE);
    assert(!mutex && !authorizations);
    missing_key = absent;
    live = 7;
    if (flag)
        assert(cal_store_reset(&a, &baseline) == CAL_STORE_OK);
    else
        assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_OK);
    assert(flag_seen == flag);
    assert(mutex && a.token_ready && a.attempted.revision == 8);
    assert(cal_store_confirm_apply(&a));
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(!mutex && !missing_key && ended == 1);
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(baseline.present && baseline.sealed && baseline.revision == 8);
}

static enum cal_store_outcome check_first_key(void *context)
{
    (void)context;
    assert(mutex);
    return conflict ? CAL_STORE_KEY_CONFLICT : CAL_STORE_OK;
}

static void first_nt_save(enum cal_store_kind kind)
{
    static const char nt_root[] = "SYSTEM\\CurrentControlSet\\Services\\rdctouch\\Parameters";
    static const char hosted_root[] = "HKLM\\Enum\\RDC\\Touch\\Parameters";
    const char *previous_key = expected_key;
    struct cal_store_location loc;
    struct cal_store_snapshot baseline, current;
    struct rdch_cal_record candidate = record(1);
    char path[512];
    rdch_u8 backup[RDCH_SEAL_BYTES];
    rdch_u32 size;

    fixture(kind);
    loc = a.location;
    loc.registry_root = nt_root;
    loc.check_binding = check_first_key;
    loc.create_binding = create_first_key;
    expected_root = kind == CAL_STORE_HOSTED ? hosted_root : nt_root;
    sprintf(path, "%s\\Calibration\\" ID, expected_root);
    expected_key = path;
    assert(cal_store_open(&a, ID, kind, hosted_root, &api, &loc,
                          scratch_a, image_a) == CAL_STORE_OK);
    missing_key = RDCH_WIN_PATH_NOT_FOUND;
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(!baseline.present && !baseline.revision && !mutex);
    assert(missing_key == RDCH_WIN_PATH_NOT_FOUND && !authorizations);
    assert(cal_store_reset(&a, &baseline) == CAL_STORE_OK);
    assert(!a.token_ready && !a.attempted_valid);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(missing_key == RDCH_WIN_PATH_NOT_FOUND && !authorizations);

    missing_root = RDCH_WIN_NOT_FOUND;
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_UNAVAILABLE);
    assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_UNAVAILABLE);
    missing_root = 0;
    missing_key = RDCH_WIN_DENIED;
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_UNAVAILABLE);
    assert(!mutex && !authorizations && !fake_edges(&medium));

    missing_key = RDCH_WIN_NOT_FOUND;
    conflict = 1;
    assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_KEY_CONFLICT);
    conflict = 0;
    deny_identity = 1;
    assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_UNAVAILABLE);
    deny_identity = 0;
    deny_authority = 1;
    assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_UNAVAILABLE);
    deny_authority = 0;
    assert(!mutex && !authorizations && missing_key == RDCH_WIN_NOT_FOUND);
    assert(!fake_edges(&medium));

    live = 7;
    assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_OK);
    assert(mutex && a.token_ready && a.attempted.revision == 8);
    assert(cal_store_confirm_apply(&a));
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(!mutex && !missing_key && authorizations == 1 && ended == 1);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.present && current.sealed && current.revision == 8);
    assert(!memcmp(current.record, a.attempted.record, RDCH_CAL_BYTES));
    assert(fake_reg_read(&medium, FAKE_B, backup, sizeof backup, &size) == FAKE_MISSING);
    expected_key = previous_key;
    expected_root = NULL;
}

static void registry(void)
{
    struct cal_store_snapshot base, after, changed;
    struct rdch_cal_record r = record(0);

    fixture(CAL_STORE_NT);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_confirm_apply(&a));
    assert(a.held && a.token && !ended);
    seed(FAKE_B, a.attempted.revision, 0);
    assert(fake_reg_delete(&medium, FAKE_C) == FAKE_OK);
    assert(!cal_store_confirm_apply(&a));
    assert(a.held && a.token && !ended);
    assert(cal_store_release(&a) == CAL_STORE_OK && ended == 1);

    fixture(CAL_STORE_NT);
    seed(FAKE_C, 8, 1);
    seed(FAKE_B, 7, 0);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_KEEP) == CAL_STORE_DAMAGED);
    assert(!a.held && !a.token && !authorizations);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_RECOVER) ==
           CAL_STORE_RESTORED_FROM_BACKUP);
    assert(flag_seen == 3 && a.attempted.revision == 8 && base.revision == 8);
    assert(cal_store_confirm_apply(&a) && a.token);
    assert(cal_store_release(&a) == CAL_STORE_OK);

    seed(FAKE_C, 8, 1);
    seed(FAKE_B, 7, 1);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_DAMAGED);
    assert(cal_store_repair(&a, ID) == CAL_STORE_OK && a.attempted.revision == 1);
    assert(a.changed);
    assert(cal_store_release(&a) == CAL_STORE_OK);

    /* A Repair of a clean store writes nothing and says so. */
    fixture(CAL_STORE_NT);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_release(&a) == CAL_STORE_OK && !a.changed);
    assert(cal_store_repair(&a, ID) == CAL_STORE_OK && !a.changed);
    assert(cal_store_release(&a) == CAL_STORE_OK);

    fixture(CAL_STORE_NT);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    /* Two recovery passes, then the canonical flush. */
    fake_fail(&medium, FAKE_OP_REG_FLUSH, 5, FAKE_IO);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_UNCONFIRMED);
    assert(!a.held && ended == 1 && medium.working.value[FAKE_C].present &&
           !medium.durable.value[FAKE_C].present);
    assert(cal_store_snapshot(&b, &after, 0) == CAL_STORE_OK && after.revision == 1);
    assert(medium.durable.value[FAKE_C].present);
    seed(FAKE_C, 1, 2);
    assert(cal_store_snapshot(&b, &changed, CAL_SNAPSHOT_KEEP) == CAL_STORE_OK);
    assert(changed.revision == after.revision);
    assert(cal_store_reapply(&b, &after) == CAL_STORE_STALE);
    assert(!b.token && authorizations == 1);
    assert(cal_store_release(&b) == CAL_STORE_OK);
    assert(cal_store_reset(&b, &after) == CAL_STORE_STALE);
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_AMBIGUOUS);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    seed(FAKE_C, 0x80000001UL, 0);
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_AMBIGUOUS);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    unreadable = 1;
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_UNREADABLE);
    unreadable = 0;
    assert(fake_reg_delete(&medium, FAKE_C) == FAKE_OK);
    assert(cal_store_classify_readback(&a, &base) == CAL_STORE_OLD);
    assert(cal_store_release(&a) == CAL_STORE_OK);
}

static void ini(void)
{
    struct cal_store_snapshot base;
    struct rdch_cal_record r = record(0);
    char c = 'x';

    fixture(CAL_STORE_INI);
    assert(fake_create(&medium, INI) == FAKE_OK);
    assert(fake_write(&medium, INI, RDCH_INI_MAX, &c, 1) == FAKE_OK);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_TOO_LARGE);

    fixture(CAL_STORE_INI);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    /* Damage only the sealed binding's hex payload. */
    assert(fake_write(&medium, INI, 64, &c, 1) == FAKE_OK);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_KEEP) == CAL_STORE_DAMAGED);
    assert(!a.held && !a.token && authorizations == 2);
    assert(cal_store_repair(&a, ID) == CAL_STORE_RESTORED_FROM_BACKUP);
    assert(a.attempted.revision == 2 && flag_seen == 3);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK && base.revision == 2);
    assert(fake_write(&medium, INI, 8, &c, 1) == FAKE_OK);
    assert(fake_write(&medium, "RDCHID.BAK", 8, &c, 1) == FAKE_OK);
    assert(cal_store_repair(&a, ID) == CAL_STORE_DAMAGED);
}

static void journal_recovery(void)
{
    struct cal_store_snapshot base, current;
    struct rdch_cal_record r = record(0);
    rdch_u32 n;

    fixture(CAL_STORE_INI);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    fake_fail(&medium, FAKE_OP_NAMESPACE, 6, FAKE_IO);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_UNCONFIRMED);
    assert(!a.held && ended == 1);
    assert(fake_image_size(&medium.working, INI, &n) == FAKE_OK);
    assert(fake_image_size(&medium.durable, INI, &n) == FAKE_MISSING);
    assert(cal_store_snapshot(&b, &current, 0) == CAL_STORE_OK && current.revision == 1);
    assert(fake_image_size(&medium.durable, INI, &n) == FAKE_OK);

    fixture(CAL_STORE_INI);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(fake_rename(&medium, INI, "RDCHID.RDY") == FAKE_OK);
    assert(cal_store_snapshot(&b, &current, 1) == CAL_STORE_OK && current.revision == 1);
    assert(flag_seen == 4 && b.token);
    assert(cal_store_release(&b) == CAL_STORE_OK);

    fixture_with_inventory(CAL_STORE_INI, 1);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK);
    assert(cal_store_commit(&a, &r, &base) == CAL_STORE_OK);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(fake_rename(&medium, INI, "RDCHID.BAK") == FAKE_OK);
    assert(cal_store_snapshot(&b, &current, 1) == CAL_STORE_RESTORED_FROM_BACKUP);
    assert(current.revision == 2 && flag_seen == 3);
    assert(cal_store_release(&b) == CAL_STORE_OK);
}

static int port(void *context, const struct rdch_ini *ini, struct cal_store_port *out)
{
    (void)context;
    assert(ini && gat);
    out->protocol = port_protocol;
    out->baud = baud;
    return 1;
}

static void tuple(void)
{
    static const struct cal_store_location loc = {
        "C:\\RDCHID.INI", 0, port, identity, authorize, end, 0, 0, 0, 0, 0, 0
    };
    struct cal_store_snapshot base, current;
    static const struct rdch_cal_point points[4] = {
        {8192, 8192}, {57343, 8192}, {8192, 57343}, {57343, 57343}
    };
    static const rdch_u16 bounds[4] = {0, 65535U, 0, 65535U};
    struct rdch_cal_record r, fit;
    unsigned retry, before;

    fixture(CAL_STORE_INI);
    baud = 9600;
    assert(cal_store_open(&a, "COM1", CAL_STORE_INI, NULL, &api, &loc,
                          scratch_a, image_a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK && !base.present);
    assert(cal_store_reset(&a, &base) == CAL_STORE_OK && flag_seen == 1);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK && base.present);
    assert(rdch_cal_decode(&r, base.record, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID);
    assert(r.mode == 4 && !r.points && !r.verified);
    fit = r;
    assert(rdch_cal_fit_tuple(&fit, points, points, bounds, 0, 0, &retry) ==
           RDCH_CAL_FIT_OK);
    before = authorizations;
    assert(cal_store_commit(&a, &fit, &base) != CAL_STORE_OK);
    assert(authorizations == before && !a.token);
    r.verified = baud;
    assert(cal_store_verify(&a, &r, &base) == CAL_STORE_OK && flag_seen == 2);
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &current, 0) == CAL_STORE_OK && current.revision == 2);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_KEEP) == CAL_STORE_OK);
    assert(cal_store_reapply(&a, &base) == CAL_STORE_OK && flag_seen == 4);
    assert(cal_store_confirm_apply(&a));
    assert(cal_store_release(&a) == CAL_STORE_OK);

    baud = 19200;
    assert(cal_store_reset(&a, &current) == CAL_STORE_STALE);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_KEEP) == CAL_STORE_OK);
    before = authorizations;
    assert(cal_store_reapply(&a, &current) == CAL_STORE_STALE);
    assert(cal_store_reapply(&a, &base) == CAL_STORE_UNCONFIRMED);
    assert(authorizations == before && !a.token);
    assert(cal_store_release(&a) == CAL_STORE_OK);
}

/* the ELO legacy and PenMount 6000 / 3000 ports (protocols 5 to 9) are served; 10 is not */
static void newer_protocol_ports(void)
{
    static const struct cal_store_location loc = {
        "C:\\RDCHID.INI", 0, port, identity, authorize, end, 0, 0, 0, 0, 0, 0
    };
    struct cal_store_snapshot base;
    unsigned p;

    for (p = 5; p <= 10; ++p) {
        fixture(CAL_STORE_INI);
        baud = 38400;
        port_protocol = p;
        assert(cal_store_open(&a, "COM1", CAL_STORE_INI, NULL, &api, &loc,
                              scratch_a, image_a) == CAL_STORE_OK);
        if (p < 10) {
            assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_OK && !base.present);
            assert(base.port.protocol == p && base.port.baud == 38400);
        } else {
            assert(cal_store_snapshot(&a, &base, 0) == CAL_STORE_UNCONFIRMED);
        }
        assert(cal_store_release(&a) == CAL_STORE_OK);
    }
    port_protocol = 1;
}

static int registry_port(void *context, const struct rdch_ini *ini, struct cal_store_port *out)
{
    (void)context;
    assert(!ini && mutex);
    out->protocol = 1;
    out->baud = 9600;
    return 1;
}

/* The first stream check of a serial screen is a Save, on every registry
 * route: the modern reader's own root, RDCTSER's service key on NT 3.1 to
 * 4.0 and the VxD's machine key. */
static void serial_registry(enum cal_store_kind kind)
{
    static const char tser[] = "SYSTEM\\CurrentControlSet\\Services\\rdctser\\Parameters";
    static const char tser_key[] =
        "SYSTEM\\CurrentControlSet\\Services\\rdctser\\Parameters\\Calibration\\" SERIAL_ID;
    struct cal_store_location loc = {
        0, SERIAL_ROOT, registry_port, identity, authorize, end, 0,
        0, 0, check_first_key, 0, create_first_key
    };
    struct cal_store_snapshot base, current;
    struct rdch_cal_record r = {0};

    fixture(CAL_STORE_NT);
    win9x = kind == CAL_STORE_9X;
    if (kind != CAL_STORE_SERIAL) loc.registry_root = tser;
    expected_root = loc.registry_root;
    expected_key = kind == CAL_STORE_SERIAL ? SERIAL_ROOT "\\Calibration\\" SERIAL_ID : tser_key;
    missing_key = RDCH_WIN_PATH_NOT_FOUND;
    assert(cal_store_open(&a, SERIAL_ID, kind, NULL, &api, &loc,
                          NULL, NULL) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &base, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(!base.present && base.port.protocol == 1 && base.port.baud == 9600);
    r.protocol = 1;
    r.verified = base.port.baud;
    assert(missing_key == RDCH_WIN_PATH_NOT_FOUND && !authorizations);
    /* The 9x machine root may be created; every other root must be there. */
    if (kind != CAL_STORE_9X) {
        missing_root = RDCH_WIN_NOT_FOUND;
        assert(cal_store_verify(&a, &r, &base) == CAL_STORE_UNAVAILABLE);
        missing_root = 0;
    }
    deny_authority = 1;
    assert(cal_store_verify(&a, &r, &base) == CAL_STORE_UNAVAILABLE);
    assert(missing_key == RDCH_WIN_PATH_NOT_FOUND && !authorizations);
    deny_authority = 0;
    assert(cal_store_verify(&a, &r, &base) == CAL_STORE_OK && flag_seen == 2);
    assert(!missing_key && authorizations == 1);
    assert(a.token && cal_store_confirm_apply(&a));
    assert(cal_store_release(&a) == CAL_STORE_OK);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.present && current.revision == 1);
    assert(rdch_cal_decode(&r, current.record, RDCH_CAL_BYTES, 1) == RDCH_SEAL_VALID);
    assert(r.protocol == 1 && r.verified == 9600 && !r.points);
    expected_root = NULL;
    expected_key = "Software\\RDC\\WinHid\\Calibration\\" ID;
}

static void first_hosted_95(int reset)
{
    static const char root[] = "SYSTEM\\CurrentControlSet\\Services\\Class\\Touch\\0001\\Parameters";
    const char *previous_key = expected_key;
    struct cal_store_location loc;
    struct cal_store_snapshot baseline;
    struct rdch_cal_record candidate = record(1);

    fixture(CAL_STORE_NT);
    win9x = 1;
    loc = a.location;
    loc.check_binding = check_first_key;
    loc.create_binding = create_first_key;
    expected_root = root;
    expected_key = "SYSTEM\\CurrentControlSet\\Services\\Class\\Touch\\0001\\Parameters\\Calibration\\" ID;
    assert(cal_store_open(&a, ID, CAL_STORE_HOSTED, root, &api, &loc,
                          NULL, NULL) == CAL_STORE_OK);
    missing_key = RDCH_WIN_PATH_NOT_FOUND;
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(!baseline.present && !baseline.revision);
    live = 7; /* A first Reset still has a live fit to clear. */
    /* Fail only the barrier between the canonical set and the first
       recovery query. The final barrier is a separate operation. */
    canon_flush_fault = CANON_FLUSH_AFTER_SET;
    if (reset)
        assert(cal_store_reset(&a, &baseline) == CAL_STORE_UNCONFIRMED);
    else
        assert(cal_store_commit(&a, &candidate, &baseline) == CAL_STORE_UNCONFIRMED);
    assert(!missing_key && authorizations == 1);
    assert(medium.working.value[FAKE_C].present && !medium.durable.value[FAKE_C].present);
    assert(!a.token_ready && !cal_store_confirm_apply(&a));
    fake_restart(&medium);
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(!baseline.present && !baseline.revision);
    expected_key = previous_key;
    expected_root = NULL;
}

static void hosted_path(int hosted_9x, int reset_only)
{
    static const char installed[] = "Software\\RDC\\WinHid";
    static const char supplied[] = "HKLM\\Enum\\RDC\\Touch\\Parameters";
    struct cal_store_location loc = {0};
    struct cal_store_snapshot current;
    struct rdch_cal_record r = record(0);
    rdch_u32 saved_revision;

    fixture(CAL_STORE_NT);
    win9x = hosted_9x;
    loc.identity = identity;
    loc.authorize = authorize;
    loc.end = end;
    loc.registry_root = cal_hosted_root("", !hosted_9x);
    if (hosted_9x) {
        assert(!loc.registry_root);
        assert(cal_store_open(&a, ID, CAL_STORE_HOSTED, "", &api, &loc,
                              NULL, NULL) == CAL_STORE_UNAVAILABLE);
    } else {
        assert(cal_store_open(&a, ID, CAL_STORE_HOSTED, "", &api, &loc,
                              NULL, NULL) == CAL_STORE_OK);
        expected_key =
            "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters\\Calibration\\" ID;
        assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    }
    loc.registry_root = installed;
    assert(!strcmp(cal_hosted_root(supplied, !hosted_9x), supplied));
    assert(cal_store_open(&a, ID, CAL_STORE_HOSTED, supplied, &api, &loc,
                          NULL, NULL) == CAL_STORE_OK);
    assert(a.reg_path.route == RDCH_REG_HOSTED);
    expected_key = "HKLM\\Enum\\RDC\\Touch\\Parameters\\Calibration\\" ID;
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    if (hosted_9x && !reset_only) {
        fake_fail(&medium, FAKE_OP_REG_FLUSH, 5, FAKE_IO);
        /* A matching cached seal must not authorize Apply after a failed flush. */
        assert(cal_store_commit(&a, &r, &current) == CAL_STORE_UNCONFIRMED);
        assert(medium.working.value[FAKE_C].present && !medium.durable.value[FAKE_C].present);
        assert(!a.held && !a.token && !cal_store_confirm_apply(&a));
        fake_restart(&medium);
        assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
        assert(!current.present && !current.revision);
    }
    assert(cal_store_commit(&a, &r, &current) == CAL_STORE_OK);
    assert(cal_store_confirm_apply(&a));
    saved_revision = a.attempted.revision;
    assert(cal_store_release(&a) == CAL_STORE_OK);
    if (hosted_9x) {
        assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
        assert(current.present && current.revision == saved_revision);
        canon_flush_fault = CANON_FLUSH_AFTER_SET;
        assert(cal_store_reset(&a, &current) == CAL_STORE_UNCONFIRMED);
        assert(!a.token_ready && !cal_store_confirm_apply(&a));
        assert(medium.working.value[FAKE_C].present && medium.durable.value[FAKE_C].present);
        assert(memcmp(medium.working.value[FAKE_C].bytes, medium.durable.value[FAKE_C].bytes,
                      RDCH_SEAL_BYTES));
        fake_restart(&medium);
        assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
        assert(current.present && current.revision == saved_revision);
    }
    expected_key = "Software\\RDC\\WinHid\\Calibration\\" ID;
    assert(cal_store_open(&a, ID, CAL_STORE_NT, supplied, &api, &loc,
                          NULL, NULL) == CAL_STORE_OK);
    assert(!strcmp(a.reg_path.key, "Software\\RDC\\WinHid\\Calibration\\" ID));
}

static enum cal_store_outcome key_conflict(void *context)
{
    (void)context;
    return CAL_STORE_KEY_CONFLICT;
}

static void conflicting_key(void)
{
    struct cal_store_snapshot baseline;

    fixture(CAL_STORE_NT);
    a.location.check_binding = key_conflict;
    assert(cal_store_snapshot(&a, &baseline, CAL_SNAPSHOT_RECOVER) == CAL_STORE_KEY_CONFLICT);
    assert(cal_store_repair(&a, ID) == CAL_STORE_KEY_CONFLICT);
    assert(!a.held && !authorizations);
}

struct publish_case {
    enum cal_result peer;
    enum cal_store_readback readback;
    unsigned peers_called, readback_called;
};

static enum cal_result publish_peer(void *context)
{
    struct publish_case *test = context;
    ++test->peers_called;
    return test->peer;
}

static enum cal_store_readback publish_readback(void *context)
{
    struct publish_case *test = context;
    ++test->readback_called;
    return test->readback;
}

static void publication(void)
{
    static const enum cal_result peer_results[] = {
        CAL_OK, CAL_STALE, CAL_EXPIRED, CAL_REFUSED, CAL_DEFERRED
    };
    static const enum cal_result target_results[] = { CAL_STALE, CAL_EXPIRED };
    static const char *const messages[] = {
        "Calibration was saved. Apply saved calibration to use it.",
        "Another program changed the calibration.", NULL, NULL,
        "Calibration could not be saved."
    };
    struct publish_case test = {0};
    struct cal_publication reply;
    enum cal_store_outcome outcome = CAL_STORE_OK;
    unsigned i, j;

    for (i = 0; i < sizeof peer_results / sizeof peer_results[0]; ++i) {
        test.peer = peer_results[i];
        reply = cal_publish(CAL_OK, &outcome, publish_peer, publish_readback, &test);
        assert(reply.exit_code == 0 && test.peers_called == i + 1 && !test.readback_called);
        assert(outcome == CAL_STORE_OK);
        if (i)
            assert(reply.message && !strcmp(reply.message,
                "Calibration is active on the selected screen. Some other screens did not receive the saved calibration."));
        else
            assert(!reply.message);
    }
    test.peers_called = 0;
    reply = cal_publish(CAL_DEFERRED, &outcome, publish_peer, publish_readback, &test);
    assert(reply.exit_code == 4 && !reply.message && !test.peers_called && !test.readback_called);
    for (i = 0; i < sizeof target_results / sizeof target_results[0]; ++i) {
        for (j = CAL_STORE_MATCHING; j <= CAL_STORE_OLD; ++j) {
            outcome = CAL_STORE_OK;
            test.readback = (enum cal_store_readback)j;
            test.readback_called = 0;
            reply = cal_publish(target_results[i], &outcome, publish_peer, publish_readback, &test);
            assert(reply.exit_code == 3 && test.readback_called == 1 && !test.peers_called);
            if (messages[j]) {
                assert(reply.message && !strcmp(reply.message, messages[j]));
                assert(outcome == CAL_STORE_OK);
            } else {
                assert(!reply.message && outcome == CAL_STORE_UNCONFIRMED);
            }
        }
    }
    assert(cal_unavailable_exit(0) == 5 && cal_unavailable_exit(1) == 3);
}

static void query_contract(void)
{
    struct rdch_st_row screen = {0}, pen = {0}, unrelated = {0};
    struct cal_query_row rows[] = {
        { 0, 1, CAL_QUERY_STORE_EMPTY, 1, 1, 0 },
        { 0, 1, CAL_QUERY_STORE_EMPTY, 1, 1, 0 },
        { 0, 2, CAL_QUERY_STORE_DAMAGED, 0, 1, 0 }
    };

    rows[0].status = &screen;
    rows[1].status = &pen;
    rows[2].status = &unrelated;
    screen.kind = RDCH_ST_KIND_SCREEN;
    screen.state = RDCH_ST_S_PRESENT;
    screen.fit_required = 1;
    screen.caps = RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_CAPTURE_READY;
    pen = unrelated = screen;
    pen.kind = RDCH_ST_KIND_PEN;

    assert(cal_query_result(rows, 3, 0, 1) == CAL_UNAVAILABLE_EXIT);
    assert(cal_query_result(rows, 3, 1, 0) == CAL_FAIL);
    assert(cal_query_result(rows, 3, 1, 1) == CAL_DONE);
    assert(cal_query_offer_row(rows, 3, 0));
    assert(!cal_query_offer_row(rows, 3, 1) && !cal_query_offer_row(rows, 3, 2));
    screen.caps &= ~RDCH_ST_CAP_CAPTURE_READY;
    assert(!cal_query_offer_row(rows, 3, 0) && cal_query_offer_row(rows, 3, 1));
    screen.caps |= RDCH_ST_CAP_CAPTURE_READY;
    pen.cal_valid = 1;
    assert(!cal_query_offer_row(rows, 3, 0) && !cal_query_offer_row(rows, 3, 1));
    assert(cal_query_result(rows, 3, 1, 1) == CAL_ALREADY_USABLE);
    pen.cal_valid = 0;
    rows[0].store = rows[1].store = CAL_QUERY_STORE_RESTART;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_RESTART);
    rows[0].store = rows[1].store = CAL_QUERY_STORE_APPLY;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_QUERY_APPLY_OR_RECOVER);
    rows[0].store = rows[1].store = CAL_QUERY_STORE_RECOVERY;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_QUERY_APPLY_OR_RECOVER);
    rows[0].store = rows[1].store = CAL_QUERY_STORE_DAMAGED;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_QUERY_APPLY_OR_RECOVER);
    rows[0].store = CAL_QUERY_STORE_UNKNOWN;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_FAIL);
    rows[0].store = rows[1].store = CAL_QUERY_STORE_EMPTY;
    rows[0].qualified = rows[1].qualified = 0;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_SKIP);
    rows[0].qualified = rows[1].qualified = 1;
    screen.state |= RDCH_ST_S_NATIVE;
    pen.caps |= RDCH_ST_CAP_OPTIONAL_FIT;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_SKIP);
    screen.state = RDCH_ST_S_PRESENT;
    screen.reason = RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
    screen.caps &= ~RDCH_ST_CAP_CAPTURE_READY;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_SKIP);
    rows[0].configured_serial = 1;
    assert(cal_query_result(rows, 3, 1, 1) == CAL_DONE);
}

struct finish_receipts {
    unsigned length[2], writes;
    rdch_u8 bytes[2][RDCH_RECEIPT_SIZE];
};

static enum rdch_receipt_read finish_read(void *context, unsigned slot,
    rdch_u8 *bytes, unsigned *length)
{
    struct finish_receipts *f = context;

    *length = f->length[slot];
    if (!*length)
        return RDCH_RECEIPT_MISSING;
    memcpy(bytes, f->bytes[slot], *length);
    return RDCH_RECEIPT_PRESENT;
}

static int finish_write(void *context, unsigned slot, const rdch_u8 *bytes, unsigned length)
{
    struct finish_receipts *f = context;

    assert(length == RDCH_RECEIPT_SIZE);
    ++f->writes;
    f->length[slot] = length;
    memcpy(f->bytes[slot], bytes, length);
    return 1;
}

static int finish_flush(void *context, unsigned slot)
{
    (void)context;
    (void)slot;
    return 1;
}

struct setup_fixture {
    struct finish_receipts receipts;
    struct cal_finish step;
    rdch_u32 boot, permit_boot;
    unsigned locked, launches, offers, checkpoints, query, instructions;
    int fail_checkpoint, cut_fold, interrupted, delay_claim, later, launch_failure;
    enum cal_exit run_outcome;
    int lose_witness_in_query;
};

static int setup_admit(void *context)
{
    struct setup_fixture *f = context;
    if (f->locked) return 0;
    f->locked = 1;
    return 1;
}

static void setup_leave(void *context)
{
    struct setup_fixture *f = context;
    assert(f->locked);
    f->locked = 0;
}

static int setup_load(void *context, struct cal_finish *step, rdch_u32 *boot)
{
    struct setup_fixture *f = context;
    *step = f->step;
    *boot = f->boot;
    return 1;
}

static int setup_checkpoint(void *context, const struct cal_finish *step)
{
    struct setup_fixture *f = context;
    assert(f->locked);
    ++f->checkpoints;
    if (f->fail_checkpoint || (step->permit && !f->boot)) return 0;
    f->step = *step;
    if (step->permit)
        f->permit_boot = f->boot;
    if (f->cut_fold && step->stage == CAL_FINISH_RESTART) {
        f->cut_fold = 0;
        f->fail_checkpoint = 1;
        return 0;
    }
    return 1;
}

static rdch_u32 setup_query(void *context)
{
    struct setup_fixture *f = context;
    assert(f->locked);
    if (f->lose_witness_in_query)
        f->boot = 0;
    return f->query;
}

static int setup_offer(void *context)
{
    struct setup_fixture *f = context;
    assert(f->locked && f->step.stage == CAL_FINISH_OFFERED);
    ++f->offers;
    return !f->later;
}

static int finish_delete(void *context, unsigned slot)
{
    struct finish_receipts *f = context;
    f->length[slot] = 0;
    return 1;
}

static const struct rdch_receipt_io setup_receipts = {
    finish_read, finish_write, finish_flush, finish_delete
};

static int setup_launch(void *context, rdch_u32 attempt)
{
    struct setup_fixture *f = context;
    struct rdch_receipt_key key;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];

    assert(!f->locked && cal_finish_key(&f->step, f->step.generation, attempt, &key));
    ++f->launches;
    if (f->delay_claim || f->launch_failure)
        return !f->launch_failure;
    assert(rdch_receipt_claim(&setup_receipts, &f->receipts, &key, bytes) == RDCH_RECEIPT_OK);
    if (!f->interrupted)
        assert(rdch_receipt_result(&setup_receipts, &f->receipts, &key,
                                   CAL_RESTART, f->boot, bytes) == RDCH_RECEIPT_OK);
    return 1;
}

static enum cal_exit client_observe(void *context)
{
    struct setup_fixture *f = context;
    return (enum cal_exit)f->query;
}

static enum cal_exit client_run(void *context)
{
    struct setup_fixture *f = context;
    assert(f->locked && f->receipts.writes == 1);
    ++f->launches;
    return f->run_outcome;
}

static void client_apply_or_recover(void *context)
{
    struct setup_fixture *f = context;
    assert(f->locked && f->receipts.writes == 1);
    ++f->instructions;
}

static void setup_client(void)
{
    static const struct cal_setup_client_ops ops = {
        setup_admit, setup_leave, setup_load, client_observe, client_run, &setup_receipts, client_apply_or_recover
    };
    struct setup_fixture f = {0};
    struct rdch_receipt_key key = { 15, 1 };
    struct rdch_receipt receipt;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];

    f.boot = 8;
    f.run_outcome = CAL_RESTART;
    assert(cal_setup_reserve(&f.step, 15));
    f.locked = 1;
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_UNAVAILABLE_EXIT);
    assert(!f.receipts.writes && !f.launches && f.locked);
    f.locked = 0;
    assert(cal_setup_client(&ops, &f, &f.receipts, 0, 0) == CAL_DONE);
    f.query = CAL_QUERY_APPLY_OR_RECOVER;
    assert(cal_setup_client(&ops, &f, &f.receipts, 0, 0) == CAL_QUERY_APPLY_OR_RECOVER);
    f.query = CAL_DONE;
    assert(!f.receipts.writes && !f.launches && !f.locked);
    assert(cal_finish_query(&f.step, CAL_DONE) && cal_finish_issue(&f.step));
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 2) == CAL_FAIL);
    assert(!f.receipts.writes && !f.launches && !f.locked);
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_RESTART);
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_FAIL);
    assert(f.receipts.writes == 2 && f.launches == 1 && !f.locked);

    memset(&f.receipts, 0, sizeof(f.receipts));
    f.query = CAL_UNAVAILABLE_EXIT;
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_UNAVAILABLE_EXIT);
    assert(rdch_receipt_lookup(&setup_receipts, &f.receipts, &key, bytes, &receipt) == RDCH_RECEIPT_RESULT);
    assert(receipt.outcome == CAL_UNAVAILABLE_EXIT && f.launches == 1);

    memset(&f.receipts, 0, sizeof(f.receipts));
    f.query = CAL_DONE;
    f.run_outcome = CAL_UNAVAILABLE_EXIT;
    assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_FAIL);
    assert(rdch_receipt_lookup(&setup_receipts, &f.receipts, &key, bytes, &receipt) == RDCH_RECEIPT_RESULT);
    assert(receipt.outcome == CAL_FAIL && f.launches == 2);
    memset(&f.receipts, 0, sizeof(f.receipts));
    {
        static const enum cal_query_store changed[] = { CAL_QUERY_STORE_DAMAGED, CAL_QUERY_STORE_APPLY };
        struct rdch_st_row screen = {0};
        struct cal_query_row observation = {0};
        unsigned i;
        screen.fit_required = 1;
        screen.kind = RDCH_ST_KIND_SCREEN;
        screen.state = RDCH_ST_S_PRESENT;
        screen.caps = RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE;
        observation.status = &screen;
        observation.group = observation.in_scope = observation.qualified = 1;
        for (i = 0; i < sizeof(changed) / sizeof(changed[0]); ++i) {
            memset(&f.receipts, 0, sizeof(f.receipts));
            observation.store = changed[i];
            f.query = cal_query_result(&observation, 1, 1, 1);
            assert(f.query == CAL_QUERY_APPLY_OR_RECOVER);
            assert(cal_setup_client(&ops, &f, &f.receipts, 1, 1) == CAL_FAIL);
            assert(rdch_receipt_lookup(&setup_receipts, &f.receipts, &key, bytes, &receipt) == RDCH_RECEIPT_RESULT);
            assert(receipt.outcome == CAL_FAIL && f.launches == 2 && f.instructions == i + 1);
        }
    }
}

static int hidi_run_load(void *context, struct cal_finish *step, rdch_u32 *boot)
{
    struct setup_fixture *f = context;
    return setup_load(context, step, boot) && *boot && *boot == f->permit_boot;
}

static int hidi_launch(void *context, rdch_u32 attempt)
{
    static const struct cal_setup_client_ops ops = {
        setup_admit, setup_leave, hidi_run_load, client_observe, client_run, &setup_receipts, client_apply_or_recover
    };
    struct setup_fixture *f = context;
    rdch_u32 live = f->boot;

    /* The read port reports a different boot, then an absent or rejected witness. */
    ++f->boot;
    assert(cal_setup_client(&ops, f, &f->receipts, 1, attempt) == CAL_UNAVAILABLE_EXIT);
    f->boot = 0;
    assert(cal_setup_client(&ops, f, &f->receipts, 1, attempt) == CAL_UNAVAILABLE_EXIT);
    assert(!f->receipts.writes && !f->launches);
    f->boot = live;
    assert(cal_setup_client(&ops, f, &f->receipts, 1, attempt) == CAL_DONE);
    return 1;
}

static void setup_hidi_finish(void)
{
    static const struct cal_setup_ops ops = {
        setup_admit, setup_leave, setup_load, setup_checkpoint,
        setup_query, setup_offer, hidi_launch, &setup_receipts
    };
    struct setup_fixture f = {0};
    struct cal_setup_result result;

    /* NT 4.0 HIDI supplies the Setup calibration nonce without an event-log witness. */
    f.boot = 23;
    f.run_outcome = CAL_DONE;
    assert(cal_setup_reserve(&f.step, 1));
    result = cal_setup_continue(&ops, &f, &f.receipts, 1);
    assert(result.confirmed && result.outcome == CAL_DONE && f.offers == 1 && f.launches == 1);
}

static void setup_finish(void)
{
    static const struct cal_setup_ops ops = {
        setup_admit, setup_leave, setup_load, setup_checkpoint,
        setup_query, setup_offer, setup_launch, &setup_receipts
    };
    struct setup_fixture fixture = {0};
    struct setup_fixture *f = &fixture;
    struct cal_setup_result r;

    f->boot = 8;
    assert(cal_setup_reserve(&f->step, 15));
    assert(!cal_finish_first_use(&f->step));
    f->fail_checkpoint = 1;
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(!r.confirmed && !f->offers && !f->launches && !f->locked);
    f->fail_checkpoint = 0;
    f->cut_fold = 1;
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(!r.confirmed && f->step.stage == CAL_FINISH_RESTART &&
           f->receipts.length[0] && f->receipts.length[1]);
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(!r.confirmed && f->receipts.length[0] && f->receipts.length[1]);
    f->fail_checkpoint = 0;
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.restart && r.outcome == CAL_RESTART &&
           f->offers == 1 && f->launches == 1 && !f->locked);
    assert(!f->receipts.length[0] && !f->receipts.length[1]);
    assert(cal_setup_continue(&ops, f, &f->receipts, 1).restart);
    ++f->boot;
    assert(!cal_setup_continue(&ops, f, &f->receipts, 1).restart);
    assert(f->step.stage == CAL_FINISH_COMPLETE && f->launches == 1);

    memset(f, 0, sizeof(*f));
    f->boot = 8;
    f->interrupted = 1;
    assert(cal_setup_reserve(&f->step, 16));
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.outcome == CAL_FAIL && f->launches == 1);
    assert(cal_setup_continue(&ops, f, &f->receipts, 1).outcome == CAL_FAIL);
    assert(f->launches == 1);

    memset(f, 0, sizeof(*f));
    f->boot = 8;
    f->launch_failure = 1;
    assert(cal_setup_reserve(&f->step, 20));
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.notify && r.outcome == CAL_FAIL &&
           f->step.stage == CAL_FINISH_COMPLETE && !f->step.permit && f->launches == 1);

    memset(f, 0, sizeof(*f));
    f->boot = 8;
    f->delay_claim = 1;
    assert(cal_setup_reserve(&f->step, 17));
    assert(!cal_setup_continue(&ops, f, &f->receipts, 1).confirmed);
    assert(f->step.stage == CAL_FINISH_ACCEPTED && !f->step.permit &&
           f->step.last_attempt == 1);
    {
        struct rdch_receipt_key stale;
        assert(!cal_finish_key(&f->step, 17, 1, &stale));
    }
    f->delay_claim = 0;
    assert(cal_setup_continue(&ops, f, &f->receipts, 1).restart);
    assert(f->step.last_attempt == 2 && f->launches == 2 && f->offers == 1);

    memset(f, 0, sizeof(*f));
    {
        unsigned has_result;
        for (has_result = 0; has_result < 2; ++has_result) {
            struct finish_receipts saved;
            struct cal_finish accepted;
            memset(f, 0, sizeof(*f));
            f->boot = 8;
            f->interrupted = !has_result;
            assert(cal_setup_reserve(&f->step, 21));
            assert(cal_finish_query(&f->step, CAL_DONE) && cal_finish_issue(&f->step));
            setup_launch(f, f->step.permit);
            accepted = f->step;
            saved = f->receipts;
            assert(!cal_setup_continue(&ops, f, &f->receipts, 0).confirmed);
            assert(!memcmp(&accepted, &f->step, sizeof(accepted)) &&
                   !memcmp(&saved, &f->receipts, sizeof(saved)) && !f->checkpoints);
            f->boot = 0;
            r = cal_setup_continue(&ops, f, &f->receipts, 1);
            assert(r.confirmed && r.outcome == (has_result ? CAL_RESTART : CAL_FAIL));
        }
    }

    memset(f, 0, sizeof(*f));
    assert(cal_setup_reserve(&f->step, 22));
    r = cal_setup_continue(&ops, f, &f->receipts, 0);
    assert(r.confirmed && cal_finish_first_use(&f->step) && !f->offers && !f->launches);

    memset(f, 0, sizeof(*f));
    f->query = CAL_UNAVAILABLE_EXIT;
    assert(cal_setup_reserve(&f->step, 18));
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && cal_finish_first_use(&f->step) && !f->offers && !f->launches);
    assert(f->step.stage == CAL_FINISH_COMPLETE && f->step.ordinary_first_use);

    memset(f, 0, sizeof(*f));
    {
        unsigned invalidated;
        for (invalidated = 0; invalidated < 2; ++invalidated) {
            memset(f, 0, sizeof(*f));
            assert(cal_setup_reserve(&f->step, 23));
            assert(cal_finish_query(&f->step, CAL_DONE) && cal_finish_issue(&f->step));
            if (invalidated)
                assert(cal_finish_invalidate(&f->step, RDCH_RECEIPT_ABSENT));
            r = cal_setup_continue(&ops, f, &f->receipts, 1);
            assert(r.confirmed && r.outcome == CAL_SKIP && cal_finish_first_use(&f->step));
            assert(!f->step.permit && !f->launches && f->step.last_attempt == 1);
        }
    }

    memset(f, 0, sizeof(*f));
    f->boot = 8;
    f->query = CAL_UNAVAILABLE_EXIT;
    assert(cal_setup_reserve(&f->step, 24));
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(!r.confirmed && f->step.stage == CAL_FINISH_PENDING);
    f->lose_witness_in_query = 1;
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.outcome == CAL_SKIP && cal_finish_first_use(&f->step));
    assert(!f->offers && !f->launches);

    memset(f, 0, sizeof(*f));
    f->query = CAL_RESTART;
    assert(cal_setup_reserve(&f->step, 18));
    f->boot = 7;
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.restart && r.outcome == CAL_RESTART &&
           f->step.stage == CAL_FINISH_RESTART && !f->offers && !f->launches);
    assert(!cal_finish_first_use(&f->step));
    ++f->boot;
    assert(!cal_setup_continue(&ops, f, &f->receipts, 1).restart);

    memset(f, 0, sizeof(*f));
    f->boot = 8;
    f->later = 1;
    assert(cal_setup_reserve(&f->step, 19));
    r = cal_setup_continue(&ops, f, &f->receipts, 1);
    assert(r.confirmed && r.notify && r.outcome == CAL_SKIP && !f->launches &&
           f->step.stage == CAL_FINISH_COMPLETE && !f->step.ordinary_first_use);
    assert(!cal_finish_first_use(&f->step));
}

struct registry_edit_fixture {
    struct cal_setup_serial_value values[2][2];
    unsigned ensured, writes, deletes, empty, fail_backup, fail_readback;
};

static unsigned registry_side(const char *parent, const char *binding, unsigned view)
{
    assert(!strcmp(binding, "SER_COM2_MTOUCH") && view == RDCH_REG_NATIVE64);
    return !strcmp(parent, CAL_SETUP_SERIAL_RETAINED);
}

static int registry_ensure(void *ctx, const char *parent, const char *binding, unsigned view)
{
    struct registry_edit_fixture *f = ctx;
    f->ensured |= 1U << registry_side(parent, binding, view);
    return 1;
}

static int registry_snapshot(void *ctx, const char *parent, const char *binding,
                             unsigned view, struct cal_setup_serial_value out[2])
{
    struct registry_edit_fixture *f = ctx;
    unsigned side = registry_side(parent, binding, view);
    memcpy(out, f->values[side], sizeof(f->values[side]));
    if (side && f->fail_readback && f->writes)
        out[0].bytes[0] ^= 1;
    return 1;
}

static int registry_store(void *ctx, const char *parent, const char *binding, unsigned view,
                          unsigned slot, const struct cal_setup_serial_value *value)
{
    struct registry_edit_fixture *f = ctx;
    unsigned side = registry_side(parent, binding, view);
    assert(side == 1 && f->ensured & 2);
    f->values[side][slot] = *value;
    ++f->writes;
    return 1;
}

static int registry_remove(void *ctx, const char *parent, const char *binding,
                           unsigned view, unsigned slot)
{
    struct registry_edit_fixture *f = ctx;
    unsigned side = registry_side(parent, binding, view);
    assert(side == 0 && slot == (f->deletes ? 0U : 1U));
    if (slot && f->fail_backup) return 0;
    memset(&f->values[side][slot], 0, sizeof(f->values[side][slot]));
    ++f->deletes;
    return 1;
}

static int registry_remove_empty(void *ctx, const char *parent, const char *binding, unsigned view)
{
    struct registry_edit_fixture *f = ctx;
    assert(!registry_side(parent, binding, view) && f->deletes == 2);
    ++f->empty;
    return 1;
}

static void serial_registry_edit(void)
{
    static const struct cal_setup_serial_registry_ops ops = {
        registry_ensure, registry_snapshot, registry_store, registry_remove, registry_remove_empty
    };
    const char *parent = CAL_SETUP_SERIAL_CALIBRATION;
    const char *name = "SER_COM2_MTOUCH";
    struct registry_edit_fixture f = {0};

    f.values[0][0].type = f.values[0][1].type = 3;
    f.values[0][0].size = f.values[0][1].size = 1;
    f.values[0][0].bytes[0] = 17;
    f.values[0][1].bytes[0] = 23;
    assert(cal_setup_serial_edit(&ops, &f, CAL_SETUP_SERIAL_PROVISION, parent, name, 0x100));
    assert(f.ensured == 1);
    f.fail_readback = 1;
    assert(!cal_setup_serial_edit(&ops, &f, CAL_SETUP_SERIAL_RETAIN, parent, name, 0x100));
    assert(f.writes == 2 && f.ensured == 3 && !f.deletes);
    f.fail_readback = 0;
    assert(cal_setup_serial_edit(&ops, &f, CAL_SETUP_SERIAL_RETAIN, parent, name, 0x100));
    assert(f.writes == 2 && !f.deletes);
    f.fail_backup = 1;
    assert(!cal_setup_serial_edit(&ops, &f, CAL_SETUP_SERIAL_PURGE, parent, name, 0x100));
    assert(!f.deletes && !f.empty && f.values[0][0].type);
    f.fail_backup = 0;
    assert(cal_setup_serial_edit(&ops, &f, CAL_SETUP_SERIAL_PURGE, parent, name, 0x100));
    assert(f.deletes == 2 && f.empty == 1 && f.values[1][0].bytes[0] == 17);
}

struct inventory_fixture {
    unsigned owned[2][2], exists[2][2];
    struct cal_setup_serial_value values[2][2][2];
    unsigned edges, cut;
};

static const char *const inventory_names[] = { "SER_COM1_ELO", "SER_COM2_MTOUCH" };

static unsigned binding_number(const char *binding, unsigned view)
{
    assert(view == RDCH_REG_NATIVE64);
    if (!strcmp(binding, inventory_names[0]))
        return 0;
    assert(!strcmp(binding, inventory_names[1]));
    return 1;
}

static int inventory_edge(struct inventory_fixture *f)
{
    return ++f->edges != f->cut;
}

static int inventory_entry(void *ctx, unsigned side, const char *binding, unsigned view)
{
    struct inventory_fixture *f = ctx;
    return f->owned[side][binding_number(binding, view)];
}

static int inventory_mark(void *ctx, unsigned side, const char *binding, unsigned view, int present)
{
    struct inventory_fixture *f = ctx;
    f->owned[side][binding_number(binding, view)] = present;
    return inventory_edge(f);
}

static int inventory_next(void *ctx, unsigned side, unsigned view, unsigned index,
                          char *name, unsigned capacity)
{
    struct inventory_fixture *f = ctx;
    unsigned i;
    assert(view == RDCH_REG_NATIVE64);
    for (i = 0; i < 2; ++i)
        if (f->owned[side][i] && !index--) {
            assert(strlen(inventory_names[i]) < capacity);
            strcpy(name, inventory_names[i]);
            return 1;
        }
    return 0;
}

static int inventory_exists(void *ctx, const char *parent, const char *binding, unsigned view)
{
    struct inventory_fixture *f = ctx;
    return f->exists[!strcmp(parent, CAL_SETUP_SERIAL_RETAINED)][binding_number(binding, view)];
}

static int inventory_ensure(void *ctx, const char *parent, const char *binding, unsigned view)
{
    struct inventory_fixture *f = ctx;
    unsigned side = !strcmp(parent, CAL_SETUP_SERIAL_RETAINED), n = binding_number(binding, view);
    assert(f->owned[side][n]);
    f->exists[side][n] = 1;
    return inventory_edge(f);
}

static int inventory_snapshot(void *ctx, const char *parent, const char *binding, unsigned view,
                              struct cal_setup_serial_value values[2])
{
    struct inventory_fixture *f = ctx;
    unsigned side = !strcmp(parent, CAL_SETUP_SERIAL_RETAINED), n = binding_number(binding, view);
    assert(f->exists[side][n]);
    memcpy(values, f->values[side][n], sizeof(f->values[side][n]));
    return 1;
}

static int inventory_store(void *ctx, const char *parent, const char *binding, unsigned view,
                           unsigned slot, const struct cal_setup_serial_value *value)
{
    struct inventory_fixture *f = ctx;
    unsigned n = binding_number(binding, view);
    assert(!strcmp(parent, CAL_SETUP_SERIAL_RETAINED) && f->exists[1][n]);
    f->values[1][n][slot] = *value;
    return inventory_edge(f);
}

static int inventory_remove(void *ctx, const char *parent, const char *binding, unsigned view,
                            unsigned slot)
{
    struct inventory_fixture *f = ctx;
    unsigned side = !strcmp(parent, CAL_SETUP_SERIAL_RETAINED), n = binding_number(binding, view);
    if (!slot)
        assert(!f->values[side][n][1].type);
    memset(&f->values[side][n][slot], 0, sizeof(f->values[side][n][slot]));
    return inventory_edge(f);
}

static int inventory_remove_empty(void *ctx, const char *parent, const char *binding, unsigned view)
{
    struct inventory_fixture *f = ctx;
    unsigned side = !strcmp(parent, CAL_SETUP_SERIAL_RETAINED), n = binding_number(binding, view);
    assert(!f->values[side][n][0].type && !f->values[side][n][1].type);
    f->exists[side][n] = 0;
    return inventory_edge(f);
}

static void durable_serial_inventory(void)
{
    static const struct cal_setup_serial_registry_ops registry = {
        inventory_ensure, inventory_snapshot, inventory_store, inventory_remove, inventory_remove_empty
    };
    static const struct cal_setup_serial_inventory_ops ops = {
        inventory_entry, inventory_mark, inventory_next, inventory_exists, &registry
    };
    struct inventory_fixture f;
    unsigned action, cut, n, slot;
    memset(&f, 0, sizeof(f));
    f.cut = 1;
    assert(!cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 1));
    assert(f.owned[0][0] && !f.exists[0][0]);
    f.cut = 0;
    assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_RETAIN, NULL, 1));
    assert(!f.owned[1][0] && !f.exists[1][0]);
    f.exists[0][0] = -1;
    assert(!cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_RETAIN, NULL, 1));
    assert(!f.owned[1][0] && !f.exists[1][0]);

    for (action = 0; action < 3; ++action) {
        for (cut = 1; cut <= 8; ++cut) {
            memset(&f, 0, sizeof(f));
            f.cut = action == 0 ? cut : 0;
            cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 1);
            f.cut = 0;
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 1));
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM2 mtouch", 1));
            for (n = 0; n < 2; ++n)
                for (slot = 0; slot < 2; ++slot) {
                    f.values[0][n][slot].type = 3;
                    f.values[0][n][slot].size = 1;
                    f.values[0][n][slot].bytes[0] = (rdch_u8)(1 + n + slot);
                }
            f.cut = action == 1 ? f.edges + cut : 0;
            cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_RETAIN, NULL, 1);
            f.cut = 0;
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_RETAIN, NULL, 1));
            assert(!memcmp(f.values[0], f.values[1], sizeof(f.values[0])));
            f.cut = action == 2 ? f.edges + cut : 0;
            cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PURGE, "COM1 elo", 1);
            f.cut = 0;
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PURGE, "COM1 elo", 1));
            assert(!f.owned[0][0] && !f.owned[1][0] && !f.exists[0][0] && !f.exists[1][0]);
            assert(f.owned[0][1] && f.owned[1][1] && f.exists[0][1] && f.exists[1][1]);
            assert(f.values[0][1][0].bytes[0] == 2 && f.values[1][1][1].bytes[0] == 3);
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 1));
            assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PURGE, NULL, 1));
            assert(!f.owned[0][0] && !f.owned[0][1] && !f.owned[1][1]);
        }
    }
    memset(&f, 0, sizeof(f));
    f.exists[0][0] = 1;
    assert(!cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 1));
    assert(cal_setup_serial_inventory(&ops, &f, CAL_SETUP_SERIAL_PURGE, NULL, 1));
    assert(f.exists[0][0] && !f.owned[0][0] && !f.edges);
}

struct serial_scope_fixture {
    unsigned retained, purged, provisioned, view;
};

static int serial_next(void *context, const char *parent, unsigned view,
                       unsigned index, char *name, unsigned capacity)
{
    static const char *const keys[] = { "SER_COM1_ELO", "foreign", "SER_COM2_MTOUCH" };
    (void)context;
    assert(!strcmp(parent, CAL_SETUP_SERIAL_CALIBRATION) && view == 0x100);
    if (index >= sizeof(keys) / sizeof(keys[0])) return 0;
    assert(strlen(keys[index]) < capacity);
    strcpy(name, keys[index]);
    return 1;
}

static int serial_owned(void *context, const char *name)
{
    (void)context;
    return !strcmp(name, "SER_COM2_MTOUCH");
}

static int serial_edit(void *context, enum cal_setup_serial_action action,
                       const char *parent, const char *name, unsigned view)
{
    struct serial_scope_fixture *f = context;
    assert(!strcmp(parent, CAL_SETUP_SERIAL_CALIBRATION));
    assert(!strcmp(name, "SER_COM2_MTOUCH"));
    f->view = view;
    if (action == CAL_SETUP_SERIAL_PROVISION) ++f->provisioned;
    else if (action == CAL_SETUP_SERIAL_RETAIN) ++f->retained;
    else ++f->purged;
    return 1;
}

static void legacy_touch_settings(void)
{
    struct cal_setup_touch_settings legacy = { 271, 8, 0, 1, 70000, 100, 0xfffffffeUL, 0xffffffffUL };
    struct cal_setup_touch_settings config;

    {
        rdch_u8 signal[12];
        rdch_put32(signal, 9);
        rdch_put32(signal + 4, 3);
        rdch_put32(signal + 8, 1);
        assert(cal_setup_hosted_publication(9, 3, NULL, 0, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_PENDING);
        assert(cal_setup_hosted_publication(0, 3, signal, 12, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_PENDING);
        assert(cal_setup_hosted_publication(10, 3, signal, 12, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_PENDING);
        assert(cal_setup_hosted_publication(9, 4, signal, 12, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_PENDING);
        assert(cal_setup_hosted_publication(9, 3, signal, 12, RDCH_CAL_BYTES) == CAL_QUERY_STORE_PENDING);
        assert(cal_setup_hosted_publication(9, 3, signal, 12, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_RESTART);
        rdch_put32(signal + 8, 0);
        assert(cal_setup_hosted_publication(9, 3, signal, 12, RDCH_SEAL_BYTES) == CAL_QUERY_STORE_APPLY);
        assert(cal_setup_hosted_publication(9, 3, signal, 12, RDCH_CAL_BYTES) == CAL_QUERY_STORE_PENDING);
    }
    assert(cal_setup_touch_configuration(&legacy, 0, 0, &config));
    assert(config.rotation == 270 && config.swap == 1 && config.invert_x == 0 &&
           config.invert_y == 1 && config.x_min == 65535 && config.x_max == 100 &&
           config.y_min == 0 && config.y_max == 65535);
    legacy.rotation = 0x8000005bUL;
    assert(cal_setup_touch_configuration(&legacy, 0, 0, &config) && config.rotation == 270);
    legacy.rotation = 0xffffffffUL;
    assert(cal_setup_touch_configuration(&legacy, 0, 0, &config) && config.rotation == 0);
    assert(!cal_setup_touch_configuration(&legacy, 1, 0, &config));
    assert(!cal_setup_touch_configuration(&legacy, 0, 1, &config));
}

static void serial_setup(void)
{
    static const struct cal_setup_serial_ops ops = { serial_next, serial_owned, serial_edit };
    struct serial_scope_fixture f = {0};
    struct cal_store_port port;
    char name[RDCH_INI_ID_MAX + 1];

    assert(cal_setup_serial_binding("COM2 9600 mtouch", name, sizeof(name), &port));
    assert(!strcmp(name, "SER_COM2_MTOUCH") && port.protocol == 2 && port.baud == 9600);
    assert(!cal_setup_serial_binding("COM0 mtouch", name, sizeof(name), &port));
    assert(cal_setup_serial_binding("COM3 penmount3000", name, sizeof(name), &port));
    assert(!strcmp(name, "SER_COM3_PENMOUNT3000") && port.protocol == 9 && port.baud == 38400);
    assert(cal_setup_serial_binding("COM3 elo4b", name, sizeof(name), &port));
    assert(!strcmp(name, "SER_COM3_ELO4B") && port.protocol == 6 && port.baud == 9600);
    {
        /* RDCHID.VXD on 95, 98 and Me reports a serial screen on auto with
         * the stream reason; its I2C screens have none. */
        struct rdch_st_row row;

        memset(&row, 0, sizeof row);
        row.fit_required = 1;
        assert(!cal_serial_undetected(&row, 0));
        assert(cal_serial_undetected(&row, 1));
        row.reason = RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
        assert(cal_serial_undetected(&row, 0));
        row.cal_valid = 1;
        assert(!cal_serial_undetected(&row, 0) && !cal_serial_undetected(&row, 1));
        row.cal_valid = 0;
        row.fit_required = 0;
        assert(!cal_serial_undetected(&row, 1));
        /* /RESET lists an undetected serial screen, which offers no Reset. */
        row.fit_required = 1;
        row.caps = RDCH_ST_CAP_SAVE;
        row.reason = 0;
        assert(cal_listed(&row, 1, 1) && cal_listed(&row, 0, 1));
        assert(!cal_listed(&row, 1, 0));
        row.reason = RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
        assert(cal_listed(&row, 1, 0));
        row.cal_valid = 1;
        assert(!cal_listed(&row, 1, 1));
        row.caps = RDCH_ST_CAP_RESET;
        assert(cal_listed(&row, 1, 0) && !cal_listed(&row, 0, 0));
    }
    assert(cal_setup_serial_auto("COM2 auto") && cal_setup_serial_auto("COM2"));
    assert(!cal_setup_serial_binding("COM2 auto", name, sizeof(name), &port));
    assert(cal_setup_serial_port_of("COM2 auto", "SER_COM2_ELO", &port));
    assert(port.protocol == 1 && port.baud == 9600);
    assert(cal_setup_serial_port_of("COM2 19200 auto", "SER_COM2_PENMOUNT", &port));
    assert(port.protocol == 3 && port.baud == 19200);
    assert(!cal_setup_serial_port_of("COM2 auto", "SER_COM3_ELO", &port));
    assert(!cal_setup_serial_auto("COM2 9600 mtouch"));
    assert(cal_setup_serial_port_of("COM2 19200 mtouch", "SER_COM2_MTOUCH", &port));
    assert(port.protocol == 2 && port.baud == 19200);
    assert(!cal_setup_serial_port_of("COM2 mtouch", "SER_COM2_ELO", &port));
    assert(!cal_setup_serial_port_of("COM2 mtouch", "SER_COM3_MTOUCH", &port));
    assert(!cal_setup_serial_port_of("COM2 mtouch", "SER_COM2_MTOUCH_", &port));
    assert(cal_setup_serial(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM2 mtouch", 1));
    assert(cal_setup_serial(&ops, &f, CAL_SETUP_SERIAL_RETAIN, 0, 1));
    assert(cal_setup_serial(&ops, &f, CAL_SETUP_SERIAL_PURGE, 0, 1));
    assert(f.provisioned == 1 && f.retained == 1 && f.purged == 1 && f.view == 0x100);
    assert(!cal_setup_serial(&ops, &f, CAL_SETUP_SERIAL_PROVISION, "COM1 elo", 0));
}

static void finish_claim(void)
{
    static const struct rdch_receipt_io io = { finish_read, finish_write, finish_flush, 0 };
    struct finish_receipts medium = {0};
    struct cal_finish step = {0};
    struct rdch_receipt receipt;
    struct rdch_receipt_key key;
    rdch_u8 bytes[RDCH_RECEIPT_SIZE];

    step.generation = 15;
    step.stage = CAL_FINISH_PENDING;
    assert(cal_finish_query(&step, CAL_DONE));
    assert(!medium.writes);
    assert(cal_finish_issue(&step));
    assert(!cal_finish_key(&step, 14, 1, &key));
    assert(!cal_finish_key(&step, 15, 2, &key));
    assert(cal_finish_key(&step, 15, 1, &key));
    assert(rdch_receipt_claim(&io, &medium, &key, bytes) == RDCH_RECEIPT_OK);
    assert(rdch_receipt_claim(&io, &medium, &key, bytes) == RDCH_RECEIPT_CLAIMED);
    assert(medium.writes == 1);
    assert(rdch_receipt_result(&io, &medium, &key, CAL_QUERY_APPLY_OR_RECOVER, 0, bytes) ==
           RDCH_RECEIPT_REFUSED);
    assert(rdch_receipt_result(&io, &medium, &key, CAL_DONE, 0, bytes) == RDCH_RECEIPT_OK);
    assert(rdch_receipt_claim(&io, &medium, &key, bytes) == RDCH_RECEIPT_RESULT);
    --medium.length[1];
    assert(rdch_receipt_lookup(&io, &medium, &key, bytes, &receipt) == RDCH_RECEIPT_CLAIMED);
    assert(cal_finish_fold(&step, RDCH_RECEIPT_CLAIMED, &receipt));
    assert(step.stage == CAL_FINISH_COMPLETE && step.outcome == CAL_FAIL && !step.permit);
    assert(!cal_finish_key(&step, 15, 1, &key));
}

static void finish_contract(void)
{
    struct cal_finish step = {0};
    struct rdch_receipt receipt = {0};
    struct rdch_receipt_key key;
    unsigned result;

    step.generation = 21;
    step.stage = CAL_FINISH_PENDING;
    assert(!cal_finish_query(&step, CAL_UNAVAILABLE_EXIT));
    assert(step.stage == CAL_FINISH_PENDING);
    assert(cal_finish_query(&step, CAL_DONE));
    assert(step.stage == CAL_FINISH_OFFERED);
    assert(cal_finish_issue(&step));
    assert(step.stage == CAL_FINISH_ACCEPTED && step.permit == 1);
    assert(!cal_finish_issue(&step));
    assert(!cal_finish_key(&step, 20, 1, &key));
    assert(!cal_finish_key(&step, 21, 2, &key));
    assert(cal_finish_key(&step, 21, 1, &key));
    receipt.key = key;
    receipt.phase = RDCH_RECEIPT_CLAIMED;
    assert(cal_finish_fold(&step, RDCH_RECEIPT_CLAIMED, &receipt));
    assert(step.stage == CAL_FINISH_COMPLETE && step.outcome == CAL_FAIL);
    assert(!cal_finish_key(&step, 21, 1, &key));

    for (result = CAL_DONE; result <= CAL_ALREADY_USABLE; ++result) {
        step.stage = CAL_FINISH_OFFERED;
        step.last_attempt = 0;
        assert(cal_finish_issue(&step));
        receipt.phase = RDCH_RECEIPT_RESULT;
        receipt.restart_boundary = result == CAL_RESTART ? 14 : 0;
        receipt.outcome = result;
        assert(cal_finish_fold(&step, RDCH_RECEIPT_RESULT, &receipt));
        assert(!step.permit);
        assert(!cal_finish_fold(&step, RDCH_RECEIPT_RESULT, &receipt));
        if (result == CAL_UNAVAILABLE_EXIT) {
            assert(step.stage == CAL_FINISH_ACCEPTED);
            assert(cal_finish_issue(&step) && step.permit == 2);
            assert(!cal_finish_fold(&step, RDCH_RECEIPT_RESULT, &receipt));
            assert(cal_finish_invalidate(&step, RDCH_RECEIPT_ABSENT));
            assert(cal_finish_issue(&step) && step.permit == 3);
            step.permit = 0;
        } else if (result == CAL_RESTART) {
            assert(step.stage == CAL_FINISH_RESTART && step.restart_boundary == 14);
            assert(!cal_finish_resume(&step, 14));
            assert(cal_finish_resume(&step, 15));
            assert(step.stage == CAL_FINISH_COMPLETE && step.outcome == CAL_RESTART);
        } else {
            assert(step.stage == CAL_FINISH_COMPLETE);
            assert(step.outcome == (result == CAL_ALREADY_USABLE ? CAL_SKIP : result));
        }
    }
    step.stage = CAL_FINISH_OFFERED;
    assert(cal_finish_query(&step, CAL_QUERY_APPLY_OR_RECOVER));
    assert(step.stage == CAL_FINISH_COMPLETE && step.ordinary_first_use);
    assert(step.outcome == CAL_QUERY_APPLY_OR_RECOVER);
    assert(!cal_finish_issue(&step));

    step.stage = CAL_FINISH_PENDING;
    step.ordinary_first_use = 0;
    assert(!cal_finish_later(&step));
    assert(cal_finish_query(&step, CAL_DONE));
    assert(cal_finish_later(&step));
    assert(step.stage == CAL_FINISH_COMPLETE && step.outcome == CAL_SKIP);
    assert(!step.ordinary_first_use && !cal_finish_issue(&step));
}

static void migration(void)
{
    static const char legacy[] =
        "; retain this comment\r\n[RDCHID]\r\nOther=42\r\n"
        "[Calibration COM1]\r\nProtocol=elo\r\n"
        "RawXMin=0\r\nRawXMax=0\r\nRawYMin=0\r\nRawYMax=0\r\n"
        "TouchSwapXY=0\r\nTouchInvertX=0\r\nTouchInvertY=0\r\n"
        "TouchXMin=0\r\nTouchXMax=65535\r\nTouchYMin=0\r\nTouchYMax=65535\r\nVerified=9600\r\n";
    static const struct cal_store_location loc = {
        "C:\\RDCHID.INI", 0, port, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };
    struct cal_store_snapshot current;
    struct rdch_cal_record r = record(12);
    rdch_u8 bytes[RDCH_SEAL_BYTES];
    char installed[512];
    rdch_u32 length;

    fixture(CAL_STORE_NT);
    a.location.identity = 0;
    a.location.authorize = 0;
    assert(rdch_cal_encode(bytes, sizeof bytes, &r));
    assert(fake_reg_set(&medium, FAKE_C, bytes + 8, RDCH_CAL_BYTES) == FAKE_OK);
    seed(FAKE_B, 16, 0);
    assert(cal_store_migrate_offline(&a) == CAL_STORE_OK && !mutex);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.sealed && current.revision == 17);
    assert(cal_store_migrate_offline(&a) == CAL_STORE_OK && !mutex);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.sealed && current.revision == 17);
    seed(FAKE_C, 18, 1);
    assert(cal_store_migrate_offline(&a) == CAL_STORE_DAMAGED && !mutex);

    fixture(CAL_STORE_INI);
    baud = 9600;
    assert(fake_create(&medium, INI) == FAKE_OK);
    assert(fake_write(&medium, INI, 0, legacy, sizeof legacy - 1) == FAKE_OK);
    assert(cal_store_open(&a, "COM1", CAL_STORE_INI, NULL, &api, &loc,
                          scratch_a, image_a) == CAL_STORE_OK);
    assert(cal_store_migrate_offline(&a) == CAL_STORE_OK && !gat);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.present && current.sealed && current.revision == 1);
    assert(fake_size(&medium, INI, &length) == FAKE_OK && length < sizeof installed);
    assert(fake_read(&medium, INI, 0, installed, length) == FAKE_OK);
    installed[length] = 0;
    assert(strstr(installed, "; retain this comment\r\n[RDCHID]\r\nOther=42\r\n"));
    assert(strstr(installed, "TouchCalCrc="));
    assert(cal_store_migrate_offline(&a) == CAL_STORE_OK && !gat);
    assert(cal_store_snapshot(&a, &current, CAL_SNAPSHOT_RELEASE) == CAL_STORE_OK);
    assert(current.revision == 1);

    fixture(CAL_STORE_INI);
    assert(fake_create(&medium, INI) == FAKE_OK);
    assert(fake_write(&medium, INI, 0, legacy, sizeof legacy - 1) == FAKE_OK);
    length = (rdch_u32)(strstr(legacy, "Verified=9600") - legacy);
    assert(fake_write(&medium, INI, length, "Verified=oops", 13) == FAKE_OK);
    assert(cal_store_open(&a, "COM1", CAL_STORE_INI, NULL, &api, &loc,
                          scratch_a, image_a) == CAL_STORE_OK);
    assert(cal_store_migrate_offline(&a) == CAL_STORE_DAMAGED && !gat);
    assert(fake_read(&medium, INI, length, installed, 13) == FAKE_OK);
    assert(!memcmp(installed, "Verified=oops", 13));
}

static void admission_name(void)
{
    char name[35];
    win9x = 0;
    assert(rdch_win_setup_name(&api, 0x7ec, name));
    assert(!strcmp(name, "Global\\RdcHidCalSetup_000007EC"));
    win9x = 1;
    assert(rdch_win_setup_name(&api, 1, name));
    assert(!strcmp(name, "RdcHidCalSetup_00000001"));
    assert(!rdch_win_setup_name(&api, 0, name));
    win9x = 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "hosted-95")) {
        hosted_path(1, 0);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "hosted-95-reset")) {
        hosted_path(1, 1);
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "first-hosted-95-save") ||
                      !strcmp(argv[1], "first-hosted-95-reset"))) {
        first_hosted_95(!strcmp(argv[1], "first-hosted-95-reset"));
        return 0;
    }
    conflicting_key();
    publication();
    hosted_path(0, 0);
    hosted_path(1, 0);
    first_hosted_95(0);
    first_hosted_95(1);
    ordinary(CAL_STORE_NT);
    ordinary(CAL_STORE_INI);
    first_9x_save(0);
    first_9x_save(1);
    first_nt_save(CAL_STORE_NT);
    first_nt_save(CAL_STORE_HOSTED);
    registry();
    ini();
    journal_recovery();
    tuple();
    newer_protocol_ports();
    migration();
    finish_contract();
    finish_claim();
    admission_name();
    setup_hidi_finish();
    setup_finish();
    serial_registry_edit();
    durable_serial_inventory();
    setup_client();
    serial_setup();
    legacy_touch_settings();
    query_contract();
    serial_registry(CAL_STORE_SERIAL);
    serial_registry(CAL_STORE_NT);
    serial_registry(CAL_STORE_9X);
    puts("Calibration store checks passed");
    return 0;
}
