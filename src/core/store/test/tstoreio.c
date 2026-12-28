/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
/* The shared test runner links only the generic fault model. */
#include "storefile.c"
#include "storereg_fake.c"
#include "rdchcrc.h"

static struct rdch_storefile file;
static struct rdch_storeio store;
static char scratch[RDCH_INI_MAX], image[RDCH_INI_MAX];
static const char old_ini[] = ";RDCHID-STORE=1\r\n[RDCHID]\r\nSpeed=1\r\n[End]\r\n";
static const char new_ini[] = ";RDCHID-STORE=1\r\n[RDCHID]\r\nSpeed=2\r\n[End]\r\n";
static const struct rdch_ini_edit edit = {"Speed", "2", 0, 0, 0, 0, 0, 0};

static void start(void)
{
    rdch_storefile_init(&file);
    rdch_storeio_init(&store, &rdch_storefile_ops, &file, scratch,
                      sizeof scratch, image, sizeof image);
}

static void seed(enum rdch_recover_name name, const char *bytes)
{
    const char *path = rdch_storefile_name(name);
    assert(fake_create(&file.disk, path) == FAKE_OK);
    assert(fake_write(&file.disk, path, 0, bytes, strlen(bytes)) == FAKE_OK);
    assert(fake_flush_data(&file.disk, path) == FAKE_OK);
    assert(fake_close(&file.disk, path) == FAKE_OK);
    assert(fake_namespace(&file.disk) == FAKE_OK);
}

static int matches(enum rdch_recover_name name, const char *bytes)
{
    int equal;
    return fake_matches(&file.disk, rdch_storefile_name(name), bytes,
                        strlen(bytes), &equal) == FAKE_OK && equal;
}

static enum rdch_store_outcome save(void)
{
    struct rdch_store_write request = {0};
    request.edit = &edit;
    return rdch_store_run(&store, 0, &request);
}

static void environments(void)
{
    unsigned i;
    static const unsigned modes[] = {
        RDCH_ENV_WIN_REAL, RDCH_ENV_WIN_STANDARD, RDCH_ENV_WIN_ENHANCED,
        RDCH_ENV_WIN_BOX, RDCH_ENV_WIN_4680
    };
    for (i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        start();
        file.env.flags = modes[i] | RDCH_ENV_SWITCHER;
        assert(save() == RDCH_STORE_DOS_WINDOWS);
        file.sharing = 1;
        assert(save() == RDCH_STORE_DOS_WINDOWS);
        assert(!file.trace[0] && !fake_edges(&file.disk));
    }
    start();
    file.env.flags = RDCH_ENV_DESQVIEW;
    assert(save() == RDCH_STORE_EXIT_DOS);
    file.env.flags = RDCH_ENV_SWITCHER;
    assert(save() == RDCH_STORE_EXIT_DOS);
    file.env.flags = RDCH_ENV_AMBIGUOUS;
    assert(save() == RDCH_STORE_EXIT_DOS);
    assert(!file.trace[0]);
    file.env.flags = 0;
    file.probe = 5;
    assert(save() == RDCH_STORE_UNAVAILABLE);
    file.extended = 32;
    assert(save() == RDCH_STORE_SAVED);
    start();
    assert(save() == RDCH_STORE_SAVED);
    start();
    file.env.route = RDCH_STORE_WIN16;
    file.env.flags = RDCH_ENV_WIN_STANDARD | RDCH_ENV_QUALIFIED;
    assert(save() == RDCH_STORE_SAVED);
    start();
    file.env.route = RDCH_STORE_WIN32;
    assert(save() == RDCH_STORE_UNAVAILABLE);
    file.probe = 5;
    assert(save() == RDCH_STORE_UNAVAILABLE);
    file.sharing = 1;
    assert(save() == RDCH_STORE_SAVED);
}

static enum rdch_store_outcome paired_step(void *context,
                                           enum rdch_store_outcome outcome)
{
    struct rdch_storefile *f = context;
    assert(f->vxd_held && f->gat_held && f->mutex_held);
    assert(outcome == RDCH_STORE_ABSENT);
    trace(f, 'S');
    return outcome;
}

static void gates(void)
{
    start();
    file.env.route = RDCH_STORE_WIN16;
    file.env.flags = RDCH_ENV_WIN_ENHANCED | RDCH_ENV_QUALIFIED;
    assert(rdch_store_run(&store, 1, 0) == RDCH_STORE_EXIT_DOS);
    file.env.flags |= RDCH_ENV_GATE;
    file.vxd_busy = 1;
    assert(rdch_store_run(&store, 1, 0) == RDCH_STORE_BUSY);
    assert(store.owner_kind == 2 && !store.restart_hint);
    assert(rdch_store_run(&store, 1, 0) == RDCH_STORE_BUSY);
    assert(store.restart_hint);
    file.vxd_busy = 0;
    file.gat_busy = 1;
    assert(rdch_store_run(&store, 1, 0) == RDCH_STORE_BUSY);
    assert(!store.owner_kind && !file.vxd_held && !fake_edges(&file.disk));
    file.gat_busy = 0;
    /* A delayed release from the old task cannot release the successor. */
    {
        rdch_u32 stale = file.last_token, successor = 0, refused = 0;
        unsigned owner = 0;
        assert(rdch_storefile_ops.try386(&file, &successor, &owner) == RDCH_IO_OK);
        rdch_storefile_ops.release386(&file, stale);
        assert(rdch_storefile_ops.try386(&file, &refused, &owner) == RDCH_IO_BUSY);
        assert(owner == 2 && !refused);
        rdch_storefile_ops.release386(&file, successor);
    }
    file.mutex = RDCH_IO_BUSY;
    file.trace[0] = 0;
    assert(rdch_store_run(&store, 1, 0) == RDCH_STORE_BUSY);
    assert(!strcmp(file.trace, "VGPMgv") && !fake_edges(&file.disk));
    file.mutex = RDCH_IO_ABANDONED;
    file.trace[0] = 0;
    assert(rdch_store_run_paired(&store, 0, paired_step, &file) == RDCH_STORE_ABSENT);
    assert(!strcmp(file.trace, "VGPMSmgv"));
}

static int durable_matches(enum rdch_recover_name name, const char *bytes)
{
    const FakeImage *disk = fake_image(&file.disk, 1);
    char data[sizeof old_ini];
    rdch_u32 size;
    const char *path = names[name];

    return fake_image_size(disk, path, &size) == FAKE_OK &&
           size == strlen(bytes) && size <= sizeof data &&
           fake_image_read(disk, path, 0, data, size) == FAKE_OK &&
           !memcmp(data, bytes, (size_t)size);
}

static void cuts(void)
{
    rdch_u32 edge, count;
    start();
    seed(RDCH_INI, old_ini);
    fake_restart(&file.disk);
    file.disk.count_reads = 1;
    assert(save() == RDCH_STORE_SAVED);
    count = fake_edges(&file.disk);
    for (edge = 0; edge <= count; ++edge) {
        enum rdch_store_outcome interrupted;
        rdch_u32 mutations, size;
        const char *expected;

        start();
        seed(RDCH_INI, old_ini);
        file.disk.count_reads = 1;
        fake_arm_cut(&file.disk, edge, FAKE_CUT);
        interrupted = save();
        assert(file.disk.crashed);
        assert(interrupted == RDCH_STORE_UNAVAILABLE ||
               interrupted == RDCH_STORE_UNCONFIRMED);

        if (durable_matches(RDCH_INI, new_ini)) {
            expected = new_ini;
        } else if (durable_matches(RDCH_INI, old_ini)) {
            expected = old_ini;
        } else {
            assert(fake_image_size(fake_image(&file.disk, 1), names[RDCH_INI],
                                   &size) == FAKE_MISSING);
            assert(durable_matches(RDCH_RDY, new_ini) &&
                   durable_matches(RDCH_BAK, old_ini));
            expected = new_ini;
        }
        fake_restart(&file.disk);
        assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
        assert(matches(RDCH_INI, expected));
        assert(fake_size(&file.disk, names[RDCH_NEW], &size) == FAKE_MISSING);
        assert(fake_size(&file.disk, names[RDCH_RDY], &size) == FAKE_MISSING);
        mutations = file.journal_mutations;
        assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
        assert(file.journal_mutations == mutations && matches(RDCH_INI, expected));
        if (expected == old_ini) {
            fake_restart(&file.disk);
            assert(save() == RDCH_STORE_SAVED);
        }
        assert(matches(RDCH_INI, new_ini));
    }
}

static void failures(void)
{
    struct rdch_ini_span bytes;
    start();
    seed(RDCH_INI, old_ini);
    fake_fail(&file.disk, FAKE_OP_NAMESPACE, 5, FAKE_IO);
    assert(save() == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_INI, new_ini));
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);

    start();
    seed(RDCH_INI, old_ini);
    file.rotation_denials = 3;
    file.tick = RDCH_STORE_TICKS_PER_DAY - 2;
    assert(save() == RDCH_STORE_SAVED);
    assert(file.tick < 20 && file.tick_reads == 12 && file.rotation_attempts == 4);
    start();
    seed(RDCH_INI, old_ini);
    file.rotation_denials = 4;
    assert(save() == RDCH_STORE_UNCONFIRMED);
    assert(file.rotation_attempts == 4 && file.tick_reads == 12);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_RDY, new_ini));
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(matches(RDCH_INI, old_ini));

    start();
    seed(RDCH_BAK, old_ini);
    file.env.route = RDCH_STORE_WIN32;
    assert(rdch_store_read(&store, &bytes) == RDCH_STORE_BACKUP);
    assert(file.elapsed == 2000 && !file.trace[0]);
    assert(bytes.len == strlen(old_ini) && !memcmp(bytes.data, old_ini, bytes.len));
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNAVAILABLE);
    file.sharing = 1;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(matches(RDCH_BAK, old_ini));

    start();
    seed(RDCH_INI, old_ini);
    fake_disk_limit(&file.disk, 8);
    assert(save() == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_INI, old_ini));
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(matches(RDCH_INI, old_ini));
}

static unsigned authorized, applied, ended;

static enum rdch_recover_fact authorize(void *context, const char *bytes,
                                        rdch_u32 length)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held && bytes && length);
    ++authorized;
    return RDCH_OK;
}

static enum rdch_store_outcome apply(void *context, const char *bytes,
                                     rdch_u32 length)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held);
    assert(match_file(f, RDCH_INI, bytes, length) == RDCH_IDENTICAL);
    ++applied;
    return RDCH_STORE_SAVED;
}

static enum rdch_recover_fact replace_baseline(void *context, const char *bytes,
                                               rdch_u32 length)
{
    assert(authorize(context, bytes, length) == RDCH_OK);
    assert(fake_delete(&file.disk, names[RDCH_INI]) == FAKE_OK);
    seed(RDCH_INI, "Speed=3\r\n");
    return RDCH_OK;
}

static void changed_baseline(void)
{
    struct rdch_store_write request = {0};

    start();
    seed(RDCH_INI, old_ini);
    request.edit = &edit;
    request.authorize = replace_baseline;
    request.apply = apply;
    request.context = &file;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_INI, "Speed=3\r\n") && !file.rotation_attempts);
}

static void end(void *context)
{
    struct rdch_storefile *f = context;
    assert(f->gat_held);
    ++ended;
}

static int plan(void *context, struct rdch_storeio *s,
                const struct rdch_recover_decision *d)
{
    int cross = *(int *)context;
    struct rdch_recover_observation *o = &s->observation;

    switch (d->arg) {
    case RDCH_READ_CROSS:
        if (!cross)
            return 0;
        if (o->file[RDCH_INI] != RDCH_V || o->file[RDCH_BAK] != RDCH_V ||
            compare_files(&file, RDCH_INI, RDCH_BAK) != RDCH_IDENTICAL ||
            !matches(RDCH_INI, old_ini))
            return 0;
        o->cross.confirmed = RDCH_OK;
        o->cross.directory = RDCH_NO;
        o->cross.count = 2;
        o->cross.first = o->cross.source[0] = RDCH_INI;
        o->cross.second = o->cross.source[1] = RDCH_BAK;
        o->cross.target[0] = RDCH_X00;
        o->cross.target[1] = RDCH_X01;
        return 1;
    case RDCH_READ_INVENTORY: o->inventory = RDCH_OK; return 1;
    case RDCH_READ_COVERAGE: o->bak_covers = RDCH_OK; return 1;
    case RDCH_READ_CANDIDATE:
        o->candidate[d->first - 1] =
            rdch_store_rebuild(s, cross ? RDCH_INI : RDCH_BAK, 0, d->first);
        return 1;
    case RDCH_READ_AUTHORIZATION:
        o->authorization = authorize(&file, s->image, s->length);
        return 1;
    default: return 0;
    }
}

static void repair_paths(void)
{
    struct rdch_store_repair repair = {plan, 0, 0, 0, 0};
    struct rdch_store_write request = {0};
    const char rebuilt[] =
        ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=1\r\n[RDCHID]\r\nSpeed=1\r\n[End]\r\n";
    int cross = 1;

    start();
    seed(RDCH_INI, old_ini);
    assert(fake_link(&file.disk, names[RDCH_INI], names[RDCH_BAK]) == FAKE_OK);
    assert(fake_namespace(&file.disk) == FAKE_OK);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNRESOLVED);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_BAK, old_ini));
    repair.context = &cross;
    store.repair = &repair;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(store.shared_warning && matches(RDCH_INI, rebuilt));
    assert(matches(RDCH_X00, old_ini) && matches(RDCH_X01, old_ini));
    assert(fake_delete(&file.disk, names[RDCH_X00]) == FAKE_OK);
    assert(matches(RDCH_INI, rebuilt));

    start();
    assert(fake_mkdir(&file.disk, "RDCHXAR") == FAKE_OK);
    seed(RDCH_X00, old_ini);
    assert(fake_link(&file.disk, names[RDCH_X00], names[RDCH_X01]) == FAKE_OK);
    seed(RDCH_RDY, rebuilt);
    fake_restart(&file.disk);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(store.shared_warning && matches(RDCH_INI, rebuilt));
    assert(matches(RDCH_X00, old_ini) && matches(RDCH_X01, old_ini));

    start();
    seed(RDCH_BAK, old_ini);
    cross = 0;
    store.repair = &repair;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(matches(RDCH_INI, rebuilt) && matches(RDCH_BAK, old_ini));

    start();
    seed(RDCH_INI, old_ini);
    authorized = applied = ended = 0;
    request.edit = &edit;
    request.authorize = authorize;
    request.apply = apply;
    request.end = end;
    request.context = &file;
    fake_fail(&file.disk, FAKE_OP_NAMESPACE, 5, FAKE_IO);
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_UNCONFIRMED);
    assert(authorized == 1 && applied == 0 && ended == 1);
    {
        const struct rdch_ini_span wanted = {new_ini, sizeof new_ini - 1};
        const struct rdch_ini_span baseline = {old_ini, sizeof old_ini - 1};

        assert(matches(RDCH_INI, new_ini));
        fake_fail(&file.disk, FAKE_OP_NAMESPACE, 1, FAKE_IO);
        assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_UNCONFIRMED);
        assert(!applied && authorized == 1);
        fake_fail(&file.disk, FAKE_OP_NAMESPACE, 1, FAKE_IO);
        assert(rdch_store_confirm(&store, 0, &wanted, &baseline, 0) ==
               RDCH_STORE_UNCONFIRMED);
        assert(!applied && matches(RDCH_INI, new_ini));
        assert(rdch_store_confirm(&store, 0, &wanted, &baseline, 0) == RDCH_STORE_SAVED);
        assert(!applied && matches(RDCH_INI, new_ini));
    }
}

static enum rdch_store_io_result cut_rdy_delete(
    void *context, enum rdch_recover_name name)
{
    if (name == RDCH_RDY)
        fake_arm_cut(&file.disk, 2, FAKE_CUT);
    return remove_file(context, name);
}

static enum rdch_store_io_result cut_promotion(
    void *context, enum rdch_recover_name from, enum rdch_recover_name to)
{
    if (from == RDCH_RDY && to == RDCH_INI)
        fake_arm_cut(&file.disk, 1, FAKE_PUBLISH_RENAME);
    return rename_file(context, from, to);
}

static int setup_plan(void *context, struct rdch_storeio *s,
                      const struct rdch_recover_decision *d)
{
    static const struct rdch_ini_span settings = {
        "[RDCHID]\r\nSpeed=2\r\n", sizeof "[RDCHID]\r\nSpeed=2\r\n" - 1
    };
    static const struct rdch_ini_replacements empty = {0, 0, 0};
    int ordinary = 0;

    switch (d->arg) {
    case RDCH_READ_SETUP:
        s->observation.setup_plan =
            *(const int *)context && matches(RDCH_BAK, old_ini) ? RDCH_OK : RDCH_NO;
        return 1;
    case RDCH_READ_CANDIDATE:
        if (d->row == 13) {
            s->observation.candidate[d->first - 1] =
                rdch_store_build_repair(s, d->row, d->first, &settings, &empty);
            return 1;
        }
        break;
    default:
        break;
    }
    return plan(&ordinary, s, d);
}

static void resume_setup_cleanup(void)
{
    static const char rebuilt[] =
        ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=1\r\n[RDCHID]\r\nSpeed=2\r\n[End]\r\n";
    static const struct rdch_store_resume resume = {1, {0, 0}, {{0, 0}}};
    struct rdch_store_ops ops = rdch_storefile_ops;
    int confirmed = 1;
    struct rdch_store_repair repair = {setup_plan, 0, 0, 0, 0};
    rdch_u32 size, mutations;

    start();
    seed(RDCH_BAK, old_ini);
    seed(RDCH_RDY, "[RDCHID]\r\nSpeed=1\r\n");
    seed(RDCH_BAD, "pending damage");
    repair.context = &confirmed;
    ops.remove = cut_rdy_delete;
    store.ops = &ops;
    store.repair = &repair;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNCONFIRMED);
    assert(file.disk.crashed);

    fake_restart(&file.disk);
    assert(fake_size(&file.disk, names[RDCH_RDY], &size) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_INI], &size) == FAKE_MISSING);
    assert(matches(RDCH_BAK, old_ini));
    store.ops = &rdch_storefile_ops;
    store.resume = &resume;
    /* The confirmed setup continuation must still be revalidated. */
    mutations = file.journal_mutations;
    confirmed = 0;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(file.journal_mutations == mutations);

    confirmed = 1;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(matches(RDCH_INI, rebuilt) && matches(RDCH_BAK, old_ini));
    assert(matches(RDCH_B00, "pending damage"));

    start();
    seed(RDCH_BAK, old_ini);
    store.repair = &repair;
    store.resume = &resume;
    confirmed = 0;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(!file.journal_mutations && matches(RDCH_BAK, old_ini));
}

static int cross_resume_plan(void *context, struct rdch_storeio *s,
                             const struct rdch_recover_decision *d)
{
    struct rdch_recover_cross *cross = &s->observation.cross;

    if (d->arg != RDCH_READ_CROSS)
        return plan(context, s, d);
    cross->confirmed = RDCH_OK;
    cross->directory = RDCH_OK;
    cross->count = 2;
    cross->first = cross->source[0] = RDCH_INI;
    cross->second = cross->source[1] = RDCH_BAK;
    cross->target[0] = RDCH_X00;
    cross->target[1] = RDCH_X01;
    return 1;
}

static void resume_cross_publication(void)
{
    static const char rebuilt[] =
        ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=1\r\n[RDCHID]\r\nSpeed=1\r\n[End]\r\n";
    static const char other[] =
        ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=1\r\n[RDCHID]\r\nSpeed=2\r\n[End]\r\n";
    struct rdch_store_resume resume = {
        0, {rebuilt, sizeof rebuilt - 1},
        {{old_ini, sizeof old_ini - 1}, {old_ini, sizeof old_ini - 1}}
    };
    struct rdch_store_ops ops = rdch_storefile_ops;
    int cross = 1;
    struct rdch_store_repair repair = {plan, 0, 0, 0, 0};
    rdch_u32 mutations, size;

    start();
    seed(RDCH_INI, old_ini);
    assert(fake_link(&file.disk, names[RDCH_INI], names[RDCH_BAK]) == FAKE_OK);
    assert(fake_namespace(&file.disk) == FAKE_OK);
    repair.context = &cross;
    ops.rename = cut_promotion;
    store.ops = &ops;
    store.repair = &repair;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNCONFIRMED);
    assert(file.disk.crashed);

    fake_restart(&file.disk);
    assert(matches(RDCH_INI, rebuilt));
    assert(matches(RDCH_X00, old_ini) && matches(RDCH_X01, old_ini));
    assert(fake_size(&file.disk, names[RDCH_RDY], &size) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_BAK], &size) == FAKE_MISSING);
    store.ops = &rdch_storefile_ops;
    store.resume = &resume;
    repair.observe = cross_resume_plan;
    mutations = file.journal_mutations;
    fake_fail(&file.disk, FAKE_OP_NAMESPACE, 2, FAKE_IO);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNCONFIRMED);
    assert(file.journal_mutations == mutations);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(store.shared_warning && matches(RDCH_INI, rebuilt));
    assert(matches(RDCH_X00, old_ini) && matches(RDCH_X01, old_ini));
    assert(file.journal_mutations == mutations);

    resume.archive[1].data = new_ini;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNRESOLVED);
    resume.archive[1].data = old_ini;
    resume.replacement.data = other;
    resume.replacement.len = sizeof other - 1;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNRESOLVED);
    assert(file.journal_mutations == mutations);
}

/* A fixture supplies the confirmed settings and live authority as Setup would. */
static const char *const repair_ids[] = {"USB_A", "USB_B"};
static const char *const repair_settings[] = {"Speed=3", "Speed=1", "Speed=3", "Speed=3"};
static const enum rdch_recover_name repair_sources[] = {RDCH_INI, RDCH_BAD};

static int binding_plan(void *context, struct rdch_storeio *s,
                        const struct rdch_recover_decision *d)
{
    static const struct rdch_recover_binding authority[] = {
        {1, 1, RDCH_OK}, {1, 1, RDCH_OK}
    };
    static const struct rdch_recover_source from_ini[] = {
        {1u << RDCH_INI, RDCH_INI}, {1u << RDCH_INI, RDCH_INI}
    };
    static const struct rdch_recover_source from_bad[] = {
        {1u << RDCH_BAD, RDCH_BAD}, {1u << RDCH_BAD, RDCH_BAD}
    };
    static const struct rdch_recover_source resets[] = {
        {0, RDCH_NAMES}, {0, RDCH_NAMES}
    };
    const unsigned scenario = *(unsigned *)context;
    const enum rdch_recover_name source = repair_sources[scenario == 3];
    struct rdch_ini ini;
    struct rdch_ini_binding bindings[2];
    struct rdch_ini_replacements set = {0, 2, 0};
    struct rdch_ini_section section;
    struct rdch_ini_span settings;
    rdch_u32 offset = 0;
    unsigned i;

    set.bindings = bindings;
    switch (d->arg) {
    case RDCH_READ_SETUP:
        s->observation.setup_plan = RDCH_OK;
        return 1;
    case RDCH_READ_AUTHORITY:
        s->observation.binding_scope = RDCH_OK;
        s->observation.bindings = authority;
        s->observation.binding_count = 2;
        return 1;
    case RDCH_READ_AUTHORIZATION:
        s->observation.authorization = RDCH_OK;
        return 1;
    case RDCH_READ_CANDIDATE:
        s->observation.binding_sources =
            scenario == 2 ? resets : scenario == 3 ? from_bad : from_ini;
        assert(rdch_store_repair_source(s, source, &ini) == RDCH_D);
        assert(rdch_ini_salvage_section(&ini, 0, &section));
        assert(section.intact == (scenario != 1));
        if (section.intact) {
            static char selected[128];
            settings.len = section.end - section.start;
            assert(settings.len <= sizeof selected);
            memcpy(selected, ini.bytes.data + section.start, settings.len);
            settings.data = selected;
        } else {
            settings.data = old_ini;
            settings.len = sizeof old_ini - 1;
        }
        for (i = 0; i < 2; ++i) {
            assert(rdch_ini_salvage_binding(&ini, offset, &bindings[i]));
            assert(bindings[i].identified && bindings[i].valid == (scenario != 2));
            offset = bindings[i].end;
            bindings[i].id.data = repair_ids[i];
            if (scenario == 2) {
                memset(bindings[i].record, 0, RDCH_CAL_BYTES);
                bindings[i].record[0] = 1;
                bindings[i].record[2] = RDCH_CAL_BYTES;
            }
            bindings[i].record[60] = 12;
        }
        set.count = 1;
        assert(rdch_store_build_repair(s, d->row, d->first,
                                       scenario == 2 ? 0 : &settings, &set) ==
               RDCH_COMPARE_FAILED);
        set.count = 2;
        if (scenario != 2) {
            bindings[0].record[60] = 1;
            assert(rdch_store_build_repair(s, d->row, d->first, &settings, &set) ==
                   RDCH_COMPARE_FAILED);
            bindings[0].record[60] = 12;
        }
        s->observation.candidate[d->first - 1] =
            rdch_store_build_repair(s, d->row, d->first,
                                    scenario == 2 ? 0 : &settings, &set);
        return 1;
    default:
        return 0;
    }
}

static void salvage_repairs(void)
{
    static const char base[] = "[RDCHID]\r\nSpeed=3\r\n";
    struct rdch_store_repair repair = {binding_plan, 0, 0, 0, 0};
    struct rdch_ini_binding bindings[2] = {0}, found;
    struct rdch_ini_replacements set = {0, 2, 0};
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_span bytes;
    struct rdch_ini ini;
    char damaged[1024];
    rdch_u32 length, offset;
    unsigned i, scenario;

    for (i = 0; i < 2; ++i) {
        bindings[i].id.data = repair_ids[i];
        bindings[i].id.len = 5;
        bindings[i].record[0] = 1;
        bindings[i].record[2] = RDCH_CAL_BYTES;
        bindings[i].record[50] = (rdch_u8)(1 + i);
        bindings[i].record[60] = (rdch_u8)(9 + i);
    }
    set.bindings = bindings;
    repair.context = &scenario;
    for (scenario = 0; scenario < 4; ++scenario) {
        start();
        rdch_ini_parse(&ini, base, sizeof base - 1);
        assert(rdch_ini_build_set(&ini, &edit, &set, damaged,
                                  sizeof damaged - 1, &length) == RDCH_INI_CANONICAL);
        damaged[length] = 0;
        if (scenario == 0 || scenario == 3)
            damaged[length - (sizeof "[End]\r\n" - 1)] = 0;
        else if (scenario == 1)
            *strchr(strstr(damaged, "Speed"), '=') = ' ';
        else {
            assert(rdch_ini_parse(&ini, damaged, length) == RDCH_INI_CANONICAL);
            offset = 0;
            for (i = 0; i < 2; ++i) {
                assert(rdch_ini_next(&ini, offset, &found));
                damaged[found.end - 3] = 'Z';
                offset = found.end;
            }
        }
        seed(repair_sources[scenario == 3], damaged);
        if (scenario == 1)
            seed(RDCH_BAK, old_ini);
        store.repair = &repair;
        assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
        assert(matches(RDCH_B00, damaged));
        assert(rdch_store_read(&store, &bytes) == RDCH_STORE_CANONICAL);
        assert(bytes.len < sizeof damaged);
        memcpy(damaged, bytes.data, bytes.len);
        damaged[bytes.len] = 0;
        assert(strstr(damaged, repair_settings[scenario]) != 0);
        assert(rdch_ini_parse(&ini, bytes.data, bytes.len) == RDCH_INI_CANONICAL);
        offset = 0;
        for (i = 0; i < 2; ++i) {
            assert(rdch_ini_next(&ini, offset, &found));
            assert(found.valid && found.sealed && found.record[60] == 12);
            assert(found.record[50] == (scenario == 2 ? 0 : 1 + i));
            assert(found.id.len == 5 && !memcmp(found.id.data, repair_ids[i], 5));
            offset = found.end;
        }
        assert(!rdch_ini_next(&ini, offset, &found));
    }
}

static unsigned quarantined, failed_read, failed_compare;

static enum rdch_store_io_result quarantine(void *context,
                                            enum rdch_recover_name from,
                                            enum rdch_recover_name to)
{
    enum rdch_store_io_result io = rename_file(context, from, to);

    if (io == RDCH_IO_OK && from == RDCH_INI && to == RDCH_BAD)
        quarantined = 1;
    return io;
}

static enum rdch_store_io_result read_after_quarantine(
    void *context, enum rdch_recover_name name, char *out,
    rdch_u32 capacity, rdch_u32 *length)
{
    if (quarantined && name == RDCH_BAD && !failed_read) {
        failed_read = 1;
        return RDCH_IO_ERROR;
    }
    return read_file(context, name, out, capacity, length);
}

static enum rdch_recover_compare compare_after_quarantine(
    void *context, enum rdch_recover_name first, enum rdch_recover_name second)
{
    if (quarantined && first == RDCH_BAK && second == RDCH_BAD) {
        ++failed_compare;
        return RDCH_COMPARE_FAILED;
    }
    return compare_files(context, first, second);
}

static void quarantine_barrier(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    struct rdch_store_repair repair = {binding_plan, 0, 0, 0, 0};
    unsigned observation;
    unsigned scenario = 0;
    struct rdch_ini ini;
    struct rdch_ini_edit rebuild = {0};
    struct rdch_ini_binding bindings[2] = {0};
    struct rdch_ini_replacements set = {0, 2, 0};
    unsigned i;
    char input[1024];
    rdch_u32 length;

    set.bindings = bindings;
    /* Stage a verified repair before the quarantine, as required by row 10. */
    for (observation = 0; observation < 2; ++observation) {
        start();
        quarantined = failed_read = failed_compare = 0;
        ops.rename = quarantine;
        ops.read = observation ? read_after_quarantine : read_file;
        ops.compare = compare_after_quarantine;
        store.ops = &ops;
        repair.context = &scenario;
        store.repair = &repair;
        rdch_ini_parse(&ini, new_ini, sizeof new_ini - 1);
        for (i = 0; i < 2; ++i) {
            bindings[i].record[0] = 1;
            bindings[i].record[2] = RDCH_CAL_BYTES;
            bindings[i].record[60] = 2;
            bindings[i].id.len = 5;
            bindings[i].id.data = repair_ids[i];
        }
        assert(rdch_ini_build_set(&ini, &rebuild, &set, input, sizeof input, &length) ==
               RDCH_INI_CANONICAL);
        input[length - (sizeof "[End]\r\n" - 1)] = 0;
        seed(RDCH_INI, input);
        seed(RDCH_BAK, old_ini);
        assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNAVAILABLE);
        assert(quarantined && (observation ? failed_read && !failed_compare :
                                           failed_compare && !failed_read));
        fake_restart(&file.disk);
        assert(matches(RDCH_BAD, input) && matches(RDCH_BAK, old_ini));
    }
}

static void writes(void)
{
    struct rdch_store_write request = {0};
    struct rdch_ini_edit binding_edit = {0};
    struct rdch_ini_binding binding = {0}, readback;
    struct rdch_ini_span bytes;
    struct rdch_ini ini;
    const rdch_u32 revisions[] = {7, 10};
    char oversized[320];

    start();
    seed(RDCH_INI, new_ini);
    fake_fail(&file.disk, FAKE_OP_CREATE, 1, FAKE_IO);
    assert(save() == RDCH_STORE_SAVED);
    assert(file.disk.fail_count == 1 && matches(RDCH_INI, new_ini));

    start();
    seed(RDCH_INI, old_ini);
    seed(RDCH_NEW, "interrupted write");
    memset(oversized, '1', sizeof oversized - 1);
    oversized[sizeof oversized - 1] = 0;
    binding_edit.key = "Speed";
    binding_edit.value = oversized;
    request.edit = &binding_edit;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_TOO_LARGE);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_NEW, "interrupted write"));

    start();
    binding_edit.key = binding_edit.value = 0;
    binding_edit.binding = &binding;
    binding.id.data = "USB_TEST";
    binding.id.len = 8;
    binding.record[0] = 1;
    binding.record[2] = 64;
    request.producer_revision = 9;
    request.revisions = revisions;
    request.revision_count = 2;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_SAVED);
    assert(rdch_store_read(&store, &bytes) == RDCH_STORE_CANONICAL);
    assert(rdch_ini_parse(&ini, bytes.data, bytes.len) == RDCH_INI_CANONICAL);
    assert(rdch_ini_next(&ini, 0, &readback) && readback.record[60] == 11);
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_SAVED);
    assert(rdch_store_read(&store, &bytes) == RDCH_STORE_CANONICAL);
    assert(rdch_ini_parse(&ini, bytes.data, bytes.len) == RDCH_INI_CANONICAL);
    assert(rdch_ini_next(&ini, 0, &readback) && readback.record[60] == 12);
}

enum substitution_point { AFTER_CLOSE, AFTER_MARK, AFTER_ROTATE };
static enum substitution_point substitution;
static enum rdch_recover_name altered_name;
static unsigned alter_on_last_read;
static const char substitute_ini[] =
    ";RDCHID-STORE=1\r\n[RDCHID]\r\nSpeed=3\r\n[End]\r\n";

static enum rdch_store_io_result close_then_substitute(void *context)
{
    enum rdch_store_io_result io = close_new(context);

    if (io == RDCH_IO_OK && substitution == AFTER_CLOSE) {
        altered_name = RDCH_NEW;
        alter_on_last_read = 1;
    }
    return io;
}

static enum rdch_store_io_result rename_then_substitute(
    void *context, enum rdch_recover_name from, enum rdch_recover_name to)
{
    enum rdch_store_io_result io = rename_file(context, from, to);

    if (io == RDCH_IO_OK && ((substitution == AFTER_MARK && to == RDCH_RDY) ||
                             (substitution == AFTER_ROTATE && to == RDCH_BAK))) {
        altered_name = RDCH_RDY;
        alter_on_last_read = 1;
    }
    return io;
}

static enum rdch_store_io_result substitute_after_observation(
    void *context, enum rdch_recover_name name, rdch_u32 batch, rdch_u32 *size)
{
    enum rdch_store_io_result io = file_size(context, name, batch, size);

    if (alter_on_last_read && name == RDCH_X03 && batch == RDCH_STORE_LIVE) {
        alter_on_last_read = 0;
        assert(fake_write(&file.disk, names[altered_name], 0, substitute_ini,
                          sizeof substitute_ini - 1) == FAKE_OK);
    }
    return io;
}

static void changed_staging(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    rdch_u32 size;
    unsigned point;

    ops.close_new = close_then_substitute;
    ops.rename = rename_then_substitute;
    ops.size = substitute_after_observation;
    for (point = AFTER_CLOSE; point <= AFTER_ROTATE; ++point) {
        start();
        seed(RDCH_INI, old_ini);
        store.ops = &ops;
        substitution = (enum substitution_point)point;
        assert(save() == RDCH_STORE_UNCONFIRMED);
        assert(matches(altered_name, substitute_ini) && !alter_on_last_read);
        if (point == AFTER_ROTATE) {
            assert(matches(RDCH_BAK, old_ini));
            assert(fake_size(&file.disk, names[RDCH_INI], &size) == FAKE_MISSING);
        } else {
            assert(matches(RDCH_INI, old_ini) && !file.rotation_attempts);
        }
    }
}

static enum rdch_store_io_result timed_rotation(
    void *context, enum rdch_recover_name from, enum rdch_recover_name to)
{
    struct rdch_storefile *f = context;

    if (from == RDCH_INI && to == RDCH_BAK)
        assert(f->tick == 3UL * f->rotation_attempts);
    return rename_file(context, from, to);
}

static void fast_poll_clock(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    struct rdch_ini_span bytes;

    start();
    ops.rename = timed_rotation;
    store.ops = &ops;
    file.polls_per_tick = 2000000UL;
    file.rotation_denials = 3;
    seed(RDCH_INI, old_ini);
    assert(save() == RDCH_STORE_SAVED);
    assert(file.rotation_attempts == 4 && file.tick == 9);
    assert(!file.gat_held && matches(RDCH_INI, new_ini));

    start();
    file.polls_per_tick = 2000000UL;
    seed(RDCH_BAK, old_ini);
    assert(rdch_store_read(&store, &bytes) == RDCH_STORE_BACKUP);
    assert(file.tick == 36 && !file.trace[0]);
    assert(bytes.len == sizeof old_ini - 1 && !memcmp(bytes.data, old_ini, bytes.len));
}

static void stopped_clock(void)
{
    struct rdch_ini_span bytes;

    start();
    file.env.route = RDCH_STORE_WIN16;
    file.env.flags = RDCH_ENV_WIN_ENHANCED | RDCH_ENV_QUALIFIED | RDCH_ENV_GATE;
    file.stopped_clock = 1;
    file.rotation_denials = 1;
    seed(RDCH_INI, old_ini);
    assert(save() == RDCH_STORE_UNAVAILABLE);
    assert(file.rotation_attempts == 1 && file.tick_reads >= (1UL << 28));
    assert(!file.gat_held && !file.vxd_held);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_RDY, new_ini));
    start();
    file.stopped_clock = 1;
    assert(rdch_store_read(&store, &bytes) == RDCH_STORE_UNAVAILABLE);
    assert(file.tick_reads >= (1UL << 28));
    assert(!bytes.data && !file.gat_held);
}

static int replace_after_verify;

static enum rdch_store_io_result arm_after_repair_flush(
    void *context, enum rdch_recover_name name)
{
    enum rdch_store_io_result io = flush_file(context, name);

    if (io == RDCH_IO_OK && name == RDCH_INI)
        replace_after_verify = 1;
    return io;
}

static const char changed_repair_ini[] =
    ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=1\r\n[RDCHID]\r\nSpeed=3\r\n[End]\r\n";

static enum rdch_store_io_result replace_at_end_of_verification(
    void *context, enum rdch_recover_name name, rdch_u32 batch, rdch_u32 *size)
{
    struct rdch_storefile *f = context;
    enum rdch_store_io_result io = file_size(context, name, batch, size);

    /* A writer outside the gate can change INI after its digest was read. */
    if (replace_after_verify && name == RDCH_X03 && batch == RDCH_STORE_LIVE) {
        replace_after_verify = 0;
        assert(fake_write(&f->disk, names[RDCH_INI], 0, changed_repair_ini,
                          sizeof changed_repair_ini - 1) == FAKE_OK);
    }
    return io;
}

static enum rdch_store_outcome count_repair_apply(void *context, const char *bytes,
                                                  rdch_u32 length)
{
    assert(file.gat_held && context && bytes && length);
    ++applied;
    return RDCH_STORE_SAVED;
}

static void changed_before_repair_apply(void)
{
    int cross = 0;
    struct rdch_store_repair repair = {plan, count_repair_apply, 0, 0, 0};
    struct rdch_store_ops ops = rdch_storefile_ops;

    start();
    seed(RDCH_BAK, old_ini);
    repair.context = &cross;
    store.repair = &repair;
    applied = 0;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_SAVED);
    assert(applied == 1);

    start();
    seed(RDCH_BAK, old_ini);
    ops.flush = arm_after_repair_flush;
    ops.size = replace_at_end_of_verification;
    store.ops = &ops;
    store.repair = &repair;
    applied = 0;
    replace_after_verify = 0;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNCONFIRMED);
    assert(!applied && !replace_after_verify && !file.gat_held);
    assert(matches(RDCH_INI, changed_repair_ini) && matches(RDCH_BAK, old_ini));
}

static enum rdch_store_outcome interrupted_apply(void *context, const char *bytes,
                                                 rdch_u32 length)
{
    apply(context, bytes, length);
    fake_fail(&file.disk, FAKE_OP_NAMESPACE, 1, FAKE_IO);
    return RDCH_STORE_APPLY_EXPIRED;
}

static enum rdch_store_outcome stale_apply(void *context, const char *bytes,
                                           rdch_u32 length)
{
    apply(context, bytes, length);
    return RDCH_STORE_APPLY_STALE;
}

static enum rdch_store_outcome expired_apply(void *context, const char *bytes,
                                             rdch_u32 length)
{
    apply(context, bytes, length);
    return RDCH_STORE_APPLY_EXPIRED;
}

static void publication(void)
{
    struct rdch_store_write request = {0};
    const struct rdch_ini_span wanted = {new_ini, sizeof new_ini - 1};
    const struct rdch_ini_span baseline = {old_ini, sizeof old_ini - 1};

    start();
    seed(RDCH_INI, old_ini);
    request.edit = &edit;
    request.apply = interrupted_apply;
    request.context = &file;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_INI, new_ini));
    assert(rdch_store_confirm(&store, 0, &wanted, &baseline, 0) == RDCH_STORE_SAVED);

    start();
    request.apply = stale_apply;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_APPLY_STALE);
    assert(matches(RDCH_INI, new_ini) && !store.live_applied);

    start();
    request.apply = expired_apply;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_APPLY_EXPIRED);
    assert(matches(RDCH_INI, new_ini) && !store.live_applied);

    start();
    request.apply = apply;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_SAVED);
    assert(matches(RDCH_INI, new_ini) && store.live_applied);
    assert(rdch_store_confirm(&store, 0, &wanted, 0, 0) == RDCH_STORE_SAVED);
    assert(!store.live_applied);

    start();
    assert(rdch_store_confirm(&store, 0, &wanted, 0, 0) == RDCH_STORE_ROLLED_BACK);
    seed(RDCH_INI, old_ini);
    seed(RDCH_RDY, new_ini);
    assert(rdch_store_confirm(&store, 0, &wanted, &baseline, 0) ==
           RDCH_STORE_ROLLED_BACK);
    assert(matches(RDCH_INI, old_ini) && !matches(RDCH_RDY, new_ini));
}

static void publication_revision(void)
{
    struct rdch_ini_binding binding = {0};
    struct rdch_ini_edit insert = {0};
    struct rdch_store_write request = {0};
    struct rdch_ini_span wanted;
    char saved[512];

    start();
    request.edit = &insert;
    insert.binding = &binding;
    binding.id.data = "USB_TEST";
    binding.id.len = 8;
    binding.record[0] = 1;
    binding.record[2] = 64;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_SAVED);
    assert(store.length <= sizeof saved);
    memcpy(saved, image, store.length);
    wanted.data = saved;
    wanted.len = store.length;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_SAVED);
    assert(rdch_store_confirm(&store, 0, &wanted, 0, &binding.id) ==
           RDCH_STORE_SUPERSEDED);
    assert(rdch_store_confirm(&store, 0, &wanted, 0, 0) ==
           RDCH_STORE_SUPERSEDED);
}

static const struct rdch_recover_binding denied_binding = {0, 1, RDCH_NO};
static unsigned row12;

static int denied_plan(void *context, struct rdch_storeio *s,
                       const struct rdch_recover_decision *d)
{
    if (d->row == 12)
        ++row12;
    if (d->arg == RDCH_READ_INVENTORY) {
        s->observation.bindings = &denied_binding;
        s->observation.binding_count = 1;
    }
    return plan(context, s, d);
}

static enum rdch_store_outcome denied_apply(void *context, const char *bytes,
                                            rdch_u32 length)
{
    (void)context;
    (void)bytes;
    (void)length;
    ++applied;
    return RDCH_STORE_SAVED;
}

static void no_authority(void)
{
    static const char serial[] =
        "[Calibration COM4]\r\nProtocol=penmount\r\nRawXMin=0\r\n"
        "RawXMax=0\r\nRawYMin=0\r\nRawYMax=0\r\nTouchSwapXY=0\r\n"
        "TouchInvertX=0\r\nTouchInvertY=0\r\nTouchXMin=0\r\n"
        "TouchXMax=65535\r\nTouchYMin=0\r\nTouchYMax=65535\r\nVerified=19200\r\n";
    struct rdch_store_repair repair = {denied_plan, denied_apply, 0, 0, 0};
    struct rdch_ini_binding binding = {0}, found;
    struct rdch_ini_edit insert = {0};
    struct rdch_ini ini;
    struct rdch_ini_span bytes;
    rdch_u32 length, missing;
    int cross = 0;

    start();
    insert.binding = &binding;
    assert(rdch_ini_parse(&ini, serial, sizeof serial - 1) == RDCH_INI_LEGACY);
    assert(rdch_ini_next(&ini, 0, &binding) && rdch_ini_applicable(&binding, 3, 19200));
    binding.record[60] = 1;
    rdch_ini_parse(&ini, old_ini, sizeof old_ini - 1);
    assert(rdch_ini_build(&ini, &insert, image, sizeof image - 1, &length) ==
           RDCH_INI_CANONICAL);
    image[length] = 0;
    seed(RDCH_BAK, image);
    repair.context = &cross;
    applied = row12 = 0;
    store.repair = &repair;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(row12 == 2 && !applied);
    assert(fake_size(&file.disk, names[RDCH_INI], &missing) == FAKE_MISSING);
    assert(rdch_store_read_backup(&store, &bytes) == RDCH_STORE_BACKUP);
    assert(bytes.len == length && !memcmp(bytes.data, image, length));
    assert(rdch_ini_parse(&ini, bytes.data, bytes.len) == RDCH_INI_CANONICAL);
    assert(rdch_ini_next(&ini, 0, &found) && rdch_ini_applicable(&found, 3, 19200));
    assert(found.id.len == 4 && !memcmp(found.id.data, "COM4", 4));
}

static struct rdch_reg_fake paired_reg;
static unsigned paired_reads, paired_writes;

static enum rdch_store_outcome resume_registry(void *context,
                                               enum rdch_store_outcome outcome)
{
    struct rdch_reg_fake *f = context;
    struct rdch_reg_gate gate = {&rdch_reg_fake_ops, 0, 0, 1};
    struct rdch_reg_path path = {"Test", RDCH_REG_9X, RDCH_REG_DEFAULT};
    struct rdch_reg_request request = {0};
    struct rdch_reg_result reg_result;
    rdch_u8 record[RDCH_CAL_BYTES] = {1, 0, 64};
    enum rdch_reg_terminal observed;

    assert(file.gat_held && file.mutex_held);
    assert(matches(RDCH_INI, new_ini));
    assert(outcome == RDCH_STORE_SAVED || outcome == RDCH_STORE_CANONICAL);
    gate.context = gate.mutex = context;
    f->held = 1;
    observed = rdch_reg_run(&gate, &path, &request, &reg_result);
    ++paired_reads;
    if (observed == RDCH_REG_EMPTY) {
        ++paired_writes;
        request.command = RDCH_REG_WRITE;
        request.record = record;
        observed = rdch_reg_run(&gate, &path, &request, &reg_result);
    }
    f->held = 0;
    return observed == RDCH_REG_CURRENT ? RDCH_STORE_SAVED : RDCH_STORE_UNCONFIRMED;
}

static void paired_resume(void)
{
    struct rdch_store_write request = {0};
    unsigned rotations;

    start();
    seed(RDCH_INI, old_ini);
    paired_reg.key = 1;
    fake_init(&paired_reg.store);
    request.edit = &edit;
    fake_fail(&paired_reg.store, FAKE_OP_REG_SET, 1, FAKE_IO);
    assert(rdch_store_run_paired(&store, &request, resume_registry, &paired_reg) ==
           RDCH_STORE_UNCONFIRMED);
    assert(paired_reads == 1 && paired_writes == 1 && matches(RDCH_INI, new_ini));
    rotations = file.rotation_attempts;
    fake_restart(&file.disk);
    fake_restart(&paired_reg.store);
    fake_fail(&file.disk, FAKE_OP_CREATE, 1, FAKE_IO);
    assert(rdch_store_run_paired(&store, 0, resume_registry, &paired_reg) ==
           RDCH_STORE_SAVED);
    assert(paired_reads == 2 && paired_writes == 2 && file.disk.fail_count == 1);
    assert(matches(RDCH_INI, new_ini) && matches(RDCH_BAK, old_ini));
    assert(file.rotation_attempts == rotations);
    assert(rdch_store_run_paired(&store, 0, resume_registry, &paired_reg) ==
           RDCH_STORE_SAVED);
    assert(paired_reads == 3 && paired_writes == 2);
}

static int confirmed_archive(const void *context, unsigned slot,
                             rdch_u32 offset, char *out, unsigned count)
{
    const char *bytes = context;

    assert(slot == 0 && offset + count <= strlen(bytes));
    memcpy(out, bytes + offset, count);
    return 1;
}

static void purge_and_archive(void)
{
    struct rdch_store_archive_plan archive = {0};
    const char target[] = "RDCOLD/A0065536/RDCHID.B00";
    const char pending[] = "quarantined damage";
    rdch_u32 size;
    int equal;

    start();
    seed(RDCH_INI, old_ini);
    seed(RDCH_NEW, "partial");
    seed(RDCH_RDY, new_ini);
    seed(RDCH_BAK, "Speed=3\r\n");
    seed(RDCH_BAD, pending);
    fake_fail(&file.disk, FAKE_OP_DELETE, 4, FAKE_IO);
    assert(rdch_store_purge(&store, 0) == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_B00, pending));
    assert(fake_size(&file.disk, names[RDCH_BAD], &size) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_NEW], &size) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_RDY], &size) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_BAK], &size) == FAKE_MISSING);
    assert(rdch_store_purge(&store, 0) == RDCH_STORE_ABSENT);
    archive.batch = 65536UL;
    archive.confirmed_read = confirmed_archive;
    archive.confirmed_context = pending;
    archive.source[0].present = 1;
    archive.source[0].size = sizeof pending - 1;
    archive.source[0].crc = rdch_crc32(0, pending, sizeof pending - 1);
    archive.source[0].fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT, pending, sizeof pending - 1);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_SAVED);
    fake_restart(&file.disk);
    assert(fake_matches(&file.disk, target, pending, sizeof pending - 1, &equal) ==
           FAKE_OK && equal);
    assert(fake_size(&file.disk, names[RDCH_B00], &size) == FAKE_MISSING);
    archive.resume = 1;
    archive.destination[0] = archive.source[0];
    memset(&archive.source[0], 0, sizeof archive.source[0]);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_SAVED);
    archive.confirmed_read = 0;
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNRESOLVED);
    assert(fake_link(&file.disk, target, names[RDCH_B00]) == FAKE_OK);
    archive.source[0] = archive.destination[0];
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNRESOLVED);
    assert(matches(RDCH_B00, pending));
    assert(fake_matches(&file.disk, target, pending, sizeof pending - 1, &equal) ==
           FAKE_OK && equal);

    start();
    seed(RDCH_INI, old_ini);
    assert(fake_link(&file.disk, names[RDCH_INI], names[RDCH_BAK]) == FAKE_OK);
    assert(rdch_store_purge(&store, 0) == RDCH_STORE_UNRESOLVED);
    assert(matches(RDCH_INI, old_ini) && matches(RDCH_BAK, old_ini));
}

static void archive_confirmation(void)
{
    static const char confirmed[] = "ZMTKPAOVAL";
    static const char replacement[] = "DBCWTACRSK";
    static const char target[] = "RDCOLD/A0000000/RDCHID.B00";
    struct rdch_store_archive_plan archive = {0};
    struct rdch_store_digest *source = &archive.source[0];
    int equal;

    archive.confirmed_read = confirmed_archive;
    archive.confirmed_context = confirmed;
    source->present = 1;
    source->size = sizeof confirmed - 1;
    source->crc = rdch_crc32(0, confirmed, source->size);
    source->fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT, confirmed, source->size);
    assert(source->crc == rdch_crc32(0, replacement, source->size));

    start();
    seed(RDCH_B00, replacement);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNCONFIRMED);
    assert(matches(RDCH_B00, replacement) && !file.journal_mutations);

    start();
    seed(RDCH_B00, confirmed);
    file.batch_replacement = replacement;
    file.batch_replacement_len = sizeof replacement - 1;
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNCONFIRMED);
    fake_restart(&file.disk);
    assert(fake_matches(&file.disk, target, replacement, source->size, &equal) ==
           FAKE_OK && equal);

    archive.resume = 1;
    archive.destination[0] = *source;
    memset(source, 0, sizeof *source);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNCONFIRMED);
}

static void assert_oversized_canonical(void)
{
    struct rdch_store_archive_plan archive = {0};

    assert(save() == RDCH_STORE_TOO_LARGE);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_TOO_LARGE);
    assert(rdch_store_purge(&store, 0) == RDCH_STORE_TOO_LARGE);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_TOO_LARGE);
    assert(!file.streamed_reads && !file.journal_mutations);
    fake_restart(&file.disk);
    assert(matches(RDCH_BAK, old_ini) && matches(RDCH_NEW, "partial"));
    assert(matches(RDCH_B00, "archive"));
}

static void oversized_canonical(void)
{
    char line[257];
    char tail;
    rdch_u32 size;

    start();
    seed(RDCH_INI, old_ini);
    seed(RDCH_BAK, old_ini);
    seed(RDCH_NEW, "partial");
    seed(RDCH_B00, "archive");
    assert(fake_write(&file.disk, names[RDCH_INI], RDCH_INI_MAX, "x", 1) == FAKE_OK);
    assert(fake_flush_data(&file.disk, names[RDCH_INI]) == FAKE_OK);
    assert_oversized_canonical();
    assert(fake_size(&file.disk, names[RDCH_INI], &size) == FAKE_OK);
    assert(size == RDCH_INI_MAX + 1);
    assert(fake_read(&file.disk, names[RDCH_INI], RDCH_INI_MAX, &tail, 1) == FAKE_OK);
    assert(tail == 'x');
    file.ini_size_error = RDCH_IO_LIMIT;
    assert_oversized_canonical();
    file.ini_size_error = RDCH_IO_ERROR;
    assert_oversized_canonical();

    start();
    memset(line, 'x', sizeof line - 1);
    line[sizeof line - 1] = 0;
    seed(RDCH_INI, line);
    seed(RDCH_BAK, old_ini);
    seed(RDCH_NEW, "partial");
    seed(RDCH_B00, "archive");
    assert_oversized_canonical();
    assert(matches(RDCH_INI, line));
}

#if UINT_MAX > 0xffffU
static void oversized_evidence(void)
{
    char chunk[256];
    rdch_u32 offset, size;
    const char *path = names[RDCH_BAK];

    start();
    seed(RDCH_INI, old_ini);
    memset(chunk, 'x', sizeof chunk);
    assert(fake_create(&file.disk, path) == FAKE_OK);
    for (offset = 0; offset < 65536UL; offset += sizeof chunk)
        assert(fake_write(&file.disk, path, offset, chunk, sizeof chunk) == FAKE_OK);
    assert(fake_flush_data(&file.disk, path) == FAKE_OK);
    assert(fake_close(&file.disk, path) == FAKE_OK);
    assert(fake_namespace(&file.disk) == FAKE_OK);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_CANONICAL);
    assert(matches(RDCH_INI, old_ini));
    assert(fake_size(&file.disk, path, &size) == FAKE_OK && size == 65536UL);
}

#endif

static int bootstrap_enter(void *context, const struct rdch_store_env *env)
{
    (void)env;
    trace(context, 'E');
    return 1;
}

static void bootstrap_leave(void *context)
{
    trace(context, 'L');
}

static enum rdch_store_io_result bootstrap_close_failed(void *context)
{
    assert(open_gat(context) == RDCH_IO_OK);
    return RDCH_IO_ERROR;
}

static void bootstrap_cleanup(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    start();
    ops.enter = bootstrap_enter;
    ops.leave = bootstrap_leave;
    ops.open_gat = bootstrap_close_failed;
    store.ops = &ops;
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_UNAVAILABLE);
    assert(!strcmp(file.trace, "EGgL") && !file.gat_held);
    assert(!file.journal_mutations);
}

static enum rdch_store_io_result uncertain_release(void *context, rdch_u32 token)
{
    struct rdch_storefile *f = context;
    assert(!f->gat_held && f->vxd_held && f->token == token);
    return RDCH_IO_UNCERTAIN;
}

static void release_result(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    struct rdch_store_write request = {0};

    start();
    file.env.route = RDCH_STORE_WIN16;
    file.env.flags = RDCH_ENV_WIN_ENHANCED | RDCH_ENV_QUALIFIED | RDCH_ENV_GATE;
    ops.release386 = uncertain_release;
    store.ops = &ops;
    request.edit = &edit;
    request.apply = apply;
    request.context = &file;
    applied = 0;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_UNAVAILABLE);
    assert(applied == 1 && !store.live_applied);
    assert(file.vxd_held && !file.gat_held && matches(RDCH_INI, new_ini));
}

static enum rdch_store_io_result unreadable_bak(void *context,
    enum rdch_recover_name name, char *bytes, rdch_u32 capacity, rdch_u32 *length)
{
    if (name == RDCH_BAK)
        return RDCH_IO_ERROR;
    return read_file(context, name, bytes, capacity, length);
}

static void unreadable_snapshot(void)
{
    struct rdch_store_ops ops = rdch_storefile_ops;
    struct rdch_store_archive_plan archive = {0};
    start();
    seed(RDCH_BAK, old_ini);
    seed(RDCH_B00, "archive");
    archive.source[0].present = 1;
    archive.source[0].size = 7;
    archive.source[0].crc = rdch_crc32(0, "archive", 7);
    archive.source[0].fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT, "archive", 7);
    archive.confirmed_read = confirmed_archive;
    archive.confirmed_context = "archive";
    ops.read = unreadable_bak;
    store.ops = &ops;
    assert(rdch_store_purge(&store, 0) == RDCH_STORE_UNAVAILABLE);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNAVAILABLE);
    assert(!file.journal_mutations && matches(RDCH_BAK, old_ini));
    assert(matches(RDCH_B00, "archive"));
}

static void restore_preflight(void)
{
    static char backup[RDCH_INI_MAX];
    static const char tail[] = "\r\n[End]\r\n";
    static const char value[] = "a value longer than the remaining space";
    struct rdch_store_repair repair = {plan, 0, 0, 0, 0};
    struct rdch_ini_edit large_edit = {"Speed", value, 0, 0, 0, 0, 0, 0};
    struct rdch_store_write request = {0};
    unsigned i, end = sizeof backup - sizeof tail - 22;
    int cross = 0;

    memcpy(backup, old_ini, sizeof old_ini - 8);
    for (i = sizeof old_ini - 8; i < end; ++i) {
        unsigned column = (i - (sizeof old_ini - 8)) % 80;
        backup[i] = column == 0 ? ';' : column == 78 ? '\r' :
                    column == 79 ? '\n' : 'x';
    }
    if (backup[end - 1] == '\r')
        --end;
    memcpy(backup + end, tail, sizeof tail);
    start();
    seed(RDCH_BAK, backup);
    store.repair = &repair;
    repair.context = &cross;
    request.edit = &large_edit;
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_TOO_LARGE);
    assert(!file.journal_mutations && matches(RDCH_BAK, backup));
    seed(RDCH_NEW, "interrupted staging");
    assert(rdch_store_run(&store, 0, &request) == RDCH_STORE_TOO_LARGE);
    assert(!file.journal_mutations && matches(RDCH_NEW, "interrupted staging"));
}

static void rdy_evidence_bytes(void)
{
    static const char damaged[] =
        ";RDCHID-STORE=1\r\n[RDCHID]\r\nSpeed=1\r\n[End]";
    static const char redundant[] = "[RDCHID]\r\nSpeed=1\r\n";
    static const char unique[] = "[RDCHID]\r\nSpeed=9\r\n";
    rdch_u32 missing;

    start();
    seed(RDCH_INI, damaged);
    seed(RDCH_RDY, redundant);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(fake_size(&file.disk, names[RDCH_RDY], &missing) == FAKE_MISSING);
    assert(fake_size(&file.disk, names[RDCH_BAD], &missing) == FAKE_MISSING);

    start();
    seed(RDCH_INI, damaged);
    seed(RDCH_RDY, unique);
    assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
    assert(matches(RDCH_BAD, unique) && matches(RDCH_INI, damaged));
}

static void rdy_binding_evidence(void)
{
    struct rdch_ini ini;
    struct rdch_ini_binding binding = {0};
    struct rdch_ini_edit insert = {0};
    char retained[512], candidate[512];
    rdch_u32 length, missing;
    unsigned unique;

    binding.id.data = "4142";
    binding.id.len = 4;
    binding.record[0] = 1;
    binding.record[2] = RDCH_CAL_BYTES;
    insert.binding = &binding;
    rdch_ini_parse(&ini, old_ini, sizeof old_ini - 1);
    binding.record[60] = 1;
    assert(rdch_ini_build(&ini, &insert, retained, sizeof retained, &length) ==
           RDCH_INI_CANONICAL);
    retained[length - (sizeof "[End]\r\n" - 1)] = 0;
    for (unique = 0; unique <= 1; ++unique) {
        start();
        seed(RDCH_INI, retained);
        binding.record[60] = (rdch_u8)(1 + unique);
        insert.rebuild = 1;
        assert(rdch_ini_build(&ini, &insert, candidate, sizeof candidate, &length) ==
               RDCH_INI_CANONICAL);
        candidate[length - (sizeof "[End]\r\n" - 1)] = 0;
        seed(RDCH_RDY, candidate);
        assert(rdch_store_run(&store, 0, 0) == RDCH_STORE_DAMAGED);
        if (unique)
            assert(matches(RDCH_BAD, candidate));
        else
            assert(fake_size(&file.disk, names[RDCH_BAD], &missing) == FAKE_MISSING);
        assert(matches(RDCH_INI, retained));
    }
}

static void digest_only(void)
{
    struct rdch_store_archive_plan archive = {0};
    start();
    seed(RDCH_B00, "archive");
    archive.source[0].present = 1;
    archive.source[0].size = 7;
    archive.source[0].crc = rdch_crc32(0, "archive", 7);
    archive.source[0].fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT, "archive", 7);
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNRESOLVED);
    assert(!file.journal_mutations && matches(RDCH_B00, "archive"));
    archive.confirmed_read = confirmed_archive;
    archive.confirmed_context = "changed";
    assert(rdch_store_move_archives(&store, 0, &archive) == RDCH_STORE_UNRESOLVED);
    assert(!file.journal_mutations && matches(RDCH_B00, "archive"));
}

int main(void)
{
    bootstrap_cleanup();
    release_result();
    unreadable_snapshot();
    restore_preflight();
    rdy_evidence_bytes();
    rdy_binding_evidence();
    digest_only();
    environments();
    gates();
    cuts();
    failures();
    repair_paths();
    resume_setup_cleanup();
    resume_cross_publication();
    salvage_repairs();
    quarantine_barrier();
    writes();
    changed_baseline();
    changed_staging();
    fast_poll_clock();
    stopped_clock();
    changed_before_repair_apply();
    publication();
    publication_revision();
    no_authority();
    paired_resume();
    purge_and_archive();
    archive_confirmation();
    oversized_canonical();
#if UINT_MAX > 0xffffU
    oversized_evidence();
#endif
    puts("storeio: PASS");
    return 0;
}
