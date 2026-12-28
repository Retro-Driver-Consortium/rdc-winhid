/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host fixtures for the 9x calibration producer: the DeviceIoControl calls
 * of record 0013 over a fake registry and fake delivery owners. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "vxdcal.h"
#include "rdchctl.h"
#include "rdchbind.h"
#include "monstream.h"

static unsigned checks;
#define CHECK(c) do { ++checks; if (!(c)) { \
    fprintf(stderr, "calibration line %d: %s\n", __LINE__, #c); exit(1); \
} } while (0)

/* The machine. */
static u32 now = 1000, interrupts_disabled;
u32 irq_save(void)
{
    u32 previous = interrupts_disabled;
    interrupts_disabled = 1;
    return previous;
}
void irq_restore(u32 flags) { interrupts_disabled = flags; }
u32 plat_ms(void) { return now; }
/* twser.c takes its host's comparison. */
int tw_stricmp(const char *a, const char *b)
{
    while (*a && (*a | 0x20) == (*b | 0x20)) { ++a; ++b; }
    return *a - *b;
}

static u32 generations[VXDCAL_UNITS];
u32 hid_status_generation(unsigned index) { return generations[index]; }

/* A registry of one Calibration key. */
static struct key {
    char name[200];
    rdch_u8 data[80], backup[80];
    u32 data_len, backup_len;
} keys[4];
static unsigned nkeys, open_fails;
#define PARENT "Software\\RDC\\WinHid\\Calibration"

int tw_stricmp(const char *a, const char *b);
u32 __cdecl vmm_reg_open(u32 root, const char *sub, u32 *out)
{
    unsigned i;
    CHECK(root == 0x80000002UL && !interrupts_disabled);
    if (open_fails) return 5;
    if (!strcmp(sub, PARENT)) {
        if (!nkeys) return 2;
        *out = 100;
        return 0;
    }
    CHECK(!strncmp(sub, PARENT "\\", sizeof(PARENT)));
    for (i = 0; i < nkeys; ++i)
        /* The registry ignores case. */
        if (!tw_stricmp(sub + sizeof(PARENT), keys[i].name)) {
            *out = i + 1;
            return 0;
        }
    return 2;
}
u32 __cdecl vmm_reg_close(u32 key) { (void)key; return 0; }
u32 __cdecl vmm_reg_enum(u32 key, u32 i, char *name, u32 len)
{
    CHECK(key == 100);
    if (i >= nkeys) return 259;
    if (strlen(keys[i].name) >= len) return 234;
    strcpy(name, keys[i].name);
    return 0;
}
u32 __cdecl vmm_reg_query(u32 key, const char *name, u32 *rsv, u32 *type, void *data, u32 *len)
{
    struct key *k = &keys[key - 1];
    int backup = !strcmp(name, "TouchCalBackup");
    u32 size = backup ? k->backup_len : k->data_len;
    (void)rsv;
    CHECK(key >= 1 && key <= nkeys && !interrupts_disabled);
    if (!size) return 2;
    if (size > *len) return 234;
    memcpy(data, backup ? k->backup : k->data, size);
    *len = size;
    *type = 3;
    return 0;
}

static struct key *key_named(const char *name)
{
    unsigned i;
    for (i = 0; i < nkeys; ++i)
        if (!strcmp(keys[i].name, name)) return &keys[i];
    CHECK(nkeys < 4);
    memset(&keys[nkeys], 0, sizeof(keys[0]));
    strcpy(keys[nkeys].name, name);
    return &keys[nkeys++];
}

/* The client's commit: the sealed record under the binding. */
static void commit(const char *binding, const rdch_u8 *record)
{
    struct key *k = key_named(binding);
    CHECK(rdch_seal_encode(k->data, record));
    k->data_len = RDCH_SEAL_BYTES;
}

/* The delivery owner. */
static unsigned releases, fits;
static struct rdch_cal_record fitted;
static int reject_fit;
static void release(void *ctx) { (void)ctx; ++releases; }
static int fit(void *ctx, const struct rdch_cal_record *record)
{
    (void)ctx;
    if (reject_fit) return 0;
    fitted = *record;
    ++fits;
    return 1;
}
static unsigned fences;
static int fence_waits;
static int fence(void *ctx) { (void)ctx; ++fences; return fence_waits; }
static const struct vxdcal_ops ops = {release, fit, fence};

static void start_unit(unsigned index, const char *binding, unsigned protocol,
                       rdch_u32 baud, int serial, int rebind)
{
    struct vxdcal_start s = {0};
    s.kinds = 1U << RDCH_ST_KIND_SCREEN;
    s.binding = binding;
    s.protocol = protocol;
    s.baud = baud;
    s.required = s.serial = serial;
    s.rebind = rebind;
    s.ops = &ops;
    vxdcal_start(index, &s);
}

static int touch(unsigned index, unsigned x, unsigned y, int down)
{
    struct tw_frame f;
    memset(&f, 0, sizeof(f));
    f.app = TW_APP_TOUCHSCREEN;
    if (down) {
        f.n = 1;
        f.c[0].flags = TW_CF_TIP | TW_CF_RANGE;
        f.c[0].x = (tw_u16)x;
        f.c[0].y = (tw_u16)y;
    }
    return vxdcal_frame(index, &f);
}

/* The wire. */
static rdch_u8 reply[485];
static u32 reply_len;

static u32 call(u32 code, unsigned index, unsigned flags, u32 token,
                const rdch_u8 *payload, unsigned payload_len)
{
    rdch_u8 in[88];
    memset(in, 0, sizeof(in));
    rdch_put16(in, 1);
    rdch_put16(in + 2, (rdch_u16)payload_len);
    rdch_put32(in + 4, index + 1);
    rdch_put32(in + 8, generations[index]);
    rdch_put16(in + 12, RDCH_ST_KIND_SCREEN);
    rdch_put16(in + 14, (rdch_u16)flags);
    rdch_put32(in + 16, token);
    if (payload_len) memcpy(in + 24, payload, payload_len);
    memset(reply, 0xee, sizeof(reply));
    reply_len = 0;
    return vxdcal_ioctl(code, in, 24 + payload_len, reply, sizeof(reply), &reply_len);
}
#define RESULT() ((unsigned)rdch_get16(reply + 20))
/* The header echoes the request's token; Save returns the write token. */
#define TOKEN() rdch_get32(reply + 16)

static struct rdch_st_row status(unsigned index)
{
    struct rdch_st_row row;
    memset(&row, 0, sizeof(row));
    row.id = index + 1;
    row.kind = RDCH_ST_KIND_SCREEN;
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING;
    vxdcal_status(index, &row);
    return row;
}

static void make_record(rdch_u8 *bytes, unsigned mode, rdch_u32 revision,
                        unsigned protocol, rdch_u32 verified)
{
    struct rdch_cal_record r;
    memset(&r, 0, sizeof(r));
    r.mode = (rdch_u16)mode;
    r.revision = revision;
    r.protocol = (rdch_u16)protocol;
    r.verified = verified;
    r.rotation = (rdch_u16)(mode == 2 ? RDCH_CAL_UNBOUND : 0);
    if (mode == 2) {
        r.points = 4;
        r.q[0] = 4096;
        r.q[4] = 8192;
    }
    CHECK(rdch_cal_encode(bytes, RDCH_CAL_BYTES, &r));
}

static void reset_world(void)
{
    unsigned i;
    for (i = 0; i < VXDCAL_UNITS; ++i) {
        vxdcal_stop(i);
        generations[i] = 1;
    }
    nkeys = releases = fits = 0;
    reject_fit = open_fails = 0;
    memset(&fitted, 0, sizeof(fitted));
}

static const char screen[] = "I2C_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1";

/* Capture, save, apply, restart and reset of a screen with an optional fit. */
static void optional_fit(void)
{
    rdch_u8 record[RDCH_CAL_BYTES];
    struct rdch_st_row row;
    u32 lease, write;

    reset_world();
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(vxdcal_delivers(0) && !fits);
    row = status(0);
    CHECK(!row.fit_required && !row.cal_valid && (row.state & RDCH_ST_S_ENABLED));
    CHECK(row.caps == (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET |
                       RDCH_ST_CAP_OPTIONAL_FIT));

    CHECK(!call(RDCHCTL_CAL_IDENTITY, 0, 0, 0, NULL, 0) && !RESULT() && reply_len == 224);
    CHECK(rdch_get16(reply + 24) == strlen(screen) && rdch_get16(reply + 26) == 2);
    CHECK(!rdch_get32(reply + 28) && !memcmp(reply + 32, screen, strlen(screen)));

    CHECK(!touch(0, 100, 100, 0));
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT() && reply_len == 40);
    lease = TOKEN();
    CHECK(lease && releases == 1 && vxdcal_capturing(0) && vxdcal_held(0));
    row = status(0);
    CHECK((row.state & RDCH_ST_S_CALIBRATING) && !(row.state & RDCH_ST_S_TOUCHING) &&
          (row.reason & RDCH_ST_R_CAPTURE));
    CHECK(touch(0, 1111, 2222, 1));
    now += 20;
    CHECK(touch(0, 0, 0, 0));
    CHECK(!call(RDCHCTL_CAL_READ, 0, 0, lease, NULL, 0) && !RESULT() && reply_len == 224);
    CHECK(rdch_get16(reply + 24) == 2);
    CHECK(rdch_get16(reply + 36) == 1111 && rdch_get16(reply + 38) == 2222);

    make_record(record, 2, 1, 0, 0);
    CHECK(!call(RDCHCTL_CAL_SAVE, 0, RDCH_CAP_SAVE_FIT, lease, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    CHECK(write && !vxdcal_capturing(0) && !fits);
    /* Apply before the client wrote the store is refused. */
    CHECK(!call(RDCHCTL_CAL_APPLY, 0, 0, write, NULL, 0) && RESULT() == RDCH_CAP_INVALID);
    CHECK(!fits);

    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    CHECK(!call(RDCHCTL_CAL_SAVE, 0, RDCH_CAP_SAVE_FIT, TOKEN(), record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(screen, record);
    CHECK(!call(RDCHCTL_CAL_APPLY, 0, 0, write, NULL, 0) && !RESULT());
    CHECK(fits == 1 && fitted.mode == 2 && fitted.revision == 1);
    row = status(0);
    CHECK(row.cal_valid);

    /* A restart loads the stored fit. */
    vxdcal_stop(0);
    ++generations[0];
    fits = 0;
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(fits == 1 && fitted.revision == 1 && status(0).cal_valid);
    CHECK(!call(RDCHCTL_CAL_IDENTITY, 0, 0, 0, NULL, 0) && rdch_get32(reply + 28) == 1);

    /* Reset returns to no fit. */
    make_record(record, 0, 2, 0, 0);
    CHECK(!call(RDCHCTL_CAL_SAVE, 0, RDCH_CAP_RESET, 0, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(screen, record);
    CHECK(!call(RDCHCTL_CAL_APPLY, 0, 0, write, NULL, 0) && !RESULT());
    CHECK(fitted.mode == 0 && !status(0).cal_valid && vxdcal_delivers(0));

    /* Delivery that rejects the record keeps the previous one. */
    make_record(record, 2, 3, 0, 0);
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    CHECK(!call(RDCHCTL_CAL_SAVE, 0, RDCH_CAP_SAVE_FIT, TOKEN(), record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(screen, record);
    reject_fit = 1;
    CHECK(!call(RDCHCTL_CAL_APPLY, 0, 0, write, NULL, 0) && RESULT() == RDCH_CAP_INVALID);
    CHECK(!TOKEN() && !status(0).cal_valid);

    /* A value read by an earlier call never stands in for a missing one. */
    reject_fit = 0;
    nkeys = 0;
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    CHECK(!call(RDCHCTL_CAL_SAVE, 0, RDCH_CAP_SAVE_FIT, TOKEN(), record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    fits = 0;
    CHECK(!call(RDCHCTL_CAL_APPLY, 0, 0, write, NULL, 0) && RESULT() == RDCH_CAP_INVALID);
    CHECK(!fits);
}

/* An abandoned capture gives input back on its own. */
static void abandoned(void)
{
    u32 lease;

    reset_world();
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    lease = TOKEN();
    CHECK(touch(0, 1, 1, 1));
    now += 5000;
    /* The touch still down is held to its lift, the next one delivers. */
    CHECK(touch(0, 1, 1, 1) && releases == 2);
    CHECK(touch(0, 0, 0, 0));
    CHECK(!touch(0, 1, 1, 1) && !vxdcal_capturing(0));
    CHECK(!call(RDCHCTL_CAL_READ, 0, 0, lease, NULL, 0) && RESULT() == RDCH_CAP_EXPIRED);

    /* A restarted device keeps no lease. */
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    lease = TOKEN();
    ++generations[0];
    CHECK(!call(RDCHCTL_CAL_READ, 0, 0, lease, NULL, 0) && RESULT() == RDCH_CAP_STALE);
    CHECK(!vxdcal_capturing(0));
}

static void serial_screen(void)
{
    static const char com2[] = "SER_COM2_MTOUCH";
    rdch_u8 record[RDCH_CAL_BYTES], revision[4] = {0};
    struct rdch_st_row row;
    u32 check, write, lease;

    reset_world();
    start_unit(VXDCAL_SERIAL, com2, 2, 9600, 1, 0);
    CHECK(!vxdcal_delivers(VXDCAL_SERIAL));
    row = status(VXDCAL_SERIAL);
    CHECK(row.fit_required && !row.cal_valid && !(row.state & RDCH_ST_S_ENABLED));
    CHECK(row.reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED);
    CHECK(row.caps == (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET |
                       RDCH_ST_CAP_CAPTURE_READY));

    /* Reset makes no credential. */
    make_record(record, 0, 1, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_RESET, 0, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    /* A check that saw nothing verifies nothing. */
    /* An unverified port is not captured. */
    CHECK(!call(RDCHCTL_CAL_BEGIN, VXDCAL_SERIAL, 1, 0, NULL, 0) &&
          RESULT() == RDCH_CAP_REFUSED);
    /* A cancelled check authorizes nothing. */
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 3, check, NULL, 0) && !RESULT());
    make_record(record, 0, 1, 2, 0);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() == RDCH_CAP_REFUSED);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    now += 2000;
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_NO_FRAMES);
    make_record(record, 0, 1, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);

    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    CHECK(check && reply_len == 32 && rdch_get32(reply + 24) == 2000);
    CHECK(!call(RDCHCTL_CAL_BEGIN, VXDCAL_SERIAL, 1, 0, NULL, 0) && RESULT() == RDCH_CAP_REFUSED);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    vxdcal_bad_frame(VXDCAL_SERIAL);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) && !rdch_get16(reply + 24));
    touch(VXDCAL_SERIAL, 5, 5, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_VERIFIED);

    make_record(record, 0, 1, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    /* One write per check, even when that write was given up. */
    CHECK(!call(RDCHCTL_CAL_END, VXDCAL_SERIAL, 0, write, NULL, 0) && !RESULT());
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() == RDCH_CAP_STALE);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(com2, record);
    CHECK(!call(RDCHCTL_CAL_APPLY, VXDCAL_SERIAL, 0, write, NULL, 0) && !RESULT());
    /* The check is spent, also for a later revision. */
    make_record(record, 0, 2, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() == RDCH_CAP_STALE);
    row = status(VXDCAL_SERIAL);
    CHECK(!row.cal_valid && !(row.reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED));
    CHECK(!vxdcal_delivers(VXDCAL_SERIAL));

    touch(VXDCAL_SERIAL, 0, 0, 0);
    CHECK(!call(RDCHCTL_CAL_BEGIN, VXDCAL_SERIAL, 1, 0, NULL, 0) && !RESULT());
    lease = TOKEN();
    CHECK(status(VXDCAL_SERIAL).state & RDCH_ST_S_CALIBRATING);
    now += 5000;
    /* Status only reports the expiry; it releases nothing. */
    releases = 0;
    CHECK(!(status(VXDCAL_SERIAL).state & RDCH_ST_S_CALIBRATING) && !releases);
    CHECK(!call(RDCHCTL_CAL_BEGIN, VXDCAL_SERIAL, 1, 0, NULL, 0) && !RESULT());
    lease = TOKEN();
    CHECK(touch(VXDCAL_SERIAL, 10, 20, 1));
    touch(VXDCAL_SERIAL, 0, 0, 0);
    /* A fit without the port's verified rate is refused. */
    make_record(record, 2, 2, 2, 19200);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_SAVE_FIT, lease, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    make_record(record, 2, 2, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_SAVE_FIT, lease, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(com2, record);
    CHECK(!call(RDCHCTL_CAL_APPLY, VXDCAL_SERIAL, 0, write, NULL, 0) && !RESULT());
    CHECK(vxdcal_delivers(VXDCAL_SERIAL) && status(VXDCAL_SERIAL).cal_valid);

    /* A re-applied fit made at another rate delivers nothing. */
    make_record(record, 2, 3, 2, 19200);
    commit(com2, record);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_REAPPLY, 0, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_REPAIR, 0, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    CHECK(vxdcal_delivers(VXDCAL_SERIAL) && status(VXDCAL_SERIAL).cal_valid);
    /* Nor does a Reset record carrying another rate. */
    make_record(record, 0, 3, 2, 19200);
    commit(com2, record);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_REAPPLY, 0, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_REPAIR, 0, record, 64) &&
          RESULT() == RDCH_CAP_INVALID);
    make_record(record, 2, 2, 2, 9600);
    commit(com2, record);

    /* Another rate or protocol never takes this fit. */
    fits = 0;
    start_unit(VXDCAL_SERIAL, com2, 2, 19200, 1, 0);
    CHECK(!fits && !vxdcal_delivers(VXDCAL_SERIAL));
    start_unit(VXDCAL_SERIAL, "SER_COM2_ELO", 1, 9600, 1, 0);
    CHECK(!fits && !vxdcal_delivers(VXDCAL_SERIAL));
    start_unit(VXDCAL_SERIAL, com2, 2, 9600, 1, 0);
    CHECK(fits == 1 && vxdcal_delivers(VXDCAL_SERIAL));
}

/* Controller auto: no binding and no pointer until the decoder finds it. */
static void serial_auto(void)
{
    static const char com2[] = "SER_COM2_ELO";
    rdch_u8 record[RDCH_CAL_BYTES], revision[4] = {0};
    struct rdch_st_row row;
    u32 check, write;

    reset_world();
    make_record(record, 2, 3, 1, 9600);
    commit(com2, record);
    start_unit(VXDCAL_SERIAL, NULL, 0, 9600, 1, 0);
    CHECK(!fits && !vxdcal_delivers(VXDCAL_SERIAL));
    row = status(VXDCAL_SERIAL);
    CHECK(row.caps == (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_CAPTURE_READY));
    CHECK(row.reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED);
    CHECK(!call(RDCHCTL_CAL_IDENTITY, VXDCAL_SERIAL, 0, 0, NULL, 0) &&
          RESULT() == RDCH_CAP_REFUSED);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    touch(VXDCAL_SERIAL, 5, 5, 1);
    /* Detection: the same port, now bound; the touch in progress is held. */
    start_unit(VXDCAL_SERIAL, com2, 1, 9600, 1, 1);
    CHECK(fits == 1 && vxdcal_delivers(VXDCAL_SERIAL));
    CHECK(touch(VXDCAL_SERIAL, 5, 5, 1));
    CHECK(touch(VXDCAL_SERIAL, 0, 0, 0));
    CHECK(!touch(VXDCAL_SERIAL, 5, 5, 1));
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) && !RESULT());

    /* The check that detected the controller is the one that is saved. */
    touch(VXDCAL_SERIAL, 0, 0, 0);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_VERIFIED);
    make_record(record, 0, 4, 1, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() == RDCH_CAP_STALE);
    /* A port repaired back to unverified takes a new check. */
    fences = 0;
    make_record(record, 0, 5, 1, 0);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_REPAIR, 0, record, 64) && !RESULT());
    write = rdch_get32(reply + 24);
    commit(com2, record);
    CHECK(!call(RDCHCTL_CAL_APPLY, VXDCAL_SERIAL, 0, write, NULL, 0) && !RESULT());
    rdch_put32(revision, 5);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    CHECK(fences == 1); /* queued input is not to reach the check */
    check = TOKEN();
    touch(VXDCAL_SERIAL, 0, 0, 0);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    make_record(record, 0, 6, 1, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) && !RESULT());
    rdch_put32(revision, 0);

    /* A check that waits for the port's queue takes no frame and does not run
     * out, however late the event that asks the port. */
    reset_world();
    start_unit(VXDCAL_SERIAL, com2, 2, 9600, 1, 0);
    fence_waits = 1;
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    fence_waits = 0;
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    vxdcal_bad_frame(VXDCAL_SERIAL);
    now += 5000;
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_RUNNING);
    vxdcal_fenced(VXDCAL_SERIAL);
    now += 1999;
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_RUNNING);
    touch(VXDCAL_SERIAL, 0, 0, 0);
    now += 1;
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_NO_FRAMES);

    /* With nothing saved, that check is the one that verifies the port. */
    reset_world();
    start_unit(VXDCAL_SERIAL, NULL, 0, 9600, 1, 0);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    start_unit(VXDCAL_SERIAL, com2, 1, 9600, 1, 1);
    make_record(record, 0, 1, 1, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) && !RESULT());

    /* Nor does the next one take a check that passed before the decoder
     * gave the controller up, in the same drain. */
    reset_world();
    start_unit(VXDCAL_SERIAL, NULL, 0, 9600, 1, 0);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    touch(VXDCAL_SERIAL, 5, 5, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_VERIFIED);
    vxdcal_protocol_lost(VXDCAL_SERIAL);
    start_unit(VXDCAL_SERIAL, "SER_COM2_MTOUCH", 2, 9600, 1, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          rdch_get16(reply + 24) == RDCH_STREAM_CANCELLED);
    make_record(record, 0, 4, 2, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_VERIFY, check, record, 64) &&
          RESULT() != RDCH_CAP_OK);

    /* A binding whose controller was given up takes no new check until it is
     * bound again: another controller's frames would verify it. */
    reset_world();
    make_record(record, 2, 3, 1, 9600);
    commit(com2, record);
    start_unit(VXDCAL_SERIAL, com2, 1, 9600, 1, 0);
    vxdcal_protocol_lost(VXDCAL_SERIAL);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) &&
          RESULT() == RDCH_CAP_BUSY);
    CHECK(!call(RDCHCTL_CAL_BEGIN, VXDCAL_SERIAL, 1, 0, NULL, 0) && RESULT() != RDCH_CAP_OK);
    start_unit(VXDCAL_SERIAL, "SER_COM2_MTOUCH", 2, 9600, 1, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());

    /* Another controller on the port takes nothing from a check. */
    reset_world();
    start_unit(VXDCAL_SERIAL, NULL, 0, 9600, 1, 0);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 1, 0, revision, 4) && !RESULT());
    check = TOKEN();
    start_unit(VXDCAL_SERIAL, com2, 1, 9600, 1, 1);
    start_unit(VXDCAL_SERIAL, "SER_COM2_MTOUCH", 2, 9600, 1, 1);
    CHECK(!call(RDCHCTL_CAL_STREAM, VXDCAL_SERIAL, 2, check, NULL, 0) &&
          RESULT() == RDCH_CAP_STALE);
}

/* Only the diverted collection's activity is withheld. */
static void activity(void)
{
    struct rdch_st_row row;

    reset_world();
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(!call(RDCHCTL_CAL_BEGIN, 0, 1, 0, NULL, 0) && !RESULT());
    CHECK(!(status(0).state & RDCH_ST_S_TOUCHING));
    memset(&row, 0, sizeof(row));
    row.kind = RDCH_ST_KIND_PEN;
    row.state = RDCH_ST_S_PRESENT | RDCH_ST_S_PEN_IN_RANGE;
    vxdcal_status(0, &row);
    CHECK((row.state & RDCH_ST_S_PEN_IN_RANGE) && !(row.state & RDCH_ST_S_CALIBRATING));
}

static void store_reading(void)
{
    rdch_u8 record[RDCH_CAL_BYTES];
    struct key *k;

    /* A damaged canonical value falls back to the backup. */
    reset_world();
    make_record(record, 2, 5, 0, 0);
    k = key_named(screen);
    memset(k->data, 1, 76);
    k->data_len = 76;
    CHECK(rdch_seal_encode(k->backup, record));
    k->backup_len = RDCH_SEAL_BYTES;
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(fits == 1 && fitted.revision == 5);

    /* A key that differs only in case is never read. */
    reset_world();
    make_record(record, 2, 5, 0, 0);
    k = key_named("I2c_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1");
    CHECK(rdch_seal_encode(k->data, record));
    k->data_len = RDCH_SEAL_BYTES;
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(!fits && vxdcal_delivers(0));

    /* A port never verified keeps its saved revision across a restart. */
    reset_world();
    make_record(record, 0, 7, 1, 0);
    commit("SER_COM2_ELO", record);
    start_unit(VXDCAL_SERIAL, "SER_COM2_ELO", 1, 9600, 1, 0);
    CHECK(!call(RDCHCTL_CAL_IDENTITY, VXDCAL_SERIAL, 0, 0, NULL, 0) &&
          rdch_get32(reply + 28) == 7 && !vxdcal_delivers(VXDCAL_SERIAL));

    /* Reset keeps the credential of the committed record after an
     * interrupted Apply. */
    make_record(record, 0, 8, 1, 9600);
    commit("SER_COM2_ELO", record);
    make_record(record, 0, 9, 1, 9600);
    CHECK(!call(RDCHCTL_CAL_SAVE, VXDCAL_SERIAL, RDCH_CAP_RESET, 0, record, 64) && !RESULT());

    /* An unreadable store leaves a required route without delivery. */
    reset_world();
    open_fails = 1;
    start_unit(VXDCAL_SERIAL, "SER_COM2_ELO", 1, 9600, 1, 0);
    CHECK(!fits && !vxdcal_delivers(VXDCAL_SERIAL));
}

static void transport(void)
{
    rdch_u8 in[24] = {0}, out[40];
    u32 written = 9;

    reset_world();
    start_unit(0, screen, 0, 0, 0, 0);
    CHECK(vxdcal_ioctl(RDCHCTL_CAL_BEGIN, in, 23, out, sizeof(out), &written) == 87 && !written);
    CHECK(vxdcal_ioctl(RDCHCTL_CAL_BEGIN, NULL, 24, out, sizeof(out), &written) == 87);
    CHECK(vxdcal_ioctl(0x8d42a074UL, in, 24, out, sizeof(out), &written) == 50);
    rdch_put16(in, 1);
    rdch_put32(in + 4, 1);
    rdch_put32(in + 8, 1);
    rdch_put16(in + 12, RDCH_ST_KIND_SCREEN);
    rdch_put16(in + 14, 1);
    CHECK(vxdcal_ioctl(RDCHCTL_CAL_BEGIN, in, 24, out, 39, &written) == 122);
    CHECK(!vxdcal_capturing(0));
    /* An absent owner is stale. */
    rdch_put32(in + 4, 3);
    CHECK(!vxdcal_ioctl(RDCHCTL_CAL_BEGIN, in, 24, out, sizeof(out), &written));
    CHECK(rdch_get16(out + 20) == RDCH_CAP_STALE && written == 24);
}

int main(void)
{
    optional_fit();
    abandoned();
    serial_screen();
    serial_auto();
    activity();
    store_reading();
    transport();
    printf("tvxdcal: PASS (%u checks)\n", checks);
    return 0;
}
