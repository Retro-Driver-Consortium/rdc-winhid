/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calstore.h"
#include "rdchbind.h"

static int equal(const void *a, const void *b, unsigned n)
{
    const rdch_u8 *x = a, *y = b;

    while (n--)
        if (*x++ != *y++)
            return 0;
    return 1;
}

static int same_id(const struct cal_store *s, const char *id)
{
    unsigned i;

    if (!id)
        return 0;
    for (i = 0; i < s->id_len; ++i)
        if (s->binding[i] != id[i])
            return 0;
    return id[i] == 0;
}

static int binding_match(const struct cal_store *s,
                         const struct rdch_ini_binding *b, int folded)
{
    unsigned i, x, y;

    if (!b->identified || b->id.len != s->id_len || b->com != s->tuple)
        return 0;
    for (i = 0; i < s->id_len; ++i) {
        x = (unsigned char)b->id.data[i];
        y = (unsigned char)s->binding[i];
        if (folded && x >= 'a' && x <= 'z')
            x -= 'a' - 'A';
        if (folded && y >= 'a' && y <= 'z')
            y -= 'a' - 'A';
        if (x != y)
            return 0;
    }
    return 1;
}

static rdch_u32 revision(const rdch_u8 *b)
{
    return (rdch_u32)b[60] | (rdch_u32)b[61] << 8 |
           (rdch_u32)b[62] << 16 | (rdch_u32)b[63] << 24;
}

static enum cal_store_outcome file_result(enum rdch_store_outcome r)
{
    switch (r) {
    case RDCH_STORE_CANONICAL:
    case RDCH_STORE_ABSENT:
    case RDCH_STORE_SAVED: return CAL_STORE_OK;
    case RDCH_STORE_BUSY: return CAL_STORE_BUSY;
    case RDCH_STORE_TOO_LARGE: return CAL_STORE_TOO_LARGE;
    case RDCH_STORE_DAMAGED: return CAL_STORE_DAMAGED;
    case RDCH_STORE_UNRESOLVED: return CAL_STORE_UNRESOLVED;
    case RDCH_STORE_CAP: return CAL_STORE_ARCHIVE_FULL;
    case RDCH_STORE_UNAVAILABLE: return CAL_STORE_UNAVAILABLE;
    default: return CAL_STORE_UNCONFIRMED;
    }
}

static enum cal_store_outcome reg_result(enum rdch_reg_terminal r)
{
    switch (r) {
    case RDCH_REG_CURRENT:
    case RDCH_REG_EMPTY: return CAL_STORE_OK;
    case RDCH_REG_BUSY: return CAL_STORE_BUSY;
    case RDCH_REG_STALE: return CAL_STORE_STALE;
    case RDCH_REG_DAMAGED: return CAL_STORE_DAMAGED;
    case RDCH_REG_UNAVAILABLE: return CAL_STORE_UNAVAILABLE;
    default: return CAL_STORE_UNCONFIRMED;
    }
}

/* The journal runner borrows the already probed Win32 handle. Its normal
 * close must leave the file and volume handles available through Apply. */
static enum rdch_store_io_result borrowed_gate(void *context)
{
    struct rdch_winfile *f = context;

    return f->gat && f->shared ? RDCH_IO_OK : RDCH_IO_ERROR;
}

static struct rdch_store_probe borrowed_probe(void *context)
{
    struct rdch_store_probe result = { RDCH_WIN_DENIED, 0, 0 };

    if (borrowed_gate(context) == RDCH_IO_OK) {
        result.error = RDCH_WIN_SHARING;
        result.sharing = 1;
    }
    return result;
}

const char *cal_store_registry_root(enum cal_store_kind kind, const char *installed,
                                    const char *identity_path)
{
    if (kind == CAL_STORE_HOSTED)
        return identity_path && *identity_path ? identity_path : installed;
    return installed;
}

static const char machine[] = "\\Registry\\Machine\\";

enum cal_store_outcome cal_store_open(struct cal_store *s, const char *id,
    enum cal_store_kind kind, const char *identity_path, const struct rdch_winapi *api,
    const struct cal_store_location *location, char *scratch, char *image)
{
    static const char component[] = "\\Calibration\\";
    enum rdch_bind_family family;
    unsigned n, i, root, prefix;

    if (!s || !id || !api || !location ||
        kind < CAL_STORE_INI || kind > CAL_STORE_SERIAL ||
        (location->identity && (!location->authorize || !location->end)))
        return CAL_STORE_UNAVAILABLE;
    for (n = 0; n <= RDCH_INI_ID_MAX && id[n]; ++n)
        ;
    if (!n || n > RDCH_INI_ID_MAX)
        return CAL_STORE_UNAVAILABLE;
    s->tuple = kind == CAL_STORE_INI && n == 4 &&
               equal(id, "COM", 3) && id[3] >= '1' && id[3] <= '4';
    family = rdch_bind_parse(id, n);
    if (!s->tuple && family == RDCH_BIND_UNKNOWN)
        return CAL_STORE_UNAVAILABLE;
    s->serial = s->tuple || family == RDCH_BIND_SERIAL;
    if ((s->serial && !location->port) ||
        (kind == CAL_STORE_SERIAL && !s->serial))
        return CAL_STORE_UNAVAILABLE;
    s->api = api;
    s->kind = kind;
    s->location = *location;
    s->location.registry_root = cal_store_registry_root(kind, location->registry_root,
                                                        identity_path);
    s->held = s->active = s->token_ready = s->attempted_valid = 0;
    s->changed = 0;
    s->token = 0;
    s->id_len = n;
    for (i = 0; i <= n; ++i)
        s->binding[i] = id[i];

    if (kind == CAL_STORE_INI) {
        if (!scratch || !image || scratch == image || !location->ini_path ||
            !rdch_winfile_init(&s->file, api, location->ini_path, 0))
            return CAL_STORE_UNAVAILABLE;
        s->borrowed = rdch_winfile_ops;
        s->borrowed.open_gat = borrowed_gate;
        s->borrowed.probe_gat = borrowed_probe;
        s->borrowed.close_gat = borrowed_gate;
        rdch_storeio_init(&s->ini, &s->borrowed, &s->file,
                         scratch, RDCH_INI_MAX, image, RDCH_INI_MAX);
    } else {
        if (!s->location.registry_root)
            return CAL_STORE_UNAVAILABLE;
        /* Supply the adapter's explicit NT prefix once. The Identity path
         * itself is relative, even if its first component is named HKLM. */
        prefix = kind == CAL_STORE_HOSTED ? sizeof machine - 1 : 0;
        for (i = 0; i < prefix; ++i)
            s->key[i] = machine[i];
        for (root = 0; root < sizeof s->key - prefix &&
             s->location.registry_root[root]; ++root)
            s->key[prefix + root] = s->location.registry_root[root];
        if (!root || prefix + root + sizeof component + n > sizeof s->key)
            return CAL_STORE_UNAVAILABLE;
        root += prefix;
        for (i = 0; i < sizeof component - 1; ++i)
            s->key[root++] = component[i];
        for (i = 0; i <= n; ++i)
            s->key[root + i] = id[i];
        s->reg_path.key = s->key;
        s->reg_path.route = kind == CAL_STORE_9X ? RDCH_REG_9X :
                            kind == CAL_STORE_NT ? RDCH_REG_KERNEL :
                            kind == CAL_STORE_HOSTED ? RDCH_REG_HOSTED :
                            RDCH_REG_SERIAL;
        s->reg_path.view = kind == CAL_STORE_SERIAL && api->native64() ?
                           RDCH_REG_NATIVE64 : RDCH_REG_DEFAULT;
    }
    return CAL_STORE_OK;
}

static enum cal_store_outcome acquire(struct cal_store *s)
{
    struct rdch_reg_os os;
    enum rdch_reg_terminal reg;
    enum rdch_store_io_result io;
    struct rdch_store_probe probe;

    if (s->held)
        return CAL_STORE_OK;
    if (s->kind == CAL_STORE_INI) {
        io = rdch_winfile_ops.open_gat(&s->file);
        if (io != RDCH_IO_OK)
            return io == RDCH_IO_BUSY ? CAL_STORE_BUSY : CAL_STORE_UNAVAILABLE;
        s->held = 1;
        probe = rdch_winfile_ops.probe_gat(&s->file);
        if (!probe.sharing)
            return CAL_STORE_UNAVAILABLE;
    } else {
        if (!rdch_winreg_os(s->api, &os))
            return CAL_STORE_UNAVAILABLE;
        reg = rdch_reg_acquire(&s->reg_gate, &rdch_winreg_ops, (void *)s->api, &os);
        if (reg != RDCH_REG_CURRENT)
            return reg_result(reg);
        s->held = 1;
    }
    return CAL_STORE_OK;
}

static void end_token(struct cal_store *s)
{
    if (s->token && s->location.end)
        s->location.end(s->location.context, s->token);
    s->token = 0;
    s->token_ready = 0;
}

static enum cal_store_outcome release(struct cal_store *s)
{
    end_token(s);
    if (s->location.end_capture)
        s->location.end_capture(s->location.context);
    if (s->held) {
        if (s->kind == CAL_STORE_INI) {
            if (rdch_winfile_ops.close_gat(&s->file) != RDCH_IO_OK)
                return CAL_STORE_UNCONFIRMED;
        } else
            rdch_reg_release(&s->reg_gate);
        s->held = 0;
    }
    return CAL_STORE_OK;
}

enum cal_store_outcome cal_store_release(struct cal_store *s)
{
    enum cal_store_outcome result;

    if (s->active)
        return CAL_STORE_BUSY;
    s->active = 1;
    result = release(s);
    s->active = 0;
    return result;
}

static int get_port(struct cal_store *s, const struct rdch_ini *ini)
{
    s->port.protocol = 0;
    s->port.baud = 0;
    return !s->serial ||
        (s->location.port(s->location.context, ini, &s->port) &&
         s->port.protocol >= 1 && s->port.protocol <= RDCH_BIND_PROTOCOLS);
}

static enum cal_store_outcome ini_record(struct cal_store *s,
    const struct rdch_ini *ini, struct rdch_ini_binding *found)
{
    struct rdch_ini_binding b;
    rdch_u32 offset = 0;

    found->valid = 0;
    while (rdch_ini_next(ini, offset, &b)) {
        if (binding_match(s, &b, 1)) {
            if (!b.valid || !binding_match(s, &b, 0))
                return CAL_STORE_DAMAGED;
            *found = b;
            return CAL_STORE_OK;
        }
        offset = b.end;
    }
    return CAL_STORE_OK;
}

static void snapshot(struct cal_store *s, struct cal_store_snapshot *out,
                     const rdch_u8 *record, unsigned sealed)
{
    unsigned i;

    for (i = 0; i <= s->id_len; ++i)
        out->binding[i] = s->binding[i];
    out->port = s->port;
    out->present = record != 0;
    out->sealed = sealed;
    out->revision = record ? revision(record) : 0;
    for (i = 0; i < RDCH_CAL_BYTES; ++i)
        out->record[i] = record ? record[i] : 0;
}

static int same_snapshot(struct cal_store *s, const struct cal_store_snapshot *a,
                         const struct cal_store_snapshot *b)
{
    return same_id(s, b->binding) && a->present == b->present && a->sealed == b->sealed &&
           a->revision == b->revision && a->port.protocol == b->port.protocol &&
           a->port.baud == b->port.baud &&
           (!a->present || equal(a->record, b->record, RDCH_CAL_BYTES));
}

static int applicable(struct cal_store *s, const rdch_u8 *bytes)
{
    struct rdch_cal_record r;

    if (rdch_cal_decode(&r, bytes, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID)
        return 0;
    if (s->tuple != (unsigned)(r.mode == 4))
        return 0;
    if (!r.points && s->port.protocol && !r.verified)
        return r.protocol == s->port.protocol;
    return rdch_cal_matches_port(&r, s->port.protocol, s->port.baud);
}

static enum rdch_reg_auth identity(struct cal_store *s, rdch_u32 *rev)
{
    *rev = 0;
    return s->location.identity ?
        s->location.identity(s->location.context, s->binding, rev) :
        RDCH_REG_AUTH_OK;
}

static enum rdch_reg_auth authorize(struct cal_store *s, unsigned flag,
                                    const rdch_u8 *record)
{
    enum rdch_reg_auth auth = RDCH_REG_AUTH_OK;

    if (!applicable(s, record))
        return RDCH_REG_AUTH_DENIED;
    if (s->location.authorize)
        auth = s->location.authorize(s->location.context, flag, record, &s->token);
    if (auth != RDCH_REG_AUTH_OK)
        return auth;
    if (s->location.identity && !s->token)
        return RDCH_REG_AUTH_UNKNOWN;
    snapshot(s, &s->attempted, record, 1);
    s->attempted_valid = 1;
    return RDCH_REG_AUTH_OK;
}

static enum rdch_recover_fact auth_fact(enum rdch_reg_auth a)
{
    if (a == RDCH_REG_AUTH_OK)
        return RDCH_OK;
    return a == RDCH_REG_AUTH_DENIED ? RDCH_NO : RDCH_UNCERTAIN;
}

static struct rdch_cal_record reset_record(struct cal_store *s, int verify_baud)
{
    struct rdch_cal_record record = {0};

    record.protocol = (rdch_u16)s->port.protocol;
    record.verified = verify_baud ? s->port.baud : 0;
    record.revision = 1;
    if (s->tuple) {
        record.mode = 4;
        record.touch[1] = record.touch[3] = 65535U;
    }
    return record;
}

static enum rdch_reg_auth reg_identity(void *context,
    const struct rdch_reg_path *path, rdch_u32 *rev)
{
    (void)path;
    return identity(context, rev);
}

static enum rdch_reg_auth reg_authorize(void *context, unsigned flag,
                                       const rdch_u8 *record, rdch_u32 *token)
{
    struct cal_store *s = context;
    enum rdch_reg_auth result = authorize(s, flag, record);

    /* The core's post-write callback is also needed for offline writes. */
    *token = s->token ? s->token : 1;
    return result;
}

static unsigned reg_confirmed(void *context, rdch_u32 token)
{
    struct cal_store *s = context;

    (void)token;
    s->token_ready = 1;
    return 0;
}

static void reg_cancel(void *context, rdch_u32 token)
{
    (void)token;
    end_token(context);
}

static void reg_producer(struct cal_store *s, struct rdch_reg_request *request)
{
    request->producer.context = s;
    request->producer.identity = reg_identity;
    request->producer.authorize = reg_authorize;
    request->producer.apply = reg_confirmed;
    request->producer.cancel = reg_cancel;
}

/* The registry runner selects any valid seal for row 19. A serial backup
 * whose credential no longer matches still supplies a predecessor, but the
 * replacement must be an unverified reset. Preserve that backup as evidence. */
static enum cal_store_outcome repair_inapplicable_backup(struct cal_store *s,
    struct rdch_reg_request *request, struct rdch_reg_result *result,
    int *handled)
{
    const struct rdch_reg_ops *ops = &rdch_winreg_ops;
    void *api = (void *)s->api;
    struct rdch_cal_record reset;
    rdch_u8 bytes[RDCH_SEAL_BYTES], payload[RDCH_CAL_BYTES];
    rdch_u32 n, seen, live, next;
    enum rdch_reg_io io;

    *handled = 0;
    io = ops->read(api, &s->reg_path, RDCH_REG_BACKUP, bytes, sizeof bytes, &n);
    if (io == RDCH_REG_IO_ERROR)
        return CAL_STORE_UNAVAILABLE;
    if (io != RDCH_REG_OK || !rdch_seal_decode(payload, bytes, n, 0) ||
        applicable(s, payload))
        return CAL_STORE_OK;

    *handled = 1;
    seen = revision(payload);
    if (identity(s, &live) != RDCH_REG_AUTH_OK ||
        !rdch_revision_next(&seen, 1, live, &next))
        return CAL_STORE_UNCONFIRMED;
    reset = reset_record(s, 0);
    reset.revision = next;
    if (!rdch_cal_encode(bytes, sizeof bytes, &reset) ||
        !rdch_seal_decode(payload, bytes, sizeof bytes, 0) ||
        authorize(s, 3, payload) != RDCH_REG_AUTH_OK)
        return CAL_STORE_UNCONFIRMED;
    if (ops->set(api, &s->reg_path, RDCH_REG_CANON, bytes, sizeof bytes) != RDCH_REG_OK ||
        ops->flush(api, &s->reg_path) != RDCH_REG_OK)
        return CAL_STORE_UNCONFIRMED;
    if (rdch_reg_run(&s->reg_gate, &s->reg_path, request, result) != RDCH_REG_CURRENT ||
        !equal(payload, result->record, RDCH_CAL_BYTES))
        return CAL_STORE_UNCONFIRMED;
    s->token_ready = 1;
    return CAL_STORE_OK;
}

enum repair_mode { RECOVER_ONLY, REPAIR_BINDING, RESTORE_BACKUP };

static enum cal_store_outcome read_reg(struct cal_store *s,
    struct cal_store_snapshot *out, enum repair_mode repair)
{
    struct rdch_reg_request request = {0};
    struct rdch_reg_result result;
    enum rdch_reg_terminal status;
    struct rdch_cal_record reset;
    rdch_u8 bytes[RDCH_SEAL_BYTES], payload[RDCH_CAL_BYTES];
    rdch_u32 n;
    enum rdch_reg_io read;
    enum cal_store_outcome repaired;
    int handled;

    if (!get_port(s, 0))
        return CAL_STORE_UNCONFIRMED;
    status = rdch_reg_run(&s->reg_gate, &s->reg_path, &request, &result);
    s->changed |= result.repaired || result.wrote;
    if (repair != RECOVER_ONLY && status == RDCH_REG_DAMAGED) {
        if (repair == RESTORE_BACKUP) {
            read = rdch_winreg_ops.read((void *)s->api, &s->reg_path, RDCH_REG_BACKUP,
                                       bytes, sizeof bytes, &n);
            if (read == RDCH_REG_IO_ERROR)
                return CAL_STORE_UNAVAILABLE;
            if (read != RDCH_REG_OK || !rdch_seal_decode(payload, bytes, n, 0) ||
                !applicable(s, payload))
                return CAL_STORE_DAMAGED;
        } else if (s->serial) {
            repaired = repair_inapplicable_backup(s, &request, &result, &handled);
            if (repaired != CAL_STORE_OK)
                return repaired;
            if (handled) {
                s->changed = 1;
                snapshot(s, out, result.record, 1);
                return CAL_STORE_OK;
            }
        }
        request.repair = 1;
        reset = reset_record(s, 0);
        if (!rdch_cal_encode(payload, sizeof payload, &reset))
            return CAL_STORE_UNCONFIRMED;
        request.reset = payload;
        reg_producer(s, &request);
        status = rdch_reg_run(&s->reg_gate, &s->reg_path, &request, &result);
        s->changed |= result.repaired || result.wrote;
    }
    if (status == RDCH_REG_CURRENT) {
        read = rdch_winreg_ops.read((void *)s->api, &s->reg_path, RDCH_REG_CANON,
                                   bytes, sizeof bytes, &n);
        if (read != RDCH_REG_OK || !rdch_seal_decode(payload, bytes, n, 1) ||
            !equal(payload, result.record, RDCH_CAL_BYTES))
            return CAL_STORE_UNCONFIRMED;
        snapshot(s, out, payload, n == RDCH_SEAL_BYTES);
        if (result.repaired)
            return result.row == 19 ? CAL_STORE_RESTORED_FROM_BACKUP : CAL_STORE_OK;
    } else if (status == RDCH_REG_EMPTY)
        snapshot(s, out, 0, 0);
    return reg_result(status);
}

static enum cal_store_outcome read_ini(struct cal_store *s,
    struct cal_store_snapshot *out)
{
    struct rdch_ini ini;
    struct rdch_ini_binding found;
    enum rdch_store_io_result io;
    enum cal_store_outcome result;
    rdch_u32 n;

    io = s->borrowed.read(&s->file, RDCH_INI, s->ini.scratch, RDCH_INI_MAX, &n);
    if (io == RDCH_IO_MISSING && s->ini.observation.file[RDCH_INI] == RDCH_A)
        rdch_ini_parse(&ini, "", 0);
    else if (io != RDCH_IO_OK ||
             s->ini.observation.file[RDCH_INI] != RDCH_V ||
             (rdch_ini_parse(&ini, s->ini.scratch, n) != RDCH_INI_CANONICAL &&
              ini.result != RDCH_INI_LEGACY))
        return CAL_STORE_UNCONFIRMED;
    if (!get_port(s, &ini))
        return CAL_STORE_UNCONFIRMED;
    result = ini_record(s, &ini, &found);
    if (result == CAL_STORE_OK)
        snapshot(s, out, found.valid ? found.record : 0, found.valid && found.sealed);
    return result;
}

static const enum rdch_recover_name source_names[4] = {
    RDCH_INI, RDCH_BAK, RDCH_BAD, RDCH_RDY
};

static void collect_evidence(struct cal_store *s, struct rdch_storeio *io)
{
    struct rdch_ini ini;
    struct rdch_ini_binding b;
    enum rdch_recover_class c;
    unsigned i;
    rdch_u32 offset, rev;

    for (i = 0; i < 4; ++i) {
        c = rdch_store_repair_source(io, source_names[i], &ini);
        if (c == RDCH_U) {
            s->evidence_failed = 1;
            continue;
        }
        if (c != RDCH_V && c != RDCH_D)
            continue;
        offset = 0;
        while (rdch_ini_salvage_binding(&ini, offset, &b)) {
            offset = b.end;
            if (b.valid && binding_match(s, &b, 0)) {
                rev = revision(b.record);
                if (s->seen[i] && rev && s->seen[i] != rev)
                    s->evidence_failed = 1;
                s->seen[i] = rev;
            }
        }
    }
}

static int binding_repair_scope(struct cal_store *s, struct rdch_storeio *io)
{
    struct rdch_ini ini;
    struct rdch_ini_binding b;
    rdch_u32 offset = 0;
    int found = 0;

    if (rdch_store_repair_source(io, RDCH_INI, &ini) != RDCH_D ||
        ini.result != RDCH_INI_BINDING_DAMAGE)
        return 0;
    while (rdch_ini_salvage_binding(&ini, offset, &b)) {
        offset = b.end;
        if (!b.valid) {
            if (!binding_match(s, &b, 1))
                return 0;
            found = 1;
        }
    }
    return found;
}

static enum rdch_recover_compare repair_candidate(struct cal_store *s,
    struct rdch_storeio *io, unsigned row, unsigned candidate)
{
    struct rdch_ini ini;
    struct rdch_ini_binding b;
    struct rdch_ini_replacements set;
    struct rdch_ini_edit edit = {0};
    struct rdch_cal_record record;
    rdch_u8 seal[RDCH_SEAL_BYTES];
    rdch_u32 live, next, offset = 0;
    enum rdch_recover_class c;

    c = rdch_store_repair_source(io, row == 12 ? RDCH_BAK : RDCH_INI, &ini);
    if (c != (row == 12 ? RDCH_V : RDCH_D) ||
        !get_port(s, &ini) || s->evidence_failed)
        return RDCH_COMPARE_FAILED;
    c = rdch_store_repair_source(io, RDCH_BAK, &ini);
    if (c == RDCH_U)
        return RDCH_COMPARE_FAILED;
    s->source.verified = 0;
    s->source.selected = RDCH_NAMES;
    record = reset_record(s, 0);
    if (c == RDCH_V || c == RDCH_D) {
        while (rdch_ini_salvage_binding(&ini, offset, &b)) {
            offset = b.end;
            if (b.valid && binding_match(s, &b, 0) && applicable(s, b.record)) {
                rdch_cal_decode(&record, b.record, RDCH_CAL_BYTES, 1);
                s->source.verified = 1u << RDCH_BAK;
                s->source.selected = RDCH_BAK;
                break;
            }
        }
    }
    if (identity(s, &live) != RDCH_REG_AUTH_OK ||
        !rdch_revision_next(s->seen, 4, live, &next)) {
        s->evidence_failed = 1;
        return RDCH_COMPARE_FAILED;
    }
    record.revision = next;
    s->replacement.id.data = s->binding;
    s->replacement.id.len = s->id_len;
    s->replacement.com = s->tuple;
    s->replacement.identified = s->replacement.valid = s->replacement.sealed = 1;
    if (!rdch_cal_encode(seal, sizeof seal, &record) ||
        !rdch_seal_decode(s->replacement.record, seal, sizeof seal, 0))
        return RDCH_COMPARE_FAILED;
    if (row == 12) {
        if (s->source.selected != RDCH_BAK)
            return RDCH_COMPARE_FAILED;
        edit.binding = &s->replacement;
        return rdch_store_rebuild(io, RDCH_BAK, &edit, candidate);
    }
    set.bindings = &s->replacement;
    set.count = 1;
    set.restamp_all = 0;
    io->observation.binding_sources = &s->source;
    return rdch_store_build_repair(io, 9, candidate, 0, &set);
}

static enum rdch_recover_fact backup_coverage(struct cal_store *s,
                                             struct rdch_storeio *io)
{
    struct rdch_ini ini;
    struct rdch_ini_binding b, extra;
    enum rdch_recover_class c = rdch_store_repair_source(io, RDCH_BAK, &ini);

    if (c == RDCH_U)
        return RDCH_ERROR;
    if (c != RDCH_V || !rdch_ini_next(&ini, 0, &b) || !b.valid ||
        !binding_match(s, &b, 0) || rdch_ini_next(&ini, b.end, &extra))
        return RDCH_NO;
    if (!get_port(s, &ini))
        return RDCH_UNCERTAIN;
    return applicable(s, b.record) ? RDCH_OK : RDCH_NO;
}

static int observe(void *context, struct rdch_storeio *io,
                   const struct rdch_recover_decision *d)
{
    struct cal_store *s = context;
    struct rdch_recover_observation *o = &io->observation;

    if (d->arg == RDCH_READ_CROSS) {
        if (s->collect) {
            collect_evidence(s, io);
            s->collect = 0;
        }
        return 0;
    }
    if (d->row == 12 && s->restore && s->location.sole_ini_binding) {
        if (d->arg == RDCH_READ_INVENTORY) {
            o->inventory = RDCH_OK;
            return 1;
        }
        if (d->arg == RDCH_READ_COVERAGE) {
            o->bak_covers = backup_coverage(s, io);
            s->scope.damaged = 0;
            s->scope.affected = 1;
            s->scope.authority = o->bak_covers;
            o->bindings = &s->scope;
            o->binding_count = 1;
            return 1;
        }
    } else if (s->flag != 3)
        return 0;
    if (d->arg == RDCH_READ_AUTHORITY && d->row == 8) {
        o->binding_scope = binding_repair_scope(s, io) ? RDCH_OK : RDCH_NO;
        s->scope.damaged = s->scope.affected = 1;
        s->scope.authority = o->binding_scope;
        o->bindings = &s->scope;
        o->binding_count = 1;
        return 1;
    }
    if (d->row != 9 && (d->row != 12 || !s->restore))
        return 0;
    if (d->arg == RDCH_READ_CANDIDATE) {
        o->candidate[d->first - 1] = repair_candidate(s, io, d->row, d->first);
        return 1;
    }
    if (d->arg == RDCH_READ_AUTHORIZATION) {
        rdch_u32 live, next;

        if (identity(s, &live) != RDCH_REG_AUTH_OK ||
            !rdch_revision_next(s->seen, 4, live, &next) ||
            next != revision(s->replacement.record))
            o->authorization = RDCH_UNCERTAIN;
        else
            o->authorization = auth_fact(authorize(s, 3, s->replacement.record));
        return 1;
    }
    return 0;
}

static enum rdch_store_outcome file_confirmed(void *context, const char *bytes,
                                               rdch_u32 n)
{
    struct cal_store *s = context;

    (void)bytes;
    (void)n;
    s->token_ready = 1;
    if (s->restore)
        s->repaired = s->source.selected == RDCH_BAK;
    return RDCH_STORE_SAVED;
}

static enum rdch_store_outcome reapply(void *context, const char *bytes, rdch_u32 n)
{
    struct cal_store *s = context;
    struct rdch_ini ini;
    struct rdch_ini_binding b;
    rdch_u32 live;

    if (rdch_ini_parse(&ini, bytes, n) != RDCH_INI_CANONICAL ||
        !get_port(s, &ini) || ini_record(s, &ini, &b) != CAL_STORE_OK)
        return RDCH_STORE_UNCONFIRMED;
    if (!b.valid)
        return RDCH_STORE_CANONICAL;
    if (identity(s, &live) != RDCH_REG_AUTH_OK)
        return RDCH_STORE_UNCONFIRMED;
    if (!live || rdch_revision_compare(revision(b.record), live) == 1) {
        if (authorize(s, 4, b.record) != RDCH_REG_AUTH_OK)
            return RDCH_STORE_UNCONFIRMED;
        s->token_ready = 1;
    }
    return RDCH_STORE_CANONICAL;
}

static void init_repair(struct cal_store *s, int allow_reapply)
{
    s->repair.observe = observe;
    s->repair.apply = file_confirmed;
    s->repair.end = 0;
    s->repair.context = s;
    s->repair.reapply = allow_reapply && s->location.identity ? reapply : 0;
    s->ini.repair = &s->repair;
}

static const char *binding_key(const struct cal_store *s)
{
    /* The hosted prefix is for the registry adapter. The API takes an
     * HKLM-relative path, including any literal HKLM component. */
    return s->key + (s->kind == CAL_STORE_HOSTED ? sizeof machine - 1 : 0);
}

static enum cal_store_outcome probe_binding_key(struct cal_store *s, int *missing)
{
    void *key;
    unsigned error;
    rdch_u32 access = RDCH_WIN_QUERY | s->reg_path.view;

    *missing = 0;
    error = s->api->open_key(binding_key(s), access, &key);
    if (error != RDCH_WIN_NOT_FOUND && error != RDCH_WIN_PATH_NOT_FOUND)
        return (error || s->api->close_key(key)) ? CAL_STORE_UNAVAILABLE : CAL_STORE_OK;

    /* Only the 9x machine route can create its store root. */
    if (s->kind != CAL_STORE_9X) {
        error = s->api->open_key(s->location.registry_root, access, &key);
        if (error || s->api->close_key(key))
            return CAL_STORE_UNAVAILABLE;
    }
    *missing = 1;
    return CAL_STORE_OK;
}

static enum cal_store_outcome recover_snapshot(struct cal_store *s,
    struct cal_store_snapshot *out, enum repair_mode repair, int allow_reapply)
{
    enum cal_store_outcome result;
    int missing;

    if (s->kind != CAL_STORE_INI) {
        if (s->location.check_binding) {
            result = s->location.check_binding(s->location.context);
            if (result != CAL_STORE_OK) return result;
        }
        result = probe_binding_key(s, &missing);
        if (result != CAL_STORE_OK)
            return result;
        /* There is no key to flush at initial absence. Leave the registry
         * untouched until a Save or Reset has been authorized. */
        if (missing) {
            if (!get_port(s, 0))
                return CAL_STORE_UNCONFIRMED;
            snapshot(s, out, 0, 0);
            return CAL_STORE_OK;
        }
        return read_reg(s, out, repair);
    }
    init_repair(s, allow_reapply);
    result = file_result(rdch_store_run(&s->ini, 0, 0));
    if (s->evidence_failed)
        return CAL_STORE_UNCONFIRMED;
    if (result == CAL_STORE_OK)
        result = read_ini(s, out);
    s->changed |= s->repaired;
    if (result == CAL_STORE_OK && s->repaired)
        result = CAL_STORE_RESTORED_FROM_BACKUP;
    return result;
}

static enum cal_store_outcome start(struct cal_store *s, unsigned flag)
{
    unsigned i;

    s->active = 1;
    s->flag = flag;
    s->stale = s->repaired = s->evidence_failed = 0;
    s->restore = flag == 3;
    s->collect = flag <= 3;
    for (i = 0; i < 4; ++i)
        s->seen[i] = 0;
    return acquire(s);
}

static int confirmed(enum cal_store_outcome result)
{
    return result == CAL_STORE_OK || result == CAL_STORE_RESTORED_FROM_BACKUP;
}

static enum cal_store_outcome finish(struct cal_store *s,
    enum cal_store_outcome result, int keep)
{
    if ((!keep || !confirmed(result)) && release(s) != CAL_STORE_OK)
        result = CAL_STORE_UNCONFIRMED;
    s->active = 0;
    return result;
}

enum cal_store_outcome cal_store_snapshot(struct cal_store *s,
    struct cal_store_snapshot *out, enum cal_snapshot_mode mode)
{
    enum cal_store_outcome result;

    if (s->active || s->token_ready)
        return CAL_STORE_BUSY;
    if (!out)
        return CAL_STORE_UNAVAILABLE;
    result = start(s, 5);
    if (mode == CAL_SNAPSHOT_RECOVER && s->kind == CAL_STORE_INI && s->location.sole_ini_binding)
        s->collect = s->restore = 1;
    if (result == CAL_STORE_OK)
        result = recover_snapshot(s, out,
                                  mode == CAL_SNAPSHOT_RECOVER ? RESTORE_BACKUP : RECOVER_ONLY,
                                  mode == CAL_SNAPSHOT_RECOVER);
    return finish(s, result, mode != CAL_SNAPSHOT_RELEASE);
}

static enum rdch_recover_fact file_identity(void *context,
    const struct rdch_ini *ini, rdch_u32 *rev)
{
    struct cal_store *s = context;
    struct cal_store_snapshot current;
    struct rdch_ini_binding b;

    if (s->evidence_failed || !get_port(s, ini) ||
        ini_record(s, ini, &b) != CAL_STORE_OK)
        return RDCH_UNCERTAIN;
    snapshot(s, &current, b.valid ? b.record : 0, b.valid && b.sealed);
    if (!same_snapshot(s, &current, s->baseline)) {
        s->stale = 1;
        return RDCH_NO;
    }
    return auth_fact(identity(s, rev));
}

static enum rdch_recover_fact file_authorize(void *context, const char *bytes,
                                             rdch_u32 n)
{
    struct cal_store *s = context;
    struct rdch_ini ini;
    struct rdch_ini_binding b;

    if (rdch_ini_parse(&ini, bytes, n) != RDCH_INI_CANONICAL ||
        ini_record(s, &ini, &b) != CAL_STORE_OK || !b.valid || !b.sealed)
        return RDCH_ERROR;
    return auth_fact(authorize(s, s->flag, b.record));
}

static enum cal_store_outcome write_ini(struct cal_store *s, const rdch_u8 *seal)
{
    struct rdch_ini_binding binding = {0};
    struct rdch_ini_edit edit = {0};
    struct rdch_store_write write = {0};
    enum cal_store_outcome result;

    binding.id.data = s->binding;
    binding.id.len = s->id_len;
    binding.com = s->tuple;
    binding.identified = binding.valid = binding.sealed = 1;
    if (!rdch_seal_decode(binding.record, seal, RDCH_SEAL_BYTES, 0))
        return CAL_STORE_UNCONFIRMED;
    edit.binding = &binding;
    edit.initial_revision = s->location.initial_revision;
    edit.revision_context = s->location.context;
    write.edit = &edit;
    write.revisions = s->seen;
    write.revision_count = 4;
    write.context = s;
    write.identity = file_identity;
    write.authorize = file_authorize;
    write.apply = file_confirmed;
    init_repair(s, 0);
    result = file_result(rdch_store_run(&s->ini, 0, &write));
    return s->stale ? CAL_STORE_STALE : result;
}

static enum cal_store_outcome first_binding_write(struct cal_store *s,
    rdch_u8 *payload)
{
    struct rdch_cal_record candidate;
    struct cal_store_snapshot current;
    rdch_u8 seal[RDCH_SEAL_BYTES];
    rdch_u32 live;
    enum rdch_reg_auth auth;
    enum cal_store_outcome result;

    if (s->baseline->present)
        return CAL_STORE_STALE;
    auth = identity(s, &live);
    if (auth != RDCH_REG_AUTH_OK)
        return auth == RDCH_REG_AUTH_DENIED ? CAL_STORE_UNAVAILABLE : CAL_STORE_UNCONFIRMED;
    /* With neither a stored record nor a live revision, Reset has nothing
     * to clear. The first serial Verify is itself a Save. */
    if (s->flag == 1 && !live)
        return CAL_STORE_OK;
    if ((s->flag > 1 && !(s->flag == 2 && s->serial)) ||
        !s->location.create_binding)
        return CAL_STORE_UNAVAILABLE;
    if (rdch_cal_decode(&candidate, payload, RDCH_CAL_BYTES, 1) != RDCH_SEAL_VALID ||
        !rdch_revision_next(0, 0, live, &candidate.revision) ||
        !rdch_cal_encode(seal, sizeof seal, &candidate) ||
        !rdch_seal_decode(payload, seal, sizeof seal, 0))
        return CAL_STORE_UNCONFIRMED;
    auth = authorize(s, s->flag, payload);
    if (auth != RDCH_REG_AUTH_OK)
        return auth == RDCH_REG_AUTH_DENIED ? CAL_STORE_UNAVAILABLE : CAL_STORE_UNCONFIRMED;

    result = s->location.create_binding(s->location.context, binding_key(s));
    if (result != CAL_STORE_OK)
        return result;
    /* The new key must pass the ordinary empty-store barrier. */
    result = read_reg(s, &current, RECOVER_ONLY);
    if (result != CAL_STORE_OK)
        return result;
    if (current.present)
        return CAL_STORE_STALE;
    if (rdch_winreg_ops.set((void *)s->api, &s->reg_path, RDCH_REG_CANON,
                           seal, sizeof seal) != RDCH_REG_OK ||
        read_reg(s, &current, RECOVER_ONLY) != CAL_STORE_OK ||
        !current.sealed || !same_snapshot(s, &current, &s->attempted))
        return CAL_STORE_UNCONFIRMED;
    s->token_ready = 1;
    return CAL_STORE_OK;
}

static enum cal_store_outcome write_reg(struct cal_store *s,
                                       const rdch_u8 *seal)
{
    struct rdch_reg_request request = {0};
    struct rdch_reg_result result;
    rdch_u8 payload[RDCH_CAL_BYTES];
    enum cal_store_outcome status;
    int missing;

    if (!rdch_seal_decode(payload, seal, RDCH_SEAL_BYTES, 0))
        return CAL_STORE_UNCONFIRMED;
    status = probe_binding_key(s, &missing);
    if (status != CAL_STORE_OK)
        return status;
    if (missing)
        return first_binding_write(s, payload);
    request.command = RDCH_REG_WRITE;
    request.record = payload;
    request.baseline = s->baseline->present ? s->baseline->record : 0;
    request.flag = s->flag;
    reg_producer(s, &request);
    return reg_result(rdch_reg_run(&s->reg_gate, &s->reg_path, &request, &result));
}

static enum cal_store_outcome write_candidate(struct cal_store *s,
    struct rdch_cal_record *candidate, const struct cal_store_snapshot *baseline)
{
    enum cal_store_outcome result;
    rdch_u8 seal[RDCH_SEAL_BYTES];

    /* The store writer stamps the final revision from gated evidence. */
    candidate->revision = 1;
    if (!rdch_cal_encode(seal, sizeof seal, candidate))
        return CAL_STORE_UNCONFIRMED;
    s->baseline = baseline;
    result = s->kind == CAL_STORE_INI ? write_ini(s, seal) : write_reg(s, seal);
    s->baseline = 0;
    return result;
}

enum cal_store_outcome cal_store_migrate_offline(struct cal_store *s)
{
    struct cal_store_snapshot current;
    struct rdch_cal_record candidate;
    rdch_u8 payload[RDCH_CAL_BYTES];
    enum cal_store_outcome result;
    unsigned i;

    if (s->active || s->held || s->token_ready)
        return CAL_STORE_BUSY;
    if (s->location.identity || s->location.authorize)
        return CAL_STORE_UNAVAILABLE;

    s->attempted_valid = 0;
    result = start(s, 0);
    if (result == CAL_STORE_OK)
        result = recover_snapshot(s, &current, RECOVER_ONLY, 0);
    if (result == CAL_STORE_OK && current.present && !current.sealed) {
        for (i = 0; i < sizeof payload; ++i)
            payload[i] = current.record[i];
        /* The INI parser has validated the unversioned tuple. The record
         * decoder requires a nonzero revision even for unsealed bytes. */
        if (s->tuple && !current.revision)
            payload[60] = 1;
        if (rdch_cal_decode(&candidate, payload, sizeof payload, 1) != RDCH_SEAL_VALID)
            result = CAL_STORE_DAMAGED;
        else
            result = write_candidate(s, &candidate, &current);
    }
    return finish(s, result, 0);
}

static enum cal_store_outcome commit(struct cal_store *s, unsigned flag,
    const struct rdch_cal_record *record, const struct cal_store_snapshot *baseline)
{
    struct cal_store_snapshot current;
    struct rdch_cal_record candidate, prior;
    enum cal_store_outcome result;

    if (s->active || s->token_ready)
        return CAL_STORE_BUSY;
    if (!baseline || !same_id(s, baseline->binding))
        return cal_store_release(s) == CAL_STORE_OK ?
               CAL_STORE_STALE : CAL_STORE_UNCONFIRMED;
    s->attempted_valid = 0;
    result = start(s, flag);
    if (result == CAL_STORE_OK)
        result = recover_snapshot(s, &current, RECOVER_ONLY, 0);
    if (result == CAL_STORE_OK && !same_snapshot(s, &current, baseline))
        result = CAL_STORE_STALE;
    if (result == CAL_STORE_OK) {
        if (record)
            candidate = *record;
        else
            candidate = reset_record(s, current.present && s->serial &&
                rdch_cal_decode(&prior, current.record, RDCH_CAL_BYTES, 1) ==
                    RDCH_SEAL_VALID && prior.protocol == s->port.protocol &&
                prior.verified == s->port.baud);
        result = write_candidate(s, &candidate, baseline);
    }
    return finish(s, result, 1);
}

enum cal_store_outcome cal_store_commit(struct cal_store *s,
    const struct rdch_cal_record *record, const struct cal_store_snapshot *baseline)
{
    return record ? commit(s, 0, record, baseline) : CAL_STORE_UNAVAILABLE;
}

enum cal_store_outcome cal_store_reset(struct cal_store *s,
    const struct cal_store_snapshot *baseline)
{
    return commit(s, 1, 0, baseline);
}

enum cal_store_outcome cal_store_verify(struct cal_store *s,
    const struct rdch_cal_record *record, const struct cal_store_snapshot *baseline)
{
    return record && s->serial ? commit(s, 2, record, baseline) : CAL_STORE_UNAVAILABLE;
}

enum cal_store_outcome cal_store_repair(struct cal_store *s, const char *binding)
{
    struct cal_store_snapshot current;
    enum cal_store_outcome result;

    if (s->active || s->token_ready)
        return CAL_STORE_BUSY;
    if (!same_id(s, binding))
        return CAL_STORE_STALE;
    s->attempted_valid = 0;
    result = start(s, 3);
    if (result == CAL_STORE_OK)
        result = recover_snapshot(s, &current, REPAIR_BINDING, 1);
    return finish(s, result, 1);
}

enum cal_store_outcome cal_store_reapply(struct cal_store *s,
    const struct cal_store_snapshot *baseline)
{
    struct cal_store_snapshot current;
    enum cal_store_outcome result;

    if (s->active || s->token)
        return CAL_STORE_BUSY;
    if (!s->held || !s->location.authorize || !baseline)
        return CAL_STORE_UNAVAILABLE;
    s->attempted_valid = 0;
    result = cal_store_snapshot(s, &current, CAL_SNAPSHOT_KEEP);
    if (result != CAL_STORE_OK)
        return result;
    if (!same_snapshot(s, &current, baseline))
        return CAL_STORE_STALE;
    if (!current.present || !current.sealed ||
        authorize(s, 4, current.record) != RDCH_REG_AUTH_OK)
        return CAL_STORE_UNCONFIRMED;
    s->token_ready = 1;
    return CAL_STORE_OK;
}

static enum cal_store_readback classify_readback(struct cal_store *s,
    const struct cal_store_snapshot *baseline, int cancel_token)
{
    struct cal_store_snapshot current;
    enum cal_store_outcome result;
    enum cal_store_readback classified = CAL_STORE_AMBIGUOUS;

    if (!s->attempted_valid || s->active)
        return CAL_STORE_AMBIGUOUS;
    result = start(s, 5);
    if (cancel_token) end_token(s);
    if (result == CAL_STORE_OK)
        result = recover_snapshot(s, &current, RECOVER_ONLY, 0);
    if (result == CAL_STORE_UNAVAILABLE || result == CAL_STORE_UNCONFIRMED ||
        result == CAL_STORE_BUSY || result == CAL_STORE_TOO_LARGE)
        classified = CAL_STORE_UNREADABLE;
    else if (result == CAL_STORE_OK) {
        if (current.sealed && same_snapshot(s, &current, &s->attempted))
            classified = CAL_STORE_MATCHING;
        else if (current.sealed &&
                 rdch_revision_compare(current.revision, s->attempted.revision) == 1)
            classified = CAL_STORE_NEWER;
        else if (baseline && same_snapshot(s, &current, baseline) &&
                 (!current.revision ||
                  rdch_revision_compare(current.revision, s->attempted.revision) == -1))
            classified = CAL_STORE_OLD;
    }
    if (cancel_token) {
        if (finish(s, result, 1) == CAL_STORE_UNCONFIRMED &&
            classified != CAL_STORE_UNREADABLE)
            classified = CAL_STORE_AMBIGUOUS;
    } else {
        s->active = 0;
    }
    return classified;
}

enum cal_store_readback cal_store_classify_readback(struct cal_store *s,
    const struct cal_store_snapshot *baseline)
{
    return classify_readback(s, baseline, 1);
}

int cal_store_confirm_apply(struct cal_store *s)
{
    return s->held && classify_readback(s, 0, 0) == CAL_STORE_MATCHING &&
           applicable(s, s->attempted.record);
}
