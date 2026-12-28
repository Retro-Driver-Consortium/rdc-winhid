/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../recover.h"
#include "fakestore.h"
#include "inifmt.h"

static unsigned long hits[22];
static unsigned executed[22];
static unsigned new_cleanup_variants;
static void model_case(const struct rdch_recover_observation *policy,
                       unsigned variant);

static void init(struct rdch_recover_observation *o)
{
    unsigned i;
    unsigned j;

    memset(o, 0, sizeof(*o));
    o->entry = o->final = RDCH_OK;
    o->terminal_checked = 1;
    o->rdy_evidence = RDCH_NO;
    o->inventory = o->bak_covers = RDCH_OK;
    o->setup_plan = o->binding_scope = RDCH_NO;
    o->candidate[0] = RDCH_DISTINCT;
    o->authorization = RDCH_OK;
    for (i = 0; i < RDCH_NAMES; ++i)
        for (j = 0; j < RDCH_NAMES; ++j)
            o->compare[i][j] = RDCH_DISTINCT;
}

static struct rdch_recover_decision decide(
    const struct rdch_recover_observation *o)
{
    struct rdch_recover_decision d;

    d = rdch_recover(o);
    assert(d.action >= RDCH_OBSERVE && d.action <= RDCH_ROLLED_BACK);
    assert(d.row <= 21);
    if (d.row)
        ++hits[d.row];
    return d;
}

static void expect(const struct rdch_recover_observation *o,
                   unsigned row, enum rdch_recover_action action)
{
    struct rdch_recover_decision d;

    d = decide(o);
    if (d.row != row || d.action != action)
        fprintf(stderr, "expected %u/%d, got %u/%d\n",
                row, action, d.row, d.action);
    assert(d.row == row && d.action == action);
}

/* Expected rows for the fixture domain: observations are conclusive and
   BAK coverage, candidate validation and authorization have succeeded. */
static void file_expected(const struct rdch_recover_observation *o, unsigned v)
{
    enum rdch_recover_class ini = o->file[RDCH_INI];
    enum rdch_recover_class rdy = o->file[RDCH_RDY];
    enum rdch_recover_class bak = o->file[RDCH_BAK];
    int bad = o->file[RDCH_BAD] != RDCH_A;
    unsigned i;

    for (i = RDCH_INI; i <= RDCH_BAD; ++i) {
        if (o->file[i] == RDCH_U) {
            expect(o, 1, RDCH_UNAVAILABLE);
            return;
        }
    }
    if (ini == RDCH_L) {
        expect(o, 1, RDCH_TOO_LARGE);
        return;
    }
    if (v & 128) {
        if (v & 256)
            expect(o, 2, RDCH_CAP);
        else if (ini == RDCH_A || rdy == RDCH_A ||
                 o->file[RDCH_NEW] != RDCH_A)
            expect(o, 2, RDCH_UNRESOLVED);
        else
            expect(o, 2, RDCH_MOVE_XAR);
        return;
    }
    if (bad && (v & 8) && (v & 64) && o->file[RDCH_NEW] == RDCH_A &&
        ((ini == RDCH_V && rdy == RDCH_A) ||
         (ini == RDCH_D &&
          (rdy != RDCH_A ? rdy != RDCH_V && (v & 16) :
           (v & 1) && (!(v & 2) || (v & 4)))) ||
         (ini == RDCH_A && rdy != RDCH_A && rdy != RDCH_V &&
          (v & 4) && (v & 16))))
        expect(o, 1, RDCH_UNAVAILABLE);
    else if ((v & 32) && ini != RDCH_A && rdy != RDCH_A)
        expect(o, 2, RDCH_UNRESOLVED);
    else if (o->file[RDCH_NEW] != RDCH_A)
        expect(o, 3, RDCH_DELETE_NEW);
    else if (ini == RDCH_V && rdy != RDCH_A)
        expect(o, 4, RDCH_DELETE_RDY);
    else if (ini == RDCH_V)
        expect(o, bad ? 5 : 6, bad ? RDCH_ARCHIVE_BAD : RDCH_CANONICAL);
    else if (ini == RDCH_D && rdy != RDCH_A)
        expect(o, 7, rdy == RDCH_V || !(v & 16) ? RDCH_DELETE_RDY :
                                bad ? RDCH_ARCHIVE_BAD : RDCH_QUARANTINE_RDY);
    else if (ini == RDCH_D) {
        if (!(v & 1) || ((v & 2) && !(v & 4)))
            expect(o, 8, RDCH_DAMAGED);
        else
            expect(o, v & 2 ? 10 : 9, bad ? RDCH_ARCHIVE_BAD :
                                    v & 2 ? RDCH_STAGE_IMAGE : RDCH_STAGE_BINDINGS);
    } else if (rdy == RDCH_V)
        expect(o, 11, RDCH_PROMOTE_RDY);
    else if (bak == RDCH_V && !bad && rdy == RDCH_A)
        expect(o, 12, v & 1 ? RDCH_STAGE_RESTORE : RDCH_DAMAGED);
    else if (rdy == RDCH_A && bak == RDCH_A && !bad)
        expect(o, 15, RDCH_ABSENT);
    else if (!(v & 4))
        expect(o, 14, RDCH_DAMAGED);
    else if (rdy != RDCH_A)
        expect(o, 13, !(v & 16) ? RDCH_DELETE_RDY :
                              bad ? RDCH_ARCHIVE_BAD : RDCH_QUARANTINE_RDY);
    else
        expect(o, 13, v & 1 ? RDCH_STAGE_IMAGE : RDCH_DAMAGED);
}

static void registry_expected(const struct rdch_recover_observation *o,
                              unsigned authorized)
{
    static const unsigned rows[4][4] = {
        {18, 19, 20, 16}, {17, 17, 17, 16},
        {20, 19, 20, 16}, {16, 16, 16, 16}
    };
    unsigned row = rows[o->file[RDCH_INI]][o->file[RDCH_BAK]];

    switch (row) {
    case 16: expect(o, row, RDCH_UNAVAILABLE); break;
    case 17: expect(o, row, RDCH_CANONICAL); break;
    case 18: expect(o, row, RDCH_ABSENT); break;
    case 19: expect(o, row, authorized ? RDCH_STAGE_RESTORE : RDCH_DAMAGED);
             break;
    default: expect(o, authorized ? 20 : 21,
                    authorized ? RDCH_STAGE_RESET : RDCH_DAMAGED);
    }
}

static void enumerate_files(int media)
{
    struct rdch_recover_observation o;
    unsigned n;
    unsigned v;
    unsigned i;
    unsigned x;
    struct rdch_recover_binding binding;

    static const struct rdch_recover_source reset_source = {0, RDCH_NAMES};

    binding.damaged = binding.affected = 1;
    for (n = 0; n < 3125; ++n) {
        for (v = 0; v < 512; ++v) {
            init(&o);
            x = n;
            for (i = RDCH_INI; i <= RDCH_BAD; ++i) {
                o.file[i] = (enum rdch_recover_class)(x % 5);
                x /= 5;
            }
            o.bindings = &binding;
            o.binding_sources = &reset_source;
            o.binding_count = 1;
            binding.authority = v & 1 ? RDCH_OK : RDCH_NO;
            o.binding_scope = binding.authority;
            o.framing = v & 2 ? RDCH_OK : RDCH_NO;
            o.setup_plan = v & 4 ? RDCH_OK : RDCH_NO;
            o.file[RDCH_B00] = v & 8 ? RDCH_D : RDCH_A;
            o.rdy_evidence = v & 16 ? RDCH_OK : RDCH_NO;
            if (v & 32)
                o.compare[RDCH_INI][RDCH_RDY] = RDCH_IDENTICAL;
            if (v & 64)
                o.compare[RDCH_BAD][RDCH_B00] = RDCH_COMPARE_FAILED;
            if (v & 128) {
                o.cross.confirmed = RDCH_OK;
                o.cross.directory = RDCH_OK;
                o.cross.count = 2;
                o.cross.first = o.cross.source[0] = RDCH_INI;
                o.cross.second = o.cross.source[1] = RDCH_RDY;
                o.cross.target[0] = RDCH_X00;
                o.cross.target[1] = RDCH_X01;
            }
            if (v & 256)
                o.file[RDCH_X00] = RDCH_D;
            if (media)
                model_case(&o, v);
            else
                file_expected(&o, v);
        }
    }
}

static void enumerate(int media)
{
    struct rdch_recover_observation o;
    struct rdch_recover_binding binding;
    unsigned n, v, i;

    enumerate_files(0);
    if (!media)
        return;
    enumerate_files(1);
    binding.damaged = binding.affected = 1;
    for (n = 0; n < 16; ++n) {
        for (v = 0; v < 2; ++v) {
            init(&o);
            o.registry = 1;
            o.file[RDCH_INI] = (enum rdch_recover_class)(n / 4);
            o.file[RDCH_BAK] = (enum rdch_recover_class)(n % 4);
            o.bindings = &binding;
            o.binding_count = 1;
            binding.authority = v ? RDCH_OK : RDCH_NO;
            o.binding_scope = binding.authority;
            registry_expected(&o, v);
            model_case(&o, v);
        }
    }
    for (i = 1; i <= 21; ++i) {
        assert(hits[i] != 0);
        assert(executed[i]);
    }
    assert(new_cleanup_variants == 3);
}

static void action_guards(void)
{
    struct rdch_recover_observation o;

    init(&o);
    o.file[RDCH_RDY] = o.file[RDCH_BAK] = RDCH_V;
    o.file[RDCH_BAD] = RDCH_D;
    o.compare[RDCH_BAK][RDCH_BAD] = RDCH_IDENTICAL;
    expect(&o, 11, RDCH_PROMOTE_RDY);
    o.file[RDCH_NEW] = o.file[RDCH_B00] = RDCH_D;
    o.compare[RDCH_BAD][RDCH_B00] = RDCH_COMPARE_FAILED;
    expect(&o, 3, RDCH_DELETE_NEW);
}

static void ordered(void)
{
    struct rdch_recover_observation o;
    struct rdch_recover_binding binding[2];
    static const struct rdch_recover_source reset_sources[2] = {
        {0, RDCH_NAMES}, {0, RDCH_NAMES}
    };

    init(&o);
    o.file[RDCH_INI] = RDCH_V;
    o.file[RDCH_NEW] = RDCH_D;
    o.file[RDCH_RDY] = RDCH_V;
    o.compare[RDCH_INI][RDCH_NEW] = RDCH_IDENTICAL;
    o.compare[RDCH_INI][RDCH_RDY] = RDCH_COMPARE_FAILED;
    expect(&o, 1, RDCH_UNAVAILABLE);
    o.compare[RDCH_INI][RDCH_RDY] = RDCH_DISTINCT;
    expect(&o, 2, RDCH_UNRESOLVED);

    init(&o);
    o.file[RDCH_INI] = RDCH_D;
    o.file[RDCH_RDY] = RDCH_D;
    o.file[RDCH_BAD] = RDCH_D;
    o.file[RDCH_B00] = RDCH_D;
    o.rdy_evidence = RDCH_OK;
    expect(&o, 7, RDCH_ARCHIVE_BAD);
    o.compare[RDCH_BAD][RDCH_B00] = RDCH_IDENTICAL;
    expect(&o, 2, RDCH_UNRESOLVED);
    o.compare[RDCH_BAD][RDCH_B00] = RDCH_DISTINCT;
    o.file[RDCH_B01] = o.file[RDCH_B02] = RDCH_D;
    expect(&o, 7, RDCH_CAP);
    o.rdy_evidence = RDCH_NO;
    expect(&o, 7, RDCH_DELETE_RDY);

    init(&o);
    o.file[RDCH_INI] = RDCH_D;
    o.framing = RDCH_NO;
    o.binding_scope = RDCH_OK;
    o.bindings = binding;
    o.binding_sources = reset_sources;
    o.binding_count = 2;
    binding[0].damaged = binding[0].affected = 1;
    binding[1].damaged = binding[1].affected = 1;
    binding[0].authority = RDCH_OK;
    binding[1].authority = RDCH_NO;
    expect(&o, 8, RDCH_DAMAGED);
    binding[1].authority = RDCH_OK;
    expect(&o, 9, RDCH_STAGE_BINDINGS);

    init(&o);
    o.file[RDCH_BAK] = RDCH_V;
    o.candidate[0] = RDCH_IDENTICAL;
    o.candidate[1] = RDCH_DISTINCT;
    expect(&o, 12, RDCH_STAGE_RESTORE);
    assert(decide(&o).arg == 2);
    o.bindings = binding;
    o.binding_count = 2;
    binding[1].authority = RDCH_NO;
    expect(&o, 12, RDCH_DAMAGED);
    o.bak_covers = RDCH_NO;
    expect(&o, 14, RDCH_DAMAGED);
    o.registry = 1;
    expect(&o, 19, RDCH_DAMAGED);

    init(&o);
    o.file[RDCH_INI] = RDCH_V;
    o.final = RDCH_ERROR;
    expect(&o, 1, RDCH_UNCONFIRMED);
    o.final = RDCH_PENDING;
    o.terminal_checked = 0;
    expect(&o, 6, RDCH_BARRIER);
    o.final = RDCH_OK;
    o.terminal_checked = 1;
    expect(&o, 6, RDCH_CANONICAL);
}


static void phase_cases(void)
{
    struct rdch_recover_observation o;
    struct rdch_recover_decision d;

    init(&o);
    o.phase = RDCH_MOVED;
    o.row = 10;
    o.result = o.match = RDCH_OK;
    o.file[RDCH_BAD] = RDCH_D;
    o.file[RDCH_BAK] = RDCH_V;
    o.file[RDCH_RDY] = RDCH_V;
    o.compare[RDCH_BAK][RDCH_BAD] = RDCH_COMPARE_FAILED;
    expect(&o, 10, RDCH_BARRIER);
    o.match = RDCH_NO;
    expect(&o, 10, RDCH_BARRIER);
    o.match = RDCH_OK;
    o.file[RDCH_BAD] = RDCH_U;
    expect(&o, 10, RDCH_BARRIER);
    o.phase = RDCH_CROSS_READY;
    expect(&o, 1, RDCH_UNAVAILABLE);
    o.file[RDCH_BAD] = RDCH_D;
    expect(&o, 10, RDCH_PROMOTE_RDY);

    init(&o);
    o.row = 12;
    o.phase = RDCH_CLOSED;
    o.result = o.match = RDCH_OK;
    expect(&o, 12, RDCH_UNCONFIRMED);
    o.file[RDCH_NEW] = RDCH_V;
    o.file[RDCH_RDY] = RDCH_V;
    expect(&o, 12, RDCH_UNCONFIRMED);
    o.file[RDCH_RDY] = RDCH_A;
    expect(&o, 12, RDCH_MARK_RDY);

    o.result = RDCH_NO;
    o.baseline_absent = 1;
    o.rollback = 1;
    d = decide(&o);
    assert(d.action == RDCH_DELETE_NEW && d.next == RDCH_ROLLBACK_SYNC);
    o.file[RDCH_NEW] = RDCH_A;
    o.result = RDCH_OK;
    o.phase = d.next;
    d = decide(&o);
    assert(d.action == RDCH_BARRIER && d.next == RDCH_ROLLBACK_CHECK);
    o.phase = d.next;
    o.final = RDCH_PENDING;
    o.terminal_checked = 0;
    d = decide(&o);
    assert(d.action == RDCH_BARRIER && d.arg == RDCH_FINAL_ABSENT);
    o.final = RDCH_OK;
    o.terminal_checked = 1;
    expect(&o, 12, RDCH_ROLLED_BACK);
    o.displaced = 1;
    expect(&o, 12, RDCH_UNCONFIRMED);

    init(&o);
    o.file[RDCH_BAK] = RDCH_V;
    o.row = 13;
    o.phase = RDCH_SYNCED;
    o.result = o.match = RDCH_OK;
    o.setup_plan = RDCH_PENDING;
    d = decide(&o);
    assert(d.row == 13 && d.action == RDCH_OBSERVE &&
           d.arg == RDCH_READ_SETUP);
    o.setup_plan = RDCH_NO;
    expect(&o, 13, RDCH_DAMAGED);
    o.setup_plan = RDCH_OK;
    expect(&o, 13, RDCH_STAGE_IMAGE);

    o.phase = RDCH_NORMAL;
    o.setup_resumed = 1;
    o.setup_plan = RDCH_NO;
    expect(&o, 13, RDCH_DAMAGED);
    o.file[RDCH_BAK] = RDCH_A;
    expect(&o, 13, RDCH_DAMAGED);

    init(&o);
    o.file[RDCH_RDY] = RDCH_V;
    o.row = 11;
    o.phase = RDCH_PROMOTED;
    o.match = RDCH_PENDING;
    o.result = RDCH_NO;
    d = decide(&o);
    assert(d.action == RDCH_OBSERVE && d.arg == RDCH_READ_MATCH);
    o.match = RDCH_OK;
    d = decide(&o);
    assert(d.action == RDCH_BARRIER && d.next == RDCH_RETRY_READY);
    o.phase = d.next;
    o.result = RDCH_OK;
    d = decide(&o);
    assert(d.action == RDCH_PROMOTE_RDY && d.next == RDCH_RETRIED);
    o.phase = d.next;
    o.result = RDCH_NO;
    expect(&o, 11, RDCH_UNCONFIRMED);
}

static FakeStore store;
static FakeImage baseline, checkpoint_image;
static unsigned replace_before_final_read, fail_quarantine_compare;
static const char *const paths[RDCH_NAMES] = {
    "RDCHID.INI", "RDCHID.NEW", "RDCHID.RDY", "RDCHID.BAK", "RDCHID.BAD",
    "RDCHID.B00", "RDCHID.B01", "RDCHID.B02", "RDCHID.B03",
    "RDCHXAR/RDCHID.B00", "RDCHXAR/RDCHID.B01",
    "RDCHXAR/RDCHID.B02", "RDCHXAR/RDCHID.B03"
};
static const char original[] = "V original";
static const char staged[] = "V rebuilt";
static const char selected_settings[] = "V Enabled=0";
static const char backup_settings[] = "V Enabled=1";
static const char restore_settings[] = "V Enabled=1 rebuild";
static const char repaired_bindings[] = "V repaired bindings";
static const char reset[] = "V reset";
static unsigned resume_setup;
static unsigned check_authorization, authorization_requests;
static const char *confirmed_bad;
static const struct rdch_recover_observation *model_policy;
static const struct rdch_recover_decision *model_first;

static const char *stage_bytes(enum rdch_recover_action action)
{
    switch (action) {
    case RDCH_STAGE_IMAGE: return model_policy || resume_setup ? selected_settings : staged;
    case RDCH_STAGE_RESTORE: return restore_settings;
    case RDCH_STAGE_BINDINGS: return repaired_bindings;
    case RDCH_STAGE_RESET: return reset;
    default: return staged;
    }
}
static const char damaged[] = "D damaged";
static const char settings[] = ";RDCHID-STORE=1\r\n[RDCHID]\r\nEnabled=1\r\n[End]\r\n";
static const char newer[] =
    "[Calibration COM1]\r\nProtocol=elo\r\nRawXMin=0\r\n"
    "RawXMax=4095\r\nRawYMin=0\r\nRawYMax=4095\r\nTouchSwapXY=0\r\n"
    "TouchInvertX=0\r\nTouchInvertY=0\r\n"
    "XMin=0\r\nXMax=65535\r\nYMin=0\r\nYMax=65535\r\nVerified=9600\r\n";
static const char two_damaged[] =
    "[Calibration COM1]\r\nProtocol=bad\r\n"
    "[Calibration COM2]\r\nProtocol=bad\r\n[End]\r\n";

static void source_precedence(void)
{
    struct rdch_recover_observation o;
    const struct rdch_recover_binding binding = {1, 1, RDCH_OK};
    struct rdch_recover_source source;
    struct rdch_ini ini;
    struct rdch_ini_binding record;
    char older[sizeof(newer)];

    memcpy(older, newer, sizeof(older));
    strstr(older, "4095")[0] = '3';
    source.verified = 0;
    assert(rdch_ini_parse(&ini, newer, sizeof(newer) - 1) == RDCH_INI_LEGACY);
    assert(rdch_ini_next(&ini, 0, &record) &&
           rdch_ini_applicable(&record, 1, 9600));
    source.verified |= 1u << RDCH_INI;
    assert(rdch_ini_parse(&ini, older, sizeof(older) - 1) == RDCH_INI_LEGACY);
    assert(rdch_ini_next(&ini, 0, &record) &&
           rdch_ini_applicable(&record, 1, 9600));
    source.verified |= 1u << RDCH_BAK;

    init(&o);
    o.file[RDCH_INI] = RDCH_D;
    o.file[RDCH_BAD] = RDCH_D;
    o.file[RDCH_BAK] = RDCH_V;
    o.framing = o.setup_plan = o.binding_scope = RDCH_OK;
    o.bindings = &binding;
    o.binding_count = 1;
    o.binding_sources = &source;
    source.selected = RDCH_INI;
    expect(&o, 10, RDCH_ARCHIVE_BAD);
    source.selected = RDCH_BAK;
    o.file[RDCH_BAD] = RDCH_A;
    expect(&o, 10, RDCH_DAMAGED);
    source.selected = RDCH_INI;
    expect(&o, 10, RDCH_STAGE_IMAGE);

    o.framing = RDCH_NO;
    source.verified = 1u << RDCH_BAK;
    source.selected = RDCH_NAMES;
    expect(&o, 9, RDCH_DAMAGED);
    source.selected = RDCH_BAK;
    expect(&o, 9, RDCH_STAGE_BINDINGS);
    source.verified = 0;
    expect(&o, 9, RDCH_DAMAGED);
    source.selected = RDCH_NAMES;
    expect(&o, 9, RDCH_STAGE_BINDINGS);

    o.file[RDCH_INI] = RDCH_A;
    o.file[RDCH_BAD] = RDCH_D;
    source.verified = (1u << RDCH_BAD) | (1u << RDCH_BAK);
    source.selected = RDCH_BAK;
    expect(&o, 13, RDCH_DAMAGED);
    source.selected = RDCH_BAD;
    expect(&o, 13, RDCH_STAGE_IMAGE);
}

static const FakeEntry *entry(const FakeImage *image, const char *path)
{
    unsigned i;

    for (i = 0; i < FAKE_ENTRIES; ++i)
        if (strcmp(image->entry[i].path, path) == 0)
            return &image->entry[i];
    return NULL;
}

static enum rdch_recover_class classify(FakeResult r, const rdch_u8 *bytes,
                                        rdch_u32 length)
{
    if (r == FAKE_MISSING)
        return RDCH_A;
    if (r == FAKE_INCOMPLETE)
        return RDCH_D;
    if (r != FAKE_OK)
        return RDCH_U;
    if (length == 4 && bytes[1] == ' ' && bytes[3] == 0) {
        if (bytes[0] == 'V')
            return RDCH_V;
        if (bytes[0] == 'L')
            return RDCH_L;
        if (bytes[0] == 'U')
            return RDCH_U;
    }
    if ((length == sizeof(original) && memcmp(bytes, original, length) == 0) ||
        (length == sizeof(staged) && memcmp(bytes, staged, length) == 0) ||
        (length == sizeof(backup_settings) &&
         memcmp(bytes, backup_settings, length) == 0) ||
        (length == sizeof(selected_settings) &&
         memcmp(bytes, selected_settings, length) == 0) ||
        (length == sizeof(restore_settings) &&
         memcmp(bytes, restore_settings, length) == 0) ||
        (length == sizeof(repaired_bindings) &&
         memcmp(bytes, repaired_bindings, length) == 0) ||
        (length == sizeof(reset) &&
         memcmp(bytes, reset, length) == 0) ||
        (length == sizeof(settings) - 1 && memcmp(bytes, settings, length) == 0) ||
        (length == sizeof(newer) - 1 && memcmp(bytes, newer, length) == 0))
        return RDCH_V;
    return RDCH_D;
}

static enum rdch_recover_class file_class(const FakeImage *image, unsigned name)
{
    rdch_u8 bytes[sizeof(newer)];
    rdch_u32 size = 0;
    FakeResult r = fake_image_size(image, paths[name], &size);

    if (r == FAKE_OK)
        r = size <= sizeof(bytes) ?
            fake_image_read(image, paths[name], 0, bytes, size) : FAKE_INCOMPLETE;
    return classify(r, bytes, size);
}

static enum rdch_recover_class value_class(FakeValue value)
{
    rdch_u8 bytes[sizeof(newer)];
    rdch_u32 size = 0;
    FakeResult r = fake_reg_read(&store, value, bytes, sizeof(bytes), &size);

    return classify(r, bytes, size);
}

static FakeResult write_new(const char *bytes, unsigned length)
{
    FakeResult r;

    r = fake_create(&store, paths[RDCH_NEW]);
    if (r == FAKE_OK)
        r = fake_write(&store, paths[RDCH_NEW], 0, bytes, length);
    return r;
}

static void put(unsigned name, const char *bytes, unsigned length)
{
    assert(fake_create(&store, paths[name]) == FAKE_OK);
    assert(fake_write(&store, paths[name], 0, bytes, length) == FAKE_OK);
    assert(fake_flush_data(&store, paths[name]) == FAKE_OK);
    assert(fake_close(&store, paths[name]) == FAKE_OK);
}

static enum rdch_recover_class live_file_class(unsigned name)
{
    rdch_u8 bytes[sizeof(newer)];
    rdch_u32 size = 0;
    FakeResult r;

    r = fake_size(&store, paths[name], &size);
    if (r == FAKE_OK)
        r = size <= sizeof(bytes) ? fake_read(&store, paths[name], 0, bytes, size) :
                                   FAKE_INCOMPLETE;
    return classify(r, bytes, size);
}

static void observe(struct rdch_recover_observation *o)
{
    const FakeImage *image;
    unsigned i;
    unsigned j;
    FakeResult r;
    int equal;

    image = fake_image(&store, 0);
    if (o->registry) {
        o->file[RDCH_INI] = value_class(FAKE_C);
        o->file[RDCH_BAK] = value_class(FAKE_B);
        return;
    }
    for (i = 0; i < RDCH_NAMES; ++i)
        o->file[i] = live_file_class(i);
    for (i = 0; i <= RDCH_BAD; ++i)
        for (j = i + 1; j < RDCH_NAMES; ++j)
            o->compare[i][j] = RDCH_UNKNOWN;
    if (!o->cross.count)
        return;
    o->cross.directory = entry(image, "RDCHXAR") ? RDCH_OK : RDCH_NO;
    o->cross.staged = 0;
    if (o->file[RDCH_RDY] == RDCH_V &&
        fake_matches(&store, paths[RDCH_RDY], staged, sizeof(staged),
                     &equal) == FAKE_OK && equal)
        o->cross.staged = 1;
    o->cross.published = o->file[RDCH_INI] == RDCH_V &&
        fake_matches(&store, paths[RDCH_INI], staged, sizeof(staged),
                     &equal) == FAKE_OK && equal;
    o->cross.moved = 0;
    for (i = 0; i < o->cross.count; ++i) {
        if (o->file[o->cross.target[i]] == RDCH_A)
            continue;
        r = fake_matches(&store, paths[o->cross.target[i]], original,
                         sizeof(original), &equal);
        if (r == FAKE_OK && equal)
            o->cross.moved |= 1u << i;
        else if (!model_policy)
            o->cross.confirmed = RDCH_NO;
    }
}

static FakeResult apply(const struct rdch_recover_observation *o,
                        struct rdch_recover_decision d)
{
    FakeResult r;
    const char *bytes;

    switch (d.action) {
    case RDCH_BARRIER:
        if (o->registry)
            return fake_reg_flush(&store);
        if (d.arg == RDCH_FINAL_CANONICAL) {
            r = fake_flush_data(&store, paths[RDCH_INI]);
            if (r != FAKE_OK)
                return r;
        }
        return fake_namespace(&store);
    case RDCH_DELETE_NEW:
        return fake_delete(&store, paths[RDCH_NEW]);
    case RDCH_DELETE_RDY:
        return fake_delete(&store, paths[RDCH_RDY]);
    case RDCH_ARCHIVE_BAD:
        return fake_rename(&store, paths[RDCH_BAD], paths[d.arg]);
    case RDCH_QUARANTINE_RDY:
        return fake_rename(&store, paths[RDCH_RDY], paths[RDCH_BAD]);
    case RDCH_QUARANTINE_INI:
        return fake_rename(&store, paths[RDCH_INI], paths[RDCH_BAD]);
    case RDCH_STAGE_BINDINGS:
    case RDCH_STAGE_IMAGE:
    case RDCH_STAGE_RESTORE:
    case RDCH_STAGE_COPY:
    case RDCH_STAGE_RESET:
        bytes = stage_bytes(d.action);
        if (o->registry)
            return fake_reg_set(&store, FAKE_C, bytes, strlen(bytes) + 1);
        return write_new(bytes, strlen(bytes) + 1);
    case RDCH_FLUSH_NEW:
        return fake_flush_data(&store, paths[RDCH_NEW]);
    case RDCH_CLOSE_NEW:
        return fake_close(&store, paths[RDCH_NEW]);
    case RDCH_MARK_RDY:
        return fake_rename(&store, paths[RDCH_NEW], paths[RDCH_RDY]);
    case RDCH_PROMOTE_RDY:
        return fake_rename(&store, paths[RDCH_RDY], paths[RDCH_INI]);
    case RDCH_CREATE_XAR:
        return fake_mkdir(&store, "RDCHXAR");
    case RDCH_MOVE_XAR:
        return fake_rename(&store, paths[o->cross.source[d.arg]],
                           paths[o->cross.target[d.arg]]);
    default:
        assert(0);
        return FAKE_INVALID;
    }
}

struct expected_bytes {
    unsigned name;
    unsigned absent;
    rdch_u32 size;
    rdch_u8 bytes[sizeof(newer)];
};

static void capture(struct expected_bytes *expected, unsigned name,
                    const FakeImage *image, unsigned source)
{
    expected->name = name;
    expected->absent = !image;
    if (image) {
        assert(fake_image_size(image, paths[source], &expected->size) == FAKE_OK);
        assert(expected->size <= sizeof(expected->bytes));
        assert(fake_image_read(image, paths[source], 0, expected->bytes,
                               expected->size) == FAKE_OK);
    }
}

static int exact_readback(unsigned registry_adapter,
                          const struct expected_bytes *expected)
{
    rdch_u8 bytes[sizeof(expected->bytes)];
    rdch_u32 size;
    FakeResult r;

    if (registry_adapter) {
        r = fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size);
    } else {
        r = fake_size(&store, paths[expected->name], &size);
        if (r == FAKE_OK && !expected->absent && size == expected->size)
            r = fake_read(&store, paths[expected->name], 0, bytes, size);
        else if (r == FAKE_OK)
            return 0;
    }
    if (expected->absent)
        return r == FAKE_MISSING;
    return r == FAKE_OK && size == expected->size &&
           memcmp(bytes, expected->bytes, size) == 0;
}

static void expect_phase(struct expected_bytes *expected, unsigned *removed,
                         const struct rdch_recover_observation *o,
                         const struct rdch_recover_decision *d)
{
    const FakeImage *image = &store.working;
    unsigned src, dst;
    const char *bytes;

    *removed = RDCH_NAMES;
    switch (d->action) {
    case RDCH_STAGE_BINDINGS:
    case RDCH_STAGE_IMAGE:
    case RDCH_STAGE_RESTORE:
    case RDCH_STAGE_COPY:
    case RDCH_STAGE_RESET:
        expected->name = o->registry ? RDCH_INI : RDCH_NEW;
        expected->absent = 0;
        bytes = stage_bytes(d->action);
        expected->size = strlen(bytes) + 1;
        memcpy(expected->bytes, bytes, expected->size);
        return;
    case RDCH_DELETE_NEW: capture(expected, RDCH_NEW, NULL, 0); return;
    case RDCH_DELETE_RDY: capture(expected, RDCH_RDY, NULL, 0); return;
    case RDCH_ARCHIVE_BAD: src = RDCH_BAD; dst = d->arg; break;
    case RDCH_QUARANTINE_RDY: src = RDCH_RDY; dst = RDCH_BAD; break;
    case RDCH_QUARANTINE_INI: src = RDCH_INI; dst = RDCH_BAD; break;
    case RDCH_MARK_RDY: src = RDCH_NEW; dst = RDCH_RDY; break;
    case RDCH_PROMOTE_RDY: src = RDCH_RDY; dst = RDCH_INI; break;
    case RDCH_MOVE_XAR:
        src = o->cross.source[d->arg];
        dst = o->cross.target[d->arg];
        break;
    case RDCH_CLOSE_NEW:
    case RDCH_FLUSH_NEW:
        capture(expected, RDCH_NEW, image, RDCH_NEW);
        return;
    default:
        expected->name = RDCH_NAMES;
        return;
    }
    capture(expected, dst, image, src);
    *removed = src;
}

static enum rdch_recover_action run_with(
    unsigned registry_adapter, unsigned cross, unsigned repair,
    const struct rdch_recover_binding *bindings, unsigned count,
    enum rdch_recover_fact coverage, unsigned rollback_requested)
{
    static const struct rdch_recover_binding binding = {1, 1, RDCH_OK};
    static const struct rdch_recover_source reset_sources[2] = {
        {0, RDCH_NAMES}, {0, RDCH_NAMES}
    };
    struct rdch_recover_observation o;
    struct rdch_recover_decision d;
    FakeResult r;
    struct expected_bytes phase_expected, terminal_expected, absent;
    unsigned step, removed = RDCH_NAMES;
    int equal;

    phase_expected.name = RDCH_NAMES;
    init(&o);
    o.registry = registry_adapter;
    o.entry = o.final = RDCH_PENDING;
    o.framing = repair == 2 ? RDCH_NO : RDCH_OK;
    if (repair == 2) {
        o.bindings = &binding;
        o.binding_count = 1;
    }
    if (bindings) {
        o.bindings = bindings;
        o.binding_count = count;
    }
    o.binding_sources = reset_sources;
    o.bak_covers = coverage;
    if (repair == 3)
        o.rdy_evidence = RDCH_OK;
    o.rollback = 0;
    o.baseline_absent = rollback_requested;
    o.setup_plan = confirmed_bad ? RDCH_PENDING : repair ? RDCH_OK : RDCH_NO;
    if (check_authorization)
        o.authorization = RDCH_PENDING;
    o.binding_scope = repair ? RDCH_OK : RDCH_NO;
    o.terminal_checked = 0;
    o.match = RDCH_OK;
    if (resume_setup && !entry(&store.working, paths[RDCH_RDY]))
        o.setup_resumed = 1;
    if (model_policy) {
        o.framing = model_policy->framing;
        o.binding_scope = model_policy->binding_scope;
        o.setup_plan = model_policy->setup_plan;
        o.rdy_evidence = model_policy->rdy_evidence;
        o.salvage = model_policy->salvage;
    }
    if (cross) {
        o.cross.confirmed = RDCH_OK;
        o.cross.count = 2;
        o.cross.first = o.cross.source[0] = cross == 2 ? RDCH_BAD : RDCH_INI;
        o.cross.second = o.cross.source[1] = RDCH_BAK;
        o.cross.target[0] = RDCH_X00;
        o.cross.target[1] = RDCH_X01;
    }
    if (model_policy)
        o.cross = model_policy->cross;
    for (step = 0; step < 256; ++step) {
        if (store.crashed)
            return RDCH_UNCONFIRMED;
        d = decide(&o);
        if (model_first && d.action != RDCH_OBSERVE &&
            !(d.action == RDCH_BARRIER && d.arg == RDCH_ENTRY)) {
            if (d.action == RDCH_BARRIER && d.arg >= RDCH_FINAL_ABSENT) {
                assert(model_first->action == (d.arg == RDCH_FINAL_ABSENT ?
                       RDCH_ABSENT : RDCH_CANONICAL));
            } else
                assert(d.action == model_first->action);
            assert(d.row == model_first->row);
            model_first = NULL;
        }
        if (d.action >= RDCH_CANONICAL)
            return d.action;
        if (d.action == RDCH_OBSERVE) {
            if (d.arg == RDCH_READ_MATCH) {
                capture(&absent, removed, NULL, 0);
                o.match = (phase_expected.name == RDCH_NAMES ||
                           exact_readback(o.registry, &phase_expected)) &&
                          (removed == RDCH_NAMES || exact_readback(0, &absent))
                          ? RDCH_OK : RDCH_UNCERTAIN;
                continue;
            }
            if (d.arg == RDCH_READ_FINAL) {
                if (replace_before_final_read) {
                    replace_before_final_read = 0;
                    assert(fake_delete(&store, paths[RDCH_INI]) == FAKE_OK);
                    put(RDCH_INI, staged, sizeof(staged));
                    assert(fake_namespace(&store) == FAKE_OK);
                }
                o.terminal_checked = exact_readback(o.registry, &terminal_expected);
                if (!o.terminal_checked)
                    o.final = RDCH_UNCERTAIN;
                continue;
            }
            if (d.arg == RDCH_READ_SETUP && confirmed_bad) {
                r = fake_matches(&store, paths[RDCH_BAD], confirmed_bad,
                                 strlen(confirmed_bad) + 1, &equal);
                o.setup_plan = r != FAKE_OK ? RDCH_ERROR :
                               equal ? RDCH_OK : RDCH_NO;
                continue;
            }
            if (d.arg == RDCH_READ_AUTHORIZATION && check_authorization) {
                o.authorization = ++authorization_requests == 1 ?
                                  RDCH_OK : RDCH_NO;
                continue;
            }
            assert(d.arg == RDCH_READ_COMPARE);
            r = fake_compare(&store, paths[d.first], paths[d.second], &equal);
            if (r == FAKE_CRASHED)
                return RDCH_UNCONFIRMED;
            if (model_policy &&
                model_policy->compare[d.first][d.second] == RDCH_COMPARE_FAILED)
                r = FAKE_IO;
            o.compare[d.first][d.second] = r != FAKE_OK ? RDCH_COMPARE_FAILED :
                                           equal ? RDCH_IDENTICAL : RDCH_DISTINCT;
            continue;
        }
        if (d.action != RDCH_BARRIER)
            expect_phase(&phase_expected, &removed, &o, &d);
        else if (d.arg == RDCH_FINAL_ABSENT)
            capture(&terminal_expected, RDCH_INI, NULL, 0);
        else if (d.arg == RDCH_FINAL_CANONICAL) {
            if (o.registry) {
                terminal_expected.absent = 0;
                if (fake_reg_read(&store, FAKE_C, terminal_expected.bytes,
                                  sizeof(terminal_expected.bytes),
                                  &terminal_expected.size) != FAKE_OK)
                    return RDCH_UNCONFIRMED;
            } else
                capture(&terminal_expected, RDCH_INI, &store.working, RDCH_INI);
        }
        r = apply(&o, d);
        if (r == FAKE_CRASHED)
            return RDCH_UNCONFIRMED;
        if (d.action == RDCH_BARRIER) {
            if (d.arg == RDCH_ENTRY)
                o.entry = r == FAKE_OK ? RDCH_OK : RDCH_ERROR;
            else if (d.arg != RDCH_NAMESPACE) {
                o.final = r == FAKE_OK ? RDCH_OK : RDCH_ERROR;
                o.terminal_checked = 0;
            }
        } else {
            o.final = RDCH_PENDING;
            o.terminal_checked = 0;
            if (r == FAKE_DENIED && d.action == RDCH_PROMOTE_RDY) {
                phase_expected.name = RDCH_RDY;
                removed = RDCH_INI;
            }
            o.match = RDCH_PENDING;
        }
        if (d.action == RDCH_QUARANTINE_INI || d.action == RDCH_MOVE_XAR)
            o.displaced = r == FAKE_OK;
        if (fail_quarantine_compare && d.action == RDCH_QUARANTINE_INI &&
            r == FAKE_OK) {
            fail_quarantine_compare = 0;
            fake_fail(&store, FAKE_OP_COMPARE, 1, FAKE_IO);
        }
        if (rollback_requested && d.action == RDCH_CLOSE_NEW && r == FAKE_DENIED)
            o.rollback = 1;
        if (o.rollback && rollback_requested == 2 && d.action == RDCH_CLOSE_NEW)
            fake_fail(&store, FAKE_OP_DELETE, 1, FAKE_IO);
        if (check_authorization && d.action == RDCH_ARCHIVE_BAD)
            o.authorization = RDCH_PENDING;
        o.row = d.row;
        o.phase = d.next;
        o.result = r == FAKE_OK ? RDCH_OK :
                   r == FAKE_DENIED ? RDCH_NO : RDCH_ERROR;
        if (o.entry == RDCH_OK && (r == FAKE_OK || !o.registry))
            observe(&o);
    }
    assert(0);
    return RDCH_UNCONFIRMED;
}

static enum rdch_recover_action run(unsigned registry_adapter,
                                    unsigned cross, unsigned repair)
{
    return run_with(registry_adapter, cross, repair, NULL, 0, RDCH_OK, 0);
}

static void exact(unsigned name, const char *bytes, unsigned length)
{
    int equal;

    FakeResult r;

    r = fake_matches(&store, paths[name], bytes, length, &equal);
    if (r != FAKE_OK || !equal)
        fprintf(stderr, "expected %s in %s\n", bytes, paths[name]);
    assert(r == FAKE_OK && equal);
}

static void same_evidence(const FakeImage *image, const FakeImage *expected)
{
    unsigned i;
    rdch_u8 a[sizeof(newer)], b[sizeof(newer)];
    rdch_u32 len_a, len_b;
    FakeResult status;

    for (i = 0; i < RDCH_NAMES; ++i) {
        status = fake_image_size(image, paths[i], &len_a);
        assert(fake_image_size(expected, paths[i], &len_b) == status);
        if (status == FAKE_OK) {
            assert(len_a == len_b && len_a <= sizeof(a));
            assert(fake_image_read(image, paths[i], 0, a, len_a) == FAKE_OK);
            assert(fake_image_read(expected, paths[i], 0, b, len_b) == FAKE_OK);
            assert(memcmp(a, b, len_a) == 0);
        }
    }
}

static void unchanged(void)
{
    same_evidence(&store.durable, &baseline);
    same_evidence(&store.working, &baseline);
}

static void salvage_guards(void)
{
    static const struct {
        unsigned source, retained, cleanup_row;
        enum rdch_recover_action cleanup;
    } cases[] = {
        {RDCH_NEW, RDCH_RDY, 3, RDCH_DELETE_NEW},
        {RDCH_NEW, RDCH_BAK, 3, RDCH_DELETE_NEW},
        {RDCH_RDY, RDCH_BAK, 7, RDCH_DELETE_RDY}
    };
    struct rdch_recover_observation policy;
    struct rdch_recover_decision first;
    unsigned i, source, retained;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        source = cases[i].source;
        retained = cases[i].retained;
        fake_init(&store);
        put(source, damaged, sizeof damaged);
        assert(fake_link(&store, paths[source], paths[retained]) == FAKE_OK);
        if (source == RDCH_RDY)
            put(RDCH_INI, "D canonical", sizeof "D canonical");
        assert(fake_namespace(&store) == FAKE_OK);
        baseline = store.durable;

        init(&policy);
        observe(&policy);
        policy.compare[RDCH_INI][source] = RDCH_DISTINCT;
        policy.compare[RDCH_INI][retained] = RDCH_DISTINCT;
        expect(&policy, cases[i].cleanup_row, cases[i].cleanup);
        policy.salvage = 1u << retained;
        policy.compare[source][retained] = RDCH_IDENTICAL;
        expect(&policy, 2, RDCH_UNRESOLVED);

        /* Read the comparisons from media and check both namespace images. */
        first = decide(&policy);
        model_policy = &policy;
        model_first = &first;
        assert(run(0, 0, 0) == RDCH_UNRESOLVED);
        assert(!model_first);
        unchanged();
        model_policy = NULL;
    }
}

static unsigned bindings_in(unsigned name)
{
    char bytes[sizeof(newer)];
    rdch_u32 length;
    struct rdch_ini ini;
    struct rdch_ini_binding binding;
    rdch_u32 offset = 0;
    unsigned count = 0;

    assert(fake_size(&store, paths[name], &length) == FAKE_OK);
    assert(length <= sizeof(bytes));
    assert(fake_read(&store, paths[name], 0, bytes, length) == FAKE_OK);
    rdch_ini_parse(&ini, bytes, length);
    while (rdch_ini_next(&ini, offset, &binding)) {
        assert(binding.identified);
        ++count;
        offset = binding.end;
    }
    return count;
}

static void backup_delivery(void)
{
    char bytes[sizeof(newer)];
    rdch_u32 length;
    struct rdch_ini ini;
    struct rdch_ini_binding binding;

    assert(fake_size(&store, paths[RDCH_INI], &length) == FAKE_MISSING);
    assert(fake_size(&store, paths[RDCH_BAK], &length) == FAKE_OK);
    assert(length == sizeof(newer) - 1);
    assert(fake_read(&store, paths[RDCH_BAK], 0, bytes, length) == FAKE_OK);
    assert(rdch_ini_parse(&ini, bytes, length) == RDCH_INI_LEGACY);
    assert(rdch_ini_next(&ini, 0, &binding));
    assert(rdch_ini_applicable(&binding, 1, 9600));
}

static void durable_refusals(void)
{
    static const struct rdch_recover_binding binding[] = {
        {1, 1, RDCH_OK}, {1, 1, RDCH_NO}
    };
    unsigned stale, known;
    fake_init(&store);
    put(RDCH_BAK, newer, sizeof(newer) - 1);
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    assert(bindings_in(RDCH_BAK) == 1);
    assert(run_with(0, 0, 0, binding + 1, 1, RDCH_OK, 0) == RDCH_DAMAGED);
    unchanged();
    backup_delivery();

    /* The producer still knows the newer identity after INI is lost. */
    fake_init(&store);
    put(RDCH_BAK, settings, sizeof(settings) - 1);
    assert(bindings_in(RDCH_BAK) == 0);
    put(RDCH_INI, newer, sizeof(newer) - 1);
    known = bindings_in(RDCH_INI);
    assert(known == 1);
    assert(fake_delete(&store, paths[RDCH_INI]) == FAKE_OK);
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    assert(run_with(0, 0, 0, binding, known,
                    bindings_in(RDCH_BAK) == known ? RDCH_OK : RDCH_NO,
                    0) == RDCH_DAMAGED);
    unchanged();

    for (stale = 0; stale < 2; ++stale) {
        fake_init(&store);
        put(RDCH_BAK, original, sizeof(original));
        put(RDCH_BAD, damaged, sizeof(damaged));
        put(RDCH_RDY, "D unique", sizeof("D unique"));
        assert(fake_namespace(&store) == FAKE_OK);
        if (stale) {
            /* The plan's source was changed while the gate was released. */
            assert(fake_write(&store, paths[RDCH_BAD], 0, "X", 1) == FAKE_OK);
            assert(fake_flush_data(&store, paths[RDCH_BAD]) == FAKE_OK);
            assert(fake_namespace(&store) == FAKE_OK);
        }
        baseline = store.durable;
        confirmed_bad = damaged;
        assert(run(0, 0, 1) == (stale ? RDCH_DAMAGED : RDCH_CANONICAL));
        confirmed_bad = NULL;
        if (stale)
            unchanged();
        else {
            exact(RDCH_INI, staged, sizeof(staged));
            exact(RDCH_B00, damaged, sizeof(damaged));
        }
    }

    fake_init(&store);
    put(RDCH_INI, two_damaged, sizeof(two_damaged) - 1);
    put(RDCH_BAK, original, sizeof(original));
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    assert(bindings_in(RDCH_INI) == 2);
    assert(run_with(0, 0, 2, binding, 2, RDCH_OK, 0) == RDCH_DAMAGED);
    unchanged();
}

static void archive_before_authorization(void)
{
    static const struct rdch_recover_binding live = {1, 1, RDCH_OK};
    unsigned repair;

    for (repair = 1; repair <= 2; ++repair) {
        fake_init(&store);
        put(RDCH_INI, damaged, sizeof(damaged));
        put(RDCH_BAD, "D older", sizeof("D older"));
        put(RDCH_B00, "D first", sizeof("D first"));
        put(RDCH_B01, "D second", sizeof("D second"));
        assert(fake_namespace(&store) == FAKE_OK);
        check_authorization = 1;
        authorization_requests = 0;
        assert(run_with(0, 0, repair, &live, 1, RDCH_OK, 0) == RDCH_CANONICAL);
        assert(authorization_requests == 1);
        check_authorization = 0;
        exact(RDCH_B02, "D older", sizeof("D older"));
        exact(RDCH_B03, damaged, sizeof(damaged));
    }
}

static void rollback_cleanup(void)
{
    unsigned fail;

    for (fail = 1; fail <= 2; ++fail) {
        fake_init(&store);
        put(RDCH_BAK, original, sizeof(original));
        assert(fake_namespace(&store) == FAKE_OK);
        fake_restart(&store);
        fake_fail(&store, FAKE_OP_CLOSE, 1, FAKE_DENIED);
        assert(run_with(0, 0, 1, NULL, 0, RDCH_OK, fail) ==
               (fail == 1 ? RDCH_ROLLED_BACK : RDCH_UNCONFIRMED));
        assert(!entry(&store.durable, paths[RDCH_INI]));
        assert(!entry(&store.durable, paths[RDCH_RDY]));
        assert(!entry(&store.durable, paths[RDCH_NEW]));
        assert((entry(&store.working, paths[RDCH_NEW]) != NULL) == (fail == 2));
        exact(RDCH_BAK, original, sizeof(original));
    }
}

static int aliases(const FakeImage *image, unsigned left, unsigned right)
{
    const FakeEntry *a = entry(image, paths[left]);
    const FakeEntry *b = entry(image, paths[right]);

    return a && b && a->chain == b->chain;
}

static void torn_cross_cases(void)
{
    static const FakeFault faults[] = { FAKE_CUT, FAKE_DIR_TEAR };
    unsigned source, name, fault, torn, absent_ready;
    rdch_u32 edge, edges;
    enum rdch_recover_action outcome;
    const FakeImage *media;

    for (source = 1; source <= 2; ++source) {
        fake_init(&store);
        name = source == 1 ? RDCH_INI : RDCH_BAD;
        put(name, original, sizeof(original));
        assert(fake_link(&store, paths[name], paths[RDCH_BAK]) == FAKE_OK);
        assert(fake_namespace(&store) == FAKE_OK);
        baseline = store.durable;
        store.count_reads = 1;
        fake_restart(&store);
        assert(run(0, source, 1) == RDCH_CANONICAL);
        edges = fake_edges(&store);
        torn = absent_ready = 0;
        for (fault = 0; fault < sizeof(faults) / sizeof(faults[0]); ++fault) {
            for (edge = 1; edge <= edges; ++edge) {
                store.durable = baseline;
                fake_restart(&store);
                fake_arm_cut(&store, edge, faults[fault]);
                (void)run(0, source, 1);
                fake_restart(&store);
                media = &store.durable;
                if (aliases(media, RDCH_NEW, RDCH_RDY) ||
                    aliases(media, RDCH_RDY, RDCH_INI) ||
                    aliases(media, name, RDCH_X00) ||
                    aliases(media, RDCH_BAK, RDCH_X01)) {
                    if (aliases(media, name, RDCH_X00))
                        torn |= 1;
                    if (aliases(media, RDCH_BAK, RDCH_X01))
                        torn |= 2;
                    if (!entry(media, paths[RDCH_INI]) &&
                        (aliases(media, name, RDCH_X00) ||
                         aliases(media, RDCH_BAK, RDCH_X01))) {
                        exact(RDCH_RDY, staged, sizeof(staged));
                        absent_ready = 1;
                    }
                    checkpoint_image = *media;
                    outcome = run(0, 0, 1);
                    if (outcome != RDCH_UNRESOLVED)
                        fprintf(stderr, "cross %u fault %u edge %lu outcome %d\n",
                                source, fault, (unsigned long)edge, outcome);
                    assert(outcome == RDCH_UNRESOLVED);
                    assert(run(0, 0, 1) == RDCH_UNRESOLVED);
                    same_evidence(&store.working, &checkpoint_image);
                    same_evidence(&store.durable, &checkpoint_image);
                    continue;
                }

                if (entry(media, paths[RDCH_NEW])) {
                    /* Unmarked staging has no authority and is discarded. */
                    outcome = run(0, 0, 0);
                    assert(outcome == (source == 1 ? RDCH_UNRESOLVED :
                                       RDCH_DAMAGED));
                }
                outcome = run(0, source, 1);
                if (outcome != RDCH_CANONICAL)
                    fprintf(stderr, "cross resume %u fault %u edge %lu outcome %d\n",
                            source, fault, (unsigned long)edge, outcome);
                assert(outcome == RDCH_CANONICAL);
                exact(RDCH_INI, staged, sizeof(staged));
                exact(RDCH_X00, original, sizeof(original));
                exact(RDCH_X01, original, sizeof(original));
                assert(!aliases(&store.durable, RDCH_INI, RDCH_X00));
                assert(!aliases(&store.durable, RDCH_INI, RDCH_X01));
            }
        }
        assert(torn == 3 && absent_ready);

        /* Each deletion starts with both archived aliases still readable. */
        for (name = RDCH_X00; name <= RDCH_X01; ++name) {
            store.durable = baseline;
            fake_restart(&store);
            assert(run(0, source, 1) == RDCH_CANONICAL);
            exact(RDCH_X00, original, sizeof(original));
            exact(RDCH_X01, original, sizeof(original));
            assert(fake_delete(&store, paths[name]) == FAKE_OK);
            assert(fake_namespace(&store) == FAKE_OK);
            exact(RDCH_INI, staged, sizeof(staged));
            assert(run(0, 0, 1) == RDCH_UNAVAILABLE);
            assert(file_class(&store.durable,
                name == RDCH_X00 ? RDCH_X01 : RDCH_X00) == RDCH_U);
        }
    }
}

static void durable_cases(void)
{
    unsigned scenario;
    rdch_u32 cut;
    rdch_u32 edges;
    unsigned registry_adapter;
    unsigned repair;
    enum rdch_recover_action outcome;
    const FakeImage *image;
    int equal;

    for (scenario = 0; scenario < 10; ++scenario) {
        fake_init(&store);
        registry_adapter = scenario == 5 || scenario == 9;
        repair = scenario == 7 ? 2 : scenario == 8 ? 3 : 1;
        if (scenario == 0) {
            put(RDCH_INI, original, sizeof(original));
            put(RDCH_NEW, "D partial", sizeof("D partial"));
            put(RDCH_BAD, damaged, sizeof(damaged));
        } else if (scenario == 1) {
            put(RDCH_INI, damaged, sizeof(damaged));
        } else if (scenario == 2) {
            put(RDCH_BAK, original, sizeof(original));
        } else if (scenario == 3) {
            put(RDCH_RDY, staged, sizeof(staged));
            put(RDCH_BAK, original, sizeof(original));
        } else if (scenario == 4) {
            put(RDCH_INI, original, sizeof(original));
            assert(fake_link(&store, paths[RDCH_INI], paths[RDCH_BAK]) == FAKE_OK);
        } else if (scenario == 5 || scenario == 9) {
            if (scenario == 5)
                assert(fake_reg_set(&store, FAKE_B, original,
                                    sizeof(original)) == FAKE_OK);
            else
                assert(fake_reg_set(&store, FAKE_B, damaged,
                                    sizeof(damaged)) == FAKE_OK);
            assert(fake_reg_flush(&store) == FAKE_OK);
        } else if (scenario == 8) {
            put(RDCH_RDY, damaged, sizeof(damaged));
            put(RDCH_BAK, original, sizeof(original));
        } else {
            if (scenario == 6)
                put(RDCH_INI, original, sizeof(original));
            else
                put(RDCH_INI, damaged, sizeof(damaged));
            put(RDCH_RDY, staged, sizeof(staged));
        }
        assert(fake_namespace(&store) == FAKE_OK);
        baseline = store.durable;
        store.count_reads = 1;
        fake_restart(&store);
        assert(run(registry_adapter, scenario == 4, repair) == RDCH_CANONICAL);
        edges = fake_edges(&store);
        for (cut = 0; cut <= edges; ++cut) {
            store.durable = baseline;
            fake_restart(&store);
            fake_arm_cut(&store, cut, FAKE_CUT);
            (void)run(registry_adapter, scenario == 4, repair);
            fake_restart(&store);
            image = fake_image(&store, 0);
            outcome = run(registry_adapter,
                          scenario == 4 &&
                          file_class(image, RDCH_INI) != RDCH_V,
                          repair);
            if (scenario == 4 && outcome == RDCH_UNRESOLVED) {
                /* A live pair needs renewed confirmation after reacquisition. */
                outcome = run(0, 1, 1);
            }
            if (outcome != RDCH_CANONICAL)
                fprintf(stderr, "scenario %u cut %lu outcome %d\n",
                        scenario, (unsigned long)cut, outcome);
            assert(outcome == RDCH_CANONICAL);
            checkpoint_image = store.durable;
            assert(run(registry_adapter, 0, repair) == RDCH_CANONICAL);
            same_evidence(&store.durable, &checkpoint_image);
            if (registry_adapter) {
                rdch_u8 bytes[sizeof(newer)];
                const char *wanted = stage_bytes(scenario == 5 ?
                    RDCH_STAGE_RESTORE : RDCH_STAGE_RESET);
                rdch_u32 size;
                assert(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes),
                                     &size) == FAKE_OK);
                assert(size == strlen(wanted) + 1 &&
                       memcmp(bytes, wanted, size) == 0);
            } else if (scenario == 0 || scenario == 6)
                exact(RDCH_INI, original, sizeof(original));
            else if (scenario == 2)
                exact(RDCH_INI, restore_settings, sizeof(restore_settings));
            else if (scenario == 7)
                exact(RDCH_INI, repaired_bindings, sizeof(repaired_bindings));
            else
                exact(RDCH_INI, staged, sizeof(staged));
            if (scenario == 2 || scenario == 3)
                assert(fake_matches(&store, paths[RDCH_BAK], original,
                                    sizeof(original), &equal) == FAKE_OK && equal);
            if (scenario == 4) {
                assert(fake_delete(&store, paths[RDCH_X00]) == FAKE_OK);
                assert(fake_namespace(&store) == FAKE_OK);
                assert(fake_matches(&store, paths[RDCH_INI], staged,
                                    sizeof(staged), &equal) == FAKE_OK && equal);
            }
        }
    }

    fake_init(&store);
    put(RDCH_RDY, staged, sizeof(staged));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_fail(&store, FAKE_OP_NAMESPACE, 2, FAKE_IO);
    assert(run(0, 0, 1) == RDCH_UNCONFIRMED);
    assert(file_class(&store.working, RDCH_INI) == RDCH_V);
    assert(file_class(&store.durable, RDCH_INI) == RDCH_A);
    assert(run(0, 0, 1) == RDCH_CANONICAL);

    fake_init(&store);
    put(RDCH_RDY, staged, sizeof(staged));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_fail(&store, FAKE_OP_RENAME, 1, FAKE_DENIED);
    assert(run(0, 0, 1) == RDCH_CANONICAL);
}


static void injected_cases(void)
{
    static const FakeFault faults[] = {
        FAKE_PREFIX, FAKE_MIXED, FAKE_SHORT, FAKE_DROP,
        FAKE_DIR_TEAR, FAKE_DIR_LOSS, FAKE_PUBLISH_RENAME
    };
    unsigned i;
    rdch_u32 cut;
    rdch_u32 edges;
    enum rdch_recover_action outcome, expected;
    const FakeImage *media;
    unsigned a, b;

    fake_init(&store);
    put(RDCH_INI, damaged, sizeof(damaged));
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    store.count_reads = 1;
    fake_restart(&store);
    assert(run(0, 0, 1) == RDCH_CANONICAL);
    edges = fake_edges(&store);
    for (i = 0; i < sizeof(faults) / sizeof(faults[0]); ++i) {
        for (cut = 1; cut <= edges; ++cut) {
            store.durable = baseline;
            fake_restart(&store);
            fake_arm_cut(&store, cut, faults[i]);
            (void)run(0, 0, 1);
            fake_restart(&store);
            media = &store.durable;
            expected = RDCH_CANONICAL;
            for (a = RDCH_INI; a <= RDCH_BAD; ++a)
                for (b = a + 1; b < RDCH_NAMES; ++b)
                    if (aliases(media, a, b))
                        expected = RDCH_UNRESOLVED;
            checkpoint_image = *media;
            outcome = run(0, 0, 1);
            assert(outcome == expected);
            if (outcome == RDCH_UNRESOLVED)
                same_evidence(&store.durable, &checkpoint_image);
            else
                exact(RDCH_INI, staged, sizeof(staged));
            checkpoint_image = store.durable;
            assert(run(0, 0, 1) == outcome);
            same_evidence(&store.durable, &checkpoint_image);
        }
    }

    /* A lost promotion can remove both names. The damaged backup is
       surviving evidence and cannot become the canonical image. */
    fake_init(&store);
    put(RDCH_RDY, staged, sizeof(staged));
    put(RDCH_BAK, damaged, sizeof(damaged));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    fake_arm_cut(&store, 3, FAKE_DIR_LOSS);
    (void)run(0, 0, 0);
    fake_restart(&store);
    assert(run(0, 0, 0) == RDCH_DAMAGED);
    assert(run(0, 0, 0) == RDCH_DAMAGED);
    exact(RDCH_BAK, damaged, sizeof(damaged));

    fake_init(&store);
    put(RDCH_INI, damaged, sizeof(damaged));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_disk_limit(&store, 2);
    assert(run(0, 0, 1) == RDCH_UNCONFIRMED);
    assert(file_class(&store.working, RDCH_NEW) == RDCH_D);
    assert(file_class(&store.working, RDCH_INI) == RDCH_D);
    fake_restart(&store);
    fake_fail(&store, FAKE_OP_CLOSE, 1, FAKE_IO);
    assert(run(0, 0, 1) == RDCH_UNCONFIRMED);
    assert(file_class(&store.working, RDCH_NEW) == RDCH_V);
    assert(file_class(&store.working, RDCH_RDY) == RDCH_A);
    assert(run(0, 0, 1) == RDCH_CANONICAL);

    fake_init(&store);
    assert(fake_reg_set(&store, FAKE_B, original, sizeof(original)) == FAKE_OK);
    assert(fake_reg_flush(&store) == FAKE_OK);
    fake_fail(&store, FAKE_OP_REG_FLUSH, 2, FAKE_IO);
    assert(run(1, 0, 1) == RDCH_UNCONFIRMED);
    assert(store.working.value[FAKE_C].present);
    assert(!store.durable.value[FAKE_C].present);
    assert(run(1, 0, 1) == RDCH_CANONICAL);
}

static void barrier_before_guard(void)
{
    fake_init(&store);
    put(RDCH_INI, damaged, sizeof(damaged));
    put(RDCH_BAK, original, sizeof(original));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    fail_quarantine_compare = 1;
    assert(run(0, 0, 1) == RDCH_UNAVAILABLE);
    assert(file_class(&store.durable, RDCH_INI) == RDCH_A);
    assert(file_class(&store.durable, RDCH_BAD) == RDCH_D);
    fake_restart(&store);
    exact(RDCH_BAD, damaged, sizeof(damaged));
    exact(RDCH_BAK, original, sizeof(original));
    exact(RDCH_RDY, staged, sizeof(staged));
    assert(run(0, 0, 1) == RDCH_CANONICAL);
}

static void final_readback(void)
{
    fake_init(&store);
    put(RDCH_INI, original, sizeof(original));
    assert(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    fake_fail(&store, FAKE_OP_READ, 1, FAKE_IO);
    assert(run(0, 0, 0) == RDCH_UNAVAILABLE);
    exact(RDCH_INI, original, sizeof(original));
    fake_fail(&store, FAKE_OP_READ, 3, FAKE_IO);
    assert(run(0, 0, 0) == RDCH_UNCONFIRMED);
    exact(RDCH_INI, original, sizeof(original));
    replace_before_final_read = 1;
    assert(run(0, 0, 0) == RDCH_UNCONFIRMED);
    exact(RDCH_INI, staged, sizeof(staged));
    assert(run(0, 0, 0) == RDCH_CANONICAL);
}

static void check_registry_media(const FakeImage *image,
                                 const FakeImage *expected)
{
    unsigned i;
    const FakeData *a, *b;

    for (i = FAKE_C; i <= FAKE_B; ++i) {
        a = &image->value[i];
        b = &expected->value[i];
        assert(a->present == b->present);
        if (a->present) {
            assert(a->length == b->length && a->length <= sizeof(a->bytes));
            assert(memcmp(a->bytes, b->bytes, a->length) == 0);
        }
    }
}

static void check_media(const FakeImage *expected, unsigned registry_adapter)
{
    if (registry_adapter) {
        check_registry_media(&store.durable, expected);
        check_registry_media(&store.working, expected);
    } else {
        assert((entry(&store.durable, "RDCHXAR") != NULL) ==
               (entry(expected, "RDCHXAR") != NULL));
        assert((entry(&store.working, "RDCHXAR") != NULL) ==
               (entry(expected, "RDCHXAR") != NULL));
        same_evidence(&store.durable, expected);
        same_evidence(&store.working, expected);
    }
}

static void model_case(const struct rdch_recover_observation *policy,
                       unsigned variant)
{
    static const char prefix[] = "AVDUL";
    struct rdch_recover_decision first;
    enum rdch_recover_action outcome, resumed;
    rdch_u32 cut, edges;
    unsigned i, registry_adapter;
    char bytes[] = "V a";
    const char *payload;
    unsigned len;

    first = rdch_recover(policy);
    registry_adapter = policy->registry;
    if (!registry_adapter && variant) {
        /* No policy observation is consulted after a failed classification. */
        for (i = RDCH_INI; i <= RDCH_BAD; ++i)
            if (policy->file[i] == RDCH_U)
                return;
        if (policy->file[RDCH_INI] == RDCH_L)
            return;
        /* Equality is observable only between present images of one class.
           Framing and RDY uniqueness require the corresponding damage. */
        if ((variant & 32) && (policy->file[RDCH_INI] == RDCH_A ||
            policy->file[RDCH_INI] != policy->file[RDCH_RDY]))
            return;
        if ((variant & 2) && policy->file[RDCH_INI] != RDCH_D)
            return;
        if ((variant & 16) && (policy->file[RDCH_RDY] == RDCH_A ||
                               policy->file[RDCH_RDY] == RDCH_V))
            return;
        if ((variant & 128) &&
            (!(variant & 32) || policy->file[RDCH_INI] != RDCH_V ||
             policy->file[RDCH_RDY] != RDCH_V))
            return;
    }
    fake_init(&store);
    if (policy->cross.count || policy->file[RDCH_X00] != RDCH_A)
        assert(fake_mkdir(&store, "RDCHXAR") == FAKE_OK);
    for (i = RDCH_INI; i < RDCH_NAMES; ++i) {
        if (policy->file[i] == RDCH_A)
            continue;
        bytes[0] = prefix[policy->file[i]];
        bytes[2] = (char)('a' + i);
        payload = bytes;
        len = sizeof(bytes);
        if (policy->cross.count && (i == RDCH_INI || i == RDCH_RDY)) {
            payload = original;
            len = sizeof(original);
        } else if ((variant & 32) && i == RDCH_RDY &&
                   policy->file[RDCH_RDY] == policy->file[RDCH_INI])
            bytes[2] = 'a';
        if (registry_adapter)
            assert(fake_reg_set(&store, i == RDCH_INI ? FAKE_C : FAKE_B,
                                payload, len) == FAKE_OK);
        else
            put(i, payload, len);
    }
    assert((registry_adapter ? fake_reg_flush(&store) : fake_namespace(&store))
           == FAKE_OK);
    baseline = store.durable;
    store.count_reads = 1;
    model_policy = policy;
    fake_restart(&store);
    model_first = &first;
    outcome = run_with(registry_adapter, 0, 0, policy->bindings,
                       policy->binding_count, policy->bak_covers, 0);
    assert(!model_first && outcome != RDCH_UNCONFIRMED);
    executed[first.row] = 1;
    edges = fake_edges(&store);
    if (first.action >= RDCH_CANONICAL)
        assert(outcome == first.action);
    if (outcome == RDCH_CANONICAL || outcome == RDCH_ABSENT) {
        assert((registry_adapter ? value_class(FAKE_C) :
                file_class(&store.durable, RDCH_INI)) ==
               (outcome == RDCH_CANONICAL ? RDCH_V : RDCH_A));
    }
    checkpoint_image = store.durable;
    for (cut = 1; cut <= edges; ++cut) {
        store.durable = baseline;
        fake_restart(&store);
        fake_arm_cut(&store, cut, FAKE_CUT);
        assert(run_with(registry_adapter, 0, 0, policy->bindings,
                        policy->binding_count, policy->bak_covers, 0) ==
               RDCH_UNCONFIRMED);
        fake_restart(&store);
        resume_setup = !registry_adapter &&
            policy->file[RDCH_INI] == RDCH_A && policy->setup_plan == RDCH_OK &&
            (policy->file[RDCH_RDY] == RDCH_D || policy->file[RDCH_RDY] == RDCH_L);
        resumed = run_with(registry_adapter, 0, 0, policy->bindings,
                           policy->binding_count, policy->bak_covers, 0);
        if (resumed != outcome)
            fprintf(stderr, "row %u action %d variant %u cut %lu: %d != %d\n",
                    first.row, first.action, variant, (unsigned long)cut,
                    resumed, outcome);
        assert(resumed == outcome);
        check_media(&checkpoint_image, registry_adapter);
        resumed = run_with(registry_adapter, 0, 0, policy->bindings,
                           policy->binding_count, policy->bak_covers, 0);
        if (resumed != outcome)
            fprintf(stderr, "repeat row %u action %d variant %u cut %lu: %d != %d\n",
                    first.row, first.action, variant, (unsigned long)cut,
                    resumed, outcome);
        assert(resumed == outcome);
        check_media(&checkpoint_image, registry_adapter);
        resume_setup = 0;
    }
    /* The same first action must exercise both later authority outcomes. */
    if ((variant == 4 || variant == 5) && first.action == RDCH_DELETE_NEW &&
        policy->file[RDCH_INI] == RDCH_A && policy->file[RDCH_NEW] == RDCH_D &&
        policy->file[RDCH_RDY] == RDCH_D && policy->file[RDCH_BAK] == RDCH_V &&
        policy->file[RDCH_BAD] == RDCH_A) {
        assert(outcome == (variant == 4 ? RDCH_DAMAGED : RDCH_CANONICAL));
        new_cleanup_variants |= 1u << (variant - 4);
    }
    model_policy = NULL;
}

static void setup_cleanup_cuts(void)
{
    rdch_u32 cut, edges;
    const FakeImage *image;

    fake_init(&store);
    put(RDCH_BAK, backup_settings, sizeof(backup_settings));
    put(RDCH_RDY, damaged, sizeof(damaged));
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    store.count_reads = 1;
    resume_setup = 1;
    fake_restart(&store);
    assert(run(0, 0, 1) == RDCH_CANONICAL);
    edges = fake_edges(&store);
    exact(RDCH_INI, selected_settings, sizeof(selected_settings));
    for (cut = 1; cut <= edges; ++cut) {
        store.durable = baseline;
        fake_restart(&store);
        fake_arm_cut(&store, cut, FAKE_CUT);
        assert(run(0, 0, 1) == RDCH_UNCONFIRMED);
        fake_restart(&store);
        image = &store.durable;
        assert(file_class(image, RDCH_INI) != RDCH_V ||
               !entry(image, paths[RDCH_RDY]));
        assert(run(0, 0, 1) == RDCH_CANONICAL);
        exact(RDCH_INI, selected_settings, sizeof(selected_settings));
        exact(RDCH_BAK, backup_settings, sizeof(backup_settings));
        checkpoint_image = store.durable;
        assert(run(0, 0, 1) == RDCH_CANONICAL);
        same_evidence(&store.durable, &checkpoint_image);
    }
    resume_setup = 0;
}

static void published_cross_resume(void)
{
    rdch_u32 cut, edges;

    fake_init(&store);
    put(RDCH_INI, original, sizeof(original));
    assert(fake_link(&store, paths[RDCH_INI], paths[RDCH_BAK]) == FAKE_OK);
    assert(fake_mkdir(&store, "RDCHXAR") == FAKE_OK);
    assert(fake_rename(&store, paths[RDCH_INI], paths[RDCH_X00]) == FAKE_OK);
    assert(fake_rename(&store, paths[RDCH_BAK], paths[RDCH_X01]) == FAKE_OK);
    put(RDCH_RDY, staged, sizeof(staged));
    assert(fake_rename(&store, paths[RDCH_RDY], paths[RDCH_INI]) == FAKE_OK);
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    store.count_reads = 1;
    fake_restart(&store);
    assert(run(0, 1, 1) == RDCH_CANONICAL);
    edges = fake_edges(&store);
    for (cut = 1; cut <= edges; ++cut) {
        fake_restart(&store);
        fake_arm_cut(&store, cut, FAKE_CUT);
        assert(run(0, 1, 1) == RDCH_UNCONFIRMED);
        fake_restart(&store);
        assert(run(0, 1, 1) == RDCH_CANONICAL);
        unchanged();
    }
    assert(fake_delete(&store, paths[RDCH_INI]) == FAKE_OK);
    put(RDCH_INI, "V z", sizeof("V z"));
    assert(fake_namespace(&store) == FAKE_OK);
    baseline = store.durable;
    assert(run(0, 1, 1) == RDCH_UNRESOLVED);
    unchanged();
}

static void named_scenarios(void)
{
    ordered();
    barrier_before_guard();
    phase_cases();
    durable_cases();
    durable_refusals();
    rollback_cleanup();
    torn_cross_cases();
    injected_cases();
    final_readback();
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        if (strcmp(argv[1], "sources") == 0)
            source_precedence();
        else if (strcmp(argv[1], "guards") == 0)
            action_guards();
        else if (strcmp(argv[1], "salvage") == 0)
            salvage_guards();
        else if (strcmp(argv[1], "phases") == 0)
            phase_cases();
        else if (strcmp(argv[1], "archive") == 0)
            archive_before_authorization();
        else if (strcmp(argv[1], "setup") == 0)
            setup_cleanup_cuts();
        else if (strcmp(argv[1], "cross") == 0)
            published_cross_resume();
        else if (strcmp(argv[1], "scenarios") == 0)
            named_scenarios();
        else
            enumerate(strcmp(argv[1], "pure") != 0);
        return 0;
    }
    action_guards();
    salvage_guards();
    source_precedence();
    archive_before_authorization();
    setup_cleanup_cuts();
    published_cross_resume();
    named_scenarios();
    enumerate(1);
    puts("recovery table, ordered cases and durable cuts passed");
    return 0;
}
