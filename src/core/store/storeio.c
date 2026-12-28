/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "storeio.h"
#include "rdchcrc.h"

#define OPS s->ops
#define CTX s->context
#define OBS s->observation
#define EXPECT s->expected
#define TICK_STALL_POLLS (1UL << 28)

enum rdch_store_change {
    RDCH_STORE_CREATE, RDCH_STORE_RENAME, RDCH_STORE_DELETE
};

void rdch_storeio_init(struct rdch_storeio *s, const struct rdch_store_ops *ops,
                       void *context, char *scratch, rdch_u32 scratch_capacity,
                       char *image, rdch_u32 image_capacity)
{
    struct rdch_storeio empty = {0};

    *s = empty;
    s->ops = ops;
    s->context = context;
    s->scratch = scratch;
    s->scratch_capacity = scratch_capacity;
    s->image = image;
    s->image_capacity = image_capacity;
}

static rdch_u32 elapsed_ticks(rdch_u32 now, rdch_u32 start)
{
    return now >= start ? now - start : RDCH_STORE_TICKS_PER_DAY - start + now;
}

static int wait_ticks(const struct rdch_store_ops *ops, void *context,
                      rdch_u32 start, unsigned count, rdch_u32 *last)
{
    rdch_u32 unchanged = 0, previous = start;

    /* Poll speed varies by host. Only a stalled tick consumes the bound. */
    while (unchanged < TICK_STALL_POLLS) {
        *last = ops->ticks(context);
        if (*last == previous) {
            ++unchanged;
        } else {
            if (elapsed_ticks(*last, start) >= count)
                return 1;
            previous = *last;
            unchanged = 0;
        }
    }
    return 0;
}

int rdch_store_rotation_delay(const struct rdch_store_ops *ops, void *context,
                              enum rdch_store_route route)
{
    rdch_u32 boundary, start, last;

    if (route == RDCH_STORE_WIN32) {
        ops->delay(context, 100);
        return 1;
    }
    start = ops->ticks(context);
    return wait_ticks(ops, context, start, 1, &boundary) &&
           wait_ticks(ops, context, boundary, 2, &last);
}

static enum rdch_store_outcome qualify(const struct rdch_store_env *env)
{
    unsigned f = env->flags;
    unsigned windows = RDCH_ENV_WIN_REAL | RDCH_ENV_WIN_STANDARD |
                       RDCH_ENV_WIN_ENHANCED | RDCH_ENV_WIN_BOX | RDCH_ENV_WIN_4680;

    if (env->route == RDCH_STORE_WIN32)
        return RDCH_STORE_CANONICAL;
    if (env->route == RDCH_STORE_DOS && (f & windows))
        return RDCH_STORE_DOS_WINDOWS;
    if (f & (RDCH_ENV_DESQVIEW | RDCH_ENV_SWITCHER | RDCH_ENV_AMBIGUOUS))
        return RDCH_STORE_EXIT_DOS;
    if (f & ~(windows | RDCH_ENV_QUALIFIED | RDCH_ENV_GATE))
        return RDCH_STORE_UNAVAILABLE;
    if (env->route == RDCH_STORE_DOS)
        return RDCH_STORE_CANONICAL;
    if (env->route != RDCH_STORE_WIN16 || !(f & windows) || (f & RDCH_ENV_WIN_BOX))
        return RDCH_STORE_UNAVAILABLE;
    if (!(f & RDCH_ENV_QUALIFIED) ||
        ((f & RDCH_ENV_WIN_ENHANCED) && !(f & RDCH_ENV_GATE)))
        return RDCH_STORE_EXIT_DOS;
    return RDCH_STORE_CANONICAL;
}

static int probe(struct rdch_storeio *s, enum rdch_store_route route)
{
    struct rdch_store_probe p = OPS->probe_gat(CTX);

    if (!p.error)
        return OPS->close_probe(CTX) == RDCH_IO_OK && route != RDCH_STORE_WIN32;
    if (route == RDCH_STORE_WIN32)
        return p.sharing != 0;
    return p.error == 32 || (p.error == 5 && p.extended == 32);
}

static enum rdch_recover_class read_name(struct rdch_storeio *s,
                                        enum rdch_recover_name name,
                                        struct rdch_ini *ini)
{
    enum rdch_store_io_result io;
    enum rdch_ini_result result;
    rdch_u32 len;

    io = OPS->read(CTX, name, s->scratch,
                   name > RDCH_BAD ? 0 : s->scratch_capacity, &len);
    switch (io) {
    case RDCH_IO_MISSING: return RDCH_A;
    case RDCH_IO_LIMIT: return name > RDCH_BAD ? RDCH_D : RDCH_L;
    case RDCH_IO_OK: break;
    default: return RDCH_U;
    }
    if (name > RDCH_BAD)
        return RDCH_D;
    result = rdch_ini_parse(ini, s->scratch, len);
    switch (result) {
    case RDCH_INI_CANONICAL: return RDCH_V;
    case RDCH_INI_LEGACY: return name == RDCH_RDY ? RDCH_D : RDCH_V;
    case RDCH_INI_TOO_LARGE: return RDCH_L;
    case RDCH_INI_UNAVAILABLE: return RDCH_U;
    default: return RDCH_D;
    }
}

static void observe_names(struct rdch_storeio *s)
{
    unsigned i, j;
    struct rdch_ini ini;

    OBS.salvage = 0;
    OBS.framing = RDCH_PENDING;
    for (i = 0; i < RDCH_NAMES; ++i) {
        OBS.file[i] = read_name(s, (enum rdch_recover_name)i, &ini);
        for (j = i + 1; j < RDCH_NAMES; ++j)
            OBS.compare[i][j] = RDCH_UNKNOWN;
        /* Keep potentially salvageable damage in the deletion guard. */
        if (i <= RDCH_BAD && i != RDCH_NEW && OBS.file[i] == RDCH_D)
            OBS.salvage |= 1u << i;
        if (i == RDCH_INI && OBS.file[i] == RDCH_D)
            OBS.framing = ini.result == RDCH_INI_BINDING_DAMAGE ? RDCH_NO : RDCH_OK;
    }
}

rdch_u32 rdch_store_fnv1a(rdch_u32 hash, const void *data, rdch_u32 len)
{
    const rdch_u8 *bytes = data;

    while (len--) {
        hash ^= *bytes++;
        hash *= 16777619u;
    }
    return hash;
}

static int digest(struct rdch_storeio *s, enum rdch_recover_name name,
                  rdch_u32 batch, struct rdch_store_digest *snapshot)
{
    char chunk[512];
    rdch_u32 offset, size;
    unsigned count;
    enum rdch_store_io_result io;

    snapshot->size = snapshot->crc = snapshot->present = snapshot->fnv1a = 0;
    io = OPS->size(CTX, name, batch, &size);
    if (io == RDCH_IO_MISSING)
        return 1;
    if (io != RDCH_IO_OK)
        return 0;
    snapshot->present = 1;
    snapshot->size = size;
    snapshot->fnv1a = RDCH_STORE_FNV1A_INIT;
    for (offset = 0; offset < size; offset += count) {
        count = size - offset > sizeof chunk ? sizeof chunk :
                (unsigned)(size - offset);
        if (OPS->read_at(CTX, name, batch, offset, chunk, count) != RDCH_IO_OK)
            return 0;
        snapshot->crc = rdch_crc32(snapshot->crc, chunk, count);
        snapshot->fnv1a = rdch_store_fnv1a(snapshot->fnv1a, chunk, count);
    }
    return OPS->size(CTX, name, batch, &size) == RDCH_IO_OK &&
           size == snapshot->size;
}

static int same_digest(const struct rdch_store_digest *a,
                       const struct rdch_store_digest *b)
{
    return a->present == b->present &&
           (!a->present || (a->size == b->size && a->crc == b->crc &&
                            a->fnv1a == b->fnv1a));
}

static int matches_bytes(const struct rdch_store_digest *want,
                         const char *bytes, rdch_u32 size)
{
    return want->present && want->size == size &&
           want->crc == rdch_crc32(0, bytes, size) &&
           want->fnv1a == rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT, bytes, size);
}

static int matches_digest(struct rdch_storeio *s, enum rdch_recover_name name,
                          rdch_u32 batch, const struct rdch_store_digest *want)
{
    struct rdch_store_digest got;

    return digest(s, name, batch, &got) && same_digest(want, &got);
}

static int verify_names(struct rdch_storeio *s)
{
    unsigned i;

    for (i = 0; i < RDCH_NAMES; ++i)
        if (!matches_digest(s, (enum rdch_recover_name)i, RDCH_STORE_LIVE,
                            &EXPECT[i]))
            return 0;
    return 1;
}

static int observed_all(const struct rdch_storeio *s)
{
    unsigned i;

    for (i = 0; i < RDCH_NAMES; ++i)
        if (OBS.file[i] == RDCH_U)
            return 0;
    return 1;
}

static enum rdch_store_outcome acquire_snapshot(struct rdch_storeio *s)
{
    struct rdch_ini ini;
    rdch_u32 size;
    enum rdch_store_io_result io;
    unsigned i;

    if (!OPS->size || !OPS->read_at)
        return RDCH_STORE_UNAVAILABLE;
    io = OPS->size(CTX, RDCH_INI, RDCH_STORE_LIVE, &size);
    if (io == RDCH_IO_LIMIT || (io == RDCH_IO_OK && size > RDCH_INI_MAX)) {
        OBS.file[RDCH_INI] = RDCH_L;
        return RDCH_STORE_TOO_LARGE;
    }
    /* A bounded read can classify long lines and can work even when the
     * adapter cannot seek to the end of an oversized file. */
    OBS.file[RDCH_INI] = read_name(s, RDCH_INI, &ini);
    if (OBS.file[RDCH_INI] == RDCH_L)
        return RDCH_STORE_TOO_LARGE;
    if (OBS.file[RDCH_INI] == RDCH_U)
        return RDCH_STORE_UNAVAILABLE;
    for (i = 0; i < RDCH_NAMES; ++i)
        if (!digest(s, (enum rdch_recover_name)i, RDCH_STORE_LIVE, &EXPECT[i]))
            return RDCH_STORE_UNAVAILABLE;
    observe_names(s);
    if (OBS.file[RDCH_INI] == RDCH_L)
        return RDCH_STORE_TOO_LARGE;
    if (!observed_all(s) || !verify_names(s))
        return RDCH_STORE_UNAVAILABLE;
    /* A prior acquisition may already have moved every old name. */
    for (i = RDCH_X00; i <= RDCH_X03; ++i)
        if (EXPECT[i].present)
            s->shared_warning = 1;
    return RDCH_STORE_CANONICAL;
}

static void invalidate_policy(struct rdch_storeio *s)
{
    unsigned i;

    OBS.final = RDCH_PENDING;
    OBS.terminal_checked = 0;
    OBS.rdy_evidence = RDCH_PENDING;
    OBS.inventory = RDCH_PENDING;
    OBS.bak_covers = RDCH_PENDING;
    OBS.binding_scope = RDCH_PENDING;
    OBS.setup_plan = RDCH_PENDING;
    OBS.binding_count = 0;
    OBS.bindings = 0;
    OBS.authorization = RDCH_PENDING;
    for (i = 0; i < 8; ++i)
        OBS.candidate[i] = RDCH_UNKNOWN;
}

static int terminal(struct rdch_storeio *s, int present)
{
    if (!verify_names(s))
        return 0;
    if ((present && OPS->flush(CTX, RDCH_INI) != RDCH_IO_OK) ||
        OPS->barrier(CTX) != RDCH_IO_OK) {
        observe_names(s);
        return 0;
    }
    observe_names(s);
    return OBS.file[RDCH_INI] == (present ? RDCH_V : RDCH_A) &&
           verify_names(s);
}

static enum rdch_recover_compare compare(struct rdch_storeio *s,
                                         enum rdch_recover_name a,
                                         enum rdch_recover_name b)
{
    return OPS->compare(CTX, a, b);
}

static void candidate_check(struct rdch_storeio *s, unsigned n)
{
    struct rdch_ini ini;
    enum rdch_ini_result result;
    enum rdch_recover_compare equal;
    unsigned i;

    if (OBS.candidate[n - 1] != RDCH_DISTINCT)
        return;
    if (s->length > s->image_capacity) {
        OBS.candidate[n - 1] = RDCH_COMPARE_FAILED;
        return;
    }
    result = rdch_ini_parse(&ini, s->image, s->length);
    if (result != RDCH_INI_CANONICAL || ini.rebuild != n) {
        OBS.candidate[n - 1] = result == RDCH_INI_TOO_LARGE ?
                               RDCH_DISTINCT_OVERSIZE : RDCH_COMPARE_FAILED;
        return;
    }
    for (i = 0; i < RDCH_NAMES; ++i) {
        if (OBS.file[i] == RDCH_A)
            continue;
        equal = OPS->matches(CTX, (enum rdch_recover_name)i, s->image, s->length);
        if (equal != RDCH_DISTINCT) {
            OBS.candidate[n - 1] = equal == RDCH_IDENTICAL ?
                                   RDCH_IDENTICAL : RDCH_COMPARE_FAILED;
            return;
        }
    }
}

enum rdch_recover_compare rdch_store_rebuild(
    struct rdch_storeio *s, enum rdch_recover_name source,
    const struct rdch_ini_edit *requested, unsigned n)
{
    struct rdch_ini_edit edit = {0};
    struct rdch_ini ini;
    enum rdch_ini_result parsed;
    rdch_u32 length;

    if (!n || n > 8 ||
        OPS->read(CTX, source, s->scratch, s->scratch_capacity, &length) != RDCH_IO_OK)
        return RDCH_COMPARE_FAILED;
    if (s->active && !matches_bytes(&EXPECT[source], s->scratch, length))
        return RDCH_COMPARE_FAILED;
    rdch_ini_parse(&ini, s->scratch, length);
    if (requested)
        edit = *requested;
    edit.rebuild = 1;
    edit.retained = 0;
    edit.retained_count = 0;
    parsed = rdch_ini_build(&ini, &edit, s->image, s->image_capacity, &s->length);
    if (parsed == RDCH_INI_TOO_LARGE)
        return RDCH_DISTINCT_OVERSIZE;
    if (parsed != RDCH_INI_CANONICAL)
        return RDCH_COMPARE_FAILED;
    /* The builder emits candidate one. Only the rebuild digit varies. */
    s->image[sizeof ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=" - 1] = (char)('0' + n);
    return RDCH_DISTINCT;
}

enum rdch_recover_class rdch_store_repair_source(
    struct rdch_storeio *s, enum rdch_recover_name name, struct rdch_ini *ini)
{
    enum rdch_recover_class c;

    if (!s->active || (name != RDCH_INI && name != RDCH_BAK &&
                       name != RDCH_BAD && name != RDCH_RDY))
        return RDCH_U;
    c = read_name(s, name, ini);
    if (c != OBS.file[name])
        return RDCH_U;
    if ((c == RDCH_V || c == RDCH_D) &&
        !matches_bytes(&EXPECT[name], ini->bytes.data, ini->bytes.len))
        return RDCH_U;
    return c;
}

static int same_binding(const struct rdch_ini_span *, const struct rdch_ini_span *);
static rdch_u32 binding_revision(const struct rdch_ini_binding *);

static int settings_base(const struct rdch_ini *ini)
{
    struct rdch_ini_binding binding;
    struct rdch_ini_section section;
    rdch_u32 offset = 0;

    if (rdch_ini_salvage_binding(ini, 0, &binding))
        return 0;
    while (rdch_ini_salvage_section(ini, offset, &section)) {
        if (!section.intact)
            return 0;
        offset = section.end;
    }
    return 1;
}

static int repair_evidence(struct rdch_storeio *s, int full,
                            const struct rdch_ini_replacements *set)
{
    static const enum rdch_recover_name sources[] = {
        RDCH_INI, RDCH_BAK, RDCH_BAD, RDCH_RDY
    };
    struct rdch_ini ini;
    struct rdch_ini_binding binding;
    enum rdch_recover_class c;
    unsigned i, j;
    rdch_u32 offset, prior;

    for (i = 0; i < sizeof sources / sizeof sources[0]; ++i) {
        c = rdch_store_repair_source(s, sources[i], &ini);
        if (c == RDCH_U || (c == RDCH_L && EXPECT[sources[i]].size <= RDCH_INI_MAX &&
                           EXPECT[sources[i]].size > s->scratch_capacity))
            return 0;
        if (c != RDCH_V && c != RDCH_D)
            continue;
        offset = 0;
        while (rdch_ini_salvage_binding(&ini, offset, &binding)) {
            offset = binding.end;
            if (!binding.identified)
                continue;
            for (j = 0; j < set->count; ++j)
                if (same_binding(&binding.id, &set->bindings[j].id))
                    break;
            if (j == set->count) {
                if (full || (sources[i] == RDCH_INI && !binding.valid))
                    return 0;
                continue;
            }
            if (!full && sources[i] == RDCH_INI && binding.valid)
                return 0;
            if (binding.valid) {
                prior = binding_revision(&binding);
                if (prior && rdch_revision_compare(binding_revision(&set->bindings[j]),
                                                   prior) != 1)
                    return 0;
            }
        }
    }
    return 1;
}

enum rdch_recover_compare rdch_store_build_repair(
    struct rdch_storeio *s, unsigned row, unsigned n,
    const struct rdch_ini_span *settings, const struct rdch_ini_replacements *set)
{
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_replacements replacements;
    struct rdch_ini_binding binding;
    struct rdch_ini ini;
    enum rdch_ini_result parsed;
    unsigned i;
    rdch_u32 offset;
    int found;

    s->length = 0;
    if (!n || n > 8 || !set || (set->count && !set->bindings) ||
        (row != 9 && row != 10 && row != 13) || ((row != 9) != (settings != 0)))
        return RDCH_COMPARE_FAILED;
    for (i = 0; i < set->count; ++i)
        if (!binding_revision(&set->bindings[i]))
            return RDCH_COMPARE_FAILED;
    if (!repair_evidence(s, settings != 0, set))
        return RDCH_COMPARE_FAILED;
    if (settings) {
        parsed = rdch_ini_parse(&ini, settings->data, settings->len);
        if (parsed == RDCH_INI_TOO_LARGE)
            return RDCH_DISTINCT_OVERSIZE;
        if ((parsed != RDCH_INI_CANONICAL && parsed != RDCH_INI_LEGACY) ||
            !settings_base(&ini))
            return RDCH_COMPARE_FAILED;
    } else if (rdch_store_repair_source(s, RDCH_INI, &ini) != RDCH_D ||
               ini.result != RDCH_INI_BINDING_DAMAGE) {
        return RDCH_COMPARE_FAILED;
    } else {
        for (i = 0; i < set->count; ++i) {
            offset = 0;
            found = 0;
            while (rdch_ini_salvage_binding(&ini, offset, &binding)) {
                offset = binding.end;
                if (binding.identified && !binding.valid &&
                    same_binding(&binding.id, &set->bindings[i].id)) {
                    found = 1;
                    break;
                }
            }
            if (!found)
                return RDCH_COMPARE_FAILED;
        }
    }

    replacements = *set;
    replacements.restamp_all = settings != 0;
    edit.rebuild = 1;
    parsed = rdch_ini_build_set(&ini, &edit, &replacements, s->image,
                                s->image_capacity, &s->length);
    if (parsed == RDCH_INI_TOO_LARGE)
        return RDCH_DISTINCT_OVERSIZE;
    if (parsed != RDCH_INI_CANONICAL)
        return RDCH_COMPARE_FAILED;
    s->image[sizeof ";RDCHID-STORE=1\r\n;RDCHID-REBUILD=" - 1] = (char)('0' + n);
    return RDCH_DISTINCT;
}

static enum rdch_recover_fact match_plan_bytes(
    struct rdch_storeio *s, enum rdch_recover_name name,
    const struct rdch_ini_span *bytes)
{
    if (!bytes->data)
        return RDCH_NO;
    switch (OPS->matches(CTX, name, bytes->data, bytes->len)) {
    case RDCH_IDENTICAL: return RDCH_OK;
    case RDCH_DISTINCT: return RDCH_NO;
    default: return RDCH_ERROR;
    }
}

static int observe_plans(struct rdch_storeio *s)
{
    const struct rdch_store_resume *p = s->resume;
    const struct rdch_recover_decision d = {RDCH_OBSERVE, 2, RDCH_NORMAL,
                                            RDCH_READ_CROSS, 0, 0};
    struct rdch_recover_cross *cross = &OBS.cross;
    enum rdch_recover_fact match;
    enum rdch_recover_name source, target;
    unsigned i;

    if (!s->repair || !s->repair->observe ||
        !s->repair->observe(s->repair->context, s, &d))
        cross->confirmed = RDCH_NO;
    OBS.setup_resumed = p && p->setup_resumed;
    cross->published = 0;
    if ((!p || !p->replacement.data) && (cross->moved || cross->staged))
        cross->confirmed = RDCH_NO;
    cross->moved = cross->staged = 0;
    if (!p || !p->replacement.data)
        return 1;

    /* Do not fall through to ordinary recovery if the recorded map is lost. */
    if (!cross->count)
        return 0;
    if (cross->confirmed != RDCH_OK || cross->count > 3)
        return 1;
    if (OBS.file[RDCH_INI] == RDCH_V) {
        match = match_plan_bytes(s, RDCH_INI, &p->replacement);
        if (match == RDCH_ERROR)
            cross->confirmed = match;
        cross->published = match == RDCH_OK;
    }
    if (OBS.file[RDCH_RDY] == RDCH_V) {
        match = match_plan_bytes(s, RDCH_RDY, &p->replacement);
        if (match == RDCH_ERROR)
            cross->confirmed = match;
        cross->staged = match == RDCH_OK;
    }
    if (cross->confirmed != RDCH_OK)
        return 1;
    for (i = 0; i < cross->count; ++i) {
        source = cross->source[i];
        target = cross->target[i];
        if (source >= RDCH_X00 || target < RDCH_X00 || target > RDCH_X03) {
            cross->confirmed = RDCH_NO;
            break;
        }
        if (OBS.file[target] == RDCH_A)
            continue;
        if (OBS.file[source] != RDCH_A &&
            !(source == RDCH_INI && cross->published) &&
            !(source == RDCH_RDY && cross->staged)) {
            cross->confirmed = RDCH_NO;
            break;
        }
        match = match_plan_bytes(s, target, &p->archive[i]);
        if (match != RDCH_OK) {
            cross->confirmed = match;
            break;
        }
        cross->moved |= 1u << i;
    }
    return 1;
}

static int published_matches(struct rdch_storeio *s)
{
    unsigned i;

    if (match_plan_bytes(s, RDCH_INI, &s->resume->replacement) != RDCH_OK)
        return 0;
    for (i = 0; i < OBS.cross.count; ++i)
        if (match_plan_bytes(s, OBS.cross.target[i],
                             &s->resume->archive[i]) != RDCH_OK)
            return 0;
    return 1;
}

static int equal_bytes(const void *a, const void *b, rdch_u32 length)
{
    const rdch_u8 *x = a, *y = b;

    while (length--)
        if (*x++ != *y++)
            return 0;
    return 1;
}

static int retained_binding(const struct rdch_ini *source,
                            const struct rdch_ini_binding *wanted)
{
    struct rdch_ini_binding binding;
    rdch_u32 offset = 0;

    while (rdch_ini_salvage_binding(source, offset, &binding)) {
        if (binding.identified && same_binding(&binding.id, &wanted->id) &&
            (!wanted->valid || (binding.valid &&
             equal_bytes(binding.record, wanted->record, RDCH_CAL_BYTES))))
            return 1;
        offset = binding.end;
    }
    return 0;
}

static int retained_section(const struct rdch_ini *source, const char *bytes,
                            rdch_u32 length)
{
    struct rdch_ini_section section;
    rdch_u32 offset = 0;

    while (rdch_ini_salvage_section(source, offset, &section)) {
        if (section.intact && section.end - section.start == length &&
            equal_bytes(bytes, source->bytes.data + section.start, length))
            return 1;
        offset = section.end;
    }
    return 0;
}

static enum rdch_recover_fact rdy_evidence(struct rdch_storeio *s)
{
    struct rdch_ini rdy, source;
    struct rdch_ini_binding binding;
    struct rdch_ini_section section;
    enum rdch_recover_class c;
    enum rdch_recover_name name;
    rdch_u32 length, offset;
    int found, evidence = 0;

    if (OBS.file[RDCH_RDY] == RDCH_L)
        return RDCH_OK;
    if (OPS->read(CTX, RDCH_RDY, s->image, s->image_capacity, &length) != RDCH_IO_OK ||
        !matches_bytes(&EXPECT[RDCH_RDY], s->image, length))
        return RDCH_ERROR;
    rdch_ini_parse(&rdy, s->image, length);
    offset = 0;
    while (rdch_ini_salvage_binding(&rdy, offset, &binding)) {
        evidence = 1;
        if (!binding.identified)
            return RDCH_OK;
        found = 0;
        for (name = RDCH_INI; name <= RDCH_BAD; ++name) {
            if (name == RDCH_NEW || name == RDCH_RDY)
                continue;
            c = rdch_store_repair_source(s, name, &source);
            if (c == RDCH_U)
                return RDCH_ERROR;
            if ((c == RDCH_V || c == RDCH_D) && retained_binding(&source, &binding)) {
                found = 1;
                break;
            }
        }
        if (!found)
            return RDCH_OK;
        offset = binding.end;
    }
    offset = 0;
    while (rdch_ini_salvage_section(&rdy, offset, &section)) {
        evidence = 1;
        if (!section.intact)
            return RDCH_OK;
        found = 0;
        for (name = RDCH_INI; name <= RDCH_BAD; ++name) {
            if (name == RDCH_NEW || name == RDCH_RDY)
                continue;
            c = rdch_store_repair_source(s, name, &source);
            if (c == RDCH_U)
                return RDCH_ERROR;
            if ((c == RDCH_V || c == RDCH_D) &&
                retained_section(&source, rdy.bytes.data + section.start,
                                 section.end - section.start)) {
                found = 1;
                break;
            }
        }
        if (!found)
            return RDCH_OK;
        offset = section.end;
    }
    /* Sole unclassifiable damage still needs an archive. */
    return evidence && (OBS.file[RDCH_INI] == RDCH_D || EXPECT[RDCH_BAD].present) ?
           RDCH_NO : RDCH_OK;
}

static int lazy(struct rdch_storeio *s, const struct rdch_recover_decision *d)
{
    if (d->arg == RDCH_READ_COMPARE) {
        OBS.compare[d->first][d->second] =
            compare(s, (enum rdch_recover_name)d->first,
                    (enum rdch_recover_name)d->second);
        return OBS.compare[d->first][d->second] != RDCH_UNKNOWN;
    }
    if (d->arg == RDCH_READ_FINAL) {
        OBS.terminal_checked = 1;
        return 1;
    }
    if (d->arg == RDCH_READ_CROSS)
        return observe_plans(s);
    if (d->arg == RDCH_READ_EVIDENCE) {
        OBS.rdy_evidence = rdy_evidence(s);
        return 1;
    }
    if (d->arg == RDCH_READ_CANDIDATE)
        OBS.binding_sources = 0;
    if (s->repair && s->repair->observe &&
        s->repair->observe(s->repair->context, s, d)) {
        if (d->arg == RDCH_READ_CANDIDATE)
            candidate_check(s, d->first);
        return 1;
    }
    switch (d->arg) {
    case RDCH_READ_INVENTORY: OBS.inventory = RDCH_NO; break;
    case RDCH_READ_COVERAGE: OBS.bak_covers = RDCH_NO; break;
    case RDCH_READ_AUTHORITY: OBS.binding_scope = RDCH_NO; break;
    case RDCH_READ_SETUP: OBS.setup_plan = RDCH_NO; break;
    case RDCH_READ_AUTHORIZATION: OBS.authorization = RDCH_NO; break;
    default: return 0;
    }
    return 1;
}

static enum rdch_store_io_result stage_new(struct rdch_storeio *s,
                                           int *open)
{
    enum rdch_store_io_result r = OPS->create_new(CTX);

    if (r != RDCH_IO_OK)
        return r;
    *open = 1;
    return OPS->write_new(CTX, s->image, s->length);
}

static enum rdch_store_io_result close_new(struct rdch_storeio *s, int *open)
{
    /* The adapter consumes the handle even if close reports uncertainty. */
    *open = 0;
    return OPS->close_new(CTX);
}

static enum rdch_store_io_result change(struct rdch_storeio *s,
                                        enum rdch_store_change kind,
                                        enum rdch_recover_name a,
                                        enum rdch_recover_name b, int *open)
{
    enum rdch_store_io_result r, synced = RDCH_IO_OK;
    struct rdch_store_digest absent = {0};
    int matched;
    unsigned i, unreadable = 0;

    if (!verify_names(s))
        return RDCH_IO_UNCERTAIN;
    if ((kind != RDCH_STORE_CREATE && !EXPECT[a].present) ||
        (kind != RDCH_STORE_DELETE && EXPECT[b].present))
        return RDCH_IO_UNCERTAIN;
    if (kind == RDCH_STORE_RENAME && a == RDCH_NEW && b == RDCH_RDY &&
        OPS->matches(CTX, RDCH_NEW, s->image, s->length) != RDCH_IDENTICAL)
        return RDCH_IO_UNCERTAIN;
    s->namespace_synced = 0;
    switch (kind) {
    case RDCH_STORE_CREATE: r = stage_new(s, open); break;
    case RDCH_STORE_RENAME: r = OPS->rename(CTX, a, b); break;
    case RDCH_STORE_DELETE: r = OPS->remove(CTX, a); break;
    default: return RDCH_IO_ERROR;
    }
    if (r == RDCH_IO_OK) {
        switch (kind) {
        case RDCH_STORE_CREATE:
            EXPECT[a].present = 1;
            EXPECT[a].size = s->length;
            EXPECT[a].crc = rdch_crc32(0, s->image, s->length);
            EXPECT[a].fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT,
                                               s->image, s->length);
            break;
        case RDCH_STORE_RENAME:
            EXPECT[b] = EXPECT[a];
            /* FALLTHROUGH */
        case RDCH_STORE_DELETE:
            EXPECT[a] = absent;
            break;
        }
    }
    observe_names(s);
    matched = verify_names(s);
    /* A completed rename or deletion needs its barrier even if the next
     * observation prevents the recovery table from advancing the phase. */
    if (kind != RDCH_STORE_CREATE && (r == RDCH_IO_OK || !matched)) {
        for (i = 0; i < RDCH_NAMES; ++i)
            if (OBS.file[i] == RDCH_U)
                unreadable |= 1u << i;
        synced = OPS->barrier(CTX);
        observe_names(s);
        /* A successful retry of a read cannot clear uncertainty in this
         * recovery attempt. The next gated acquisition gets a new snapshot. */
        for (i = 0; i < RDCH_NAMES; ++i)
            if (unreadable & (1u << i))
                OBS.file[i] = RDCH_U;
        s->namespace_synced = synced == RDCH_IO_OK;
        if (!verify_names(s))
            matched = 0;
    }
    return matched && synced == RDCH_IO_OK ? r : RDCH_IO_UNCERTAIN;
}

static enum rdch_store_io_result checked_io(struct rdch_storeio *s,
                                            enum rdch_recover_action action,
                                            int *open)
{
    enum rdch_store_io_result r;

    if (!verify_names(s))
        return RDCH_IO_UNCERTAIN;
    switch (action) {
    case RDCH_BARRIER:
        if (s->namespace_synced) {
            s->namespace_synced = 0;
            return RDCH_IO_OK;
        }
        r = OPS->barrier(CTX);
        break;
    case RDCH_CREATE_XAR:
        r = OPS->mkdir_xar(CTX);
        if (r == RDCH_IO_OK) {
            r = OPS->barrier(CTX);
            s->namespace_synced = r == RDCH_IO_OK;
        }
        break;
    case RDCH_FLUSH_NEW: r = OPS->flush(CTX, RDCH_NEW); break;
    case RDCH_CLOSE_NEW: r = close_new(s, open); break;
    default: return RDCH_IO_ERROR;
    }
    observe_names(s);
    if (!verify_names(s))
        return RDCH_IO_UNCERTAIN;
    return r;
}

static enum rdch_store_io_result recovery_action(
    struct rdch_storeio *s, const struct rdch_recover_decision *d, int *open)
{
    enum rdch_recover_name a, b;
    enum rdch_store_io_result r;
    unsigned i;

    switch (d->action) {
    case RDCH_STAGE_BINDINGS:
    case RDCH_STAGE_IMAGE:
    case RDCH_STAGE_RESTORE:
    case RDCH_STAGE_COPY:
        candidate_check(s, d->arg);
        if (OBS.candidate[d->arg - 1] != RDCH_DISTINCT)
            return RDCH_IO_ERROR;
        return change(s, RDCH_STORE_CREATE, RDCH_NEW, RDCH_NEW, open);
    case RDCH_DELETE_NEW:
    case RDCH_DELETE_RDY:
        a = d->action == RDCH_DELETE_NEW ? RDCH_NEW : RDCH_RDY;
        return change(s, RDCH_STORE_DELETE, a, a, open);
    case RDCH_ARCHIVE_BAD: a = RDCH_BAD; b = (enum rdch_recover_name)d->arg; break;
    case RDCH_QUARANTINE_INI: a = RDCH_INI; b = RDCH_BAD; break;
    case RDCH_QUARANTINE_RDY: a = RDCH_RDY; b = RDCH_BAD; break;
    case RDCH_MARK_RDY: a = RDCH_NEW; b = RDCH_RDY; break;
    case RDCH_PROMOTE_RDY: a = RDCH_RDY; b = RDCH_INI; break;
    case RDCH_MOVE_XAR:
        i = d->arg;
        a = OBS.cross.source[i];
        b = OBS.cross.target[i];
        break;
    default:
        r = checked_io(s, d->action, open);
        if (r == RDCH_IO_OK && d->action == RDCH_CREATE_XAR)
            OBS.cross.directory = RDCH_OK;
        return r;
    }
    r = change(s, RDCH_STORE_RENAME, a, b, open);
    if (r == RDCH_IO_OK && d->action == RDCH_MOVE_XAR) {
        OBS.cross.moved |= 1u << d->arg;
        s->shared_warning = 1;
    }
    if (r == RDCH_IO_OK && d->row == 2 && d->action == RDCH_MARK_RDY)
        OBS.cross.staged = 1;
    return r;
}

static enum rdch_store_outcome recheck_publication(
    struct rdch_storeio *, const struct rdch_ini_span *,
    const struct rdch_store_digest *, const struct rdch_ini_span *);

static enum rdch_store_outcome finish_apply(
    struct rdch_storeio *s, enum rdch_store_outcome result,
    const struct rdch_store_digest *baseline, const struct rdch_ini_span *id,
    rdch_u32 length)
{
    struct rdch_ini_span candidate;
    enum rdch_store_outcome confirmed;

    s->live_applied = result == RDCH_STORE_SAVED;
    if (result != RDCH_STORE_APPLY_STALE && result != RDCH_STORE_APPLY_EXPIRED)
        return result;
    candidate.data = s->image;
    candidate.len = length;
    confirmed = recheck_publication(s, &candidate, baseline, id);
    return confirmed == RDCH_STORE_SAVED ? result : confirmed;
}

static enum rdch_store_outcome build_edit(
    const struct rdch_store_write *, const struct rdch_ini *, int,
    char *, rdch_u32, rdch_u32 *);

static enum rdch_store_outcome restore_preflight(
    struct rdch_storeio *s, const struct rdch_store_write *w)
{
    struct rdch_ini candidate;
    rdch_u32 length, capacity = s->scratch_capacity;

    if (capacity > s->image_capacity)
        capacity = s->image_capacity;
    rdch_ini_parse(&candidate, s->image, s->length);
    return build_edit(w, &candidate, 0, s->scratch, capacity, &length);
}

/* Row 3 normally cleans NEW before row 12 can build its candidate.
 * Forecast only that restore, leaving NEW and the live snapshot intact. */
static enum rdch_store_outcome preflight_after_new(
    struct rdch_storeio *s, const struct rdch_store_write *w)
{
    struct rdch_recover_observation saved = OBS;
    struct rdch_recover_decision d;
    enum rdch_store_outcome result = RDCH_STORE_CANONICAL;
    unsigned steps;

    OBS.file[RDCH_NEW] = RDCH_A;
    for (steps = 0; steps < 2048; ++steps) {
        d = rdch_recover(&OBS);
        if (d.action != RDCH_OBSERVE ||
            (d.arg != RDCH_READ_COMPARE && d.row != 12) ||
            d.arg == RDCH_READ_AUTHORIZATION)
            break;
        if (!lazy(s, &d))
            break;
        if (d.arg == RDCH_READ_CANDIDATE &&
            OBS.candidate[d.first - 1] == RDCH_DISTINCT) {
            result = restore_preflight(s, w);
            break;
        }
    }
    if (d.action == RDCH_TOO_LARGE && d.row == 12)
        result = RDCH_STORE_TOO_LARGE;
    OBS = saved;
    return result;
}

static enum rdch_store_outcome recover(struct rdch_storeio *s,
                                       const struct rdch_store_write *w)
{
    struct rdch_recover_decision d;
    enum rdch_store_outcome outcome = RDCH_STORE_UNCONFIRMED;
    enum rdch_store_io_result io;
    int open = 0, staged = 0, recovered = 0;
    rdch_u32 promoted_length = 0;
    struct rdch_store_digest baseline = {0};
    unsigned steps;

    for (steps = 0; steps < 2048; ++steps) {
        d = rdch_recover(&OBS);
        switch (d.action) {
        case RDCH_OBSERVE:
            if (lazy(s, &d)) {
                if (w && d.row == 12 && d.arg == RDCH_READ_CANDIDATE &&
                    OBS.candidate[d.first - 1] == RDCH_DISTINCT) {
                    outcome = restore_preflight(s, w);
                    if (outcome != RDCH_STORE_CANONICAL)
                        return outcome;
                    outcome = RDCH_STORE_UNCONFIRMED;
                }
                continue;
            }
            outcome = RDCH_STORE_UNAVAILABLE;
            break;
        case RDCH_CANONICAL:
            outcome = RDCH_STORE_CANONICAL;
            if (OBS.cross.published && !published_matches(s)) {
                outcome = RDCH_STORE_UNCONFIRMED;
            } else if (staged) {
                if (OPS->matches(CTX, RDCH_INI, s->image, s->length) != RDCH_IDENTICAL)
                    outcome = RDCH_STORE_UNCONFIRMED;
                else if (s->repair && s->repair->apply)
                    outcome = finish_apply(s, s->repair->apply(s->repair->context,
                                          s->image, s->length), &baseline, 0, s->length);
            } else if (recovered && s->repair && s->repair->reapply) {
                if (OPS->matches(CTX, RDCH_INI, s->image, promoted_length) != RDCH_IDENTICAL)
                    outcome = RDCH_STORE_UNCONFIRMED;
                else
                    outcome = finish_apply(s, s->repair->reapply(s->repair->context,
                                          s->image, promoted_length), 0, 0, promoted_length);
            }
            break;
        case RDCH_ABSENT: outcome = RDCH_STORE_ABSENT; break;
        case RDCH_UNAVAILABLE: outcome = RDCH_STORE_UNAVAILABLE; break;
        case RDCH_TOO_LARGE: outcome = RDCH_STORE_TOO_LARGE; break;
        case RDCH_UNRESOLVED: outcome = RDCH_STORE_UNRESOLVED; break;
        case RDCH_DAMAGED: outcome = RDCH_STORE_DAMAGED; break;
        case RDCH_CAP: outcome = RDCH_STORE_CAP; break;
        case RDCH_ROLLED_BACK: outcome = RDCH_STORE_ROLLED_BACK; break;
        case RDCH_UNCONFIRMED: break;
        case RDCH_BARRIER:
            if (d.arg != RDCH_NAMESPACE) {
                if (d.arg == RDCH_ENTRY) {
                    if (OPS->barrier(CTX) != RDCH_IO_OK)
                        break;
                    OBS.entry = RDCH_OK;
                    outcome = acquire_snapshot(s);
                    if (outcome != RDCH_STORE_CANONICAL)
                        return outcome;
                    outcome = RDCH_STORE_UNCONFIRMED;
                    if (!observe_plans(s))
                        return RDCH_STORE_UNRESOLVED;
                } else {
                    if (!terminal(s, d.arg == RDCH_FINAL_CANONICAL))
                        break;
                    OBS.final = RDCH_OK;
                    OBS.terminal_checked = 1;
                }
                continue;
            }
            /* FALLTHROUGH */
        default:
            if (w && d.action == RDCH_DELETE_NEW && OBS.file[RDCH_INI] == RDCH_A &&
                OBS.file[RDCH_RDY] == RDCH_A && OBS.file[RDCH_BAD] == RDCH_A &&
                OBS.file[RDCH_BAK] == RDCH_V) {
                outcome = preflight_after_new(s, w);
                if (outcome != RDCH_STORE_CANONICAL)
                    return outcome;
                outcome = RDCH_STORE_UNCONFIRMED;
            }
            if (d.action == RDCH_PROMOTE_RDY && !staged &&
                s->repair && s->repair->reapply) {
                if (OPS->read(CTX, RDCH_RDY, s->image, s->image_capacity,
                              &promoted_length) != RDCH_IO_OK)
                    break;
                recovered = 1;
            }
            if (d.next == RDCH_CREATED)
                baseline = EXPECT[RDCH_INI];
            io = recovery_action(s, &d, &open);
            if (io != RDCH_IO_OK &&
                !(io == RDCH_IO_BUSY && d.action == RDCH_PROMOTE_RDY &&
                  d.next == RDCH_PROMOTED))
                break;
            if (d.next == RDCH_CREATED)
                staged = 1;
            OBS.result = io == RDCH_IO_OK ? RDCH_OK : RDCH_NO;
            OBS.match = RDCH_OK;
            OBS.phase = d.next;
            OBS.row = d.row;
            if (d.action != RDCH_BARRIER && d.next != RDCH_CREATED &&
                d.next != RDCH_FLUSHED && d.next != RDCH_CLOSED && d.next != RDCH_MARKED)
                invalidate_policy(s);
            continue;
        }
        break;
    }
    if (open) {
        close_new(s, &open);
        observe_names(s);
    }
    return outcome;
}

static rdch_u32 binding_revision(const struct rdch_ini_binding *binding)
{
    const rdch_u8 *b = binding->record + 60;

    return (rdch_u32)b[0] | (rdch_u32)b[1] << 8 |
           (rdch_u32)b[2] << 16 | (rdch_u32)b[3] << 24;
}

static int same_binding(const struct rdch_ini_span *a, const struct rdch_ini_span *b)
{
    rdch_u32 i;
    unsigned x, y;

    if (a->len != b->len)
        return 0;
    for (i = 0; i < a->len; ++i) {
        x = (unsigned char)a->data[i];
        y = (unsigned char)b->data[i];
        if (x >= 'a' && x <= 'z')
            x -= 'a' - 'A';
        if (y >= 'a' && y <= 'z')
            y -= 'a' - 'A';
        if (x != y)
            return 0;
    }
    return 1;
}

static int publication_order(const struct rdch_ini *current,
                       const struct rdch_ini_span *candidate,
                       const struct rdch_ini_span *id)
{
    struct rdch_ini intended;
    struct rdch_ini_binding want, found;
    rdch_u32 offset = 0, search;
    unsigned i;
    int order, newer = 0, have = 0;

    if (rdch_ini_parse(&intended, candidate->data, candidate->len) != RDCH_INI_CANONICAL)
        return 0;
    while (rdch_ini_next(&intended, offset, &want)) {
        offset = want.end;
        if (id && !same_binding(&want.id, id))
            continue;
        have = 0;
        search = 0;
        while (rdch_ini_next(current, search, &found)) {
            search = found.end;
            if (same_binding(&want.id, &found.id)) {
                have = 1;
                break;
            }
        }
        if (!have || !found.valid || !found.sealed ||
            found.com != want.com || !binding_revision(&found) ||
            !binding_revision(&want))
            return 0;
        order = rdch_revision_compare(binding_revision(&found), binding_revision(&want));
        if (order == 1)
            newer = 1;
        else if (order != 0)
            return 0;
        else
            for (i = 0; i < RDCH_CAL_BYTES; ++i)
                if (found.record[i] != want.record[i])
                    return 0;
    }
    return newer ? 1 : (id && have ? 2 : 0);
}

static enum rdch_store_outcome recheck_publication(
    struct rdch_storeio *s, const struct rdch_ini_span *candidate,
    const struct rdch_store_digest *baseline, const struct rdch_ini_span *id)
{
    struct rdch_recover_observation fresh = {0};
    const struct rdch_store_repair *repair = s->repair;
    const struct rdch_store_resume *resume = s->resume;
    enum rdch_store_outcome current;
    struct rdch_ini ini;
    enum rdch_recover_compare match;
    int order;

    OBS = fresh;
    s->namespace_synced = 0;
    s->repair = 0;
    s->resume = 0;
    current = recover(s, 0);
    s->resume = resume;
    s->repair = repair;
    if (current == RDCH_STORE_CANONICAL) {
        match = OPS->matches(CTX, RDCH_INI, candidate->data, candidate->len);
        if (match == RDCH_IDENTICAL)
            return verify_names(s) ? RDCH_STORE_SAVED : RDCH_STORE_UNCONFIRMED;
        if (match != RDCH_DISTINCT)
            return RDCH_STORE_UNCONFIRMED;
        if (read_name(s, RDCH_INI, &ini) == RDCH_V) {
            order = publication_order(&ini, candidate, id);
            if (order && verify_names(s))
                return order == 1 ? RDCH_STORE_SUPERSEDED : RDCH_STORE_SAVED;
        }
    }
    if (baseline && OBS.file[RDCH_RDY] == RDCH_A &&
        ((current == RDCH_STORE_ABSENT && !baseline->present) ||
         (current == RDCH_STORE_CANONICAL && baseline->present &&
          matches_digest(s, RDCH_INI, RDCH_STORE_LIVE, baseline))) &&
        verify_names(s))
        return RDCH_STORE_ROLLED_BACK;
    return RDCH_STORE_UNCONFIRMED;
}

static enum rdch_store_outcome build_edit(
    const struct rdch_store_write *w, const struct rdch_ini *ini, int fresh,
    char *out, rdch_u32 capacity, rdch_u32 *length)
{
    struct rdch_ini_edit edit = *w->edit;
    struct rdch_ini_binding binding, old;
    enum rdch_ini_result result;
    rdch_u32 producer = w->producer_revision;
    rdch_u32 next, newest, previous = 0, offset = 0;
    unsigned i;

    if (fresh && w->identity && w->identity(w->context, ini, &producer) != RDCH_OK)
        return RDCH_STORE_UNCONFIRMED;
    if (edit.binding) {
        binding = *edit.binding;
        while (rdch_ini_next(ini, offset, &old)) {
            if (old.valid && same_binding(&old.id, &binding.id)) {
                previous = binding_revision(&old);
                break;
            }
            offset = old.end;
        }
        /* Include current canonical in the same wrapping order as Identity. */
        if (previous && producer && rdch_revision_compare(previous, producer) == 2)
            return RDCH_STORE_UNCONFIRMED;
        newest = producer;
        if (previous && (!producer || rdch_revision_compare(previous, producer) == 1))
            newest = previous;
        if (!rdch_revision_next(w->revisions, w->revision_count, newest, &next) ||
            (previous && rdch_revision_compare(next, previous) != 1) ||
            (producer && rdch_revision_compare(next, producer) != 1))
            return RDCH_STORE_UNCONFIRMED;
        for (i = 0; i < 4; ++i)
            binding.record[60 + i] = (rdch_u8)(next >> (8 * i));
        edit.binding = &binding;
    }
    result = rdch_ini_build(ini, &edit, out, capacity, length);
    if (result == RDCH_INI_TOO_LARGE)
        return RDCH_STORE_TOO_LARGE;
    return result == RDCH_INI_CANONICAL ? RDCH_STORE_CANONICAL : RDCH_STORE_UNCONFIRMED;
}

static enum rdch_store_outcome build(struct rdch_storeio *s,
                                     const struct rdch_store_write *w,
                                     enum rdch_recover_name source, int fresh)
{
    struct rdch_ini ini;
    enum rdch_recover_class c = read_name(s, source, &ini);

    if ((c == RDCH_A && EXPECT[source].present) ||
        (c == RDCH_V && !matches_bytes(&EXPECT[source], ini.bytes.data, ini.bytes.len)))
        return RDCH_STORE_UNCONFIRMED;
    if (c == RDCH_U)
        return RDCH_STORE_UNAVAILABLE;
    if (c == RDCH_A)
        rdch_ini_parse(&ini, "", 0);
    else if (c != RDCH_V)
        return c == RDCH_L ? RDCH_STORE_TOO_LARGE : RDCH_STORE_DAMAGED;
    return build_edit(w, &ini, fresh, s->image, s->image_capacity, &s->length);
}

static int sync_names(struct rdch_storeio *s, int *open)
{
    return checked_io(s, RDCH_BARRIER, open) == RDCH_IO_OK && observed_all(s);
}

static enum rdch_store_outcome write_image(struct rdch_storeio *s,
                                           const struct rdch_store_write *w,
                                           enum rdch_store_route route,
                                           int present)
{
    enum rdch_store_outcome result;
    enum rdch_recover_compare equal;
    enum rdch_store_io_result io;
    unsigned retries, i;
    int open = 0;
    struct rdch_store_digest baseline = EXPECT[RDCH_INI];
    const struct rdch_ini_span *id = w->edit->binding ? &w->edit->binding->id : 0;

    result = build(s, w, RDCH_INI, 1);
    if (result != RDCH_STORE_CANONICAL)
        return result;
    if (present) {
        equal = OPS->matches(CTX, RDCH_INI, s->image, s->length);
        if (equal == RDCH_IDENTICAL)
            return terminal(s, 1) &&
                   OPS->matches(CTX, RDCH_INI, s->image, s->length) == RDCH_IDENTICAL ?
                   RDCH_STORE_SAVED : RDCH_STORE_UNCONFIRMED;
        if (equal != RDCH_DISTINCT)
            return RDCH_STORE_UNAVAILABLE;
    }
    for (i = RDCH_B00; i < RDCH_NAMES; ++i) {
        if (OBS.file[i] == RDCH_A)
            continue;
        equal = OPS->matches(CTX, (enum rdch_recover_name)i, s->image, s->length);
        if (equal != RDCH_DISTINCT)
            return equal == RDCH_IDENTICAL ? RDCH_STORE_UNRESOLVED : RDCH_STORE_UNAVAILABLE;
        if (OBS.file[RDCH_BAK] == RDCH_A)
            continue;
        equal = compare(s, RDCH_BAK, (enum rdch_recover_name)i);
        if (equal != RDCH_DISTINCT)
            return equal == RDCH_IDENTICAL ? RDCH_STORE_UNRESOLVED : RDCH_STORE_UNAVAILABLE;
    }
    if (w->authorize && w->authorize(w->context, s->image, s->length) != RDCH_OK)
        return RDCH_STORE_UNCONFIRMED;

    if (change(s, RDCH_STORE_CREATE, RDCH_NEW, RDCH_NEW, &open) != RDCH_IO_OK ||
        checked_io(s, RDCH_FLUSH_NEW, &open) != RDCH_IO_OK ||
        checked_io(s, RDCH_CLOSE_NEW, &open) != RDCH_IO_OK) {
        if (open) {
            close_new(s, &open);
            observe_names(s);
        }
        return RDCH_STORE_UNCONFIRMED;
    }
    if (change(s, RDCH_STORE_RENAME, RDCH_NEW, RDCH_RDY, &open) != RDCH_IO_OK ||
        !sync_names(s, &open))
        return RDCH_STORE_UNCONFIRMED;
    if (present) {
        if (OBS.file[RDCH_BAK] != RDCH_A &&
            (change(s, RDCH_STORE_DELETE, RDCH_BAK, RDCH_BAK, &open) != RDCH_IO_OK ||
             !sync_names(s, &open)))
            return RDCH_STORE_UNCONFIRMED;
        for (retries = 0; ; ++retries) {
            io = change(s, RDCH_STORE_RENAME, RDCH_INI, RDCH_BAK, &open);
            if (io == RDCH_IO_OK)
                break;
            if (io != RDCH_IO_BUSY || retries == 3)
                return RDCH_STORE_UNCONFIRMED;
            if (!rdch_store_rotation_delay(OPS, CTX, route))
                return RDCH_STORE_UNAVAILABLE;
            observe_names(s);
            if (!verify_names(s))
                return RDCH_STORE_UNCONFIRMED;
        }
        if (!sync_names(s, &open))
            return RDCH_STORE_UNCONFIRMED;
    }
    io = change(s, RDCH_STORE_RENAME, RDCH_RDY, RDCH_INI, &open);
    if (io == RDCH_IO_BUSY && sync_names(s, &open))
        io = change(s, RDCH_STORE_RENAME, RDCH_RDY, RDCH_INI, &open);
    if (io != RDCH_IO_OK || !sync_names(s, &open) || !terminal(s, 1) ||
        OPS->matches(CTX, RDCH_INI, s->image, s->length) != RDCH_IDENTICAL)
        return RDCH_STORE_UNCONFIRMED;
    if (w->apply)
        return finish_apply(s, w->apply(w->context, s->image, s->length),
                            &baseline, id, s->length);
    return RDCH_STORE_SAVED;
}

static enum rdch_store_outcome run(struct rdch_storeio *s, int paired,
                                  const struct rdch_store_write *w,
                                  enum rdch_store_outcome (*next)(void *,
                                                            enum rdch_store_outcome),
                                  void *next_context,
                                  enum rdch_store_outcome (*special)(struct rdch_storeio *,
                                                                     const void *),
                                  const void *argument)
{
    struct rdch_store_env env;
    struct rdch_recover_observation fresh = {0};
    enum rdch_store_outcome outcome = RDCH_STORE_UNAVAILABLE;
    enum rdch_store_io_result io;
    int entered = 0, gat = 0, mutex = 0, ran = 0;
    rdch_u32 token = 0;
    unsigned owner = 0;
    struct rdch_ini ini;
    enum rdch_recover_class c;

    if (s->active)
        return RDCH_STORE_BUSY;
    s->active = 1;
    s->namespace_synced = s->live_applied = 0;
    s->owner_kind = s->restart_hint = s->shared_warning = 0;
    if (!OPS->environment(CTX, &env))
        goto release;
    outcome = qualify(&env);
    if (outcome != RDCH_STORE_CANONICAL)
        goto release;
    outcome = RDCH_STORE_UNAVAILABLE;
    if (OPS->enter && !OPS->enter(CTX, &env))
        goto release;
    entered = 1;
    if (env.route == RDCH_STORE_WIN16 && (env.flags & RDCH_ENV_WIN_ENHANCED)) {
        if (!OPS->try386 || !OPS->release386)
            goto release;
        io = OPS->try386(CTX, &token, &owner);
        if (io == RDCH_IO_BUSY && !token && owner == 2) {
            s->owner_kind = owner;
            outcome = RDCH_STORE_BUSY;
            goto release;
        }
        if (io != RDCH_IO_OK || !token)
            goto release;
    }
    gat = 1;
    io = OPS->open_gat(CTX);
    if (io != RDCH_IO_OK) {
        if (io == RDCH_IO_BUSY)
            outcome = RDCH_STORE_BUSY;
        goto release;
    }
    if (!probe(s, env.route))
        goto release;
    if (paired) {
        if (!OPS->try_mutex || !OPS->release_mutex)
            goto release;
        io = OPS->try_mutex(CTX);
        if (io != RDCH_IO_OK && io != RDCH_IO_ABANDONED) {
            if (io == RDCH_IO_BUSY)
                outcome = RDCH_STORE_BUSY;
            goto release;
        }
        mutex = 1;
    }
    OBS = fresh;
    if (special) {
        outcome = special(s, argument);
        goto release;
    }
    ran = 1;
    if (w) {
        /* Check output size before recovery can clean up journal names. */
        if (OPS->barrier(CTX) != RDCH_IO_OK) {
            outcome = RDCH_STORE_UNCONFIRMED;
            goto release;
        }
        OBS.entry = RDCH_OK;
        outcome = acquire_snapshot(s);
        if (outcome != RDCH_STORE_CANONICAL)
            goto release;
        c = OBS.file[RDCH_INI];
        if (c == RDCH_V || c == RDCH_A) {
            outcome = build(s, w, c == RDCH_A && OBS.file[RDCH_RDY] == RDCH_V ?
                                  RDCH_RDY : RDCH_INI, 0);
            if (outcome == RDCH_STORE_TOO_LARGE)
                goto release;
        }
        if (!observe_plans(s)) {
            outcome = RDCH_STORE_UNRESOLVED;
            goto release;
        }
    }
    outcome = recover(s, w);
    if (w && (outcome == RDCH_STORE_CANONICAL || outcome == RDCH_STORE_ABSENT)) {
        s->live_applied = 0;
        c = read_name(s, RDCH_INI, &ini);
        if ((c == RDCH_V && outcome == RDCH_STORE_CANONICAL) ||
            (c == RDCH_A && outcome == RDCH_STORE_ABSENT))
            outcome = write_image(s, w, env.route, c == RDCH_V);
        else
            outcome = RDCH_STORE_UNCONFIRMED;
    }
    if (next && (outcome == RDCH_STORE_CANONICAL || outcome == RDCH_STORE_ABSENT ||
                 outcome == RDCH_STORE_SAVED || outcome == RDCH_STORE_RESTART ||
                 outcome == RDCH_STORE_APPLY_STALE ||
                 outcome == RDCH_STORE_APPLY_EXPIRED))
        outcome = next(next_context, outcome);
release:
    if (ran && w && w->end)
        w->end(w->context);
    if (ran && s->repair && s->repair->end)
        s->repair->end(s->repair->context);
    if (mutex)
        OPS->release_mutex(CTX);
    if (gat && OPS->close_gat(CTX) != RDCH_IO_OK)
        outcome = RDCH_STORE_UNCONFIRMED;
    if (token && OPS->release386(CTX, token) != RDCH_IO_OK) {
        outcome = RDCH_STORE_UNAVAILABLE;
        s->live_applied = 0;
    }
    if (outcome == RDCH_STORE_UNCONFIRMED)
        s->live_applied = 0;
    if (entered && OPS->leave)
        OPS->leave(CTX);
    s->restart_hint = outcome == RDCH_STORE_BUSY && s->was_busy;
    s->was_busy = outcome == RDCH_STORE_BUSY;
    s->active = 0;
    return outcome;
}

enum rdch_store_outcome rdch_store_run(struct rdch_storeio *s, int paired,
                                      const struct rdch_store_write *w)
{
    return run(s, paired, w, 0, 0, 0, 0);
}

enum rdch_store_outcome rdch_store_run_paired(
    struct rdch_storeio *s, const struct rdch_store_write *w,
    enum rdch_store_outcome (*next)(void *, enum rdch_store_outcome), void *context)
{
    return run(s, 1, w, next, context, 0, 0);
}

struct confirm_request {
    const struct rdch_ini_span *candidate, *baseline, *id;
};

static enum rdch_store_outcome confirm(struct rdch_storeio *s, const void *arg)
{
    const struct confirm_request *r = arg;
    struct rdch_store_digest baseline = {0};
    enum rdch_store_outcome outcome;
    struct rdch_ini ini;

    if (rdch_ini_parse(&ini, r->candidate->data, r->candidate->len) != RDCH_INI_CANONICAL)
        return RDCH_STORE_UNCONFIRMED;
    if (r->baseline) {
        baseline.present = 1;
        baseline.size = r->baseline->len;
        baseline.crc = rdch_crc32(0, r->baseline->data, baseline.size);
        baseline.fnv1a = rdch_store_fnv1a(RDCH_STORE_FNV1A_INIT,
                                          r->baseline->data, baseline.size);
    }
    outcome = recheck_publication(s, r->candidate, &baseline, r->id);
    if (outcome == RDCH_STORE_ROLLED_BACK && r->baseline &&
        OPS->matches(CTX, RDCH_INI, r->baseline->data, r->baseline->len) != RDCH_IDENTICAL)
        return RDCH_STORE_UNCONFIRMED;
    return outcome;
}

enum rdch_store_outcome rdch_store_confirm(
    struct rdch_storeio *s, int paired, const struct rdch_ini_span *candidate,
    const struct rdch_ini_span *baseline, const struct rdch_ini_span *binding)
{
    struct confirm_request request;

    if (!candidate || !candidate->data)
        return RDCH_STORE_UNCONFIRMED;
    request.candidate = candidate;
    request.baseline = baseline;
    request.id = binding;
    return run(s, paired, 0, 0, 0, confirm, &request);
}

static enum rdch_store_outcome mutation_snapshot(struct rdch_storeio *s)
{
    if (OPS->barrier(CTX) != RDCH_IO_OK)
        return RDCH_STORE_UNCONFIRMED;
    return acquire_snapshot(s);
}

static enum rdch_store_outcome guard_pair(struct rdch_storeio *s,
                                          unsigned a, unsigned b)
{
    enum rdch_recover_compare equal;

    if (!EXPECT[a].present || !EXPECT[b].present)
        return RDCH_STORE_CANONICAL;
    equal = compare(s, (enum rdch_recover_name)a, (enum rdch_recover_name)b);
    if (equal == RDCH_IDENTICAL)
        return RDCH_STORE_UNRESOLVED;
    return equal == RDCH_DISTINCT ? RDCH_STORE_CANONICAL : RDCH_STORE_UNAVAILABLE;
}

static enum rdch_store_outcome purge(struct rdch_storeio *s, const void *arg)
{
    static const enum rdch_recover_name order[] = {
        RDCH_NEW, RDCH_RDY, RDCH_BAK, RDCH_INI
    };
    enum rdch_store_outcome outcome;
    enum rdch_recover_name name;
    unsigned i, j;
    int open = 0;

    (void)arg;
    outcome = mutation_snapshot(s);
    if (outcome != RDCH_STORE_CANONICAL)
        return outcome;
    for (i = RDCH_INI; i <= RDCH_BAD; ++i) {
        for (j = i + 1; j < RDCH_NAMES; ++j) {
            outcome = guard_pair(s, i, j);
            if (outcome != RDCH_STORE_CANONICAL)
                return outcome;
        }
    }
    if (EXPECT[RDCH_BAD].present) {
        for (i = RDCH_B00; i <= RDCH_B03 && EXPECT[i].present; ++i)
            ;
        if (i > RDCH_B03)
            return RDCH_STORE_CAP;
        if (change(s, RDCH_STORE_RENAME, RDCH_BAD, (enum rdch_recover_name)i,
                   &open) != RDCH_IO_OK || !sync_names(s, &open))
            return RDCH_STORE_UNCONFIRMED;
    }
    for (i = 0; i < sizeof order / sizeof order[0]; ++i) {
        name = order[i];
        if (EXPECT[name].present &&
            (change(s, RDCH_STORE_DELETE, name, name, &open) != RDCH_IO_OK ||
             !sync_names(s, &open)))
            return RDCH_STORE_UNCONFIRMED;
    }
    return terminal(s, 0) ? RDCH_STORE_ABSENT : RDCH_STORE_UNCONFIRMED;
}

enum rdch_store_outcome rdch_store_purge(struct rdch_storeio *s, int paired)
{
    return run(s, paired, 0, 0, 0, purge, 0);
}

static enum rdch_store_outcome batch_conflict(
    struct rdch_storeio *s, enum rdch_recover_name name, rdch_u32 batch,
    const struct rdch_store_digest *a, const struct rdch_store_digest *b)
{
    char live[256], target[256];
    rdch_u32 offset;
    unsigned count;

    if (!same_digest(a, b))
        return RDCH_STORE_UNRESOLVED;
    for (offset = 0; offset < a->size; offset += count) {
        count = a->size - offset > sizeof live ? sizeof live :
                (unsigned)(a->size - offset);
        if (OPS->read_at(CTX, name, RDCH_STORE_LIVE, offset, live, count) != RDCH_IO_OK ||
            OPS->read_at(CTX, name, batch, offset, target, count) != RDCH_IO_OK)
            return RDCH_STORE_UNAVAILABLE;
        if (!equal_bytes(live, target, count))
            return RDCH_STORE_UNRESOLVED;
    }
    /* Equal coexisting names may share the same allocation. */
    return RDCH_STORE_UNRESOLVED;
}

static enum rdch_store_outcome archive_exact(
    struct rdch_storeio *s, const struct rdch_store_archive_plan *p,
    unsigned slot, enum rdch_recover_name name, rdch_u32 batch, rdch_u32 size)
{
    char actual[256], confirmed[256];
    rdch_u32 offset;
    unsigned count;

    if (!p->confirmed_read)
        return RDCH_STORE_UNRESOLVED;
    for (offset = 0; offset < size; offset += count) {
        count = size - offset > sizeof actual ? sizeof actual :
                (unsigned)(size - offset);
        if (!p->confirmed_read(p->confirmed_context, slot, offset, confirmed, count))
            return RDCH_STORE_UNRESOLVED;
        if (OPS->read_at(CTX, name, batch, offset, actual, count) != RDCH_IO_OK)
            return RDCH_STORE_UNAVAILABLE;
        if (!equal_bytes(actual, confirmed, count))
            return RDCH_STORE_UNRESOLVED;
    }
    return RDCH_STORE_CANONICAL;
}

static int verify_batch(struct rdch_storeio *s, unsigned first, rdch_u32 batch,
                        const struct rdch_store_digest *targets)
{
    unsigned i;

    for (i = 0; i < 4; ++i)
        if (!matches_digest(s, (enum rdch_recover_name)(first + i), batch, &targets[i]))
            return 0;
    return 1;
}

static enum rdch_store_outcome move_archives(struct rdch_storeio *s, const void *arg)
{
    const struct rdch_store_archive_plan *p = arg;
    struct rdch_store_digest targets[4], absent = {0};
    enum rdch_store_outcome outcome;
    enum rdch_store_io_result io, synced;
    struct rdch_store_digest live, destination;
    rdch_u32 size;
    unsigned first = p->cross ? RDCH_X00 : RDCH_B00;
    unsigned i, j, moves = 0;
    enum rdch_recover_name name;

    if (p->batch > RDCH_STORE_BATCH_MAX || !OPS->mkdir_batch ||
        !OPS->batch_status || !OPS->move_batch)
        return RDCH_STORE_UNAVAILABLE;
    s->shared_warning = p->cross != 0;
    outcome = mutation_snapshot(s);
    if (outcome != RDCH_STORE_CANONICAL)
        return outcome;
    io = OPS->batch_status(CTX, p->cross, p->batch);
    if (io != RDCH_IO_OK && io != RDCH_IO_MISSING)
        return RDCH_STORE_UNAVAILABLE;
    for (i = 0; i < 4; ++i) {
        name = (enum rdch_recover_name)(first + i);
        if (!digest(s, name, p->batch, &targets[i]))
            return RDCH_STORE_UNAVAILABLE;
        if (EXPECT[name].present && targets[i].present) {
            if (same_digest(&EXPECT[name], &p->source[i]) &&
                same_digest(&targets[i], &p->destination[i]))
                return batch_conflict(s, name, p->batch, &EXPECT[name], &targets[i]);
            return RDCH_STORE_UNRESOLVED;
        }
        if (!same_digest(&EXPECT[name], &p->source[i]) ||
            !same_digest(&targets[i], &p->destination[i]))
            return RDCH_STORE_UNCONFIRMED;
        if (EXPECT[name].present || targets[i].present) {
            outcome = archive_exact(s, p, i, name,
                                    EXPECT[name].present ? RDCH_STORE_LIVE : p->batch,
                                    EXPECT[name].present ? EXPECT[name].size : targets[i].size);
            if (outcome != RDCH_STORE_CANONICAL)
                return outcome;
        }
        if (!EXPECT[name].present)
            continue;
        ++moves;
        for (j = RDCH_INI; j <= RDCH_BAD; ++j) {
            outcome = guard_pair(s, j, name);
            if (outcome != RDCH_STORE_CANONICAL)
                return outcome;
        }
    }
    if ((io == RDCH_IO_OK) != (p->resume != 0))
        return RDCH_STORE_UNCONFIRMED;
    if (io == RDCH_IO_MISSING) {
        if (!moves || !verify_names(s) || !verify_batch(s, first, p->batch, targets))
            return RDCH_STORE_UNCONFIRMED;
        io = OPS->mkdir_batch(CTX, p->cross, p->batch);
        synced = OPS->barrier(CTX);
        observe_names(s);
        if (io != RDCH_IO_OK || synced != RDCH_IO_OK ||
            OPS->batch_status(CTX, p->cross, p->batch) != RDCH_IO_OK)
            return RDCH_STORE_UNCONFIRMED;
        if (!observed_all(s))
            return RDCH_STORE_UNAVAILABLE;
    }
    for (i = 0; i < 4; ++i) {
        name = (enum rdch_recover_name)(first + i);
        if (!EXPECT[name].present)
            continue;
        if (!verify_names(s) || !verify_batch(s, first, p->batch, targets))
            return RDCH_STORE_UNCONFIRMED;
        outcome = archive_exact(s, p, i, name, RDCH_STORE_LIVE, EXPECT[name].size);
        if (outcome != RDCH_STORE_CANONICAL)
            return outcome;
        io = OPS->move_batch(CTX, name, p->batch);
        if (io == RDCH_IO_OK) {
            targets[i] = EXPECT[name];
            EXPECT[name] = absent;
        }
        synced = OPS->barrier(CTX);
        observe_names(s);
        if (synced != RDCH_IO_OK)
            return RDCH_STORE_UNCONFIRMED;
        if (!observed_all(s))
            return RDCH_STORE_UNAVAILABLE;
        if (OPS->size(CTX, name, RDCH_STORE_LIVE, &size) == RDCH_IO_OK) {
            if (!digest(s, name, RDCH_STORE_LIVE, &live) ||
                !digest(s, name, p->batch, &destination))
                return RDCH_STORE_UNCONFIRMED;
            if (live.present && destination.present)
                return batch_conflict(s, name, p->batch, &live, &destination);
            return RDCH_STORE_UNCONFIRMED;
        }
        if (io != RDCH_IO_OK || !verify_names(s) ||
            !verify_batch(s, first, p->batch, targets))
            return RDCH_STORE_UNCONFIRMED;
        outcome = archive_exact(s, p, i, name, p->batch, targets[i].size);
        if (outcome != RDCH_STORE_CANONICAL)
            return outcome;
    }
    for (i = 0; i < 4; ++i) {
        if (!targets[i].present)
            continue;
        outcome = archive_exact(s, p, i, (enum rdch_recover_name)(first + i),
                                p->batch, targets[i].size);
        if (outcome != RDCH_STORE_CANONICAL)
            return outcome;
    }
    return verify_names(s) && verify_batch(s, first, p->batch, targets) ?
           RDCH_STORE_SAVED : RDCH_STORE_UNCONFIRMED;
}

enum rdch_store_outcome rdch_store_move_archives(
    struct rdch_storeio *s, int paired, const struct rdch_store_archive_plan *plan)
{
    if (!plan)
        return RDCH_STORE_UNAVAILABLE;
    return run(s, paired, 0, 0, 0, move_archives, plan);
}

enum rdch_store_outcome rdch_store_read(struct rdch_storeio *s,
                                       struct rdch_ini_span *bytes)
{
    struct rdch_store_env env;
    struct rdch_ini ini;
    enum rdch_recover_class c;
    enum rdch_store_outcome backup;
    rdch_u32 start = 0, tick;
    unsigned attempt;
    rdch_u32 next;

    bytes->data = 0;
    bytes->len = 0;
    if (s->active || !OPS->environment(CTX, &env))
        return RDCH_STORE_UNAVAILABLE;
    if (env.route != RDCH_STORE_WIN32)
        start = OPS->ticks(CTX);
    for (attempt = 0; ; ++attempt) {
        c = read_name(s, RDCH_INI, &ini);
        if (c != RDCH_A)
            break;
        if (env.route == RDCH_STORE_WIN32) {
            if (attempt == 20)
                break;
            OPS->delay(CTX, 100);
        } else {
            tick = OPS->ticks(CTX);
            if (attempt == 36 || elapsed_ticks(tick, start) >= 36)
                break;
            if (!wait_ticks(OPS, CTX, tick, 1, &next))
                return RDCH_STORE_UNAVAILABLE;
        }
    }
    if (c == RDCH_V || (c == RDCH_D && ini.result == RDCH_INI_BINDING_DAMAGE)) {
        *bytes = ini.bytes;
        return c == RDCH_V ? RDCH_STORE_CANONICAL : RDCH_STORE_DAMAGED;
    }
    if (c == RDCH_U)
        return RDCH_STORE_UNAVAILABLE;
    backup = rdch_store_read_backup(s, bytes);
    if (backup == RDCH_STORE_BACKUP || c == RDCH_A)
        return backup;
    return c == RDCH_L ? RDCH_STORE_TOO_LARGE : RDCH_STORE_DAMAGED;
}


enum rdch_store_outcome rdch_store_read_backup(struct rdch_storeio *s,
                                              struct rdch_ini_span *bytes)
{
    struct rdch_ini ini;
    enum rdch_recover_class c;

    bytes->data = 0;
    bytes->len = 0;
    if (s->active)
        return RDCH_STORE_UNAVAILABLE;
    c = read_name(s, RDCH_BAK, &ini);
    if (c == RDCH_V) {
        *bytes = ini.bytes;
        return RDCH_STORE_BACKUP;
    }
    if (c == RDCH_A)
        return RDCH_STORE_ABSENT;
    if (c == RDCH_L)
        return RDCH_STORE_TOO_LARGE;
    return c == RDCH_U ? RDCH_STORE_UNAVAILABLE : RDCH_STORE_DAMAGED;
}
