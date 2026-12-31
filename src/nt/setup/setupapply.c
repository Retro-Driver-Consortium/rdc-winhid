/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include <limits.h>
#include "setupcore.h"

#define PROGRESS_SINGLE_FINISH 7UL
#define PROGRESS_PRE_FINISH 6UL
#define U32_MAXIMUM 0xffffffffUL
enum phase {
    BOOTSTRAP = 1, FORWARD, SCM_PENDING, WAIT_FORWARD, SELF_PENDING,
    REVERSE, WAIT_REVERSE, WAIT_FILE, FINAL, CLOSED
};
enum observation { UNTOUCHED, STARTED, VERIFIED, RESTORED, AT_ORIGINAL, WRITE_FAILED, DEFERRED, KEY_RETAINED,
                   SHELL_ABSENT, SHELL_FAILED, SHELL_PENDING, SHELL_CONFLICT, SHELL_SIMPLE,
                   /* An undo step left at the newer file: its saved copy is lost. */
                   COPY_KEPT };
enum trigger_phase { TRIGGER_NONE, TRIGGER_INTENT, TRIGGER_OWNED, TRIGGER_CONSUMED };
enum outcome { GOOD, WAITING, BAD, STOP, REBOOT, DRAIN, QUEUE_INVERSE, NOT_WRITTEN, PROMPTED };

static const struct setup_snapshot absent = { STATE_ABSENT, 0, 0, { 0 } };
static const struct setup_object identity_value = {
    OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity"
};
#define ADD_REMOVE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDCWinHID"
#define INSTALLED_SETUP "RDCHID\\SETUP.EXE"
#define UNINSTALL_ITEM "Uninstall RDC WinHID"

static void clear(void *p, unsigned length)
{
    unsigned char *b = p;
    while (length--)
        *b++ = 0;
}

static int equal_bytes(const void *a, const void *b, unsigned length)
{
    const unsigned char *left = a, *right = b;
    while (length--)
        if (*left++ != *right++)
            return 0;
    return 1;
}

static int same_text(const char *a, const char *b)
{
    if (!a || !b)
        return 0;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static int terminated(const char *s, unsigned n)
{
    while (n--)
        if (!*s++)
            return 1;
    return 0;
}

static void copy_root(char *to, const char *from)
{
    while ((*to++ = *from++) != 0)
        ;
}

static int same_object(const struct setup_object *a, const struct setup_object *b)
{
    return a->kind == b->kind && same_text(a->name, b->name) &&
           same_text(a->value, b->value);
}

static int reference_prefix(const char *name, const char *prefix)
{
    while (*prefix) {
        char a = *name++, b = *prefix++;
        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return 0;
    }
    return 1;
}

static const char *reference_key(const struct setup_object *o, unsigned long control)
{
    static const char prefix[] = "SYSTEM\\CONTROLSET";
    const char *n = o->name + sizeof(prefix) - 1;
    if ((o->kind == OBJ_VALUE || o->kind == OBJ_SUBTREE) &&
        reference_prefix(o->name, prefix) && control <= 999 &&
        n[0] == '0' + (int)(control / 100) && n[1] == '0' + (int)(control / 10 % 10) &&
        n[2] == '0' + (int)(control % 10) && n[3] == '\\' && reference_prefix(n+4, "SERVICES\\"))
        return n+4;
    return o->name;
}

static int reference_child(const char *name, const char *key)
{
    if (!reference_prefix(name, key))
        return 0;
    while (*key++)
        ++name;
    return !*name || *name == '\\';
}

static int reference_match(const struct setup_object *a, const struct setup_object *b,
                           unsigned long control)
{
    const char *left = reference_key(a, control), *right = reference_key(b, control);
    if (a->kind == OBJ_SUBTREE && (b->kind == OBJ_SUBTREE || b->kind == OBJ_VALUE) &&
        reference_child(right, left))
        return 1;
    if (b->kind == OBJ_SUBTREE && (a->kind == OBJ_VALUE || a->kind == OBJ_SUBTREE) &&
        reference_child(left, right))
        return 1;
    if ((a->kind != b->kind) &&
        !((a->kind == OBJ_START || a->kind == OBJ_SERVICE) &&
          (b->kind == OBJ_START || b->kind == OBJ_SERVICE)))
        return 0;
    return reference_prefix(left, right) && reference_prefix(right, left) &&
           reference_prefix(a->value, b->value) && reference_prefix(b->value, a->value);
}

void setup_mark_peer_references(struct setup_entry *entries, unsigned count,
                               unsigned long control, const struct setup_generation *peer)
{
    unsigned i, k;
    for (i = 0; i < peer->count; ++i) {
        const struct setup_entry *e = &peer->entries[i];
        if (!e->owners)
            continue;
        for (k = 0; k < count; ++k) {
            struct setup_entry *entry = &entries[k];
            if (!reference_match(&entry->object, &e->object, control))
                continue;
            if (!(e->flags & ENTRY_CLEANUP_CLAIM))
                entry->flags |= ENTRY_SHARED;
            else if (peer->provider.owner[0]) {
                unsigned n;
                for (n = 0; n < SETUP_RELATED_LIMIT && entry->peer_cleanup_owner[n][0]; ++n)
                    if (same_text(entry->peer_cleanup_owner[n], peer->provider.owner))
                        break;
                if (n == SETUP_RELATED_LIMIT)
                    entry->flags |= ENTRY_CLEANUP_OVERFLOW;
                else if (!entry->peer_cleanup_owner[n][0])
                    copy_root(entry->peer_cleanup_owner[n], peer->provider.owner);
            }
        }
    }
}

static int known(const struct setup_snapshot *s)
{
    return (s->presence == STATE_ABSENT && s->length == 0) ||
           (s->presence == STATE_PRESENT && s->length <= SETUP_DATA);
}

static int same(const struct setup_snapshot *a, const struct setup_snapshot *b)
{
    unsigned i;
    if (!known(a) || !known(b) || a->presence != b->presence)
        return 0;
    if (a->presence == STATE_ABSENT)
        return 1;
    if (a->type != b->type || a->length != b->length)
        return 0;
    for (i = 0; i < a->length; ++i)
        if (a->bytes[i] != b->bytes[i])
            return 0;
    return 1;
}

/* This format uses a native x86 layout. Reject a different record length or
 * version before reading fields. CRC is for accidental corruption. */
static unsigned long checksum(const void *p, unsigned length)
{
    const unsigned char *bytes = p;
    static const unsigned long nibble[16] = {
        0x00000000UL, 0x1db71064UL, 0x3b6e20c8UL, 0x26d930acUL,
        0x76dc4190UL, 0x6b6b51f4UL, 0x4db26158UL, 0x5005713cUL,
        0xedb88320UL, 0xf00f9344UL, 0xd6d6a3e8UL, 0xcb61b38cUL,
        0x9b64c2b0UL, 0x86d3d2d4UL, 0xa00ae278UL, 0xbdbdf21cUL
    };
    unsigned i;
    const unsigned first = offsetof(struct setup_header, checksum);
    unsigned long crc = U32_MAXIMUM;
    for (i = 0; i < length; ++i) {
        if (i < first || i >= first + sizeof(unsigned long))
            crc ^= bytes[i];
        crc = (crc >> 4) ^ nibble[crc & 15];
        crc = (crc >> 4) ^ nibble[crc & 15];
    }
    return crc ^ U32_MAXIMUM;
}

static int valid(unsigned long version, unsigned long length,
                 unsigned long digest, const void *p, unsigned size)
{
    return version == SETUP_GENERATION_FORMAT && length == size && digest == checksum(p, size);
}

static unsigned long plan_checksum(const struct setup_saved_plan *a)
{
    return checksum(a, offsetof(struct setup_saved_plan, steps) +
                    a->plan.count * sizeof(a->steps[0]));
}

static unsigned long generation_checksum(const struct setup_generation *g)
{
    return checksum(g, offsetof(struct setup_generation, entries) +
                    g->count * sizeof(g->entries[0]));
}

static int ok(enum setup_status s)
{
    return s == PORT_OK || s == PORT_NO_CHANGE;
}

static int persist(const struct setup_apply_port *p, enum setup_store k,
                   const void *data, unsigned len)
{
    return ok(p->write(p->context, k, data, len)) &&
           ok(p->flush(p->context, k));
}

static enum setup_store progress_slot(unsigned n)
{
    return n ? STORE_PROGRESS1 : STORE_PROGRESS0;
}

static enum setup_store header_slot(unsigned n)
{
    return n ? STORE_HEADER1 : STORE_HEADER0;
}

static enum setup_store generation_bank(unsigned n)
{
    return n ? STORE_GENERATION1 : STORE_GENERATION0;
}

static unsigned newest(unsigned long a, unsigned long b)
{
    return b > a;
}

static struct setup_result result(enum setup_exit code, enum setup_reason reason)
{
    struct setup_result r;
    clear(&r, sizeof(r));
    r.code = code;
    r.reason = reason;
    r.restart = code == EXIT_RESTART;
    return r;
}

static int key_retirement(const struct setup_step *s)
{
    return s->object.kind == OBJ_KEY && s->action == STEP_WRITE;
}

static int identity_retirement(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->retirement &&
           same_object(&s->object, &identity_value);
}

static int final_cleanup(const struct setup_step *s)
{
    return key_retirement(s) || identity_retirement(s) ||
           (s->action == STEP_PROVIDER_REGISTRATION && s->retirement);
}

static int shell_item_step(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->component == CMP_COMMON &&
           s->object.kind == OBJ_SHELL && s->object.value[0] &&
           !s->provider.owner[0] && !s->related_count;
}

/* The early-NT shell list is worked once per plan, at its first shell step.
 * On removal PORT_CONFLICT means a reported item was kept without holding
 * Setup; unestablished removal state is PORT_FAILURE or PORT_PENDING. */
static unsigned simple_shell_state(enum setup_status status)
{
    return status == PORT_OK ? SHELL_SIMPLE :
           status == PORT_NO_CHANGE ? SHELL_ABSENT :
           status == PORT_PENDING ? SHELL_PENDING :
           status == PORT_CONFLICT ? SHELL_CONFLICT : SHELL_FAILED;
}

static int first_shell_step(const struct setup_plan *a, unsigned index)
{
    unsigned i;
    for (i = 0; i < index && !shell_item_step(&a->steps[i]); ++i)
        ;
    return i == index;
}

static enum setup_reason cleanup_notice(struct setup_workspace *w, struct setup_result *r,
                           const struct setup_object *object, const char *root, const char *owner)
{
    struct setup_snapshot command;
    unsigned i;
    if (!setup_provider_removal_command(root, owner, &command))
        return REASON_RECORD;
    for (i = 0; i < r->cleanup_count; ++i)
        if (object == w->cleanup_notices[i].object && same(&command, &w->cleanup_notices[i].command))
            return REASON_NONE;
    if (r->cleanup_count == SETUP_LIMIT)
        return REASON_CAPACITY;
    if (!r->cleanup_count) {
        r->retained = object;
        r->removal_command = command;
        r->cleanup_notices = w->cleanup_notices;
    }
    w->cleanup_notices[i].object = object;
    w->cleanup_notices[i].command = command;
    ++r->cleanup_count;
    return REASON_NONE;
}

static int held_reversal(const struct setup_saved_plan *, const struct setup_progress *);

static struct setup_result report(struct setup_workspace *w, enum setup_exit code,
                                  enum setup_reason reason, const struct setup_progress *j,
                                  int reverse)
{
    struct setup_result r = result(code, reason);
    const struct setup_plan *a = &w->saved.plan;
    unsigned i;
    for (i = 0; i < sizeof(r.other_owner); ++i)
        r.other_owner[i] = a->other_owner[i];
    r.unresolved = a->blocked;
    r.targets = w->targets;
    r.target_count = a->count;
    clear(w->targets, sizeof(w->targets));
    for (i = 0; i < a->count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        struct setup_target_result *t = &w->targets[i];
        unsigned state = j ? j->observed[i] : UNTOUCHED;
        t->step_id = s->id;
        /* The summary names the item, which a resumed run cannot infer from the step. */
        if (shell_item_step(s))
            t->shell_item = &s->object;
        t->blocked_id = t->member_id = 0;
        t->component = s->component;
        t->reason = REASON_NONE;
        if (state == RESTORED || (!reverse && (state == VERIFIED || state == SHELL_SIMPLE))) {
            t->status = PORT_OK;
            if (s->action != STEP_RESTART)
                ++r.verified;
        } else if (state == SHELL_SIMPLE) {
            /* A reverse has not yet reached the shell list, so its items remain. */
            t->status = PORT_PENDING;
            t->reason = reason;
            r.unresolved |= t->component;
        } else if (state >= SHELL_FAILED && state <= SHELL_CONFLICT) {
            t->status = state == SHELL_PENDING ? PORT_PENDING :
                        state == SHELL_CONFLICT ? PORT_CONFLICT : PORT_FAILURE;
            t->reason = state == SHELL_CONFLICT ? REASON_OWNER : REASON_UNQUALIFIED;
            r.unresolved |= t->component;
        } else if (state == SHELL_ABSENT) {
            t->status = PORT_NO_CHANGE;
        } else if (state == KEY_RETAINED || state == COPY_KEPT) {
            t->status = PORT_CONFLICT;
            t->reason = REASON_RECOVERY;
            r.unresolved |= t->component;
        } else if (state == AT_ORIGINAL || (reverse && state == UNTOUCHED)) {
            t->status = PORT_NO_CHANGE;
        } else {
            t->status = state == WRITE_FAILED ? PORT_FAILURE :
                        state == UNTOUCHED ? PORT_NO_CHANGE : PORT_PENDING;
            t->reason = state == UNTOUCHED && j ? REASON_NONE : reason;
            r.unresolved |= t->component;
        }
    }
    if (j && j->inflight && code == EXIT_PENDING &&
        w->saved.steps[j->inflight - 1].action == STEP_STOP_AGENT)
        r.agent_held = j->observed[w->saved.steps[j->inflight - 1].after] == DEFERRED ? 2 : 1;
    for (i = 0; i < a->blocked_count; ++i) {
        const struct setup_blocked_target *b = &a->blocked_targets[i];
        struct setup_target_result *t = &w->targets[r.target_count++];
        t->step_id = 0;
        t->member_id = 0;
        t->blocked_id = i + 1;
        t->component = b->component;
        t->status = b->pending ? PORT_PENDING : PORT_CONFLICT;
        t->reason = b->reason;
    }
    if (j && j->member_step) {
        const struct setup_step *s = &w->saved.steps[j->member_step - 1];
        for (i = 0; i < s->related_count; ++i) {
            struct setup_target_result *t;
            if (!j->member_status[i])
                continue;
            t = &w->targets[r.target_count++];
            t->step_id = s->id;
            t->member_id = i + 1;
            t->blocked_id = 0;
            t->component = s->component;
            t->status = (enum setup_status)j->member_status[i];
            t->reason = t->status == PORT_PENDING ? REASON_PENDING : REASON_RECOVERY;
            r.unresolved |= t->component;
        }
    }
    if (j) {
        for (i = 0; i <= a->count; ++i) {
            const struct setup_step *s = i == a->count ? &w->saved.bootstrap : &w->saved.steps[i];
            unsigned mask = i == a->count ? j->bootstrap_residuals : j->key_residuals[i];
            unsigned k;
            for (k = 0; k < s->related_count; ++k) {
                struct setup_target_result *t;
                if (!(mask & (1U << k)))
                    continue;
                t = &w->targets[r.target_count++];
                t->step_id = s->id;
                t->member_id = k + 1;
                t->blocked_id = 0;
                t->component = s->component;
                t->status = PORT_CONFLICT;
                t->reason = REASON_RECOVERY;
                r.unresolved |= t->component;
            }
        }
    }
    return r;
}

static struct setup_result recovery_result(struct setup_workspace *w,
                                           const struct setup_progress *j, int restart)
{
    struct setup_result r = report(w, EXIT_FAILED, REASON_RECOVERY, j, 1);
    r.restart = restart;
    if (restart && j->boundary) {
        struct setup_target_result *t = &w->targets[j->boundary - 1];
        t->status = PORT_PENDING;
        t->reason = REASON_RECOVERY;
        r.unresolved |= t->component;
    }
    return r;
}

static struct setup_result reverse_pending(struct setup_workspace *w,
                                           const struct setup_progress *j)
{
    struct setup_result r = recovery_result(w, j, 0);
    r.code = EXIT_PENDING;
    r.reason = REASON_PENDING;
    r.recover_own = w->saved.plan.provider.owner[0] != 0;
    return r;
}

static struct setup_result restart_result(struct setup_workspace *w, const struct setup_progress *j)
{
    struct setup_result r = report(w, w->saved.plan.blocked ? EXIT_PENDING : EXIT_RESTART,
                                   REASON_PENDING, j, 0);
    r.restart = 1;
    return r;
}

static struct setup_result pending_restart_result(struct setup_workspace *w,
                                                  const struct setup_progress *j)
{
    struct setup_result r = report(w, EXIT_PENDING, REASON_PENDING, j, 0);
    r.restart = 1;
    return r;
}

static enum setup_reason admit(const struct setup_apply_port *p, struct setup_workspace *w)
{
    struct setup_system *s = &w->facts;
    unsigned long boot, control;
    clear(s, sizeof(*s));
    if (p->facts(p->context, s) != PORT_OK ||
        p->targets->restart.boot(p->targets->context, &boot, &control) != PORT_OK)
        return REASON_EVIDENCE;
    if (boot != s->boot || control != s->control_set)
        s->previous_control_set = 0;
    s->boot = boot;
    s->control_set = control;
    if (s->provider) {
        const struct setup_provider_row *row;
        enum setup_reason reason = setup_provider_row(s, &row);
        if (reason != REASON_NONE && reason != REASON_UNQUALIFIED)
            return reason;
    } else if (s->family != SETUP_NT34 || s->os < OS_NT31 || s->os > OS_NT40 ||
               s->arch != ARCH_X86)
        return REASON_FAMILY;
    if (!s->native_view)
        return REASON_FAMILY;
    if (!s->administrator || s->virtualized ||
        (s->provider && s->os_major >= 6 && !s->elevated))
        return REASON_ACCESS;
    if (!s->root || !*s->root || !terminated(s->root, SETUP_ROOT) || !s->control_set)
        return REASON_EVIDENCE;
    return REASON_NONE;
}

static int valid_object(const struct setup_object *o)
{
    return o->kind >= OBJ_VALUE && o->kind <= OBJ_KEY && *o->name &&
           terminated(o->name, SETUP_NAME) && terminated(o->value, sizeof(o->value));
}

static int valid_trigger(const struct setup_progress *j)
{
    if (!terminated(j->trigger.name, SETUP_NAME) ||
        !terminated(j->trigger.value, sizeof(j->trigger.value)))
        return 0;
    if (j->trigger_phase == TRIGGER_NONE)
        return j->trigger_value.presence == STATE_ABSENT && known(&j->trigger_value);
    return j->trigger_phase <= TRIGGER_CONSUMED && valid_object(&j->trigger) &&
           (j->trigger.kind == OBJ_SHELL || j->trigger.kind == OBJ_VALUE) &&
           j->trigger_value.presence == STATE_PRESENT && known(&j->trigger_value);
}

static int valid_plan(const struct setup_plan *a)
{
    unsigned i;
    if (a->count > a->capacity || a->count > SETUP_LIMIT ||
        a->blocked_count > SETUP_LIMIT || (a->count && !a->steps) ||
        !a->root || !*a->root || !terminated(a->root, SETUP_ROOT) ||
        !terminated(a->other_owner, sizeof(a->other_owner)))
        return 0;
    for (i = 0; i < a->blocked_count; ++i)
        if (!valid_object(&a->blocked_targets[i].object) ||
            a->blocked_targets[i].reason <= REASON_NONE ||
            (a->blocked_targets[i].reason > REASON_LOADED &&
             a->blocked_targets[i].reason != REASON_OLD_PLATFORM_INPUT &&
             a->blocked_targets[i].reason != REASON_HOST_ORDER))
            return 0;
    return 1;
}

static int secondary_valid(enum setup_verify forward, enum setup_verify reverse,
                           const struct setup_object *function, enum setup_verify first,
                           enum setup_verify last)
{
    return (forward == VERIFY_OBJECT && reverse == VERIFY_OBJECT) ||
           (function->kind == OBJ_DEVICE && valid_object(function) && function->name[0] &&
            (forward == VERIFY_OBJECT || (forward >= first && forward <= last)) &&
            (reverse == VERIFY_OBJECT || (reverse >= first && reverse <= last)));
}

static int valid_step(const struct setup_step *s, unsigned i)
{
    unsigned k, l;
    if (s->id != i + 1 || s->after != i || s->related_count > SETUP_EFFECT_LIMIT(s->object.kind) ||
        !known(&s->shipped_default) ||
        (s->refresh_default &&
         (s->action != STEP_INVENTORY || !s->owners_after ||
          s->shipped_default.presence != STATE_PRESENT)))
        return 0;
    if (s->action == STEP_RESTART)
        return s->verify >= VERIFY_BOOT && s->verify <= VERIFY_STOCK_INPUT &&
               s->inverse_verify >= VERIFY_BOOT && s->inverse_verify <= VERIFY_STOCK_INPUT &&
               s->inverse_after <= i && !s->related_count && !s->final_deferred &&
               secondary_valid(s->i2c_verify, s->inverse_i2c_verify, &s->i2c_input,
                               VERIFY_RDC_I2C, VERIFY_I2C_STOOD_DOWN) &&
               secondary_valid(s->smb_verify, s->inverse_smb_verify, &s->smb_input,
                               VERIFY_RDC_SMB, VERIFY_RELEASED_SMB) &&
               secondary_valid(s->serial_verify, VERIFY_OBJECT, &s->serial_input,
                               VERIFY_RDC_SERIAL, VERIFY_RELEASED_SERIAL) &&
               secondary_valid(VERIFY_OBJECT, s->inverse_serial_verify, &s->serial_inverse,
                               VERIFY_RDC_SERIAL, VERIFY_RELEASED_SERIAL);
    if (!valid_object(&s->object) || !known(&s->expected) || !known(&s->intended) ||
        !known(&s->inverse) || !known(&s->first_original) ||
        (s->final_deferred && s->action != STEP_DEFER_FILE))
        return 0;
    if (s->action == STEP_STOP_AGENT)
        return s->object.kind == OBJ_PROCESS && !s->related_count &&
               s->intended.presence == STATE_ABSENT && same(&s->inverse, &s->expected) &&
               s->first_original.presence == STATE_PRESENT &&
               (s->expected.presence == STATE_ABSENT || same(&s->expected, &s->first_original));
    if (!same(&s->expected, &s->inverse))
        return 0;
    for (k = 0; k < s->related_count; ++k) {
        const struct setup_effect *e = &s->related[k];
        if (!valid_object(&e->object) || same_object(&e->object, &s->object) ||
            (e->object.kind == OBJ_KEY && s->object.kind != OBJ_VALUE) ||
            !same(&e->expected, &e->inverse) || !known(&e->intended) ||
            (e->track && !known(&e->first_original)))
            return 0;
        for (l = 0; l < k; ++l)
            if (same_object(&e->object, &s->related[l].object))
                return 0;
    }
    if (s->action == STEP_PROVIDER_REGISTRATION)
        return s->provider.owner[0] && s->related_count == 3 &&
               same(&s->expected, &absent) && same(&s->intended, &absent);
    if (s->action == STEP_DEFER_FILE) {
        const struct setup_effect *q = &s->related[0];
        return s->object.kind == OBJ_FILE && s->related_count == 1 &&
               q->object.kind == OBJ_DEFERRED && !q->track &&
               q->expected.presence == STATE_ABSENT &&
               (same(&q->intended, &s->intended) ?
                q->intended.presence == STATE_PRESENT :
                (s->intended.presence == STATE_ABSENT &&
                 q->intended.presence == STATE_PRESENT &&
                 q->intended.type == SETUP_DELETE && !q->intended.length));
    }
    if (key_retirement(s))
        return s->retirement && !s->ownership && !s->related_count &&
               !s->object.value[0] && (s->entry_flags & ENTRY_EFFECT) &&
               s->expected.presence == STATE_PRESENT && s->expected.type == SETUP_KEY_CREATION &&
               s->expected.length == 24 && same(&s->first_original, &absent) &&
               same(&s->intended, &absent) &&
               (!s->owners_after || s->owners_after == CMP_COMMON);
    if (identity_retirement(s))
        return !s->ownership && !s->related_count && !s->owners_after &&
               s->expected.presence == STATE_PRESENT && s->expected.type == SETUP_DWORD &&
               s->expected.length == 4 && same(&s->first_original, &absent) &&
               same(&s->intended, &absent);
    return (s->object.kind <= OBJ_SHELL ||
            (s->provider.owner[0] &&
             (s->object.kind == OBJ_PACKAGE || s->object.kind == OBJ_DEVICE)) ||
            (s->object.kind == OBJ_KEY && s->action == STEP_INVENTORY)) &&
           (s->object.kind != OBJ_VALUE || setup_key_effects_valid(s)) &&
           (s->action == STEP_WRITE ||
            (s->action == STEP_INVENTORY && !s->related_count && same(&s->expected, &s->intended)));
}

static int valid_arrays(const struct setup_plan *a)
{
    unsigned i;
    if (!valid_plan(a))
        return 0;
    for (i = 0; i < a->count; ++i)
        if (!valid_step(&a->steps[i], i) ||
            (a->steps[i].final_deferred && i + 1 != a->count))
            return 0;
    return 1;
}

static int owns_control_set(const struct setup_system *s, unsigned long control)
{
    return control && (control == s->control_set || control == s->previous_control_set);
}

static int valid_oem_name(const char *name)
{
    unsigned i;
    if (!terminated(name, SETUP_OEM_NAME) ||
        name[0] != 'O' || name[1] != 'E' || name[2] != 'M' ||
        name[3] < '0' || name[3] > '9')
        return 0;
    for (i = 4; name[i] >= '0' && name[i] <= '9'; ++i)
        ;
    return (i == 4 || name[3] != '0') && same_text(name + i, ".INF");
}

static int valid_generation(const struct setup_apply_port *p, struct setup_workspace *w,
                            struct setup_generation *g, const struct setup_header *h,
                            const char *peer)
{
    const struct setup_provider_row *row;
    unsigned i, k;
    unsigned bits;
    enum setup_status read;
    row = NULL;
    if (!peer || *peer) {
        enum setup_reason reason = setup_provider_row(&w->facts, &row);
        if ((peer && !row) ||
            (reason != REASON_NONE && reason != REASON_UNQUALIFIED))
            return 0;
    }
    g->version = SETUP_GENERATION_FORMAT;
    read = p->read(p->context, generation_bank(h->bank), g, sizeof(*g));
    if (g->version != SETUP_GENERATION_FORMAT)
        return read == PORT_OK && g->length == sizeof(*g) && g->count <= SETUP_LIMIT &&
               g->checksum == generation_checksum(g) ? -1 : 0;
    if (!(read == PORT_OK && g->length == sizeof(*g) &&
           g->count <= SETUP_LIMIT && g->checksum == generation_checksum(g) &&
           g->checksum == h->digest && g->generation == h->generation &&
           terminated(g->root, SETUP_ROOT) &&
           same_text(g->root, w->facts.root) &&
           g->identity && g->removal_marker <= 1 &&
           (g->removal_marker ? !g->count && !g->components && !g->handback_verified :
                                g->identity == w->facts.identity) &&
           owns_control_set(&w->facts, g->control_set) &&
           (!peer || setup_provider_binding_valid(&g->provider, peer)) &&
           setup_provider_bound(&w->facts, row, &g->provider) &&
           (!g->provider.owner[0] || (g->provider_manifest && g->provider_source &&
            (!peer || (g->provider_manifest == w->facts.provider->identity &&
                       g->provider_source == w->facts.provider->source))))))
        return 0;
    bits = g->provider.owner[0] ? g->provider.offered :
           (CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL | SETUP_HOSTED_COMPONENTS);
    if (g->components & ~bits)
        return 0;
    for (i = 0; i < g->count; ++i) {
        const struct setup_entry *e = &g->entries[i];
        if (!valid_object(&e->object) || !known(&e->live) || !known(&e->installed) ||
            !known(&e->original) || !known(&e->old_default) || !e->owners ||
            (e->owners & ~(bits | CMP_COMMON)) ||
            (!g->provider.owner[0] && e->claim_components) ||
            ((e->flags & ENTRY_SHELL_INTENT) &&
             (e->object.kind != OBJ_SHELL || !e->object.value[0] || e->owners != CMP_COMMON ||
              g->provider.owner[0])) ||
            (g->provider.owner[0] && e->object.kind == OBJ_PACKAGE &&
             e->installed.presence == STATE_PRESENT ? !valid_oem_name(e->oem_name) : e->oem_name[0]) ||
            (g->provider.owner[0] &&
             !setup_provider_entry_valid(&g->provider, row, g->root, g->control_set,
                                         g->components, e)))
            return 0;
        for (k = 0; k < i; ++k)
            if (same_object(&e->object, &g->entries[k].object))
                return 0;
    }
    return 1;
}

static struct setup_snapshot identity_snapshot(unsigned long);
static int valid_calibration(const struct setup_calibration *c)
{
    const unsigned scope = CMP_HIDI | CMP_SERIAL | CMP_HOSTED;
    if (!c->stage)
        return !(c->generation || c->scope || c->outcome || c->last_attempt ||
                 c->permit || c->restart_boundary || c->ordinary_first_use);
    if (!c->generation || !c->scope || (c->scope & ~scope) ||
        c->stage > 5 || c->outcome > 7 || c->ordinary_first_use > 1)
        return 0;
    if ((c->stage == 3 && !c->last_attempt) ||
        (c->permit && (c->stage != 3 || c->permit != c->last_attempt)) ||
        c->outcome == 5 || (c->outcome == 7 && !c->ordinary_first_use))
        return 0;
    if (c->stage < 4 && (c->outcome || c->ordinary_first_use || c->restart_boundary))
        return 0;
    if (c->stage == 4 && (c->outcome != 4 || !c->restart_boundary || c->ordinary_first_use))
        return 0;
    return !c->restart_boundary || c->outcome == 4;
}

static unsigned finish_producers(unsigned long scope)
{
    unsigned count = 0;
    while (scope) {
        scope &= scope - 1;
        ++count;
    }
    return count;
}

static int valid_finish_list(const struct setup_progress *q)
{
    unsigned i, occupied = q->calibration.stage != 0;
    unsigned long generation = q->calibration.generation, scope = q->calibration.scope;
    const struct setup_calibration *previous = &q->calibration;
    if (!valid_calibration(previous) || !valid_calibration(&q->reservation) ||
        (q->reservation.stage && (q->reservation.stage != 1 || q->phase == CLOSED)) ||
        (q->calibration_consumed & ~(CMP_HIDI | CMP_SERIAL | CMP_HOSTED)))
        return 0;
    for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i) {
        const struct setup_calibration *next = &q->calibration_waiting[i];
        if (!valid_calibration(next) || (next->stage &&
            (next->stage != 1 || generation > next->generation || !previous->stage ||
             (generation == next->generation && (scope & next->scope)))))
            return 0;
        if (next->stage) {
            scope = (generation == next->generation ? scope : 0) | next->scope;
            generation = next->generation;
            ++occupied;
        }
        previous = next;
    }
    return !q->reservation.stage ||
           (q->reservation.generation > generation &&
            occupied + finish_producers(q->reservation.scope) <= SETUP_CALIBRATION_LIMIT);
}

static enum setup_status read_progress(const struct setup_apply_port *p, enum setup_store slot,
                                       struct setup_progress *q)
{
    enum setup_status read;
    const unsigned prefix = offsetof(struct setup_progress, retirement_armed);
    const unsigned retirement_fields = offsetof(struct setup_progress, forward_boot) - prefix;
    const unsigned member_growth = SETUP_INF_RELATED_LIMIT - SETUP_RELATED_LIMIT;
    const unsigned core_fields = retirement_fields + member_growth;
    unsigned length, i;
    unsigned long version;
    unsigned char *bytes = (unsigned char *)q;

    q->version = SETUP_PROGRESS_FORMAT;
    q->length = 0;
    read = p->read(p->context, slot, q, sizeof(*q));
    if (read != PORT_OK && read != PORT_CONFLICT)
        return read;
    if (read == PORT_OK && q->version == SETUP_PROGRESS_FORMAT) {
        if (q->length != sizeof(*q) || q->checksum != checksum(q, sizeof(*q)))
            return PORT_CONFLICT;
        return valid_finish_list(q) ? PORT_OK : PORT_CONFLICT;
    }

    /* The pre-calibration cores have no finish list. Validate each
     * exact wire size and checksum before expanding older checkpoints. */
    if (q->version == SETUP_PROGRESS_FORMAT)
        length = offsetof(struct setup_progress, calibration);
    else if (q->version == 8)
        length = offsetof(struct setup_progress, calibration) - member_growth;
    else if (q->version == PROGRESS_PRE_FINISH)
        length = offsetof(struct setup_progress, calibration) - core_fields;
    else if (q->version == PROGRESS_SINGLE_FINISH)
        length = offsetof(struct setup_progress, calibration_waiting) - core_fields;
    else
        return PORT_FAILURE;
    if (read == PORT_OK)
        return PORT_FAILURE;
    version = q->version;
    clear(q, sizeof(*q));
    read = p->read(p->context, slot, q, length);
    if (read == PORT_FAILURE)
        return read;
    if (read != PORT_OK || q->version != version || q->length != length ||
        q->checksum != checksum(q, length))
        return PORT_CONFLICT;
    if (version == PROGRESS_PRE_FINISH || version == PROGRESS_SINGLE_FINISH) {
        const unsigned member_end = offsetof(struct setup_progress, calibration) - core_fields;
        /* The historical prefix predates independent retirement and the
         * expanded INF member vector. Move the finish tail past both. */
        for (i = length; i > member_end; --i)
            bytes[i - 1 + core_fields] = bytes[i - 1];
        for (i = member_end; i > prefix; --i)
            bytes[i - 1 + retirement_fields] = bytes[i - 1];
        clear(bytes + member_end + retirement_fields, member_growth);
        q->retirement_armed = 0;
        q->scm_cancel = 0;
    }
    return valid_finish_list(q) ? PORT_OK : PORT_CONFLICT;
}

/* Every retired effect must be in the base generation, and every base
 * effect must be retired except registration kept for a cleanup claim. */
static int uninstall_membership(const struct setup_plan *plan,
                                const struct setup_generation *base)
{
    unsigned char seen[SETUP_LIMIT] = { 0 };
    unsigned i, j, k;
    int claim = 0;
    if (!plan->provider.owner[0] || plan->request.operation != SETUP_UNINSTALL)
        return 1;
    if (plan->request.previous != base->components ||
        (base->generation && (base->provider_manifest != plan->manifest ||
                             base->provider_source != plan->source)))
        return 0;
    for (i = 0; i < plan->count; ++i) {
        const struct setup_step *s = &plan->steps[i];
        int registration = s->action == STEP_PROVIDER_REGISTRATION;
        if (s->action == STEP_RESTART)
            continue;
        claim |= (s->entry_flags & ENTRY_CLEANUP_CLAIM) != 0;
        for (j = registration ? 1U : 0U; j <= s->related_count; ++j) {
            const struct setup_object *object = j ? &s->related[j-1].object : &s->object;
            const struct setup_snapshot *original = j ? &s->related[j-1].first_original :
                                                       &s->first_original;
            unsigned owners = registration ? CMP_COMMON : s->component;
            for (k = 0; k < base->count; ++k)
                if (same_object(object, &base->entries[k].object))
                    break;
            if (k == base->count || seen[k] || base->entries[k].owners != owners ||
                !same(original, &base->entries[k].original))
                return 0;
            seen[k] = 1;
        }
    }
    for (k = 0; k < base->count; ++k)
        if (seen[k] != !(claim && base->entries[k].owners == CMP_COMMON))
            return 0;
    return 1;
}

static enum setup_status read_plan(const struct setup_apply_port *p, struct setup_saved_plan *plan)
{
    enum setup_status read;
    plan->version = SETUP_PLAN_FORMAT;
    read = p->read(p->context, STORE_PLAN, plan, sizeof(*plan));
    return (read == PORT_OK || read == PORT_CONFLICT) && plan->version != SETUP_PLAN_FORMAT ?
           PORT_FAILURE : read;
}

static enum setup_reason load(const struct setup_apply_port *p, struct setup_workspace *w,
                              const char *peer)
{
    unsigned i, journal_present = 0, headers_present = 0;
    unsigned long failed = w->facts.previous_control_set;
    enum setup_status plan_read = PORT_NO_CHANGE;
    struct setup_progress *j;
    struct setup_plan *plan = &w->load_plan;
    struct setup_object expected_identity;
    struct setup_snapshot bootstrap_value;
    struct setup_saved_plan *a = &w->saved;
    clear(&w->inventory, sizeof(w->inventory));
    w->prepared_bootstrap = 0;
    w->facts.previous_control_set = 0;
    for (i = 0; i < 2; ++i) {
        struct setup_progress *q = &w->progress[i];
        enum setup_status read = read_progress(p, progress_slot(i), q);
        if (read == PORT_FAILURE)
            return REASON_RECORD;
        journal_present |= (read != PORT_NO_CHANGE) << i;
        if (read != PORT_OK || q->phase < BOOTSTRAP || q->phase > CLOSED || !q->sequence)
            clear(q, sizeof(*q));
    }
    w->active = newest(w->progress[0].sequence, w->progress[1].sequence);
    j = &w->progress[w->active];
    /* A Failed value can survive an ordinary reboot. Bind it to the
     * journal before using it to read a generation from that set. */
    if (j->sequence && failed && failed <= 999 && failed != w->facts.control_set) {
        plan_read = read_plan(p, a);
        if (plan_read == PORT_OK && a->length == sizeof(*a) &&
            a->plan.count <= SETUP_LIMIT && a->checksum == plan_checksum(a) &&
            a->checksum == j->plan_checksum && a->plan.control_set == failed &&
            w->facts.boot != a->plan.boot)
            w->facts.previous_control_set = failed;
    }
    for (i = 0; i < 2; ++i) {
        struct setup_header *h = &w->headers[i];
        enum setup_status read;
        int generation = 0;
        h->version = SETUP_GENERATION_FORMAT;
        read = p->read(p->context, header_slot(i), h, sizeof(*h));
        if (read == PORT_FAILURE ||
            (read == PORT_OK && h->version != SETUP_GENERATION_FORMAT &&
             h->length == sizeof(*h) && h->checksum == checksum(h, sizeof(*h))))
            return REASON_RECORD;
        headers_present |= read != PORT_NO_CHANGE;
        if (read == PORT_OK && valid(h->version, h->length, h->checksum, h, sizeof(*h)) &&
            h->bank <= 1 && h->sequence)
            generation = valid_generation(p, w, &w->candidate, h, peer);
        if (generation < 0)
            return REASON_RECORD;
        if (!generation)
            clear(h, sizeof(*h));
        else if (!w->inventory.generation || h->sequence > w->headers[0].sequence)
            w->inventory = w->candidate;
    }
    w->facts.handback_verified = w->inventory.handback_verified;
    w->published = newest(w->headers[0].sequence, w->headers[1].sequence);
    if (!j->sequence) {
        /* A virgin journal writes slot 1 first. Both slots must carry
         * a valid intent before any mutation can have occurred. */
        if ((journal_present && (journal_present != 2 || headers_present ||
                                w->facts.record_present)) ||
            (headers_present && !w->inventory.generation))
            return REASON_RECORD;
        if (!journal_present && !headers_present && !w->facts.identity &&
            !w->facts.record_present) {
            enum setup_status read = read_plan(p, a);
            if (read == PORT_FAILURE)
                return REASON_RECORD;
            if (read == PORT_OK) {
                if (!a->new_identity || a->serial || a->plan.generation)
                    return REASON_RECORD;
                /* Give a fully staged preparation a display stamp. No
                 * target can have changed before a checkpoint was flushed. */
                w->prepared_bootstrap = 1;
                j->phase = BOOTSTRAP;
                j->sequence = 1;
                j->plan_checksum = a->checksum;
                j->checksum = a->checksum;
                j->boot = a->plan.boot;
                j->trigger_value = absent;
            }
        }
        if (!w->prepared_bootstrap) {
            clear(a, sizeof(*a));
            return REASON_NONE;
        }
    }
    if (plan_read == PORT_NO_CHANGE)
        plan_read = read_plan(p, a);
    if (j->phase == CLOSED) {
        if (plan_read == PORT_FAILURE)
            return REASON_RECORD;
        /* An unreferenced preparation can be left after a cut before
         * the first checkpoint. It owns no target effects. */
        if (plan_read != PORT_OK || a->checksum != j->plan_checksum ||
            (!w->facts.identity && !j->cursor && !j->reverse_end && !j->inflight)) {
            clear(a, sizeof(*a));
            return headers_present && !w->inventory.generation ? REASON_RECORD : REASON_NONE;
        }
    }
    if (plan_read != PORT_OK ||
        a->version != SETUP_PLAN_FORMAT || a->length != sizeof(*a) ||
        a->plan.count > SETUP_LIMIT || a->checksum != plan_checksum(a) ||
        a->checksum != j->plan_checksum || a->plan.steps || a->plan.root ||
        !a->transaction || a->transaction != a->plan.generation + 1 ||
        j->sequence <= a->serial ||
        j->cursor > a->plan.count || !valid_trigger(j) ||
        j->forward_start > a->plan.count ||
        j->boundary > a->plan.count || j->inflight > a->plan.count ||
        j->reverse_end > a->plan.count || j->queued_inverse > a->plan.count ||
        (j->inflight && (j->inflight != j->cursor + 1 ||
                         (j->phase != FORWARD && j->phase != SCM_PENDING))) ||
        ((j->phase == FORWARD || j->phase == WAIT_FORWARD || j->phase == SCM_PENDING) &&
         j->forward_start > j->cursor) ||
        ((j->phase == WAIT_FORWARD || j->phase == WAIT_REVERSE) &&
         (!j->boundary || a->steps[j->boundary - 1].action != STEP_RESTART)) ||
        (j->phase == WAIT_FORWARD && j->boundary != j->cursor + 1) ||
        (j->phase == WAIT_REVERSE &&
         (j->cursor >= j->reverse_end ||
          a->steps[j->boundary - 1].inverse_after != j->cursor + 1)) ||
        (j->phase == WAIT_FILE && !j->queued_inverse) ||
        (j->queued_inverse &&
         ((j->phase != WAIT_FILE && j->phase != REVERSE) || !j->cursor ||
          j->queued_inverse != j->cursor || j->inflight || j->forward_only ||
          a->steps[j->cursor - 1].action != STEP_DEFER_FILE ||
          (j->boundary && (j->boundary <= j->cursor ||
           a->steps[j->boundary - 1].action != STEP_RESTART ||
           a->steps[j->boundary - 1].inverse_after != j->cursor)))) ||
        j->forward_only > 1 || j->retirement_armed > 1 || j->scm_cancel > 1 ||
        (j->retirement_armed && j->phase != FINAL && j->phase != CLOSED) ||
        (j->scm_cancel && (j->phase != SCM_PENDING || !a->plan.provider.owner[0]) &&
         !held_reversal(a, j)) ||
        !terminated(a->root, SETUP_ROOT) || !same_text(a->root, w->facts.root) ||
        !owns_control_set(&w->facts, a->plan.control_set) ||
        (w->facts.identity != (a->new_identity ? a->new_identity : a->plan.identity) &&
         !((j->phase == BOOTSTRAP || (j->phase == CLOSED && j->bootstrap_undo)) &&
           a->new_identity && !w->facts.identity) &&
         !(!w->facts.identity && (j->phase == FINAL || j->phase == CLOSED) &&
           w->inventory.generation == a->transaction &&
           w->inventory.identity == a->plan.identity &&
           w->inventory.removal_marker && j->cursor == a->plan.count)) ||
        (j->phase == BOOTSTRAP && (!a->new_identity || j->cursor || j->inflight)) ||
        (j->phase == SCM_PENDING &&
         (j->inflight != j->cursor + 1 || j->inflight > a->plan.count ||
          a->steps[j->cursor].object.kind != OBJ_SERVICE ||
          a->steps[j->cursor].intended.presence != STATE_ABSENT)) ||
        (j->phase == SELF_PENDING &&
         (!j->cursor || !a->steps[j->cursor - 1].final_deferred)) ||
        (w->inventory.generation != a->plan.generation &&
         ((j->phase != FINAL && j->phase != CLOSED) ||
          w->inventory.generation != a->transaction)) ||
        (headers_present && !w->inventory.generation &&
         j->phase != FINAL && j->phase != REVERSE && j->phase != WAIT_REVERSE))
        return REASON_RECORD;
    bootstrap_value = identity_snapshot(a->new_identity);
    if (a->bootstrap.related_count > SETUP_RELATED_LIMIT ||
        (!a->new_identity && a->bootstrap.related_count) ||
        (a->new_identity &&
         (!valid_object(&a->bootstrap.object) ||
          !terminated(a->plan.provider.owner, sizeof(a->plan.provider.owner)) ||
          !setup_record_identity(a->plan.provider.owner, &expected_identity) ||
          !same_object(&a->bootstrap.object, &expected_identity) ||
          !same(&a->bootstrap.intended, &bootstrap_value) ||
          !setup_key_effects_valid(&a->bootstrap))))
        return REASON_RECORD;
    *plan = a->plan;
    plan->steps = a->steps;
    plan->root = a->root;
    if (!valid_arrays(plan) ||
        !setup_provider_plan_record_valid(&w->facts, plan) ||
        (peer && (!setup_provider_binding_valid(&plan->provider, peer) ||
         (*peer && (plan->manifest != w->facts.provider->identity ||
                    plan->source != w->facts.provider->source)))) ||
        (plan->provider.owner[0] && j->trigger_phase != TRIGGER_NONE))
        return REASON_RECORD;
    if (plan->provider.owner[0] && plan->request.operation == SETUP_UNINSTALL) {
        const struct setup_generation *base = &w->inventory;
        if (w->inventory.generation == a->transaction) {
            struct setup_header previous = w->headers[w->published];
            previous.bank = 1 - previous.bank;
            previous.generation = plan->generation;
            previous.digest = a->base_digest;
            if (valid_generation(p, w, &w->candidate, &previous, NULL) != 1)
                return REASON_RECORD;
            base = &w->candidate;
        }
        if (base->checksum != a->base_digest || !uninstall_membership(plan, base))
            return REASON_RECORD;
    }
    for (i = 0; i < plan->count; ++i)
        if (j->observed[i] > COPY_KEPT ||
            (j->observed[i] >= SHELL_ABSENT && j->observed[i] != COPY_KEPT &&
             !shell_item_step(&plan->steps[i])) ||
            (j->observed[i] == COPY_KEPT && plan->steps[i].object.kind != OBJ_FILE) ||
            (j->observed[i] == KEY_RETAINED &&
             (!key_retirement(&plan->steps[i]) || (j->phase != FINAL && j->phase != CLOSED))) ||
            j->forward_booted[i] > 1 ||
            j->key_residuals[i] >= (1U << plan->steps[i].related_count) ||
            (j->key_residuals[i] && plan->steps[i].object.kind != OBJ_VALUE) ||
            ((j->forward_booted[i] || j->forward_boot[i]) &&
             plan->steps[i].action != STEP_RESTART))
            return REASON_RECORD;
    if (j->bootstrap_undo > 1 ||
        (j->bootstrap_undo && (!a->new_identity ||
         (j->phase != BOOTSTRAP && j->phase != CLOSED))) ||
        j->bootstrap_residuals >= (1U << a->bootstrap.related_count) ||
        j->member_step > plan->count)
        return REASON_RECORD;
    for (i = 0; i < SETUP_INF_RELATED_LIMIT; ++i)
        if (j->member_status[i] &&
            (!j->member_step || i >= plan->steps[j->member_step - 1].related_count ||
             j->member_status[i] < PORT_PENDING || j->member_status[i] > PORT_FAILURE))
            return REASON_RECORD;
    return REASON_NONE;
}

static int checkpoint(const struct setup_apply_port *p, struct setup_workspace *w,
                      struct setup_progress *j)
{
    unsigned n = 1 - w->active;
    unsigned long previous = w->progress[w->active].sequence;
    if (previous >= U32_MAXIMUM)
        return 0;
    j->version = SETUP_PROGRESS_FORMAT;
    j->length = sizeof(*j);
    j->plan_checksum = w->saved.checksum;
    j->sequence = previous + 1;
    j->checksum = checksum(j, sizeof(*j));
    if (!persist(p, progress_slot(n), j, sizeof(*j)))
        return 0;
    if ((j->calibration.stage || j->reservation.stage ||
         w->progress[w->active].calibration.stage ||
         w->progress[w->active].reservation.stage) &&
        (p->read(p->context, progress_slot(n), &w->progress[n], sizeof(*j)) != PORT_OK ||
         !equal_bytes(&w->progress[n], j, sizeof(*j))))
        return 0;
    w->progress[n] = *j;
    w->active = n;
    return 1;
}

/* A stop journaled as started or unconfirmed in this boot may already have
 * posted its close, to this process or to one that has since been replaced.
 * No later evidence can be tied to that process instance, so the hold lasts
 * until Windows restarts, across pending retries, replacement and reversal. */
static int stop_held(const struct setup_workspace *w, const struct setup_plan *a,
                     const struct setup_progress *j)
{
    const struct setup_step *s;
    if (!j->inflight || j->inflight > a->count)
        return 0;
    s = &a->steps[j->inflight - 1];
    return s->action == STEP_STOP_AGENT && j->boot == w->facts.boot &&
           (j->observed[s->after] == STARTED || j->observed[s->after] == DEFERRED);
}

/* A reversal requested while a status program stop is held keeps its
 * request in the journal until the restart lets it proceed. The journal is
 * read through this before its step fields are validated. */
static int held_reversal(const struct setup_saved_plan *a, const struct setup_progress *j)
{
    const struct setup_step *s;
    if (j->phase != FORWARD || j->forward_only || !j->inflight || j->inflight > a->plan.count)
        return 0;
    s = &a->steps[j->inflight - 1];
    return s->action == STEP_STOP_AGENT && s->after < SETUP_LIMIT &&
           (j->observed[s->after] == STARTED || j->observed[s->after] == DEFERRED);
}

static int intent(const struct setup_apply_port *p, struct setup_workspace *w,
                  struct setup_progress *j)
{
    /* Keep an intent in either selectable slot before exposing its effect. */
    return checkpoint(p, w, j) && checkpoint(p, w, j);
}

struct target_port {
    setup_read read;
    setup_write write;
    setup_checked_write write_checked;
    setup_flush flush, namespace_flush;
};

static struct target_port target(const struct setup_ports *p, enum setup_kind k)
{
    struct target_port t;
    clear(&t, sizeof(t));
    switch (k) {
    case OBJ_VALUE:
    case OBJ_SUBTREE:
    case OBJ_KEY:
        t.read = p->registry.read;
        t.write = p->registry.write;
        t.write_checked = p->registry.write_checked;
        t.flush = p->registry.flush;
        break;
    case OBJ_FILE:
        t.read = p->files.inspect;
        t.write = p->files.replace;
        t.write_checked = p->files.replace_checked;
        t.flush = p->files.flush_file;
        t.namespace_flush = p->files.flush_namespace;
        break;
    case OBJ_DEFERRED:
        t.read = p->files.read_deferred;
        t.write = p->files.write_deferred;
        t.flush = p->files.flush_deferred;
        break;
    case OBJ_SERVICE:
    case OBJ_START:
        t.read = p->services.configuration;
        t.write = p->services.configure;
        t.flush = p->services.flush_hive;
        break;
    case OBJ_PACKAGE:
        t.read = p->inf.inspect;
        t.write = p->inf.publish;
        t.flush = p->inf.flush;
        break;
    case OBJ_DEVICE:
        t.read = p->inf.binding;
        t.write = p->inf.bind;
        t.flush = p->inf.flush;
        break;
    case OBJ_SHELL:
        t.read = p->shell.read;
        t.write = p->shell.write;
        t.flush = p->shell.flush;
        break;
    default:
        break;
    }
    return t;
}

static enum setup_status read_target(const struct setup_apply_port *p,
                                     const struct setup_object *o,
                                     struct setup_snapshot *s)
{
    struct target_port t = target(p->targets, o->kind);
    return t.read ? t.read(p->targets->context, o, s) : PORT_FAILURE;
}

static int flush_target(const struct setup_apply_port *p, const struct setup_object *o)
{
    struct target_port t = target(p->targets, o->kind);
    return t.flush && (o->kind != OBJ_FILE || t.namespace_flush) &&
           ok(t.flush(p->targets->context, o)) &&
           (!t.namespace_flush || ok(t.namespace_flush(p->targets->context, o)));
}

static int durable_same(const struct setup_apply_port *p, const struct setup_object *o,
                        const struct setup_snapshot *expected)
{
    struct setup_snapshot got;
    return flush_target(p, o) && read_target(p, o, &got) == PORT_OK && same(&got, expected);
}

static enum outcome replace(const struct setup_apply_port *p, const struct setup_object *o,
                            const struct setup_snapshot *s, const struct setup_snapshot *before)
{
    struct target_port t = target(p->targets, o->kind);
    struct setup_snapshot got;
    enum setup_status written, read;
    if ((!t.write && !t.write_checked) || !t.read || !t.flush ||
        (o->kind == OBJ_FILE && !t.namespace_flush) ||
        (o->kind == OBJ_FILE && before->presence == STATE_PRESENT &&
         s->presence == STATE_ABSENT && !flush_target(p, o)))
        return STOP;
    read = t.read(p->targets->context, o, &got);
    if (read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK || !same(&got, before))
        return NOT_WRITTEN;
    written = t.write_checked ? t.write_checked(p->targets->context, o, s, before) :
              t.write(p->targets->context, o, s);
    /* The file port holds a write before it changes anything, or after the
     * unlink of a target whose name another opener still keeps. The proof
     * and the stage are flushed by then; the unlink may not be. They account
     * for the old image, the empty name and the new image alike, so a flush
     * error must not turn the hold into a failure. A pending shell item
     * waits the same way. */
    if (written == PORT_PENDING && (o->kind == OBJ_FILE || o->kind == OBJ_SHELL))
        return WAITING;
    if (!flush_target(p, o))
        return STOP;
    read = t.read(p->targets->context, o, &got);
    if (written == PORT_PROMPT)
        return PROMPTED;
    if (written == PORT_PENDING || read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK)
        return STOP;
    if (!ok(written) || read != PORT_OK || !same(&got, s))
        return BAD;
    return GOOD;
}

static int image_ok(const struct setup_apply_port *p, const struct setup_object *o,
                    const struct setup_snapshot *s)
{
    return known(s) && ok(p->image(p->context, o, s));
}

static struct setup_snapshot identity_snapshot(unsigned long n)
{
    struct setup_snapshot s = absent;
    unsigned i;
    s.presence = STATE_PRESENT;
    s.type = SETUP_DWORD;
    s.length = 4;
    for (i = 0; i < 4; ++i)
        s.bytes[i] = (unsigned char)(n >> (8 * i));
    return s;
}

static int value_keys(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->object.kind == OBJ_VALUE && s->related_count;
}

static enum outcome create_keys(const struct setup_apply_port *p,
                                const struct setup_step *s, int resume)
{
    unsigned i;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        enum outcome result;
        if (resume && durable_same(p, &e->object, &e->intended))
            continue;
        result = replace(p, &e->object, &e->intended, &e->expected);
        if (result != GOOD)
            return result == NOT_WRITTEN ? BAD : result;
    }
    return GOOD;
}

static enum outcome identity(const struct setup_apply_port *p, struct setup_workspace *w)
{
    const struct setup_step *s = &w->saved.bootstrap;
    struct setup_snapshot now, wanted = identity_snapshot(w->saved.new_identity);
    unsigned i;
    if (read_target(p, &s->object, &now) != PORT_OK)
        return STOP;
    if (same(&now, &wanted)) {
        for (i = 0; i < s->related_count; ++i)
            if (!durable_same(p, &s->related[i].object, &s->related[i].intended))
                return STOP;
        return durable_same(p, &s->object, &wanted) ? GOOD : STOP;
    }
    if (!same(&now, &absent) || create_keys(p, s, 1) != GOOD)
        return STOP;
    return replace(p, &s->object, &wanted, &absent);
}

static enum outcome remove_created_key(const struct setup_apply_port *p,
                                       const struct setup_object *object,
                                       const struct setup_snapshot *tag)
{
    const struct setup_registry_port *reg = &p->targets->registry;
    struct setup_snapshot now;
    enum setup_status status;
    if (!reg->remove_key)
        return STOP;
    status = reg->remove_key(p->targets->context, object, tag);
    if (status == PORT_CONFLICT) {
        if (object->kind == OBJ_KEY && same_text(object->name, SETUP_HIDI_KEY)) {
            if (read_target(p, object, &now) != PORT_OK)
                return STOP;
            if (same(&now, tag)) {
                /* This receipt survives both generation retirement and rollback. */
                if (!flush_target(p, object) ||
                    !persist(p, STORE_HIDI_ROOT, tag, sizeof(*tag)) ||
                    p->read(p->context, STORE_HIDI_ROOT, &now, sizeof(now)) != PORT_OK ||
                    !same(&now, tag))
                    return STOP;
            }
        }
        return BAD;
    }
    if (!ok(status) || !flush_target(p, object) || read_target(p, object, &now) != PORT_OK)
        return STOP;
    return same(&now, &absent) ? GOOD : BAD;
}

static enum outcome undo_partial_keys(const struct setup_apply_port *p,
                                       const struct setup_step *s, unsigned char *residual)
{
    struct setup_snapshot now;
    unsigned i;
    int original_path = 1;
    *residual = 0;
    if (!p->targets->registry.remove_key)
        return STOP;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        if (read_target(p, &e->object, &now) != PORT_OK ||
            (!same(&now, &absent) && !same(&now, &e->intended)))
            original_path = 0;
    }
    if (original_path) {
        if (read_target(p, &s->object, &now) != PORT_OK)
            return STOP;
        if (same(&now, &s->intended)) {
            if (replace(p, &s->object, &s->inverse, &now) != GOOD)
                return STOP;
        } else if (!flush_target(p, &s->object)) {
            return STOP;
        }
    }
    for (i = s->related_count; i; --i) {
        const struct setup_effect *e = &s->related[i - 1];
        enum outcome effect = remove_created_key(p, &e->object, &e->intended);
        if (effect == STOP)
            return STOP;
        if (effect == BAD)
            *residual |= (unsigned char)(1U << (i - 1));
    }
    return GOOD;
}

static int qualify_set(const struct setup_apply_port *, const struct setup_step *, int);

static int trigger_qualified(const struct setup_apply_port *p,
                             const struct setup_progress *j, int remove)
{
    struct setup_step step;
    if (j->trigger.kind != OBJ_SHELL)
        return 1;
    clear(&step, sizeof(step));
    step.action = STEP_WRITE;
    step.component = CMP_COMMON;
    step.object = j->trigger;
    step.expected = step.inverse = step.first_original = absent;
    step.intended = j->trigger_value;
    return qualify_set(p, &step, remove);
}

static enum outcome trigger_state(const struct setup_apply_port *p, struct setup_workspace *w,
                                  struct setup_progress *j, int remove)
{
    struct setup_snapshot now;
    enum outcome effect;
    if (j->trigger_phase == TRIGGER_NONE || j->trigger_phase == TRIGGER_CONSUMED)
        return GOOD;
    if (read_target(p, &j->trigger, &now) != PORT_OK || !known(&now))
        return STOP;
    if (remove) {
        if (same(&now, &j->trigger_value)) {
            if (!trigger_qualified(p, j, 1))
                return STOP;
            effect = replace(p, &j->trigger, &absent, &j->trigger_value);
            if (effect != GOOD)
                return effect;
        } else if (same(&now, &absent) && !durable_same(p, &j->trigger, &absent))
            return STOP;
        j->trigger_phase = TRIGGER_CONSUMED;
    } else if (same(&now, &j->trigger_value)) {
        if (!durable_same(p, &j->trigger, &now))
            return STOP;
        j->trigger_phase = TRIGGER_OWNED;
    } else if (!same(&now, &absent) || j->trigger_phase == TRIGGER_OWNED) {
        j->trigger_phase = TRIGGER_CONSUMED;
    } else {
        if (!trigger_qualified(p, j, 0))
            return STOP;
        effect = replace(p, &j->trigger, &j->trigger_value, &absent);
        if (effect != GOOD)
            return effect;
        j->trigger_phase = TRIGGER_OWNED;
    }
    return intent(p, w, j) ? GOOD : STOP;
}

static enum outcome prepare_trigger(const struct setup_apply_port *p, struct setup_workspace *w,
                                     struct setup_progress *j, int requested)
{
    struct setup_snapshot now;
    enum setup_status s = PORT_NO_CHANGE;
    clear(&j->trigger, sizeof(j->trigger));
    j->trigger_value = absent;
    j->trigger_phase = TRIGGER_NONE;
    if (requested && p->trigger && !w->saved.plan.provider.owner[0])
        s = p->trigger(p->context, w->saved.checksum,
                       w->saved.plan.request.operation, &j->trigger, &j->trigger_value);
    if (!ok(s))
        return STOP;
    if (s == PORT_OK) {
        j->trigger_phase = TRIGGER_INTENT;
        if (!valid_trigger(j) ||
            read_target(p, &j->trigger, &now) != PORT_OK || !known(&now))
            return STOP;
        if (!same(&now, &absent))
            j->trigger_phase = TRIGGER_CONSUMED;
    } else {
        j->trigger_value = absent;
    }
    if (!intent(p, w, j))
        return STOP;
    return trigger_state(p, w, j, 0);
}

static enum outcome arm(const struct setup_apply_port *p, struct setup_workspace *w,
                        struct setup_progress *j, unsigned phase, unsigned boundary,
                        enum setup_mode mode)
{
    j->phase = phase;
    j->boot = w->facts.boot;
    j->boundary = boundary;
    if (phase == WAIT_FORWARD)
        j->forward_boot[boundary - 1] = j->boot;
    return prepare_trigger(p, w, j, mode == SETUP_INTERACTIVE || p->trigger_unattended);
}

/* A logon in the boot that asked for the restart uses the continuation up:
 * NT 4.0 deletes its RunOnce value before it runs it. The restart is still to
 * come, so there is another one. */
static int rearm(const struct setup_apply_port *p, struct setup_workspace *w,
                 struct setup_progress *j, enum setup_mode mode)
{
    return (mode != SETUP_INTERACTIVE && !p->trigger_unattended) ||
           (j->trigger_phase != TRIGGER_NONE && j->trigger_phase != TRIGGER_CONSUMED) ||
           prepare_trigger(p, w, j, 1) == GOOD;
}

static int legacy_set(const struct setup_step *s)
{
    return s->action == STEP_WRITE &&
           (s->object.kind == OBJ_SERVICE || s->object.kind == OBJ_START ||
            s->object.kind == OBJ_SHELL || s->object.kind == OBJ_SUBTREE ||
            s->object.kind == OBJ_PACKAGE || s->object.kind == OBJ_DEVICE);
}

/* Called with the writer lock held. A registration child is checked
 * separately at its write boundary, using its original declared index. */
static enum setup_reason provider_effect_row(const struct setup_system *fresh,
    const struct setup_provider_row **row, int inverse)
{
    enum setup_reason reason = setup_provider_row(fresh, row);
    if (reason == REASON_UNQUALIFIED && inverse && *row && (*row)->qualified)
        return REASON_NONE;
    return reason == REASON_UNQUALIFIED ? reason :
           reason != REASON_NONE || !*row ? REASON_RECORD : REASON_NONE;
}

enum setup_reason setup_provider_guard_child(const struct setup_apply_port *p,
    const struct setup_step *s, unsigned child, int inverse)
{
    struct setup_system fresh;
    const struct setup_provider_row *r;
    enum setup_reason reason;
    clear(&fresh, sizeof(fresh));
    if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)
        return REASON_EVIDENCE;
    reason = provider_effect_row(&fresh, &r, inverse);
    if (reason != REASON_NONE)
        return reason;
    if (!fresh.provider_registration || child >= s->related_count ||
        !setup_provider_bound(&fresh, r, &s->provider) ||
        s->provider_manifest != fresh.provider->identity)
        return REASON_RECORD;
    return setup_provider_reason(fresh.provider->checks->guard_child(
        fresh.provider, r, &fresh, s, child, inverse), 1);
}

static enum setup_reason provider_guard_reason(const struct setup_apply_port *p,
                                              const struct setup_step *s, int inverse)
{
    struct setup_system fresh;
    const struct setup_provider_row *r;
    enum setup_reason reason;
    clear(&fresh, sizeof(fresh));
    if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)
        return REASON_EVIDENCE;
    reason = provider_effect_row(&fresh, &r, inverse);
    if (reason != REASON_NONE)
        return reason;
    if (!setup_provider_bound(&fresh, r, &s->provider) ||
        fresh.provider->identity != s->provider_manifest ||
        (s->action == STEP_PROVIDER_REGISTRATION ?
         !fresh.provider_registration : !setup_provider_step_valid(r, s, s->provider_operation)))
        return REASON_RECORD;
    if (s->action == STEP_PROVIDER_REGISTRATION && s->retirement &&
        !fresh.provider_retirement_ready)
        return REASON_UNQUALIFIED;
    if (s->action == STEP_WRITE || s->action == STEP_INVENTORY) {
        unsigned i;
        int forward = !inverse && s->provider_operation != SETUP_UNINSTALL;
        for (i = 0; i < r->object_count; ++i)
            if (same_object(&r->objects[i].primary.object, &s->object))
                break;
        if (i == r->object_count ||
            (forward && !setup_provider_selector_match(&fresh, &r->objects[i])) ||
            (!inverse && !setup_provider_images_match(&fresh, s)) ||
            !setup_provider_predicates_match(&fresh, &r->objects[i], !forward))
            return REASON_EVIDENCE;
    }
    if (s->action == STEP_WRITE) {
        unsigned i;
        for (i = 0; i < fresh.entry_count; ++i) {
            const struct setup_entry *e = &fresh.entries[i];
            unsigned k;
            if (!(e->flags & ENTRY_SHARED))
                continue;
            if (same_object(&e->object, &s->object))
                return REASON_OWNER;
            for (k = 0; k < s->related_count; ++k)
                if (same_object(&e->object, &s->related[k].object) &&
                    !same(&s->related[k].expected, &s->related[k].intended))
                    return REASON_OWNER;
        }
    }
    return setup_provider_reason(fresh.provider->checks->guard(
        fresh.provider, r, &fresh, s, inverse), 1);
}

static enum setup_status compare_members(const struct setup_apply_port *p,
                                         const struct setup_step *s, setup_list list)
{
    struct setup_entry e;
    unsigned i, k, seen = 0;
    enum setup_status status;
    if (!list)
        return PORT_CONFLICT;
    for (i = 0; i <= s->related_count; ++i) {
        status = list(p->targets->context, &s->object, i, &e);
        if (status == PORT_NO_CHANGE)
            return i == s->related_count ? PORT_OK : PORT_CONFLICT;
        if (status != PORT_OK)
            return status;
        if (!valid_object(&e.object))
            return PORT_CONFLICT;
        for (k = 0; k < s->related_count; ++k)
            if (same_object(&e.object, &s->related[k].object))
                break;
        if (k == s->related_count || (seen & (1U << k)))
            return PORT_CONFLICT;
        seen |= 1U << k;
    }
    return PORT_CONFLICT;
}

static int inf_members_changed(const struct setup_apply_port *p, const struct setup_step *s)
{
    return s->action == STEP_WRITE &&
           (s->object.kind == OBJ_PACKAGE || s->object.kind == OBJ_DEVICE) &&
           compare_members(p, s, p->targets->inf.enumerate) != PORT_OK;
}

static enum setup_status qualify_status(const struct setup_apply_port *p,
                                        const struct setup_step *s, int inverse,
                                        enum setup_reason *denied)
{
    setup_list list = NULL;
    enum setup_status status;
    if (s->provider.owner[0]) {
        enum setup_reason reason = provider_guard_reason(p, s, inverse);
        if (denied && reason != REASON_NONE)
            *denied = reason;
        status = reason == REASON_NONE ? PORT_OK :
                 reason == REASON_OWNER ? PORT_CONFLICT : PORT_FAILURE;
    } else
        status = p->guard(p->context, s, inverse);
    if (!ok(status))
        return status;
    if (value_keys(s)) {
        if (!setup_key_effects_valid(s) || !p->targets->registry.remove_key || !p->qualify_set)
            return PORT_CONFLICT;
        return p->qualify_set(p->context, s, inverse);
    }
    if (s->action == STEP_PROVIDER_REGISTRATION)
        return PORT_OK;
    if (!legacy_set(s))
        return !s->related_count || s->action == STEP_DEFER_FILE ? PORT_OK : PORT_CONFLICT;
    if (!p->qualify_set || (s->related_count && !p->undo_partial))
        return PORT_CONFLICT;
    status = p->qualify_set(p->context, s, inverse);
    if (!ok(status))
        return status;
    if (s->object.kind == OBJ_SERVICE || s->object.kind == OBJ_START)
        list = p->targets->services.affected;
    else if (s->object.kind == OBJ_SHELL)
        list = p->targets->shell.affected;
    else if (s->object.kind == OBJ_PACKAGE || s->object.kind == OBJ_DEVICE)
        list = p->targets->inf.enumerate;
    else
        return PORT_OK;
    return compare_members(p, s, list);
}

static int qualify_set(const struct setup_apply_port *p, const struct setup_step *s, int inverse)
{
    return qualify_status(p, s, inverse, NULL) == PORT_OK;
}

static enum outcome service_live(const struct setup_apply_port *p, const struct setup_step *s,
                                 const struct setup_snapshot *expected)
{
    struct setup_snapshot live;
    enum setup_status status;
    if (s->object.kind != OBJ_SERVICE && s->object.kind != OBJ_START)
        return GOOD;
    if (!p->targets->services.live)
        return STOP;
    status = p->targets->services.live(p->targets->context, &s->object, &live);
    if (status == PORT_PENDING)
        return WAITING;
    if (status != PORT_OK || !known(&live))
        return STOP;
    if (s->object.kind == OBJ_SERVICE && expected->presence == STATE_ABSENT &&
        live.presence != STATE_ABSENT)
        return WAITING;
    return GOOD;
}

static enum outcome check_related(const struct setup_apply_port *p, const struct setup_step *s, int flush,
                         int inverse, unsigned char *details)
{
    unsigned i;
    enum outcome outcome = GOOD;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        struct setup_snapshot now;
        int durable = !flush || flush_target(p, &e->object);
        enum setup_status read = read_target(p, &e->object, &now);
        enum setup_status status = PORT_OK;
        if (!durable || (read != PORT_OK && read != PORT_PENDING)) {
            outcome = STOP;
            status = PORT_FAILURE;
        } else if (read == PORT_PENDING) {
            if (outcome != STOP)
                outcome = WAITING;
            status = PORT_PENDING;
        } else if (!same(&now, inverse ? &e->inverse : flush ? &e->intended : &e->expected)) {
            if (outcome == GOOD)
                outcome = BAD;
            status = PORT_CONFLICT;
        }
        if (status == PORT_OK && flush &&
            (e->object.kind == OBJ_SERVICE || e->object.kind == OBJ_START)) {
            const struct setup_snapshot *want = inverse ? &e->inverse : &e->intended;
            read = p->targets->services.live ?
                   p->targets->services.live(p->targets->context, &e->object, &now) :
                   PORT_FAILURE;
            if (read == PORT_PENDING ||
                (read == PORT_OK && known(&now) && want->presence == STATE_ABSENT &&
                 now.presence != STATE_ABSENT)) {
                if (outcome != STOP)
                    outcome = WAITING;
                status = PORT_PENDING;
            } else if (read != PORT_OK || !known(&now)) {
                outcome = STOP;
                status = PORT_FAILURE;
            }
        }
        if (details)
            details[i] = (unsigned char)status;
    }
    return outcome;
}

static enum outcome precheck(const struct setup_apply_port *p, const struct setup_step *s,
                              enum setup_reason *denied)
{
    struct setup_snapshot now;
    enum setup_status read = qualify_status(p, s, 0, denied);
    if (read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK)
        return read == PORT_CONFLICT ? NOT_WRITTEN : STOP;
    if (s->action == STEP_STOP_AGENT)
        return p->targets->agent_state ? GOOD : NOT_WRITTEN;
    if (s->action == STEP_PROVIDER_REGISTRATION) {
        enum outcome related = check_related(p, s, 0, 0, NULL);
        return related == BAD ? NOT_WRITTEN : related;
    }
    read = read_target(p, &s->object, &now);
    if (read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK)
        return STOP;
    {
        enum outcome related = check_related(p, s, 0, 0, NULL);
        if (related == STOP || related == WAITING)
            return related;
        if (!same(&now, &s->expected) || related != GOOD)
            return NOT_WRITTEN;
    }
    return service_live(p, s, &s->expected);
}

static int images_ok(const struct setup_apply_port *p, const struct setup_step *s,
                     const struct setup_system *source)
{
    unsigned i;
    if (s->action == STEP_RESTART || s->action == STEP_STOP_AGENT)
        return 1;
    if ((source && !setup_provider_images_match(source, s)) ||
        !image_ok(p, &s->object, &s->first_original) ||
        !image_ok(p, &s->object, &s->inverse) ||
        !image_ok(p, &s->object, &s->intended))
        return 0;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        if (!image_ok(p, &e->object, &e->inverse) ||
            !image_ok(p, &e->object, &e->intended) ||
            (e->track && !image_ok(p, &e->object, &e->first_original)))
            return 0;
    }
    return 1;
}

static enum outcome finish_value_keys(const struct setup_apply_port *p, const struct setup_step *s)
{
    struct setup_step pending = *s;
    struct setup_snapshot now;
    unsigned i;
    pending.related_count = 0;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        if (read_target(p, &e->object, &now) != PORT_OK)
            return STOP;
        if (same(&now, &e->expected))
            pending.related[pending.related_count++] = *e;
        else if (!same(&now, &e->intended))
            return STOP;
    }
    if (!qualify_set(p, &pending, 0) || !images_ok(p, s, NULL) ||
        read_target(p, &s->object, &now) != PORT_OK)
        return STOP;
    if (same(&now, &s->intended))
        return !pending.related_count && durable_same(p, &s->object, &now) &&
               check_related(p, s, 1, 0, NULL) == GOOD ? GOOD : STOP;
    if (!same(&now, &s->expected) || create_keys(p, &pending, 0) != GOOD ||
        replace(p, &s->object, &s->intended, &now) != GOOD)
        return STOP;
    return check_related(p, s, 1, 0, NULL);
}

static enum outcome registration_write(const struct setup_apply_port *p,
                                      const struct setup_step *s, int inverse,
                                      enum setup_reason *denied)
{
    unsigned i;
    int reverse_order = inverse != s->retirement;
    for (i = 0; i < s->related_count; ++i) {
        unsigned k = reverse_order ? s->related_count - 1 - i : i;
        const struct setup_effect *child = &s->related[k];
        const struct setup_snapshot *before = inverse ? &child->intended : &child->expected;
        const struct setup_snapshot *after = inverse ? &child->inverse : &child->intended;
        struct setup_snapshot live;
        if (read_target(p, &child->object, &live) != PORT_OK)
            return STOP;
        if (same(&live, after)) {
            if (!durable_same(p, &child->object, after))
                return STOP;
            continue;
        }
        if (!same(&live, before))
            return inverse ? STOP : BAD;
        {
            enum setup_reason reason = setup_provider_guard_child(p, s, k, inverse);
            if (reason != REASON_NONE) {
                if (denied)
                    *denied = reason;
                return inverse ? STOP : BAD;
            }
        }
        {
            enum outcome effect = replace(p, &child->object, after, before);
            if (effect == PROMPTED)
                return PROMPTED;
            if (effect != GOOD)
                return inverse ? STOP : BAD;
        }
    }
    return GOOD;
}

/* The completed prefix describes the live side before either mutation.
 * When reversing, later steps have already been undone. */
static const struct setup_snapshot *recorded_target(const struct setup_workspace *w,
                                                    const struct setup_object *object,
                                                    unsigned limit)
{
    unsigned i;
    for (i = limit; i; --i)
        if (same_object(&w->saved.steps[i - 1].object, object))
            return &w->saved.steps[i - 1].intended;
    /* A file that an undo keeps is in effect on both sides of every
     * boundary: its step has one image for the change and the undo. */
    for (i = limit; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        if (s->action == STEP_WRITE && s->object.kind == OBJ_FILE &&
            s->intended.presence == STATE_PRESENT && same(&s->inverse, &s->intended) &&
            same_object(&s->object, object))
            return &s->intended;
    }
    for (i = 0; i < w->inventory.count; ++i)
        if (same_object(&w->inventory.entries[i].object, object))
            return &w->inventory.entries[i].installed;
    return NULL;
}

static int service_root(const struct setup_object *object, struct setup_object *root)
{
    static const char prefix[] = "Services\\";
    const char *name = object->name;
    unsigned length = sizeof(prefix) - 1, i;

    clear(root, sizeof(*root));
    root->kind = OBJ_KEY;
    if (object->kind == OBJ_VALUE || object->kind == OBJ_KEY || object->kind == OBJ_SUBTREE) {
        if (reference_prefix(name, "HKLM\\"))
            name += sizeof("HKLM\\") - 1;
        if (reference_prefix(name, "SYSTEM\\CurrentControlSet\\"))
            name += sizeof("SYSTEM\\CurrentControlSet\\") - 1;
        if (!reference_prefix(name, prefix))
            return 0;
        /* A hosted registration is a host's Drivers entry, not a service. */
        for (i = 0; i < SETUP_HOSTED_COUNT; ++i) {
            const char *key = setup_hosted[i].key;
            unsigned n = 0;
            while (key[n])
                ++n;
            if (reference_prefix(name, key) && (!name[n] || name[n] == '\\')) {
                copy_root(root->name, key);
                return 1;
            }
        }
        name += length;
    } else if (object->kind != OBJ_SERVICE && object->kind != OBJ_START)
        return 0;
    copy_root(root->name, prefix);
    while (*name && *name != '\\' && length < sizeof(root->name) - 1)
        root->name[length++] = *name++;
    return length > sizeof(prefix) - 1 && (!*name || *name == '\\');
}

static int lkg_recovery(const struct setup_workspace *w)
{
    return w->saved.plan.control_set &&
           w->saved.plan.control_set == w->facts.previous_control_set &&
           w->saved.plan.control_set != w->facts.control_set &&
           w->facts.boot != w->saved.plan.boot;
}

static int registration_vanished(const struct setup_apply_port *p,
                                 const struct setup_object *root)
{
    struct setup_snapshot live;
    return read_target(p, root, &live) == PORT_OK && live.presence == STATE_ABSENT;
}

/* Only the component's own RDC registration can be undone by a set that
 * lacks it. A previous owner absent from the selected set has lost the
 * state its handback needs, so its step keeps the recorded readback. */
static int rdc_registration(const struct setup_step *s, const struct setup_object *root)
{
    const char *key = s->component == CMP_HIDI ? SETUP_HIDI_KEY :
                      s->component == CMP_PS2 ? SETUP_PS2_KEY :
                      s->component == CMP_SMB ? SETUP_SMB_KEY :
                      s->component == CMP_SERIAL ? SETUP_TSER_KEY :
                      setup_hosted_of(s->component) ? setup_hosted_of(s->component)->key : NULL;
    const char *name = root->name;
    if (s->component == CMP_HIDI && reference_prefix(name, SETUP_BUS_KEY))
        key = SETUP_BUS_KEY;
    if (!key || !reference_prefix(name, key))
        return 0;
    while (*key++)
        ++name;
    return !*name;
}

/* After a loader switch to the failed plan's set, an RDC registration
 * absent with its whole key is on its inverse side. The status is that
 * of the key read, so unavailable evidence is never taken as absence. */
static enum setup_status registration_absent(const struct setup_apply_port *p,
                                             const struct setup_step *s,
                                             const struct setup_snapshot *got, int *undone)
{
    struct setup_object root;
    struct setup_snapshot key;
    enum setup_status read = PORT_OK;
    *undone = 0;
    if (got->presence == STATE_ABSENT && service_root(&s->object, &root) &&
        rdc_registration(s, &root)) {
        read = read_target(p, &root, &key);
        *undone = read == PORT_OK && key.presence == STATE_ABSENT;
    }
    return read;
}

static int registration_undone(const struct setup_apply_port *p, const struct setup_step *s,
                               const struct setup_snapshot *got)
{
    int undone;
    return registration_absent(p, s, got, &undone) == PORT_OK && undone;
}

static int lkg_undone(const struct setup_apply_port *p, const struct setup_workspace *w,
                      const struct setup_step *s)
{
    struct setup_object root;
    struct setup_snapshot live;
    unsigned i;

    if (!lkg_recovery(w) || s->action != STEP_WRITE || !service_root(&s->object, &root) ||
        read_target(p, &s->object, &live) != PORT_OK || !registration_undone(p, s, &live))
        return 0;
    for (i = 0; i < s->related_count; ++i) {
        const struct setup_effect *e = &s->related[i];
        struct setup_object related_root;

        if (read_target(p, &e->object, &live) != PORT_OK ||
            (!same(&live, &e->inverse) &&
             !(live.presence == STATE_ABSENT && service_root(&e->object, &related_root) &&
               same_object(&root, &related_root))))
            return 0;
    }
    return 1;
}

static const struct setup_object hidi_start_value = { OBJ_VALUE, SETUP_HIDI_KEY, "Start" };

static int hidi_activation_write(const struct setup_workspace *w, const struct setup_step *s,
                                 const struct setup_snapshot *to)
{
    return w->facts.legacy_hidi_exact && s->component == CMP_HIDI && s->action == STEP_WRITE &&
           s->ownership && same_object(&s->object, &hidi_start_value) &&
           to->presence == STATE_PRESENT && to->type == SETUP_DWORD &&
           to->length == 4 && to->bytes[0] < 4 &&
           !to->bytes[1] && !to->bytes[2] && !to->bytes[3];
}

static int hidi_mutation_ready(const struct setup_apply_port *p, const struct setup_workspace *w,
                               const struct setup_step *s, int inverse)
{
    static const struct setup_object image = { OBJ_FILE, SETUP_HIDI_IMAGE, "" };
#define HIDI_VALUE(name) { OBJ_VALUE, SETUP_HIDI_KEY, name },
    static const struct setup_object values[] = { SETUP_HIDI_VALUES(HIDI_VALUE) };
#undef HIDI_VALUE
    const struct setup_snapshot *to = inverse ? &s->inverse : &s->intended;
    const struct setup_snapshot *wanted;
    struct setup_snapshot live;
    unsigned i, limit = s->id - 1;
    int activation, replacement, placement;

    if (!w->facts.legacy_hidi_exact || s->component != CMP_HIDI ||
        (s->action != STEP_WRITE && s->action != STEP_DEFER_FILE))
        return 1;
    activation = hidi_activation_write(w, s, to);
    replacement = same_object(&s->object, &image) &&
                  s->expected.presence == STATE_PRESENT && s->intended.presence == STATE_PRESENT;
    placement = s->action == STEP_WRITE && same_object(&s->object, &image) &&
                s->expected.presence == STATE_ABSENT && s->intended.presence == STATE_PRESENT;
    if (!activation && !replacement && !placement)
        return 1;
    if (inverse && !activation && lkg_recovery(w)) {
        static const struct setup_object root = { OBJ_KEY, SETUP_HIDI_KEY, "" };
        /* The adapter still proves the image is unloaded before replacement. */
        if (registration_vanished(p, &root))
            return 1;
    }
    for (i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
        int start = same_object(&values[i], &hidi_start_value);
        if (activation && start)
            continue; /* The Start write has its own exact preimage check. */
        if (placement && !start)
            wanted = &absent;
        else {
            wanted = recorded_target(w, &values[i], limit);
            if (!wanted || wanted->presence != STATE_PRESENT)
                return 0;
        }
        if (read_target(p, &values[i], &live) != PORT_OK || !same(&live, wanted))
            return 0;
    }
    if (!activation)
        return 1;
    wanted = recorded_target(w, &image, limit);
    return wanted && wanted->presence == STATE_PRESENT &&
           read_target(p, &image, &live) == PORT_OK && same(&live, wanted);
}

static int hidi_activation_ready(const struct setup_apply_port *p,
                                 const struct setup_workspace *w,
                                 const struct setup_step *s, int inverse)
{
    const struct setup_snapshot *start = inverse ? &s->inverse : &s->intended;
    return !hidi_activation_write(w, s, start) ||
           (qualify_set(p, s, inverse) && hidi_mutation_ready(p, w, s, inverse) &&
            durable_same(p, &s->object, start));
}

static int hidi_restart_ready(const struct setup_apply_port *p, const struct setup_workspace *w,
                              const struct setup_progress *j)
{
    int inverse = j->phase == WAIT_REVERSE;
    unsigned first = inverse ? j->cursor : j->forward_start;
    unsigned end = inverse ? j->boundary - 1 : j->cursor;
    unsigned i;

    /* Only the steps on this side of the pending boundary can have
     * enabled RDCHIDI for the restart that has yet to occur. */
    for (i = first; i < end; ++i)
        if (!hidi_activation_ready(p, w, &w->saved.steps[i], inverse))
            return 0;
    return 1;
}

static enum outcome forward_write(const struct setup_apply_port *p,
                                   const struct setup_workspace *w, const struct setup_step *s,
                                   unsigned char *details, enum setup_reason *denied)
{
    enum outcome effect;
    if (s->retirement && !ok(p->barrier(p->context)))
        return STOP;
    effect = precheck(p, s, denied);
    if (effect != GOOD)
        return effect;
    if (s->action == STEP_STOP_AGENT) {
        enum setup_status stopped = p->targets->agent_state(p->targets->context, &s->object,
                                      &s->first_original, &s->expected, &s->intended);
        return ok(stopped) ? GOOD : stopped == PORT_PENDING ? WAITING :
               stopped == PORT_DEFERRED ? REBOOT : STOP;
    }
    if (s->action == STEP_INVENTORY)
        return durable_same(p, &s->object, &s->intended) ? GOOD : STOP;
    if (!ok(p->save(p->context, s)))
        return STOP;
    if (!images_ok(p, s, NULL))
        return STOP;
    effect = precheck(p, s, denied);
    if (effect != GOOD)
        return effect;
    if (!hidi_mutation_ready(p, w, s, 0))
        return STOP;
    if (s->action == STEP_DEFER_FILE) {
        const struct setup_effect *q = &s->related[0];
        return replace(p, &q->object, &q->intended, &q->expected);
    }
    if (value_keys(s)) {
        effect = create_keys(p, s, 0);
        if (effect != GOOD)
            return effect;
    }
    if (s->provider.owner[0]) {
        enum setup_reason reason = provider_guard_reason(p, s, 0);
        if (reason != REASON_NONE) {
            if (denied)
                *denied = reason;
            return STOP;
        }
    }
    if (s->action == STEP_PROVIDER_REGISTRATION)
        return registration_write(p, s, 0, denied);
    effect = replace(p, &s->object, &s->intended, &s->expected);
    if (inf_members_changed(p, s))
        return STOP;
    if (value_keys(s) && effect == NOT_WRITTEN)
        effect = BAD;
    if (effect == GOOD || effect == BAD || effect == WAITING || effect == STOP || effect == PROMPTED) {
        enum outcome related = check_related(p, s, 1, 0, details);
        enum outcome live = effect == GOOD ? service_live(p, s, &s->intended) : GOOD;
        if (effect == STOP || related == STOP || live == STOP)
            return STOP;
        if (effect == PROMPTED)
            return PROMPTED;
        if (effect == WAITING || related == WAITING || live == WAITING)
            return WAITING;
        if (effect == GOOD)
            return related;
    }
    return effect;
}

/* A write that was not made proves a replacement only when the route
 * still qualifies and an exact read shows an image other than the one
 * expected. A qualification refusal or a failed read proves nothing. */
static const struct setup_entry *recorded_entry(const struct setup_workspace *w,
                                               const struct setup_object *o)
{
    unsigned k;
    for (k = 0; k < w->inventory.count; ++k)
        if (same_object(&w->inventory.entries[k].object, o))
            return &w->inventory.entries[k];
    return NULL;
}

/* An absent item or one of the images an unresolved write can leave is
 * not a replacement: the port may still publish that write. */
static int shell_replaced(const struct setup_apply_port *p, const struct setup_workspace *w,
                          const struct setup_step *s)
{
    struct setup_snapshot live;
    const struct setup_entry *e = recorded_entry(w, &s->object);
    return qualify_set(p, s, 0) && read_target(p, &s->object, &live) == PORT_OK &&
           known(&live) && !same(&live, &s->expected) &&
           !(s->retirement && (live.presence == STATE_ABSENT || same(&live, &s->intended))) &&
           !(e && (e->flags & ENTRY_SHELL_INTENT) &&
             (live.presence == STATE_ABSENT || same(&live, &e->installed) ||
              same(&live, &e->old_default)));
}

/* The shell port qualifies a single-item write and exact readback.
 * An item already absent or restored needs no retirement write or inverse. */
static int shell_port_settled(const struct setup_apply_port *p, const struct setup_step *s)
{
    return p->targets->shell.settle &&
           p->targets->shell.settle(p->targets->context, &s->object) == PORT_OK;
}

static enum observation apply_shell_item(const struct setup_apply_port *p,
                                         const struct setup_workspace *w,
                                         const struct setup_step *s, int resumed)
{
    struct setup_snapshot live;
    enum outcome effect;
    /* An unresolved or interrupted write is touched only after the port
     * guarantees it can no longer take effect, so every read below is taken
     * after that point. Until then a replay, a removal or a foreign item
     * proves nothing. */
    if (((s->entry_flags & ENTRY_SHELL_INTENT) || resumed) && !shell_port_settled(p, s))
        return SHELL_PENDING;
    /* Only a qualified route makes an absent or restored read evidence.
     * An unresolved write is settled by a write of its own instead. */
    if (s->retirement && !(s->entry_flags & ENTRY_SHELL_INTENT) && qualify_set(p, s, 0) &&
        read_target(p, &s->object, &live) == PORT_OK &&
        (live.presence == STATE_ABSENT || same(&live, &s->intended)))
        return SHELL_ABSENT;
    if (s->entry_flags & ENTRY_SHARED)
        return SHELL_CONFLICT;
    effect = forward_write(p, w, s, NULL, NULL);
    if (effect == WAITING)
        return SHELL_PENDING;
    if (effect != GOOD && !(effect == NOT_WRITTEN && shell_replaced(p, w, s)))
        return SHELL_FAILED;
    return effect == GOOD ? VERIFIED : SHELL_CONFLICT;
}

/* The journal is the only record of a rolled-back shortcut write. Before it
 * closes, each write that may still publish is settled by the port, then
 * read on a qualified route and removed if it holds the image Setup wrote.
 * While the port cannot settle one, rollback stays pending and reported. */
static enum outcome settle_reverse_shell(const struct setup_apply_port *p,
                                         struct setup_workspace *w, struct setup_progress *j)
{
    unsigned i;
    for (i = 0; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        struct setup_snapshot now;
        unsigned char *observed = &j->observed[s->after];
        /* The early-NT list reverses its own entries; its port is not asked. */
        if (!shell_item_step(s) || s->retirement || p->simple_shell ||
            (*observed != SHELL_PENDING && *observed != SHELL_FAILED))
            continue;
        /* Only a qualified readback of the restored image or of a foreign
         * item lets the journal close; anything less keeps the retry. */
        if (!shell_port_settled(p, s) || !qualify_set(p, s, 1) ||
            read_target(p, &s->object, &now) != PORT_OK || !known(&now))
            return WAITING;
        if (same(&now, &s->intended)) {
            if (replace(p, &s->object, &s->inverse, &s->intended) != GOOD)
                return WAITING;
            *observed = RESTORED;
        } else if (same(&now, &s->inverse)) {
            /* The restored image must be on disk before the checkpoint. */
            if (!durable_same(p, &s->object, &s->inverse))
                return WAITING;
            *observed = AT_ORIGINAL;
        } else
            *observed = SHELL_CONFLICT;
        if (!checkpoint(p, w, j))
            return STOP;
    }
    return GOOD;
}

static struct setup_snapshot inverse_queue_image(const struct setup_step *s)
{
    struct setup_snapshot queue = s->inverse;
    if (queue.presence == STATE_ABSENT) {
        queue.presence = STATE_PRESENT;
        queue.type = SETUP_DELETE;
    }
    return queue;
}

/* The status program's file as a first installation places it. */
static int placed_agent(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->object.kind == OBJ_FILE &&
           s->inverse.presence == STATE_ABSENT && same_text(s->object.name, SETUP_AGENT);
}

/* The status program runs again from its Startup entry after a restart, so a
 * run that goes on with a change, or undoes it, finds it holding its file
 * although its stop step is done. It is stopped again before that file is
 * written, as the first run did; a stop that does not end leaves the file to
 * a later run. A first installation has no stop step: its undo stops the
 * program too before it takes the file back. 1 where it ended without saying
 * that it let go of the keys it held: Windows has to restart. */
static int stop_agent_again(const struct setup_apply_port *p, const struct setup_step *steps,
                             unsigned at, int undo)
{
    struct setup_snapshot now;
    struct setup_object agent = steps[at].object;
    int stopped = at && steps[at - 1].action == STEP_STOP_AGENT &&
                  same_text(steps[at - 1].object.name, agent.name);
    if (!p->targets->agent_state || agent.kind != OBJ_FILE ||
        (!stopped && !(undo && placed_agent(&steps[at]))) ||
        read_target(p, &steps[at].object, &now) != PORT_OK || now.presence != STATE_PRESENT)
        return 0;
    /* Another program in its place is not Setup's to stop. */
    if (!stopped && !same(&now, &steps[at].intended))
        return 0;
    agent.kind = OBJ_PROCESS;
    return p->targets->agent_state(p->targets->context, &agent, &now, &now, &absent) ==
           PORT_DEFERRED;
}

static enum outcome inverse_write(const struct setup_apply_port *p,
                                   const struct setup_workspace *w, const struct setup_step *s,
                                   int queued, unsigned long transaction, unsigned char *details,
                                   enum setup_reason *denied)
{
    struct setup_snapshot now;
    enum setup_status read;
    /* One that did not run before is not started, nor one of now stopped. */
    if (s->action == STEP_STOP_AGENT && s->inverse.presence == STATE_ABSENT)
        return qualify_set(p, s, 1) ? GOOD : STOP;
    if (s->action == STEP_STOP_AGENT)
        return p->targets->agent_state && qualify_set(p, s, 1) &&
               ok(p->targets->agent_state(p->targets->context, &s->object,
                                          &s->first_original, &s->intended, &s->inverse)) ?
               GOOD : STOP;
    if (s->action == STEP_INVENTORY)
        return NOT_WRITTEN;
    if (s->action == STEP_PROVIDER_REGISTRATION)
        return images_ok(p, s, NULL) && (qualify_status(p, s, 1, denied) == PORT_OK) ?
               registration_write(p, s, 1, denied) : STOP;
    if (!images_ok(p, s, NULL))
        return STOP;
    if (s->action == STEP_DEFER_FILE) {
        const struct setup_effect *q = &s->related[0];
        if (read_target(p, &q->object, &now) != PORT_OK)
            return STOP;
        if (!same(&now, &absent)) {
            struct setup_snapshot inverse = inverse_queue_image(s);
            if (queued && same(&now, &inverse))
                return durable_same(p, &q->object, &inverse) ? REBOOT : STOP;
            /* The shared boot queue can only be appended to. Observe
             * the forward entry after boot before deciding on its inverse. */
            return durable_same(p, &q->object, &q->intended) ? DRAIN : STOP;
        } else if (!flush_target(p, &q->object))
            return STOP;
    }
    read = read_target(p, &s->object, &now);
    if (read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK)
        return STOP;
    if (s->action == STEP_WRITE &&
        (s->object.kind == OBJ_PACKAGE || s->object.kind == OBJ_DEVICE) &&
        p->reconcile_inf) {
        /* A restored member can already be visible after process loss
         * even when its inverse has yet to reach stable storage. */
        read = p->reconcile_inf(p->context, s, transaction);
        if (read == PORT_PENDING)
            return WAITING;
        if (read != PORT_NO_CHANGE && read != PORT_OK)
            return STOP;
        read = read_target(p, &s->object, &now);
        if (read == PORT_PENDING)
            return WAITING;
        if (read != PORT_OK)
            return STOP;
    }
    if (inf_members_changed(p, s))
        return STOP;
    if (same(&now, &s->inverse)) {
        enum outcome related = check_related(p, s, 1, 1, details);
        if (related == STOP || related == WAITING)
            return related;
        if (related == GOOD) {
            enum outcome live = durable_same(p, &s->object, &s->inverse) ?
                                service_live(p, s, &s->inverse) : STOP;
            return live == GOOD ? NOT_WRITTEN : live;
        }
    }
    if (shell_item_step(s) && !same(&now, &s->intended))
        return STOP;
    if (legacy_set(s) && (s->related_count || !same(&now, &s->intended))) {
        enum setup_status undone;
        enum outcome related;
        int primary;
        if (!p->undo_partial || !(qualify_status(p, s, 1, denied) == PORT_OK))
            return STOP;
        undone = p->undo_partial(p->context, s);
        primary = durable_same(p, &s->object, &s->inverse);
        related = check_related(p, s, 1, 1, details);
        if (!ok(undone) || !primary || related != GOOD || inf_members_changed(p, s))
            return STOP;
        return service_live(p, s, &s->inverse);
    }
    if (!same(&now, &s->intended) &&
        (s->action != STEP_WRITE || s->object.kind != OBJ_FILE ||
         !p->file_intermediate || p->file_intermediate(p->context, s, &now) != PORT_OK))
        return STOP;
    if (s->action == STEP_DEFER_FILE && !(qualify_status(p, s, 1, denied) == PORT_OK))
        return STOP;
    if (s->action == STEP_DEFER_FILE)
        return QUEUE_INVERSE;
    if (s->object.kind == OBJ_FILE && s->inverse.presence == STATE_ABSENT &&
        !ok(p->barrier(p->context)))
        return STOP;
    {
        enum setup_status qualified = qualify_status(p, s, 1, denied);
        /* A held inverse deletion (an image a bootable set still names, or
         * the serial service whose key holds foreign content) waits in the
         * journal for a later rerun. */
        if (qualified == PORT_PENDING && s->inverse.presence == STATE_ABSENT &&
            (s->object.kind == OBJ_FILE ||
             (s->object.kind == OBJ_SERVICE && s->component == CMP_SERIAL)))
            return WAITING;
        if (qualified != PORT_OK || !hidi_mutation_ready(p, w, s, 1))
            return STOP;
    }
    {
        enum outcome effect = replace(p, &s->object, &s->inverse, &now);
        if (inf_members_changed(p, s))
            return STOP;
        return effect == GOOD ? service_live(p, s, &s->inverse) : effect;
    }
}

/* APPLY can replace a prepared token within one session. A changed token
 * alone then shows no boot, so the boundary needs a reading of the loaded
 * state or, after hand-back, the applied deferred file operations. Hosted
 * touch takes no device from another driver and leaves the PC its keyboard
 * and mouse either way, so its values and image read back suffice. */
static int token_only(const struct setup_apply_port *p, const struct setup_step *b, int forward)
{
    return (b->component & ~(SETUP_HOSTED_COMPONENTS | CMP_COMMON)) &&
           (forward ? b->verify : b->inverse_verify) == VERIFY_BOOT &&
           (forward ? b->i2c_verify : b->inverse_i2c_verify) == VERIFY_OBJECT &&
           (forward ? b->smb_verify : b->inverse_smb_verify) == VERIFY_OBJECT &&
           (forward ? b->serial_verify : b->inverse_serial_verify) == VERIFY_OBJECT &&
           p->targets->restart.prepare_boot;
}

static enum setup_status verify_input(const struct setup_apply_port *p, const struct setup_step *b,
                                      int forward, enum setup_mode mode)
{
    enum setup_verify verify = forward ? b->verify : b->inverse_verify;
    enum setup_verify i2c = forward ? b->i2c_verify : b->inverse_i2c_verify;
    enum setup_verify smb = forward ? b->smb_verify : b->inverse_smb_verify;
    enum setup_verify serial = forward ? b->serial_verify : b->inverse_serial_verify;
    int interactive = mode == SETUP_INTERACTIVE;
    enum setup_status s;
    if (token_only(p, b, forward))
        return PORT_PENDING;
    s = p->targets->restart.verify(p->targets->context, verify, b->component,
                                   verify == VERIFY_RDC_INPUT && b->object.kind == OBJ_DEVICE ?
                                   &b->object : NULL, verify != VERIFY_BOOT, interactive);
    if (s == PORT_OK && i2c != VERIFY_OBJECT)
        s = p->targets->restart.verify(p->targets->context, i2c, b->component,
                                      &b->i2c_input, b->i2c_timed &&
                                      (i2c == VERIFY_RDC_I2C || i2c == VERIFY_PLATFORM_I2C),
                                      interactive);
    if (s == PORT_OK && smb != VERIFY_OBJECT)
        s = p->targets->restart.verify(p->targets->context, smb, b->component,
                                      &b->smb_input, 0, interactive);
    /* RDCTSER's SCM state and port link need no timed reading. */
    if (s == PORT_OK && serial != VERIFY_OBJECT)
        s = p->targets->restart.verify(p->targets->context, serial, b->component,
                                      forward ? &b->serial_input : &b->serial_inverse, 0,
                                      interactive);
    return s;
}

enum boot_check { BOOT_OK, BOOT_PENDING, BOOT_MISMATCH, BOOT_FAILED, BOOT_QUEUE };

static enum boot_check boot_status(enum setup_status status)
{
    switch (status) {
    case PORT_OK: return BOOT_OK;
    case PORT_PENDING: return BOOT_PENDING;
    case PORT_CONFLICT: return BOOT_MISMATCH;
    default: return BOOT_FAILED;
    }
}

static enum boot_check boot_images(const struct setup_apply_port *p,
                                   const struct setup_step *steps, unsigned first,
                                   unsigned end, int forward, int flush, int vanished)
{
    unsigned i;
    enum boot_check images = BOOT_OK;
    for (i = first; i < end; ++i) {
        const struct setup_step *s = &steps[i];
        struct setup_snapshot got;
        unsigned k;
        enum setup_status read;
        setup_read effective = s->action == STEP_WRITE && s->object.kind == OBJ_DEVICE ?
                               p->targets->inf.effective : NULL;
        if (final_cleanup(s) || shell_item_step(s))
            continue;
        if (s->action == STEP_PROVIDER_REGISTRATION) {
            for (k = 0; k < s->related_count; ++k) {
                const struct setup_effect *child = &s->related[k];
                if (flush && !flush_target(p, &child->object))
                    return BOOT_FAILED;
                read = read_target(p, &child->object, &got);
                if (read != PORT_OK)
                    return boot_status(read);
                if (!same(&got, forward ? &child->intended : &child->inverse) &&
                    images == BOOT_OK)
                    images = BOOT_MISMATCH;
            }
            continue;
        }
        if (s->action != STEP_DEFER_FILE && !s->ownership && !effective &&
            (flush || s->action != STEP_WRITE))
            continue;
        for (k = forward ? i + 1 : first; k < (forward ? end : i); ++k)
            if (steps[k].action != STEP_RESTART &&
                same_object(&s->object, &steps[k].object))
                break;
        if (k != (forward ? end : i))
            continue;
        if (inf_members_changed(p, s))
            return BOOT_FAILED;
        if (s->action == STEP_DEFER_FILE) {
            const struct setup_effect *q = &s->related[0];
            if (flush && !flush_target(p, &q->object))
                return BOOT_FAILED;
            read = read_target(p, &q->object, &got);
            if (read != PORT_OK)
                return read == PORT_PENDING ? BOOT_PENDING : BOOT_FAILED;
            if (!same(&got, &absent)) {
                if (same(&got, &q->intended)) {
                    images = BOOT_QUEUE;
                    continue;
                }
                if (images == BOOT_OK)
                    images = BOOT_MISMATCH;
            }
        }
        if (flush && !flush_target(p, &s->object))
            return BOOT_FAILED;
        read = read_target(p, &s->object, &got);
        if (read != PORT_OK)
            return read == PORT_PENDING ? BOOT_PENDING : BOOT_FAILED;
        if (!same(&got, forward ? &s->intended : &s->inverse)) {
            int undone = 0;
            /* The key read decides the inverse side, so its unavailable
             * evidence holds the boundary rather than failing it. */
            if (vanished && !forward) {
                read = registration_absent(p, s, &got, &undone);
                if (read != PORT_OK)
                    return read == PORT_PENDING ? BOOT_PENDING : BOOT_FAILED;
            }
            if (!undone && images == BOOT_OK)
                images = BOOT_MISMATCH;
        }
        if (effective && flush) {
            read = effective(p->targets->context, &s->object, &got);
            if (read != PORT_OK)
                return boot_status(read);
            if (!same(&got, forward ? &s->intended : &s->inverse) && images == BOOT_OK)
                images = BOOT_MISMATCH;
        }
        if (s->provider.owner[0] && flush) {
            enum outcome live = service_live(p, s, forward ? &s->intended : &s->inverse);
            enum outcome related;
            if (live == WAITING)
                return BOOT_PENDING;
            if (live != GOOD)
                return BOOT_FAILED;
            related = check_related(p, s, 1, !forward, NULL);
            if (related == STOP)
                return BOOT_FAILED;
            if (related == WAITING)
                return BOOT_PENDING;
            if (related == BAD && images == BOOT_OK)
                images = BOOT_MISMATCH;
        }
        if (!flush && s->action != STEP_DEFER_FILE && !value_keys(s)) {
            enum outcome related = check_related(p, s, 0, 1, NULL);
            if (related == STOP)
                return BOOT_FAILED;
            if (related == WAITING)
                return BOOT_PENDING;
            if (related == BAD && images == BOOT_OK)
                images = BOOT_MISMATCH;
        }
    }
    return images;
}

static enum setup_reason provider_verify(const struct setup_apply_port *p,
    const struct setup_plan *a, const struct setup_step *boundary, int inverse)
{
    struct setup_system fresh;
    const struct setup_provider_row *r;
    enum setup_reason reason;
    clear(&fresh, sizeof(fresh));
    if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)
        return REASON_EVIDENCE;
    reason = provider_effect_row(&fresh, &r, inverse);
    if (reason != REASON_NONE)
        return reason;
    if (!setup_provider_bound(&fresh, r, &a->provider) ||
        fresh.provider->identity != a->manifest)
        return REASON_RECORD;
    reason = setup_provider_reason(fresh.provider->checks->verify(
        fresh.provider, r, &fresh, a, boundary, inverse), 1);
    if (reason == REASON_NONE && !inverse && a->request.operation != SETUP_UNINSTALL &&
        r->pairing && fresh.nt_i2c_live.transport != r->pairing)
        return REASON_EVIDENCE;
    return reason;
}

static enum boot_check hidi_boot_image(const struct setup_apply_port *p,
                                       const struct setup_workspace *w, enum setup_verify check,
                                       unsigned limit)
{
    static const struct setup_object image = { OBJ_FILE, SETUP_HIDI_IMAGE, "" };
    const struct setup_snapshot *wanted;
    struct setup_snapshot got;
    enum setup_status read;
    if (!w->facts.legacy_hidi_exact || check != VERIFY_RDC_I2C)
        return BOOT_OK;
    /* Read the image in effect at the verified side of the boundary.
     * An unchanged image can predate this transaction. */
    wanted = recorded_target(w, &image, limit);
    if (!wanted || wanted->presence != STATE_PRESENT)
        return BOOT_MISMATCH;
    if (!flush_target(p, &image))
        return BOOT_FAILED;
    read = read_target(p, &image, &got);
    if (read != PORT_OK)
        return boot_status(read);
    return same(&got, wanted) ? BOOT_OK : BOOT_MISMATCH;
}

/* The host loads hosted touch only with its class value and with the image
 * its entry names. An upgrade need not have written them, so the check boot
 * reads them as Setup recorded them. */
static enum boot_check hosted_boot_image(const struct setup_apply_port *p,
                                         const struct setup_workspace *w,
                                         const struct setup_step *b, unsigned limit)
{
    static const struct setup_object registered[] = {
        { OBJ_VALUE, SETUP_TOUCH_CLASS_KEY, "Class" }, { OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath" },
        { OBJ_FILE, SETUP_TOUCH_IMAGE, "" }, { OBJ_FILE, SETUP_TOUCH_IMAGE_B, "" }
    };
    struct setup_snapshot got;
    unsigned i, image = 0;
    if (!(w->saved.plan.selected & b->component & CMP_HOSTED))
        return BOOT_OK;
    for (i = 0; i < 4; ++i) {
        const struct setup_snapshot *wanted = recorded_target(w, &registered[i], limit);
        enum setup_status read;
        if (!wanted || wanted->presence != STATE_PRESENT || (i > 1 && i != image))
            continue;
        read = read_target(p, &registered[i], &got);
        if (read != PORT_OK)
            return boot_status(read);
        if (!same(&got, wanted))
            return BOOT_MISMATCH;
        if (i == 1) {
            static const char second[] = "RDCTOUCB.SYS";
            const char *text = (const char *)wanted->bytes;
            image = wanted->length > sizeof(second) && !wanted->bytes[wanted->length - 1] &&
                    same_text(text + wanted->length - sizeof(second), second) ? 3 : 2;
        }
    }
    return BOOT_OK;
}

static int deferred_range(const struct setup_step *steps, unsigned first, unsigned end)
{
    unsigned i;
    for (i = first; i < end; ++i)
        if (steps[i].action == STEP_DEFER_FILE && !final_cleanup(&steps[i]))
            return 1;
    return 0;
}

static enum boot_check lkg_boot_images(const struct setup_apply_port *p,
                                       const struct setup_workspace *w,
                                       unsigned first, unsigned end)
{
    unsigned i, k;
    enum boot_check result = BOOT_OK;
    int pending = 0;

    for (i = first; i < end; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        struct setup_object root;
        struct setup_snapshot live;
        enum setup_status read;

        if (s->action != STEP_WRITE || !service_root(&s->object, &root))
            continue;
        for (k = i + 1; k < end; ++k)
            if (w->saved.steps[k].action == STEP_WRITE &&
                same_object(&s->object, &w->saved.steps[k].object))
                break;
        if (k != end)
            continue;
        /* A mismatch elsewhere skips the ordinary boot readback, so
         * unavailable evidence here must hold the classification. */
        read = read_target(p, &s->object, &live);
        if (read == PORT_OK && !same(&live, &s->intended)) {
            int undone;
            read = registration_absent(p, s, &live, &undone);
            if (read == PORT_OK && undone) {
                result = BOOT_MISMATCH;
                continue;
            }
        }
        if (read == PORT_PENDING) {
            pending = 1;
            continue;
        }
        if (read != PORT_OK)
            return BOOT_FAILED;
        if (!same(&live, &s->intended) && !same(&live, &s->inverse) &&
            !same(&live, &s->first_original))
            return BOOT_FAILED;
    }
    return pending ? BOOT_PENDING : result;
}

/* The loader's choice of the failed plan's set decides a forward boundary
 * before the ordinary readback, on every path that reaches one. */
static enum boot_check lkg_forward_images(const struct setup_apply_port *p,
                                          const struct setup_workspace *w,
                                          const struct setup_progress *j, unsigned end)
{
    return j->boot != w->facts.boot && lkg_recovery(w) ?
           lkg_boot_images(p, w, j->forward_start, end) : BOOT_OK;
}

static enum boot_check verify_boot(const struct setup_apply_port *p, struct setup_workspace *w,
                                   const struct setup_progress *j, enum setup_mode mode, unsigned end)
{
    const struct setup_step *b = &w->saved.steps[j->boundary - 1];
    int forward = j->phase == WAIT_FORWARD;
    unsigned first = forward ? j->forward_start : j->cursor;
    enum boot_check images, input;

    if (!ok(p->barrier(p->context)))
        return BOOT_FAILED;
    images = boot_images(p, w->saved.steps, first, end, forward, 1, lkg_recovery(w));
    if (images != BOOT_OK && images != BOOT_MISMATCH)
        return images;
    /* After a verified hand-back only file retirement remains. Consumed
     * queue entries with their files applied complete it, and a consumed
     * entry with an unchanged file goes to the guarded retry. */
    if (forward && j->forward_only && token_only(p, b, forward) &&
        deferred_range(w->saved.steps, first, end))
        return images;
    input = boot_status(verify_input(p, b, forward, mode));
    if (input == BOOT_OK && images == BOOT_OK && forward)
        images = hosted_boot_image(p, w, b, end);
    if (input == BOOT_OK && images == BOOT_OK)
        return hidi_boot_image(p, w, forward ? b->i2c_verify : b->inverse_i2c_verify,
                               forward ? end : first);
    return input == BOOT_OK ? images : input;
}

static enum outcome retry_retired_files(const struct setup_apply_port *p,
                                        const struct setup_workspace *w, const struct setup_plan *a,
                                        const struct setup_progress *j)
{
    unsigned i;
    enum outcome result = NOT_WRITTEN;
    for (i = j->forward_start; i < j->boundary - 1; ++i) {
        const struct setup_step *s = &a->steps[i];
        enum outcome effect;
        if (s->action != STEP_DEFER_FILE || !s->retirement)
            continue;
        effect = precheck(p, s, NULL);
        if (effect == STOP || effect == WAITING)
            return effect;
        if (effect != GOOD)
            continue;
        /* The recorded queue intent already covers this exact entry.
         * The precheck requires an empty projection and the old file. */
        effect = forward_write(p, w, s, NULL, NULL);
        if (effect != GOOD)
            return effect;
        result = GOOD;
    }
    return result;
}

static int inventory_effect(struct setup_generation *g, const struct setup_object *object,
                            const struct setup_snapshot *original,
                            const struct setup_snapshot *intended, unsigned owners,
                            unsigned flags, const struct setup_snapshot *shipped,
                            unsigned claim_components)
{
    unsigned k;
    struct setup_entry *e;
    for (k = 0; k < g->count; ++k)
        if (same_object(&g->entries[k].object, object))
            break;
    if (!owners) {
        if (k < g->count) {
            --g->count;
            g->entries[k] = g->entries[g->count];
            clear(&g->entries[g->count], sizeof(*e));
        }
        return 1;
    }
    if (k == SETUP_LIMIT)
        return 0;
    e = &g->entries[k];
    if (k == g->count) {
        clear(e, sizeof(*e));
        e->object = *object;
        e->original = *original;
        e->old_default = absent;
        ++g->count;
    } else if (!same(&e->original, original))
        return 0;
    e->installed = e->live = *intended;
    e->owners = owners;
    if (!(flags & ENTRY_CLEANUP_CLAIM))
        e->claim_components = 0;
    else if (!(e->flags & ENTRY_CLEANUP_CLAIM))
        e->claim_components = claim_components;
    if (e->flags & ENTRY_SHELL_INTENT)
        e->old_default = absent;
    e->flags &= ~(ENTRY_PREEXISTING | ENTRY_CLEANUP_CLAIM | ENTRY_SHELL_INTENT |
                  ENTRY_KEPT_COPY);
    e->flags |= ENTRY_OWNED | (flags & (ENTRY_SETTING | ENTRY_CALIBRATION | ENTRY_EFFECT |
                                       ENTRY_PREEXISTING | ENTRY_DIAG_BASELINE | ENTRY_CLEANUP_CLAIM));
    if (shipped->presence == STATE_PRESENT) {
        e->flags |= ENTRY_SETTING;
        e->old_default = *shipped;
    }
    return 1;
}

static int shell_retirement_held(const struct setup_step *s, unsigned observed)
{
    return shell_item_step(s) && s->retirement &&
           (observed == SHELL_FAILED || observed == SHELL_PENDING);
}

static int retry_held(const struct setup_saved_plan *a, const struct setup_progress *j)
{
    unsigned i;
    for (i = 0; j && i < a->plan.count; ++i)
        if (shell_retirement_held(&a->steps[i], j->observed[i]))
            return 1;
    return 0;
}

static int key_on_path(const struct setup_step *s, const char *path)
{
    unsigned length = 0;
    if (!key_retirement(s) || !reference_prefix(path, s->object.name))
        return 0;
    while (s->object.name[length])
        ++length;
    return !path[length] || path[length] == '\\';
}

/* The installed command, its Add/Remove entry or Program Manager item and
 * the installation identity start a later uninstall of a held shell item. */
static int retry_record_step(const struct setup_step *s)
{
    if (identity_retirement(s) || key_on_path(s, identity_value.name) ||
        key_on_path(s, ADD_REMOVE_KEY))
        return 1;
    if (!s->retirement || s->component != CMP_COMMON || s->provider.owner[0])
        return 0;
    return (s->object.kind == OBJ_VALUE && same_text(s->object.name, ADD_REMOVE_KEY)) ||
           (s->object.kind == OBJ_FILE && same_text(s->object.name, INSTALLED_SETUP)) ||
           (shell_item_step(s) && same_text(s->object.value, UNINSTALL_ITEM));
}

/* An unresolved shell item write keeps both images in its entry so the
 * next run can settle it by exact readback. A proven foreign item clears
 * an intent that never became ownership. */
static int shell_intent(struct setup_generation *g, const struct setup_step *s, unsigned observed)
{
    struct setup_entry *e;
    unsigned k;
    for (k = 0; k < g->count; ++k)
        if (same_object(&g->entries[k].object, &s->object))
            break;
    e = k < g->count ? &g->entries[k] : NULL;
    if (observed == SHELL_CONFLICT) {
        if (e && !(e->flags & ENTRY_OWNED))
            return inventory_effect(g, &s->object, &e->original, &e->installed, 0, 0, &absent, 0);
        return 1;
    }
    if (observed != SHELL_PENDING && observed != SHELL_FAILED)
        return 1;
    /* Only a verified write or a settled removal ends a recorded write.
     * Until then both recorded images stay, whatever the planner saw. */
    if (e && (e->flags & ENTRY_SHELL_INTENT))
        return 1;
    if (!e) {
        if (k == SETUP_LIMIT)
            return 0;
        e = &g->entries[g->count++];
        clear(e, sizeof(*e));
        e->object = s->object;
        e->original = s->first_original;
    } else if (!same(&e->original, &s->first_original)) {
        return 0;
    }
    e->owners = CMP_COMMON;
    e->live = e->installed = s->intended;
    e->old_default = s->expected;
    e->flags |= ENTRY_SHELL_INTENT;
    return 1;
}

static int build_generation(struct setup_workspace *w, const struct setup_progress *j)
{
    struct setup_generation *g = &w->candidate;
    const struct setup_saved_plan *a = &w->saved;
    unsigned i, k;
    /* A residual shortcut still needs its retry record for a later uninstall. */
    int hold = retry_held(a, j);
    *g = w->inventory;
    g->version = SETUP_GENERATION_FORMAT;
    g->length = sizeof(*g);
    g->generation = a->transaction;
    g->removal_marker = 0;
    g->identity = a->new_identity ? a->new_identity : a->plan.identity;
    g->control_set = w->facts.control_set;
    g->provider = a->plan.provider;
    g->provider_manifest = g->provider.owner[0] ? a->plan.manifest : 0;
    g->provider_source = g->provider.owner[0] ? a->plan.source : 0;
    copy_root(g->root, a->root);
    g->components = a->plan.selected | (a->plan.request.previous & a->plan.blocked);
    if (!a->plan.provider.owner[0] && a->bootstrap.related_count &&
        !inventory_effect(g, &identity_value, &absent, &a->bootstrap.intended,
                          CMP_COMMON, ENTRY_EFFECT, &absent, 0))
        return 0;
    for (k = 0; !a->plan.provider.owner[0] && k < a->bootstrap.related_count; ++k) {
        const struct setup_effect *e = &a->bootstrap.related[k];
        if (!inventory_effect(g, &e->object, &e->first_original, &e->intended,
                              e->owners_after, ENTRY_EFFECT, &absent, 0))
            return 0;
    }
    for (i = 0; i < a->plan.count; ++i) {
        const struct setup_step *s = &a->steps[i];
        if (s->action == STEP_RESTART) {
            g->handback_verified |= s->handback;
            continue;
        }
        if (j && shell_item_step(s) && !s->retirement && j->observed[i] != VERIFIED) {
            /* The early-NT saved list, not an ownership entry, records its items. */
            if (!w->facts.simple_shell && !shell_intent(g, s, j->observed[i]))
                return 0;
            continue;
        }
        if (s->action == STEP_STOP_AGENT ||
            (hold && retry_record_step(s) && j->observed[i] != VERIFIED) ||
            (j && shell_retirement_held(s, j->observed[i])))
            continue;
        if (identity_retirement(s))
            g->removal_marker = 1;
        if (s->object.kind == OBJ_KEY && s->action == STEP_INVENTORY) {
            /* A membership change cannot adopt the class of a replacement key. */
            for (k = 0; k < g->count; ++k)
                if (same_object(&g->entries[k].object, &s->object))
                    break;
            if (k == g->count || !s->owners_after)
                return 0;
            g->entries[k].owners = s->owners_after;
        } else if (s->refresh_default) {
            struct setup_entry *e;
            for (k = 0; k < g->count; ++k)
                if (same_object(&g->entries[k].object, &s->object))
                    break;
            if (k == g->count)
                return 0;
            e = &g->entries[k];
            if (e->owners != s->owners_after || !same(&e->original, &s->first_original))
                return 0;
            e->old_default = s->shipped_default;
            e->flags |= ENTRY_SETTING;
        } else if (!inventory_effect(g, &s->object, &s->first_original,
                                     key_retirement(s) && s->owners_after ?
                                     &s->expected : &s->intended,
                                     s->owners_after, s->entry_flags, &s->shipped_default,
                                     a->plan.request.previous)) {
            return 0;
        }
        for (k = 0; k < s->related_count; ++k) {
            const struct setup_effect *e = &s->related[k];
            if (e->track && !inventory_effect(g, &e->object, &e->first_original,
                                              &e->intended, e->owners_after, ENTRY_EFFECT, &absent, 0))
                return 0;
        }
    }
    if (g->removal_marker && (g->count || g->components))
        return 0;
    g->handback_verified = g->removal_marker ? 0 : g->handback_verified & ~a->plan.removed;
    g->checksum = generation_checksum(g);
    return 1;
}

static int write_header(const struct setup_apply_port *p, struct setup_workspace *w,
                        struct setup_header *h)
{
    struct setup_header readback;
    unsigned slot = 1 - w->published;
    unsigned long sequence = w->headers[w->published].sequence;
    if (sequence >= U32_MAXIMUM)
        return 0;
    h->version = SETUP_GENERATION_FORMAT;
    h->length = sizeof(*h);
    h->sequence = sequence + 1;
    h->checksum = checksum(h, sizeof(*h));
    if (!persist(p, header_slot(slot), h, sizeof(*h)) ||
        p->read(p->context, header_slot(slot), &readback, sizeof(readback)) != PORT_OK ||
        !valid(readback.version, readback.length, readback.checksum, &readback, sizeof(readback)) ||
        readback.checksum != h->checksum)
        return 0;
    w->headers[slot] = *h;
    w->published = slot;
    return 1;
}

static struct setup_calibration *finish_slot(struct setup_progress *j, unsigned index)
{
    return index ? &j->calibration_waiting[index - 1] : &j->calibration;
}

static void prune_finish(struct setup_progress *j, unsigned components)
{
    unsigned read, written = 0;
    int head_removed = j->calibration.stage && !(j->calibration.scope & components);
    for (read = 0; read < SETUP_CALIBRATION_LIMIT; ++read) {
        struct setup_calibration *slot = finish_slot(j, read);
        slot->scope &= components;
        if (slot->scope)
            *finish_slot(j, written++) = *slot;
    }
    while (written < SETUP_CALIBRATION_LIMIT)
        clear(finish_slot(j, written++), sizeof(j->calibration));
    j->calibration_consumed &= components;
    if (head_removed && j->calibration.stage)
        j->calibration.last_attempt = j->sequence;
}

static int close_journal(const struct setup_apply_port *p, struct setup_workspace *w,
                         struct setup_progress *j)
{
    if (!ok(p->barrier(p->context)))
        return 0;
    if (w->saved.transaction && w->inventory.generation == w->saved.transaction) {
        unsigned i = 0, producer;
        prune_finish(j, w->inventory.components);
        while (i < SETUP_CALIBRATION_LIMIT && finish_slot(j, i)->stage)
            ++i;
        for (producer = CMP_HIDI; producer <= CMP_HOSTED; producer <<= 1) {
            if (!(j->reservation.scope & w->inventory.components & producer))
                continue;
            if (i == SETUP_CALIBRATION_LIMIT)
                return 0;
            *finish_slot(j, i) = j->reservation;
            finish_slot(j, i++)->scope = producer;
        }
    }
    clear(&j->reservation, sizeof(j->reservation));
    j->phase = CLOSED;
    return intent(p, w, j) && ok(p->erase(p->context, STORE_PLAN)) &&
           ok(p->flush(p->context, STORE_PLAN));
}

static int retire_registry(const struct setup_apply_port *p, struct setup_workspace *w,
                           struct setup_progress *j)
{
    unsigned i;
    int hold = retry_held(&w->saved, j);
    for (i = 0; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        enum outcome effect;
        if (hold && final_cleanup(s) && retry_record_step(s)) {
            j->observed[i] = AT_ORIGINAL;
            continue;
        }
        if (identity_retirement(s)) {
            struct setup_snapshot now;
            if (!w->inventory.removal_marker || !qualify_set(p, s, 0) ||
                read_target(p, &s->object, &now) != PORT_OK)
                return 0;
            if (same(&now, &absent)) {
                if (!flush_target(p, &s->object))
                    return 0;
            } else if (replace(p, &s->object, &s->intended, &s->expected) != GOOD)
                return 0;
            j->observed[i] = VERIFIED;
        } else if (key_retirement(s)) {
            if (!qualify_set(p, s, 0))
                return 0;
            effect = remove_created_key(p, &s->object, &s->expected);
            if (effect == STOP)
                return 0;
            j->observed[i] = effect == GOOD ? VERIFIED : KEY_RETAINED;
        }
    }
    return 1;
}

static enum setup_reason provider_final_check(const struct setup_apply_port *p,
                                              const struct setup_saved_plan *a)
{
    struct setup_system fresh;
    unsigned i, j, k;
    if (!a->plan.provider.owner[0] || a->plan.request.operation != SETUP_UNINSTALL)
        return REASON_NONE;
    clear(&fresh, sizeof(fresh));
    if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)
        return REASON_EVIDENCE;
    for (i = 0; i < a->plan.count; ++i) {
        const struct setup_step *s = &a->steps[i];
        if (s->action == STEP_PROVIDER_REGISTRATION && !fresh.provider_retirement_ready)
            return REASON_UNQUALIFIED;
        if (!s->retirement || s->action == STEP_PROVIDER_REGISTRATION)
            continue;
        for (j = 0; j <= s->related_count; ++j) {
            const struct setup_object *object = j ? &s->related[j - 1].object : &s->object;
            const struct setup_snapshot *to = j ? &s->related[j - 1].intended : &s->intended;
            struct setup_snapshot live;
            for (k = 0; k < fresh.entry_count; ++k) {
                const struct setup_entry *e = &fresh.entries[k];
                if (!reference_match(object, &e->object, a->plan.control_set))
                    continue;
                if (e->flags & ENTRY_CLEANUP_OVERFLOW)
                    return REASON_CAPACITY;
                if (s->action == STEP_WRITE && (e->flags & (ENTRY_SHARED | ENTRY_LOADED)))
                    return REASON_OWNER;
            }
            if (read_target(p, object, &live) != PORT_OK || !same(&live, to))
                return REASON_EVIDENCE;
        }
    }
    return REASON_NONE;
}

static int record_package_associations(const struct setup_apply_port *p, struct setup_generation *g)
{
    unsigned i;
    if (!g->provider.owner[0])
        return 1;
    for (i = 0; i < g->count; ++i) {
        struct setup_entry *e = &g->entries[i];
        if (e->object.kind != OBJ_PACKAGE || e->installed.presence != STATE_PRESENT)
            continue;
        clear(e->oem_name, sizeof(e->oem_name));
        /* Real OEM attribution and pre-publication inventory are owed by S5
         * for nt-x86 and S6 for nt-x64. Keep FINAL pending without that proof. */
        if (!p->targets->inf.association ||
            p->targets->inf.association(p->targets->context, &e->object, e->oem_name,
                                        sizeof(e->oem_name)) != PORT_OK ||
            !valid_oem_name(e->oem_name))
            return 0;
    }
    g->checksum = generation_checksum(g);
    return 1;
}

static int finalize(const struct setup_apply_port *p, struct setup_workspace *w,
                    struct setup_progress *j, enum setup_reason *denied)
{
    struct setup_header h = w->headers[w->published];
    unsigned i;
    for (i = 0; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        if (s->action == STEP_PROVIDER_REGISTRATION && s->retirement) {
            if (!p->arm_retirement ||
                p->arm_retirement(p->context, s->provider.owner, w->saved.transaction) != PORT_OK) {
                *denied = REASON_UNQUALIFIED;
                return 0;
            }
            if (!j->retirement_armed) {
                j->retirement_armed = 1;
                if (!intent(p, w, j))
                    return 0;
            }
            break;
        }
    }
    if (!ok(p->barrier(p->context)))
        return 0;
    if (w->inventory.generation != w->saved.transaction) {
        *denied = provider_final_check(p, &w->saved);
        if (*denied != REASON_NONE || !build_generation(w, j))
            return 0;
        if (!record_package_associations(p, &w->candidate)) {
            *denied = REASON_EVIDENCE;
            return 0;
        }
        h.bank = w->inventory.generation ? 1 - h.bank : 0;
        h.generation = w->candidate.generation;
        h.digest = w->candidate.checksum;
        if (!persist(p, generation_bank(h.bank), &w->candidate, sizeof(w->candidate)) ||
            valid_generation(p, w, &w->inventory, &h, NULL) != 1 ||
            !write_header(p, w, &h))
            return 0;
    } else if (!ok(p->flush(p->context, generation_bank(h.bank))) ||
               !ok(p->flush(p->context, header_slot(w->published))))
        return 0;
    /* Both selectors must protect the current generation before retirement. */
    if (!write_header(p, w, &h))
        return 0;
    if (!(w->saved.plan.provider.owner[0] &&
          w->saved.plan.request.operation == SETUP_UNINSTALL) &&
        (!ok(p->erase(p->context, generation_bank(1 - h.bank))) ||
         !ok(p->flush(p->context, generation_bank(1 - h.bank)))))
        return 0;
    if (!retire_registry(p, w, j))
        return 0;
    for (i = 0; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        if (s->action != STEP_PROVIDER_REGISTRATION || !s->retirement)
            continue;
        *denied = provider_guard_reason(p, s, 0);
        if (*denied != REASON_NONE ||
            registration_write(p, s, 0, denied) != GOOD)
            return 0;
        j->observed[i] = VERIFIED;
    }
    if (p->retire && !ok(p->retire(p->context, w->inventory.entries, w->inventory.count)))
        return 0;
    return close_journal(p, w, j);
}

static unsigned reverse_boundary(const struct setup_workspace *w,
                                 const struct setup_progress *j)
{
    unsigned i;
    for (i = j->cursor; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        if (s->action == STEP_RESTART)
            return s->inverse_after == j->cursor && j->forward_booted[i] &&
                   w->facts.boot != j->forward_boot[i] ? i + 1 : 0;
    }
    return 0;
}

/* Another owner's transition in the interval of a vanished registration,
 * whether rewritten or already original in the selected set. */
static int owner_transition(const struct setup_workspace *w, const struct setup_progress *j,
                            unsigned boundary)
{
    unsigned i;
    for (i = j->cursor; boundary && i + 1 < boundary; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        struct setup_object root;
        if (s->ownership && (!service_root(&s->object, &root) || !rdc_registration(s, &root)))
            return 1;
    }
    return 0;
}

static int scm_delete(const struct setup_step *s)
{
    return s->action == STEP_WRITE && s->object.kind == OBJ_SERVICE &&
           s->intended.presence == STATE_ABSENT;
}

static enum outcome pending_delete(const struct setup_apply_port *p, const struct setup_step *s)
{
    struct setup_snapshot now;
    enum setup_status read = read_target(p, &s->object, &now);
    if (read == PORT_PENDING)
        return WAITING;
    if (read != PORT_OK)
        return STOP;
    if (same(&now, &s->expected))
        return NOT_WRITTEN;
    if (!same(&now, &s->intended))
        return STOP;
    if (!durable_same(p, &s->object, &s->intended) || check_related(p, s, 1, 0, NULL) != GOOD)
        return STOP;
    return service_live(p, s, &s->intended);
}

static unsigned inverse_consent(const struct setup_step *steps, const struct setup_progress *j)
{
    unsigned i, needed = 0;
    unsigned end = j->inflight ? j->inflight : j->cursor;
    /* An earlier inverse may already have stopped the platform owner.
     * Its recorded transaction range still authorizes the later boot
     * that can re-enable WinHID. */
    if (j->reverse_end > end)
        end = j->reverse_end;
    for (i = 0; i < end; ++i) {
        const struct setup_step *s = &steps[i];
        if ((s->component & (CMP_SMB | CMP_HIDI)) && s->ownership &&
            s->object.kind == OBJ_START && s->intended.presence == STATE_PRESENT &&
            s->intended.type == SETUP_DWORD && s->intended.length == 4 &&
            s->intended.bytes[0] < 4)
            needed |= s->component;
    }
    return needed;
}

unsigned setup_inverse_consent(const struct setup_workspace *w)
{
    const struct setup_progress *j = &w->progress[w->active];
    if (!w->saved.plan.count || !j->sequence || j->forward_only || j->phase >= FINAL)
        return 0;
    return inverse_consent(w->saved.steps, j);
}

static int undo_provider_bootstrap(const struct setup_apply_port *p,
                                   struct setup_workspace *w, struct setup_progress *j)
{
    const struct setup_step *id = &w->saved.bootstrap;
    struct setup_snapshot now;
    j->phase = BOOTSTRAP;
    j->bootstrap_undo = 1;
    if (!intent(p, w, j) || read_target(p, &id->object, &now) != PORT_OK)
        return 0;
    if (id->related_count) {
        if (undo_partial_keys(p, id, &j->bootstrap_residuals) != GOOD)
            return 0;
    } else if (same(&now, &id->intended) &&
               replace(p, &id->object, &absent, &now) != GOOD)
        return 0;
    return durable_same(p, &id->object, &absent);
}

static enum setup_reason collect_cleanup(const struct setup_apply_port *p,
                                         struct setup_workspace *w, const struct setup_plan *plan,
                                         struct setup_result *notices)
{
    struct setup_system fresh;
    unsigned i, k;
    enum setup_reason reason;
    if (plan->request.operation != SETUP_UNINSTALL)
        return REASON_NONE;
    clear(&fresh, sizeof(fresh));
    if (p->facts(p->context, &fresh) != PORT_OK || !fresh.inventory_complete)
        return REASON_EVIDENCE;
    for (i = 0; i < plan->count; ++i) {
        const struct setup_step *step = &plan->steps[i];
        if (step->entry_flags & ENTRY_CLEANUP_CLAIM) {
            reason = cleanup_notice(w, notices, &step->object, fresh.root, plan->provider.owner);
            if (reason != REASON_NONE)
                return reason;
        }
        if (!step->retirement || step->owners_after || step->action == STEP_PROVIDER_REGISTRATION)
            continue;
        for (k = 0; k < fresh.entry_count; ++k) {
            const struct setup_entry *e = &fresh.entries[k];
            unsigned n;
            if (!reference_match(&step->object, &e->object, fresh.control_set))
                continue;
            if (e->flags & ENTRY_CLEANUP_OVERFLOW)
                return REASON_CAPACITY;
            if (e->flags & ENTRY_SHARED)
                continue;
            for (n = 0; n < SETUP_RELATED_LIMIT && e->peer_cleanup_owner[n][0]; ++n) {
                reason = cleanup_notice(w, notices, NULL, fresh.root, e->peer_cleanup_owner[n]);
                if (reason != REASON_NONE)
                    return reason;
            }
        }
    }
    return REASON_NONE;
}

static struct setup_result guard_result(const struct setup_apply_port *p,
                                        struct setup_workspace *w,
                                        const struct setup_progress *j,
                                        enum setup_reason reason, int pending)
{
    struct setup_result r = report(w, reason == REASON_OWNER ? EXIT_OWNER : EXIT_REFUSED,
                                   reason, j, 0);
    r.recover_own = pending;
    if (pending && (j->cursor || j->reverse_end) &&
        (reason == REASON_OWNER || j->phase == FORWARD))
        r.code = EXIT_FAILED;
    if (reason == REASON_OWNER) {
        struct setup_system fresh;
        const char *owner = r.other_owner;
        unsigned i;
        clear(&fresh, sizeof(fresh));
        if (p->facts(p->context, &fresh) == PORT_OK && fresh.dependency_owner[0])
            owner = fresh.dependency_owner;
        else if (!owner[0])
            owner = w->saved.plan.provider.owner;
        if (owner != r.other_owner) {
            clear(r.other_owner, sizeof(r.other_owner));
            for (i = 0; i + 1 < sizeof(r.other_owner) && owner[i]; ++i)
                r.other_owner[i] = owner[i];
        }
        if (r.code == EXIT_OWNER && !pending) {
            for (i = 0; i < w->saved.plan.count; ++i)
                if (j->observed[i] == RESTORED)
                    r.code = EXIT_FAILED;
        }
    }
    return r;
}

static enum setup_reason provider_start_check(const struct setup_apply_port *p,
    const struct setup_plan *a, struct setup_system *fresh)
{
    const struct setup_provider_row *row;
    enum setup_reason reason;
    clear(fresh, sizeof(*fresh));
    if (p->facts(p->context, fresh) != PORT_OK || !fresh->inventory_complete)
        return REASON_EVIDENCE;
    reason = setup_provider_row(fresh, &row);
    if (reason != REASON_NONE || !row || !setup_provider_plan_valid(fresh, a))
        return reason == REASON_NONE ? REASON_REQUEST : reason;
    return setup_provider_reason(fresh->provider->checks->start_check(
        fresh->provider, row, fresh, a), 0);
}

/* The adapter holds the deletion of the serial service while its key has
 * foreign content. No restart helps: the user removes that content, so the
 * result names the key. */
static int serial_key_held(const struct setup_apply_port *p, const struct setup_step *s, int inverse)
{
    return s->action == STEP_WRITE && s->object.kind == OBJ_SERVICE &&
           s->component == CMP_SERIAL &&
           (inverse ? s->inverse.presence : s->intended.presence) == STATE_ABSENT &&
           qualify_status(p, s, inverse, NULL) == PORT_PENDING;
}

static struct setup_result name_serial_key(const struct setup_apply_port *p, struct setup_result r)
{
    static const struct setup_object key = { OBJ_KEY, SETUP_TSER_KEY, "" };
    struct setup_system fresh;
    /* The guard holds an unreadable key too. Only a reading that found
     * foreign content says that it is another program's. */
    clear(&fresh, sizeof(fresh));
    if (!p->facts || p->facts(p->context, &fresh) != PORT_OK ||
        !(fresh.serial_key & SERIAL_KEY_FOREIGN)) {
        r.reason = REASON_EVIDENCE;
        return r;
    }
    r.reason = REASON_OWNER;
    r.retained = &key;
    return r;
}

/* A write whose inverse gives a port back: the enable of a service is
 * undone to disabled, and a driver Setup disabled is enabled again. */
static int port_back(const struct setup_step *s)
{
    if (s->action != STEP_WRITE || !s->ownership || s->provider.owner[0] ||
        s->inverse.presence != STATE_PRESENT)
        return 0;
    if (s->object.kind == OBJ_SERVICE)
        return s->inverse.type == SETUP_SERVICE_DATA && s->inverse.length >= 3 &&
               s->inverse.bytes[0] == 4;
    if (s->object.kind == OBJ_START)
        return s->intended.presence == STATE_PRESENT && s->intended.bytes[0] == 4;
    return s->object.kind == OBJ_VALUE && setup_hosted_of(s->component) &&
           same_text(s->object.name, setup_hosted_of(s->component)->key) &&
           same_text(s->object.value, "Start") && s->inverse.bytes[0] == 4;
}

/* NT 3.1 to 4.0: an undo gives the ports back before it touches a file or
 * another service, so that nothing held further on leaves the PC without a
 * keyboard or a mouse. The reversal that follows finds these writes made.
 * Where one cannot be made, the component's earlier writes are left to it,
 * so its own driver is not disabled with the replaced one still off.
 * Returns whether the next start loads the ports given back: also for
 * writes an earlier run of this boot made. With loaded, Windows has started
 * since the journal was last written, so an earlier run's writes are loaded;
 * observed keeps that, so that a second run does not ask again. */
static int give_ports_back(const struct setup_apply_port *p, const struct setup_workspace *w,
                           struct setup_progress *j, int loaded)
{
    unsigned i, held = 0;
    int given = 0;
    if (w->facts.os < OS_NT31 || w->facts.os > OS_NT40)
        return 0;
    for (i = j->cursor; i; --i) {
        const struct setup_step *s = &w->saved.steps[i - 1];
        unsigned char details[SETUP_INF_RELATED_LIMIT];
        enum setup_reason denied = REASON_NONE;
        enum outcome effect;
        if (!port_back(s) || (held & s->component) || j->observed[s->after] >= SHELL_ABSENT)
            continue;
        clear(details, sizeof(details));
        effect = inverse_write(p, w, s, 0, w->saved.transaction, details, &denied);
        if (effect == GOOD) {
            j->observed[s->after] = RESTORED;
            given = 1;
        } else if (effect == NOT_WRITTEN) {
            if (loaded)
                j->observed[s->after] = AT_ORIGINAL;
            else if (j->observed[s->after] != AT_ORIGINAL)
                given = 1;
        } else
            held |= s->component;
    }
    return given;
}

static struct setup_entry *inventory_file(struct setup_generation *g,
                                          const struct setup_object *o)
{
    unsigned i;
    for (i = 0; i < g->count; ++i)
        if (same_object(&g->entries[i].object, o))
            return &g->entries[i];
    return NULL;
}

/* Record 0011 section 7.6.2: the saved copy is not good, and what is at the
 * name is the newer file of Setup's own that replaced Setup's own. A file
 * that was there before Setup came is never given up this way. */
static int copy_lost(const struct setup_apply_port *p, struct setup_workspace *w,
                     const struct setup_step *s)
{
    const struct setup_entry *e;
    struct setup_snapshot now;
    if (w->facts.os < OS_NT31 || w->facts.os > OS_NT40 || w->saved.plan.provider.owner[0] ||
        s->action != STEP_WRITE || s->object.kind != OBJ_FILE || s->object.value[0] ||
        s->inverse.presence != STATE_PRESENT || s->intended.presence != STATE_PRESENT ||
        same(&s->inverse, &s->intended))
        return 0;
    e = inventory_file(&w->inventory, &s->object);
    return e && (e->flags & ENTRY_OWNED) && !(e->flags & ENTRY_SHARED) &&
           same(&e->installed, &s->inverse) && !same(&e->original, &s->inverse) &&
           !image_ok(p, &s->object, &s->inverse) && image_ok(p, &s->object, &s->intended) &&
           read_target(p, &s->object, &now) == PORT_OK && same(&now, &s->intended);
}

/* From the mark on the newer file is what the undo of that step ends with.
 * The saved plan in memory says so for every check that follows; the stored
 * one is not written again. */
static void kept_copies(struct setup_workspace *w, const struct setup_progress *j)
{
    unsigned i;
    for (i = 0; i < w->saved.plan.count; ++i)
        if (j->observed[i] == COPY_KEPT)
            w->saved.steps[i].inverse = w->saved.steps[i].intended;
}

/* The components whose driver file stayed. */
static unsigned kept_components(const struct setup_workspace *w, const struct setup_progress *j)
{
    unsigned i, kept = 0;
    for (i = 0; i < w->saved.plan.count; ++i)
        if (j->observed[i] == COPY_KEPT)
            kept |= w->saved.steps[i].component;
    return kept & ~(unsigned)CMP_COMMON;
}

/* The record again, under the same generation number, with the kept files
 * as their installed state: a later run would else find them changed. */
static int publish_kept(const struct setup_apply_port *p, struct setup_workspace *w,
                        const struct setup_progress *j)
{
    struct setup_generation *g = &w->candidate;
    struct setup_header h;
    unsigned i;
    int any = 0;
    *g = w->inventory;
    for (i = 0; i < w->saved.plan.count; ++i) {
        const struct setup_step *s = &w->saved.steps[i];
        struct setup_entry *e;
        struct setup_snapshot now;
        if (j->observed[i] != COPY_KEPT)
            continue;
        /* One changed since the mark stays with the open record. */
        e = inventory_file(g, &s->object);
        if (!e || !flush_target(p, &s->object) ||
            read_target(p, &s->object, &now) != PORT_OK || !same(&now, &s->intended))
            return 0;
        e->live = e->installed = s->intended;
        e->flags |= ENTRY_KEPT_COPY;
        any = 1;
    }
    if (!any)
        return 1;
    g->checksum = generation_checksum(g);
    h = w->headers[w->published];
    h.bank = 1 - h.bank;
    h.generation = g->generation;
    h.digest = g->checksum;
    if (!persist(p, generation_bank(h.bank), g, sizeof(*g)) ||
        valid_generation(p, w, &w->inventory, &h, NULL) != 1)
        return 0;
    return write_header(p, w, &h) && write_header(p, w, &h);
}

static struct setup_result execute(const struct setup_apply_port *p, struct setup_workspace *w,
                                   struct setup_progress j, enum setup_mode mode,
                                   int continuing, int cancel, unsigned recovery_consent)
{
    struct setup_plan a = w->saved.plan;
    enum outcome effect;
    enum setup_reason denied = REASON_NONE;
    enum setup_status verified;
    enum boot_check checked;
    unsigned boundary, i;
    enum setup_reason inverse_denial = REASON_NONE;
    int reverse = 0, prompt = 0, given = 0, owed = 0;
    /* A boot that is not known counts as one that has loaded nothing. */
    int loaded = j.boot && w->facts.boot && j.boot != w->facts.boot;
    struct setup_result notices = result(EXIT_DONE, REASON_NONE);
    a.root = w->saved.root;
    a.steps = w->saved.steps;
    cancel |= j.scm_cancel != 0;
    kept_copies(w, &j);
    if (j.phase == CLOSED) {
        if (!close_journal(p, w, &j))
            goto failed;
        if (w->inventory.generation == w->saved.transaction)
            return report(w, a.blocked ? EXIT_PENDING : EXIT_DONE, a.reason, &j, 0);
        notices = recovery_result(w, &j, 0);
        notices.undone = 1;
        notices.kept_components = kept_components(w, &j);
        return notices;
    }
    if (j.phase == BOOTSTRAP) {
        if ((cancel || j.bootstrap_undo) && a.provider.owner[0] &&
            w->saved.new_identity) {
            if (!undo_provider_bootstrap(p, w, &j) || !close_journal(p, w, &j))
                goto failed;
            return recovery_result(w, &j, 0);
        }
        if ((cancel || j.bootstrap_undo) && w->saved.bootstrap.related_count) {
            j.bootstrap_undo = 1;
            if (!intent(p, w, &j) ||
                undo_partial_keys(p, &w->saved.bootstrap, &j.bootstrap_residuals) != GOOD ||
                !close_journal(p, w, &j))
                goto failed;
            return recovery_result(w, &j, 0);
        }
        if (cancel && !w->facts.identity) {
            if (!close_journal(p, w, &j))
                goto failed;
            return recovery_result(w, &j, 0);
        }
        if (continuing && !cancel) {
            struct setup_system fresh;
            enum setup_reason reason = REASON_NONE;
            if (!ok(p->revalidate(p->context, &a, 0)))
                reason = REASON_STALE;
            else if (a.provider.owner[0])
                reason = provider_start_check(p, &a, &fresh);
            else if (!setup_provider_plan_valid(&w->facts, &a))
                reason = REASON_REQUEST;
            if (reason != REASON_NONE)
                return guard_result(p, w, &j, reason, 1);
            continuing = 0;
        }
        if (identity(p, w) != GOOD)
            goto failed;
        w->facts.identity = w->saved.new_identity;
        j.phase = FORWARD;
        if (!intent(p, w, &j))
            goto failed;
    }
    if (cancel && a.provider.owner[0] && j.forward_only && j.phase != SCM_PENDING) {
        if (j.phase == FINAL && w->inventory.generation == w->saved.transaction)
            return reverse_pending(w, &j);
        j.forward_only = 0;
    }
    if (j.phase == FINAL && (w->inventory.generation == w->saved.transaction ||
                            j.forward_only || (j.retirement_armed && !cancel)))
        goto publish;

    /* Reconcile an SCM deletion before deciding which direction to take. */
    if (j.phase == SCM_PENDING ||
        (j.phase == FORWARD && j.inflight && scm_delete(&a.steps[j.inflight - 1]))) {
        const struct setup_step *s = &a.steps[j.inflight - 1];
        struct setup_snapshot now;
        enum setup_status read = read_target(p, &s->object, &now);
        if (read != PORT_OK && read != PORT_PENDING)
            goto failed;
        if (j.phase == SCM_PENDING || read == PORT_PENDING ||
            (read == PORT_OK && same(&now, &s->intended))) {
            j.phase = SCM_PENDING;
            j.forward_only = 1;
            j.scm_cancel = cancel && a.provider.owner[0];
            if (!intent(p, w, &j))
                goto failed;
            effect = pending_delete(p, s);
            if (effect == WAITING) {
                if (cancel)
                    return reverse_pending(w, &j);
                goto scm_restart;
            }
            if (cancel && effect != GOOD && effect != NOT_WRITTEN)
                return reverse_pending(w, &j);
            if ((effect != GOOD && effect != NOT_WRITTEN) ||
                (!cancel && !ok(p->revalidate(p->context, &a, effect == GOOD ? j.inflight : j.cursor))))
                goto failed;
            if (trigger_state(p, w, &j, 1) != GOOD)
                goto failed;
            j.trigger_phase = TRIGGER_NONE;
            j.trigger_value = absent;
            j.phase = FORWARD;
            j.observed[s->after] = effect == GOOD ? VERIFIED : UNTOUCHED;
            if (effect == GOOD)
                j.cursor = j.inflight;
            j.inflight = 0;
            j.scm_cancel = 0;
            if (cancel)
                j.forward_only = 0;
            if (!intent(p, w, &j))
                goto failed;
            if (cancel)
                goto recover;
            continuing = 0;
        }
    }
    if (j.phase == SELF_PENDING ||
        (j.phase == FORWARD && a.count && a.steps[a.count - 1].final_deferred &&
         j.cursor + (j.inflight > j.cursor) == a.count &&
         !(p->simple_shell && retry_held(&w->saved, &j)))) {
        const struct setup_step *s = &a.steps[a.count - 1];
        const struct setup_effect *q = &s->related[0];
        struct setup_snapshot queue;
        if (read_target(p, &q->object, &queue) != PORT_OK)
            goto failed;
        if (j.boot != w->facts.boot && same(&queue, &q->inverse) &&
            durable_same(p, &s->object, &s->expected)) {
            /* The boot happened before the schedule took effect. Retry only
             * with a fresh independent continuation. */
            if (trigger_state(p, w, &j, 1) != GOOD)
                goto failed;
            j.phase = FORWARD;
            j.cursor = a.count - 1;
            j.observed[s->after] = UNTOUCHED;
            j.inflight = 0;
            j.boot = w->facts.boot;
            j.forward_only = 1;
            j.trigger_phase = TRIGGER_NONE;
            j.trigger_value = absent;
            if (!intent(p, w, &j))
                goto failed;
        } else if (j.phase == SELF_PENDING || same(&queue, &q->intended) ||
                   j.boot != w->facts.boot) {
            j.cursor = a.count;
            j.observed[s->after] = DEFERRED;
            j.inflight = 0;
            j.phase = SELF_PENDING;
            j.forward_only = 1;
            if (!intent(p, w, &j))
                goto failed;
            if (same(&queue, &q->intended)) {
                if (!durable_same(p, &q->object, &q->intended))
                    goto failed;
                if (j.boot != w->facts.boot) {
                    struct setup_snapshot now;
                    if (read_target(p, &j.trigger, &now) != PORT_OK)
                        goto failed;
                    if (same(&now, &absent) &&
                        (prepare_trigger(p, w, &j, 1) != GOOD || j.trigger_phase != TRIGGER_OWNED))
                        goto failed;
                }
                return pending_restart_result(w, &j);
            }
            if (j.boot == w->facts.boot || !same(&queue, &q->inverse) ||
                !ok(p->barrier(p->context)) || !durable_same(p, &q->object, &q->inverse) ||
                !durable_same(p, &s->object, &s->intended))
                goto failed;
            if (trigger_state(p, w, &j, 1) != GOOD)
                goto failed;
            j.phase = FINAL;
            j.observed[s->after] = VERIFIED;
            if (!intent(p, w, &j))
                goto failed;
            goto publish;
        }
    }
    if (j.phase == REVERSE && j.queued_inverse && j.boot != w->facts.boot) {
        j.phase = WAIT_FILE;
        if (!intent(p, w, &j))
            goto failed;
    }
    if (j.phase == FORWARD && !j.forward_only && j.boot != w->facts.boot &&
        (j.cursor > j.forward_start || j.inflight)) {
        unsigned applied = j.inflight ? j.inflight : j.cursor;
        for (i = j.forward_start; i < applied; ++i)
            if (a.steps[i].ownership || a.steps[i].action == STEP_DEFER_FILE)
                break;
        for (boundary = applied; boundary < a.count; ++boundary)
            if (a.steps[boundary].action == STEP_RESTART)
                break;
        if (boundary < a.count) {
            j.forward_boot[boundary] = j.boot;
            j.forward_booted[boundary] = 1;
        }
        if (i < applied) {
            if (boundary == a.count)
                goto failed;
            j.boundary = boundary + 1;
            j.phase = WAIT_FORWARD;
            checked = lkg_forward_images(p, w, &j, applied);
            if (checked == BOOT_FAILED)
                return guard_result(p, w, &j, REASON_EVIDENCE, 1);
            if (checked == BOOT_OK)
                checked = verify_boot(p, w, &j, mode, applied);
            if (checked == BOOT_QUEUE) {
                j.phase = FORWARD;
                j.boundary = 0;
                goto queue_restart;
            }
            if (checked == BOOT_PENDING)
                return report(w, EXIT_PENDING, REASON_PENDING, &j, 0);
            if (checked == BOOT_FAILED) {
                j.observed[j.boundary - 1] = WRITE_FAILED;
                goto failed;
            }
            /* An observed early boot still recovers interrupted APPLY. */
            j.phase = REVERSE;
            j.boundary = 0;
        }
    }
    if (j.phase == WAIT_FILE) {
        const struct setup_step *s = &a.steps[j.cursor - 1];
        const struct setup_effect *q = &s->related[0];
        struct setup_snapshot queue;
        reverse = 1;
        if (j.boot == w->facts.boot) {
            if (!intent(p, w, &j) || trigger_state(p, w, &j, 0) != GOOD || !rearm(p, w, &j, mode))
                goto failed;
            return recovery_result(w, &j, 1);
        }
        if (!ok(p->barrier(p->context)) || !flush_target(p, &q->object) ||
            read_target(p, &q->object, &queue) != PORT_OK)
            goto failed;
        if (queue.presence == STATE_PRESENT) {
            const struct setup_snapshot inverse = inverse_queue_image(s);
            if (!same(&queue, &inverse))
                goto failed;
            reverse = 1;
            goto queue_restart;
        }
        if (!same(&queue, &absent))
            goto failed;
        if (!flush_target(p, &s->object) || read_target(p, &s->object, &queue) != PORT_OK)
            goto failed;
        if (!same(&queue, &s->inverse)) {
            if (!same(&queue, &s->intended))
                goto failed;
            /* The queue intent reached disk but its write did not. */
            j.phase = REVERSE;
            j.boundary = 0;
            j.queued_inverse = 0;
            if (!intent(p, w, &j))
                goto failed;
            goto recover;
        }
        verified = j.boundary ? verify_input(p, &a.steps[j.boundary - 1], 0, mode) :
                   p->targets->restart.verify(p->targets->context, VERIFY_BOOT, s->component,
                                              NULL, 0, mode == SETUP_INTERACTIVE);
        if (verified == PORT_PENDING)
            return reverse_pending(w, &j);
        if (verified != PORT_OK || !intent(p, w, &j) || trigger_state(p, w, &j, 1) != GOOD)
            goto failed;
        j.phase = REVERSE;
        j.boundary = 0;
        j.trigger_phase = TRIGGER_NONE;
        j.trigger_value = absent;
        j.observed[s->after] = RESTORED;
        --j.cursor;
        j.queued_inverse = 0;
        if (!intent(p, w, &j))
            goto failed;
    }
    if (j.phase == WAIT_FORWARD || j.phase == WAIT_REVERSE) {
        int advance, handback;
        if (j.forward_only)
            cancel = 0;
        if (j.phase == WAIT_REVERSE) {
            cancel = 0;
            reverse = 1;
        }
        if (!cancel && j.boot == w->facts.boot) {
            if (!intent(p, w, &j) || trigger_state(p, w, &j, 0) != GOOD ||
                !hidi_restart_ready(p, w, &j))
                goto failed;
            if (!rearm(p, w, &j, mode))
                goto failed;
            return j.phase == WAIT_REVERSE ? recovery_result(w, &j, 1) :
                   restart_result(w, &j);
        }
        if (j.phase == WAIT_FORWARD && j.forward_boot[j.boundary - 1] != w->facts.boot)
            j.forward_booted[j.boundary - 1] = 1;
        checked = j.phase == WAIT_FORWARD ? lkg_forward_images(p, w, &j, j.boundary - 1) : BOOT_OK;
        if (checked == BOOT_FAILED)
            return guard_result(p, w, &j, REASON_EVIDENCE, 1);
        if (checked == BOOT_OK)
            checked = cancel && j.boot == w->facts.boot ? BOOT_MISMATCH :
                      verify_boot(p, w, &j, mode, j.phase == WAIT_FORWARD ?
                                   j.boundary - 1 : j.reverse_end);
        if (a.provider.owner[0] && checked == BOOT_OK && (!cancel || j.phase == WAIT_REVERSE)) {
            enum setup_reason reason = provider_verify(p, &a, &a.steps[j.boundary - 1],
                                                          j.phase == WAIT_REVERSE);
            if (reason != REASON_NONE)
                return guard_result(p, w, &j, reason, 1);
        }
        if (checked == BOOT_QUEUE)
            goto queue_restart;
        if (j.phase == WAIT_FORWARD && j.forward_only) {
            if (checked == BOOT_MISMATCH && ok(p->revalidate(p->context, &a, j.forward_start)) &&
                retry_retired_files(p, w, &a, &j) == GOOD) {
                /* The retried files share the boundary with the forward
                 * steps since forward_start, which can enable RDCHIDI. */
                if (trigger_state(p, w, &j, 1) != GOOD ||
                    arm(p, w, &j, WAIT_FORWARD, j.boundary, mode) != GOOD ||
                    !hidi_restart_ready(p, w, &j))
                    goto failed;
                return restart_result(w, &j);
            }
        }
        if (checked == BOOT_PENDING)
            return reverse ? reverse_pending(w, &j) :
                   report(w, EXIT_PENDING, REASON_PENDING, &j, 0);
        if (checked == BOOT_FAILED ||
            ((j.phase == WAIT_REVERSE || j.forward_only) && checked != BOOT_OK)) {
            j.observed[j.boundary - 1] = WRITE_FAILED;
            goto failed;
        }
        handback = j.phase == WAIT_FORWARD && checked == BOOT_OK &&
                   (a.steps[j.boundary - 1].handback ||
                    (a.steps[j.boundary - 1].component & w->inventory.handback_verified));
        advance = j.phase == WAIT_FORWARD && (!cancel || handback) && checked == BOOT_OK;
        if (advance && !handback && !ok(p->revalidate(p->context, &a, j.boundary)))
            goto failed;
        if (!advance && j.phase == WAIT_FORWARD &&
            (inverse_consent(a.steps, &j) & ~recovery_consent))
            return result(EXIT_REFUSED, REASON_CONSENT);
        if (advance) {
            for (i = j.forward_start; i < j.boundary; ++i)
                if (j.observed[i] == DEFERRED || i + 1 == j.boundary)
                    j.observed[i] = VERIFIED;
        }
        if (handback) {
            j.forward_only = 1;
            j.cursor = j.forward_start = j.boundary;
            j.boundary = 0;
            j.boot = w->facts.boot;
            j.phase = FORWARD;
            if (!intent(p, w, &j))
                goto failed;
            continuing = 1;
        } else {
            if ((j.phase == WAIT_FORWARD && j.forward_only && !advance) ||
                !intent(p, w, &j) || trigger_state(p, w, &j, 1) != GOOD)
                goto failed;
            j.trigger_phase = TRIGGER_NONE;
            j.trigger_value = absent;
            if (j.phase == WAIT_REVERSE) {
                j.boot = w->facts.boot;
                j.phase = REVERSE;
            } else if (advance) {
                j.cursor = j.boundary;
                j.forward_start = j.cursor;
                j.boot = w->facts.boot;
                j.phase = FORWARD;
                continuing = 0;
            } else {
                j.phase = REVERSE;
            }
            j.boundary = 0;
            if (!intent(p, w, &j))
                goto failed;
        }
    }
    if (continuing && j.phase == FORWARD && j.forward_only &&
        !ok(p->revalidate(p->context, &a, j.cursor)))
        goto failed;
    if (j.phase == FORWARD && j.forward_only && !j.inflight &&
        j.trigger_phase != TRIGGER_NONE) {
        if (trigger_state(p, w, &j, 1) != GOOD)
            goto failed;
        j.trigger_phase = TRIGGER_NONE;
        j.trigger_value = absent;
        if (!intent(p, w, &j))
            goto failed;
    }
    if (j.phase == FORWARD && j.forward_only && j.inflight &&
        shell_item_step(&a.steps[j.inflight - 1])) {
        /* An interrupted shell item takes the same settlement, qualification
         * and readback as a first attempt; its readback alone proves nothing. */
        const struct setup_step *s = &a.steps[j.inflight - 1];
        /* The early-NT list work is repeated; it creates or removes only
         * what its list still lacks or holds. */
        j.observed[s->after] = !p->simple_shell ? apply_shell_item(p, w, s, 1) :
            simple_shell_state(p->simple_shell(p->context, &a, s->retirement ?
                                               SHELL_LIST_REMOVE : SHELL_LIST_CREATE,
                                               w->saved.transaction));
        j.cursor = j.inflight;
        j.inflight = 0;
        if (!intent(p, w, &j))
            goto failed;
    }
    if (j.phase == FORWARD && j.forward_only && j.inflight) {
        const struct setup_step *s = &a.steps[j.inflight - 1];
        struct setup_snapshot now;
        if (value_keys(s) && finish_value_keys(p, s) != GOOD)
            goto failed;
        if (s->action == STEP_WRITE && s->object.kind == OBJ_FILE && p->file_intermediate &&
            read_target(p, &s->object, &now) == PORT_OK &&
            !same(&now, &s->expected) && !same(&now, &s->intended) &&
            p->file_intermediate(p->context, s, &now) == PORT_OK &&
            (!images_ok(p, s, NULL) || !qualify_set(p, s, 0) ||
             !hidi_mutation_ready(p, w, s, 0) ||
             replace(p, &s->object, &s->intended, &now) != GOOD))
            goto failed;
        if ((s->action == STEP_DEFER_FILE &&
             durable_same(p, &s->related[0].object, &s->related[0].intended)) ||
            (s->action != STEP_STOP_AGENT &&
             durable_same(p, &s->object, &s->intended) &&
             (check_related(p, s, 1, 0, NULL) == GOOD ||
              (s->action == STEP_DEFER_FILE && j.boot != w->facts.boot &&
               durable_same(p, &s->related[0].object, &s->related[0].inverse))) &&
             service_live(p, s, &s->intended) == GOOD)) {
            j.observed[s->after] = s->action == STEP_DEFER_FILE ? DEFERRED : VERIFIED;
            j.cursor = j.inflight;
            j.inflight = 0;
            if (!intent(p, w, &j))
                goto failed;
        }
    }
    /* A stop that returned pending is still in flight. Ordinary continuation
     * asks for the live state again through the forward step and moves on
     * once the monitor is gone; cancellation keeps the reversal below. */
    if (continuing && !cancel && j.phase == FORWARD && !j.forward_only &&
        j.inflight && j.inflight == j.cursor + 1 &&
        a.steps[j.inflight - 1].action == STEP_STOP_AGENT) {
        if (!ok(p->revalidate(p->context, &a, j.cursor)))
            goto recover;
        continuing = 0;
    }
    if ((!continuing || j.forward_only) && j.phase == FORWARD) {
        while (j.cursor < a.count) {
            const struct setup_step *s = &a.steps[j.cursor];
            if (final_cleanup(s)) {
                j.cursor = s->id;
                continue;
            }
            if (retry_record_step(s) && retry_held(&w->saved, &j)) {
                /* A self-removal continuation has nothing left to remove. */
                if (s->final_deferred) {
                    if (trigger_state(p, w, &j, 1) != GOOD)
                        goto failed;
                    j.trigger_phase = TRIGGER_NONE;
                    j.trigger_value = absent;
                }
                j.observed[s->after] = AT_ORIGINAL;
                j.cursor = s->id;
                if (!checkpoint(p, w, &j))
                    goto failed;
                continue;
            }
            if (s->action == STEP_RESTART) {
                if (arm(p, w, &j, WAIT_FORWARD, s->id, mode) != GOOD ||
                    !hidi_restart_ready(p, w, &j))
                    goto failed;
                return restart_result(w, &j);
            }
            if (a.steps[a.count - 1].final_deferred && j.trigger_phase != TRIGGER_OWNED &&
                !(p->simple_shell && retry_held(&w->saved, &j))) {
                for (i = j.cursor; i < a.count && a.steps[i].action != STEP_RESTART; ++i)
                    ;
                if (i == a.count) {
                    if (prepare_trigger(p, w, &j, 1) != GOOD ||
                        j.trigger_phase != TRIGGER_OWNED)
                        goto failed;
                }
            }
            if (stop_held(w, &a, &j)) {
                j.observed[s->after] = DEFERRED;
                if (!intent(p, w, &j))
                    goto failed;
                return pending_restart_result(w, &j);
            }
            if (s->provider.owner[0]) {
                enum setup_reason reason = provider_guard_reason(p, s, 0);
                if (reason != REASON_NONE)
                    return guard_result(p, w, &j, reason, 1);
            }
            if (shell_item_step(s) && p->simple_shell) {
                enum setup_status status;
                if (!first_shell_step(&a, j.cursor)) {
                    for (i = 0; !shell_item_step(&a.steps[i]); ++i)
                        ;
                    j.observed[s->after] = j.observed[i];
                }
                else {
                    /* The work kind follows the step: a retirement removes the list.
                     * An interruption during the work leaves the step started, so
                     * a reverse still reaches the list. */
                    j.inflight = s->id;
                    j.observed[s->after] = STARTED;
                    if (!intent(p, w, &j))
                        goto failed;
                    status = p->simple_shell(p->context, &a,
                                             s->retirement ? SHELL_LIST_REMOVE : SHELL_LIST_CREATE,
                                             w->saved.transaction);
                    j.observed[s->after] = simple_shell_state(status);
                    j.inflight = 0;
                }
                j.cursor = s->id;
                if (!checkpoint(p, w, &j))
                    goto failed;
                continue;
            }
            if (shell_item_step(s)) {
                j.inflight = s->id;
                j.observed[s->after] = STARTED;
                if (!intent(p, w, &j))
                    goto failed;
                j.observed[s->after] = apply_shell_item(p, w, s, 0);
                j.cursor = s->id;
                j.inflight = 0;
                if (!checkpoint(p, w, &j))
                    goto failed;
                continue;
            }
            (void)stop_agent_again(p, a.steps, j.cursor, 0);
            effect = precheck(p, s, &denied);
            if (denied != REASON_NONE)
                return guard_result(p, w, &j, denied, 1);
            if (effect == WAITING) {
                if (serial_key_held(p, s, 0)) {
                    j.observed[s->after] = STARTED;
                    return name_serial_key(p, report(w, EXIT_PENDING, REASON_PENDING, &j, 0));
                }
                if (scm_delete(s)) {
                    j.inflight = s->id;
                    j.observed[s->after] = STARTED;
                    j.phase = SCM_PENDING;
                    j.forward_only = 1;
                    goto scm_restart;
                }
                j.observed[s->after] = STARTED;
                return report(w, EXIT_PENDING, REASON_PENDING, &j, 0);
            }
            if (effect == STOP) {
                j.observed[s->after] = WRITE_FAILED;
                goto failed;
            }
            if (effect != GOOD)
                break;
            /* The boot of each stop attempt is journaled before its close
             * can be posted. */
            if (s->action == STEP_STOP_AGENT)
                j.boot = w->facts.boot;
            j.inflight = s->id;
            j.observed[s->after] = STARTED;
            if (!intent(p, w, &j))
                goto failed;
            j.member_step = s->id;
            clear(j.member_status, sizeof(j.member_status));
            effect = forward_write(p, w, s, j.member_status, &denied);
            if (denied != REASON_NONE && effect != BAD)
                return guard_result(p, w, &j, denied, 1);
            if (effect == STOP) {
                j.observed[s->after] = WRITE_FAILED;
                goto failed;
            }
            if (effect == REBOOT && s->action == STEP_STOP_AGENT) {
                /* The journal keeps the unconfirmed cleanup apart from a
                 * stop still in progress until Windows restarts. */
                j.observed[s->after] = DEFERRED;
                if (!intent(p, w, &j))
                    goto failed;
                return pending_restart_result(w, &j);
            }
            if (effect == WAITING && s->action == STEP_STOP_AGENT) {
                /* No close was posted: the next run retries as usual. */
                j.observed[s->after] = UNTOUCHED;
                if (!intent(p, w, &j))
                    goto failed;
            }
            if (effect == WAITING) {
                if (scm_delete(s)) {
                    j.phase = SCM_PENDING;
                    j.forward_only = 1;
                    goto scm_restart;
                }
                return report(w, EXIT_PENDING, REASON_PENDING, &j, 0);
            }
            if (effect == GOOD && s->final_deferred) {
                j.phase = SELF_PENDING;
                j.forward_only = 1;
                j.cursor = s->id;
                j.observed[s->after] = DEFERRED;
                j.inflight = 0;
                if (!intent(p, w, &j))
                    goto failed;
                return pending_restart_result(w, &j);
            }
            if (effect == NOT_WRITTEN) {
                j.observed[s->after] = AT_ORIGINAL;
                j.inflight = 0;
            }
            if (effect == PROMPTED) {
                prompt = 1;
                break;
            }
            if (effect == BAD || effect == NOT_WRITTEN)
                break;
            j.observed[s->after] = s->action == STEP_DEFER_FILE ? DEFERRED : VERIFIED;
            j.cursor = s->id;
            j.inflight = 0;
            if (!checkpoint(p, w, &j))
                goto failed;
        }
        if (j.cursor == a.count) {
            j.phase = FINAL;
            if (!intent(p, w, &j))
                goto failed;
            goto publish;
        }
    }
recover:
    if (j.forward_only)
        goto failed;
    /* Reversal would restart the monitor and close the journal, and a later
     * transaction in this boot could then pass a release still unconfirmed.
     * Cancellation and recovery complete after Windows restarts; the
     * journal keeps the requested direction, so the run after the restart
     * reverses without being asked again. */
    if (stop_held(w, &a, &j)) {
        j.observed[a.steps[j.inflight - 1].after] = DEFERRED;
        j.scm_cancel = 1;
        if (!intent(p, w, &j))
            goto failed;
        return pending_restart_result(w, &j);
    }
    j.scm_cancel = 0;
    if (inverse_consent(a.steps, &j) & ~recovery_consent)
        return result(EXIT_REFUSED, REASON_CONSENT);
    reverse = 1;
    j.phase = REVERSE;
    j.retirement_armed = 0;
    if (j.inflight > j.cursor)
        j.cursor = j.inflight;
    j.inflight = 0;
    if (!j.reverse_end)
        j.reverse_end = j.cursor;
    for (i = 0; i < j.cursor; ++i)
        if (copy_lost(p, w, &a.steps[i]))
            j.observed[a.steps[i].after] = COPY_KEPT;
    kept_copies(w, &j);
    /* A newer boot can have loaded either side of a cut between an
     * inverse hive flush and its progress checkpoint. Inspect the range
     * before any inverse here can change the evidence. */
    if (j.boot != w->facts.boot) {
        if (j.cursor && a.steps[j.cursor - 1].action != STEP_RESTART) {
            for (boundary = j.cursor; boundary < a.count; ++boundary)
                if (a.steps[boundary].action == STEP_RESTART)
                    break;
            if (boundary < a.count) {
                const struct setup_step *b = &a.steps[boundary];
                if (b->inverse_after && b->inverse_after <= j.cursor) {
                    checked = boot_images(p, a.steps, b->inverse_after - 1, j.cursor, 0, 0, 0);
                    if (checked == BOOT_OK)
                        checked = boot_status(verify_input(p, b, 0, mode));
                    if (checked == BOOT_PENDING)
                        return reverse_pending(w, &j);
                    if (checked == BOOT_FAILED)
                        goto failed;
                    if (checked == BOOT_OK) {
                        /* The restored image may precede the inverse Start range. */
                        checked = hidi_boot_image(p, w, b->inverse_i2c_verify,
                                                  b->inverse_after - 1);
                        if (checked == BOOT_PENDING)
                            return reverse_pending(w, &j);
                        if (checked != BOOT_OK)
                            goto failed;
                    }
                    j.forward_booted[boundary] = checked != BOOT_OK;
                    j.forward_boot[boundary] = j.forward_booted[boundary] ? j.boot : 0;
                }
            }
        }
        j.boot = w->facts.boot;
    }
    if (!prompt) {
        if (!intent(p, w, &j))
            goto failed;
        given = give_ports_back(p, w, &j, loaded);
        if (!intent(p, w, &j))
            goto failed;
    }
    for (i = 0; i < j.cursor; ++i) {
        const struct setup_step *s = &a.steps[i];
        if (!images_ok(p, s, NULL))
            goto failed;
    }
    if (!intent(p, w, &j) || trigger_state(p, w, &j, 1) != GOOD)
        goto failed;
    j.trigger_value = absent;
    j.trigger_phase = TRIGGER_NONE;
    if (prompt) {
        struct setup_result r = recovery_result(w, &j, 0);
        r.recover_own = 1;
        r.prompt_interrupted = 1;
        return r;
    }
    while (j.cursor) {
        const struct setup_step *s = &a.steps[j.cursor - 1];
        int vanished;
        if (s->action == STEP_RESTART || final_cleanup(s)) {
            j.observed[s->after] = AT_ORIGINAL;
            --j.cursor;
            continue;
        }
        if (shell_item_step(s) && p->simple_shell && !s->retirement &&
            (j.observed[s->after] >= SHELL_ABSENT || j.observed[s->after] == STARTED) &&
            first_shell_step(&a, j.cursor - 1)) {
            /* Best effort: remove the listed items this plan added, the NT 3.x
             * helper included, before its SETUP.EXE is reversed. Items an
             * earlier install created stay listed. */
            enum setup_status status = p->simple_shell(p->context, &a, SHELL_LIST_REVERSE,
                                                       w->saved.transaction);
            unsigned state = status == PORT_OK ? SHELL_ABSENT : simple_shell_state(status);
            for (i = 0; i < a.count; ++i)
                if (shell_item_step(&a.steps[i]) && !a.steps[i].retirement)
                    j.observed[a.steps[i].after] = state;
            --j.cursor;
            if (!checkpoint(p, w, &j))
                goto failed;
            continue;
        }
        /* An interrupted list removal is not undone; its items are reported. */
        if (shell_item_step(s) && p->simple_shell && j.observed[s->after] == STARTED)
            j.observed[s->after] = SHELL_FAILED;
        if (j.observed[s->after] >= SHELL_ABSENT && j.observed[s->after] != COPY_KEPT) {
            --j.cursor;
            continue;
        }
        /* An interrupted or completed shortcut write may still publish. The
         * drivers roll back first; the item is settled, qualified, read and
         * removed below, before the journal can close. */
        if (shell_item_step(s) && !s->retirement && !p->simple_shell) {
            j.observed[s->after] = SHELL_PENDING;
            --j.cursor;
            if (!checkpoint(p, w, &j))
                goto failed;
            continue;
        }
        if (lkg_recovery(w)) {
            checked = lkg_boot_images(p, w, s->id - 1, s->id);
            if (checked == BOOT_PENDING)
                return reverse_pending(w, &j);
            if (checked == BOOT_FAILED)
                return guard_result(p, w, &j, REASON_EVIDENCE, 1);
        }
        if (s->provider.owner[0]) {
            enum setup_reason reason = provider_guard_reason(p, s, 1);
            if (reason != REASON_NONE)
                return guard_result(p, w, &j, reason, 1);
        }
        if (!intent(p, w, &j))
            goto failed;
        j.member_step = s->id;
        clear(j.member_status, sizeof(j.member_status));
        if (s->action == STEP_PROVIDER_REGISTRATION && !s->retirement &&
            s->related[0].inverse.presence == STATE_ABSENT &&
            (!p->arm_retirement ||
             p->arm_retirement(p->context, a.provider.owner, w->saved.transaction) != PORT_OK))
            return guard_result(p, w, &j, REASON_UNQUALIFIED, 1);
        if (stop_agent_again(p, a.steps, j.cursor - 1, 1))
            owed = 1;
        vanished = lkg_undone(p, w, s);
        if (vanished)
            effect = NOT_WRITTEN;
        else if (value_keys(s))
            effect = qualify_status(p, s, 1, &inverse_denial) == PORT_OK ?
                     undo_partial_keys(p, s, &j.key_residuals[s->after]) : STOP;
        else
            effect = inverse_write(p, w, s, j.queued_inverse == s->id, w->saved.transaction,
                                   j.member_status, &inverse_denial);
        if (inverse_denial != REASON_NONE)
            return guard_result(p, w, &j, inverse_denial, 1);
        if (effect == QUEUE_INVERSE) {
            const struct setup_effect *q = &s->related[0];
            struct setup_snapshot inverse = inverse_queue_image(s), now;
            j.queued_inverse = s->id;
            j.boot = w->facts.boot;
            j.boundary = reverse_boundary(w, &j);
            if (!intent(p, w, &j) || !qualify_set(p, s, 1) ||
                !hidi_mutation_ready(p, w, s, 1) ||
                read_target(p, &s->object, &now) != PORT_OK || !same(&now, &s->intended))
                goto failed;
            effect = replace(p, &q->object, &inverse, &absent);
            if (effect == GOOD)
                effect = REBOOT;
        }
        if (shell_item_step(s) && effect != GOOD && effect != NOT_WRITTEN) {
            j.observed[s->after] = effect == WAITING ? SHELL_PENDING : SHELL_FAILED;
            --j.cursor;
            if (!checkpoint(p, w, &j))
                goto failed;
            continue;
        }
        if (effect == WAITING) {
            struct setup_result r = reverse_pending(w, &j);
            /* The ports given back are loaded at the next start. */
            r.restart = given || owed;
            return serial_key_held(p, s, 1) ? name_serial_key(p, r) : r;
        }
        if (effect == DRAIN) {
            if (arm(p, w, &j, REVERSE, 0, mode) != GOOD)
                goto failed;
            return recovery_result(w, &j, 1);
        }
        if (effect == REBOOT) {
            if (arm(p, w, &j, WAIT_FILE, reverse_boundary(w, &j), mode) != GOOD)
                goto failed;
            return recovery_result(w, &j, 1);
        }
        if (effect != GOOD && effect != NOT_WRITTEN) {
            j.observed[s->after] = WRITE_FAILED;
            if (s->provider.owner[0] && scm_delete(s))
                return reverse_pending(w, &j);
            goto failed;
        }
        /* A port given back earlier in this boot is still to be loaded. */
        if (j.observed[s->after] != COPY_KEPT)
            j.observed[s->after] = effect == GOOD ||
                                   (port_back(s) && j.observed[s->after] == RESTORED) ?
                                   RESTORED : AT_ORIGINAL;
        /* A vanished registration has no inverse Start write to load, but
         * another owner's transition in the same interval still needs its
         * boot verification before the journal can close. */
        boundary = reverse_boundary(w, &j);
        if (vanished && !owner_transition(w, &j, boundary))
            boundary = 0;
        /* A cut after the inverse Start flush can leave the write complete
         * without a restart checkpoint. Recheck the restored side before arming. */
        if (boundary && effect == NOT_WRITTEN && !hidi_activation_ready(p, w, s, 1))
            goto failed;
        --j.cursor;
        j.queued_inverse = 0;
        if (boundary) {
            if (arm(p, w, &j, WAIT_REVERSE, boundary, mode) != GOOD ||
                !hidi_restart_ready(p, w, &j))
                goto failed;
            return recovery_result(w, &j, 1);
        }
        if (!checkpoint(p, w, &j))
            goto failed;
    }
    effect = settle_reverse_shell(p, w, &j);
    if (effect == WAITING) {
        struct setup_result r = reverse_pending(w, &j);
        r.restart = owed;
        return r;
    }
    if (effect != GOOD)
        goto failed;
    /* An interrupted first publication may have left only an invalid
     * selector. Its transaction is still the sole authority for cleanup. */
    if (!w->inventory.generation &&
        (!ok(p->erase(p->context, STORE_HEADER0)) ||
         !ok(p->flush(p->context, STORE_HEADER0)) ||
         !ok(p->erase(p->context, STORE_HEADER1)) ||
         !ok(p->flush(p->context, STORE_HEADER1))))
        goto failed;
    if (a.provider.owner[0] && w->saved.new_identity) {
        if (!undo_provider_bootstrap(p, w, &j))
            goto failed;
    } else if (w->saved.bootstrap.related_count) {
        j.phase = BOOTSTRAP;
        j.bootstrap_undo = 1;
        if (!intent(p, w, &j) ||
            undo_partial_keys(p, &w->saved.bootstrap, &j.bootstrap_residuals) != GOOD)
            goto failed;
    }
    if (!publish_kept(p, w, &j) || !close_journal(p, w, &j))
        goto failed;
    {
        struct setup_result done = denied == REASON_NONE ? recovery_result(w, &j, 0) :
                                   guard_result(p, w, &j, denied, 0);
        done.undone = 1;
        done.restart = done.restart || owed;
        done.kept_components = kept_components(w, &j);
        return done;
    }

queue_restart:
    if (trigger_state(p, w, &j, 0) != GOOD)
        goto failed;
    if ((mode == SETUP_INTERACTIVE || p->trigger_unattended) &&
        (j.trigger_phase == TRIGGER_NONE || j.trigger_phase == TRIGGER_CONSUMED) &&
        prepare_trigger(p, w, &j, 1) != GOOD)
        goto failed;
    return reverse ? recovery_result(w, &j, 1) : pending_restart_result(w, &j);

scm_restart:
    if (!flush_target(p, &a.steps[j.inflight - 1].object))
        goto failed;
    if (!intent(p, w, &j))
        goto failed;
    if (trigger_state(p, w, &j, 0) != GOOD)
        goto failed;
    if ((mode == SETUP_INTERACTIVE || p->trigger_unattended) &&
        (j.trigger_phase == TRIGGER_NONE || j.trigger_phase == TRIGGER_CONSUMED) &&
        prepare_trigger(p, w, &j, 1) != GOOD)
        goto failed;
    return pending_restart_result(w, &j);

publish:
    denied = collect_cleanup(p, w, &a, &notices);
    if (denied != REASON_NONE)
        return guard_result(p, w, &j, denied, 1);
    if (!finalize(p, w, &j, &denied)) {
        if (denied != REASON_NONE)
            return guard_result(p, w, &j, denied, 1);
        goto failed;
    }
    {
        struct setup_result done = report(w, a.blocked ? EXIT_PENDING : EXIT_DONE, a.reason, &j, 0);
        if (done.code == EXIT_DONE) {
            done.retained = notices.retained;
            done.removal_command = notices.removal_command;
            done.cleanup_count = notices.cleanup_count;
            done.cleanup_notices = notices.cleanup_notices;
        }
        if (a.request.operation == SETUP_UNINSTALL && !a.provider.owner[0])
            for (i = 0; i < a.count; ++i) {
                const struct setup_step *s = &a.steps[i];
                if (j.observed[i] == VERIFIED && s->action == STEP_INVENTORY &&
                    s->retirement && s->component == CMP_COMMON && !s->owners_after &&
                    s->object.kind == OBJ_FILE && !s->object.value[0] &&
                    same_text(s->object.name, "RDCHID\\SETUP.EXE") &&
                    s->intended.presence == STATE_PRESENT && s->first_original.presence == STATE_ABSENT)
                    done.retained = &s->object;
            }
        return done;
    }

failed:
    return reverse ? recovery_result(w, &j, given) :
           report(w, EXIT_FAILED, REASON_RECOVERY, &j, 0);
}

static int inspect_port(const struct setup_apply_port *p)
{
    return p && p->facts && p->read &&
           p->targets && p->targets->restart.boot;
}

static int apply_port(const struct setup_apply_port *p)
{
    return inspect_port(p) && p->lock && p->unlock && p->targets->restart.verify &&
           p->revalidate &&
           p->guard && p->image && p->save && p->write && p->flush && p->erase && p->barrier;
}

/* The next run goes on with an undo, not with the recorded change. */
int setup_reversing(const struct setup_workspace *w)
{
    unsigned phase = w->progress[w->active].phase;
    /* Only an undo waits for a file at the next start. */
    return phase == REVERSE || phase == WAIT_REVERSE || phase == WAIT_FILE;
}

/* A change that waits for a start of Windows may be finished without the
 * user. One that is being undone, or that stopped before it asked for that
 * start, may not. */
int setup_finishable(const struct setup_workspace *w)
{
    unsigned phase = w->progress[w->active].phase;
    return !setup_reversing(w) && phase != BOOTSTRAP && phase != FORWARD;
}

int setup_undo_waits(const struct setup_workspace *w)
{
    const struct setup_progress *j = &w->progress[w->active];
    return (j->phase == WAIT_REVERSE || j->phase == WAIT_FILE) && j->boot == w->facts.boot;
}

int setup_closed(const struct setup_workspace *w)
{
    return w->progress[w->active].phase == CLOSED;
}

int setup_pending_verification(const struct setup_workspace *w)
{
    unsigned phase = w->progress[w->active].phase;
    return phase == WAIT_FORWARD || phase == WAIT_REVERSE || phase == WAIT_FILE;
}

static enum setup_reason inspect_local(const struct setup_apply_port *p,
                                        struct setup_workspace *w)
{
    enum setup_reason r = admit(p, w);
    return r == REASON_NONE ? load(p, w, NULL) : r;
}

enum setup_status setup_probe_record(const struct setup_apply_port *p,
    struct setup_workspace *w, const struct setup_system *facts, const char *owner, int content)
{
    const struct setup_progress *j;
    w->facts = *facts;
    if (load(p, w, owner) != REASON_NONE)
        return PORT_FAILURE;
    j = &w->progress[w->active];
    if (j->sequence && w->saved.version)
        return PORT_PENDING;
    if ((facts->identity && !w->inventory.generation) ||
        (content && !j->sequence && !w->inventory.generation))
        return PORT_FAILURE;
    return PORT_OK;
}

static struct setup_result named_result(enum setup_exit code, enum setup_reason reason,
                                        const char *owner, int recover)
{
    struct setup_result r = result(code, reason);
    unsigned i;
    for (i = 0; i < sizeof(r.other_owner) - 1 && owner[i]; ++i)
        r.other_owner[i] = owner[i];
    r.recover_own = recover;
    return r;
}

static enum setup_status peers(const struct setup_apply_port *p,
                               const struct setup_system *s, char *owner)
{
    owner[0] = 0;
    if (!p->peer_record)
        return s->provider ? PORT_FAILURE : PORT_OK;
    return p->peer_record(p->context, s, owner);
}

struct setup_result setup_inspect(const struct setup_apply_port *p, struct setup_workspace *w,
                                  struct setup_stamp *stamp)
{
    enum setup_reason r;
    const struct setup_progress *j;
    char owner[SETUP_PROVIDER_ID];
    enum setup_status peer;
    if (!stamp)
        return result(EXIT_REFUSED, REASON_EVIDENCE);
    stamp->sequence = stamp->checksum = 0;
    if (!w || !inspect_port(p))
        return result(EXIT_REFUSED, REASON_EVIDENCE);
    r = inspect_local(p, w);
    if (r == REASON_NONE) {
        j = &w->progress[w->active];
        if (j->sequence && w->saved.version) {
            stamp->sequence = j->sequence;
            stamp->checksum = j->checksum;
        }
    }
    if (r != REASON_NONE)
        return result(EXIT_REFUSED, r);
    peer = peers(p, &w->facts, owner);
    if (peer != PORT_OK && peer != PORT_PENDING) {
        stamp->sequence = stamp->checksum = 0;
        return named_result(EXIT_REFUSED, REASON_RECORD, owner, 0);
    }
    if (peer == PORT_PENDING && !stamp->sequence)
        return named_result(EXIT_DONE, REASON_PENDING, owner, 0);
    return result(stamp->sequence ? EXIT_PENDING : EXIT_DONE,
                  stamp->sequence ? REASON_PENDING : REASON_NONE);
}

int setup_calibration_installed(const struct setup_workspace *w)
{
    const struct setup_progress *j = &w->progress[w->active];
    const struct setup_header *h = &w->headers[w->published];
    const struct setup_header *other = &w->headers[1 - w->published];

    unsigned i;
    for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i)
        if (j->calibration_waiting[i].generation > w->inventory.generation ||
            (j->calibration_waiting[i].scope & ~w->inventory.components))
            return 0;
    return h->sequence && other->sequence && h->sequence - 1 == other->sequence &&
           h->bank == other->bank && h->generation == other->generation &&
           h->digest == other->digest && h->generation == w->inventory.generation &&
           !w->saved.version && j->sequence && j->phase == CLOSED &&
           !j->reservation.stage && j->calibration.generation <= w->inventory.generation &&
           w->inventory.generation && !w->inventory.removal_marker &&
           w->inventory.identity == w->facts.identity &&
           w->inventory.control_set == w->facts.control_set &&
           !(j->calibration.scope & ~w->inventory.components);
}

int setup_calibration_permitted(const struct setup_workspace *w, unsigned long current_boot)
{
    const struct setup_progress *j = &w->progress[w->active];
    const struct setup_progress *other = &w->progress[1 - w->active];

    /* A fallback slot must never resurrect a permit after receipt retirement. */
    return current_boot && current_boot == j->boot &&
           setup_calibration_installed(w) && j->calibration.permit &&
           other->phase == CLOSED && other->sequence == j->sequence - 1 &&
           other->boot == j->boot && other->plan_checksum == j->plan_checksum &&
           !other->reservation.stage &&
           equal_bytes(&j->calibration, &other->calibration, sizeof(j->calibration)) &&
           equal_bytes(j->calibration_waiting, other->calibration_waiting,
                       sizeof(j->calibration_waiting)) &&
           j->calibration_consumed == other->calibration_consumed;
}

int setup_calibration_read(const struct setup_apply_port *p, struct setup_workspace *w)
{
    struct setup_system *s;
    if (!w || !inspect_port(p))
        return 0;
    s = &w->facts;
    clear(s, sizeof(*s));
    return p->facts(p->context, s) == PORT_OK &&
           p->targets->restart.boot(p->targets->context, &s->boot, &s->control_set) == PORT_OK &&
           s->control_set && load(p, w, NULL) == REASON_NONE && setup_calibration_installed(w);
}

static int calibration_write_ready(const struct setup_apply_port *p, struct setup_workspace *w)
{
    /* The closed calibration record uses the family installer lock.
     * Core apply admission is for transactions that can change devices. */
    return setup_calibration_read(p, w) && w->facts.native_view &&
           w->facts.administrator && !w->facts.virtualized;
}

int setup_calibration_checkpoint(const struct setup_apply_port *p,
    struct setup_workspace *w, const struct setup_stamp *expected,
    const struct setup_calibration *next, unsigned long calibration_boot)
{
    struct setup_progress j;
    int confirmed = 0;
    enum setup_status lock;

    if (!w || !expected || !next || !valid_calibration(next) || !inspect_port(p) ||
        !p->write || !p->flush || !p->lock || !p->unlock)
        return 0;
    lock = p->lock(p->context);
    if (lock != PORT_OK && lock != PORT_PENDING)
        return 0;
    if (lock == PORT_OK && calibration_write_ready(p, w)) {
        j = w->progress[w->active];
        if (j.sequence == expected->sequence && j.checksum == expected->checksum &&
            j.calibration.stage && next->stage &&
            next->generation == j.calibration.generation && next->scope == j.calibration.scope &&
            !(next->scope & ~w->inventory.components) && !w->inventory.removal_marker &&
            (!next->permit || calibration_boot)) {
            j.calibration = *next;
            if (next->permit)
                j.boot = calibration_boot;
            confirmed = intent(p, w, &j);
        }
    }
    p->unlock(p->context);
    return confirmed;
}

int setup_calibration_first_use(const struct setup_workspace *w)
{
    const struct setup_progress *j = &w->progress[w->active];
    const struct setup_calibration *head = &j->calibration;
    unsigned i;
    if (!setup_calibration_installed(w) || !(w->inventory.components & CMP_SERIAL) ||
        (j->calibration_consumed & CMP_SERIAL))
        return 0;
    for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i)
        if (j->calibration_waiting[i].scope & CMP_SERIAL)
            return 0;
    return !(head->scope & CMP_SERIAL) || (head->stage == 5 && head->ordinary_first_use);
}

int setup_calibration_advance(const struct setup_apply_port *p, struct setup_workspace *w,
                              const struct setup_stamp *expected)
{
    struct setup_progress j;
    unsigned i;
    int confirmed = 0;
    enum setup_status lock;

    if (!w || !expected || !inspect_port(p) ||
        !p->write || !p->flush || !p->lock || !p->unlock)
        return 0;
    lock = p->lock(p->context);
    if (lock != PORT_OK && lock != PORT_PENDING)
        return 0;
    if (lock == PORT_OK && calibration_write_ready(p, w)) {
        j = w->progress[w->active];
        if (j.sequence == expected->sequence && j.checksum == expected->checksum &&
            j.calibration.stage == 5 &&
            j.calibration_waiting[0].stage) {
            if (!j.calibration.ordinary_first_use)
                j.calibration_consumed |= j.calibration.scope;
            for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i)
                *finish_slot(&j, i) = *finish_slot(&j, i + 1);
            clear(finish_slot(&j, i), sizeof(j.calibration));
            j.calibration.last_attempt = j.sequence;
            confirmed = intent(p, w, &j);
        }
    }
    p->unlock(p->context);
    return confirmed;
}

static struct setup_result begin(const struct setup_apply_port *p, struct setup_workspace *w,
                                 const struct setup_plan *a, const struct setup_decision *d)
{
    struct setup_progress j;
    struct setup_saved_plan *stored = &w->saved;
    struct setup_system fresh;
    const struct setup_system *s = &w->facts;
    enum setup_reason r = inspect_local(p, w);
    unsigned i;
    unsigned long digest;
    char owner[SETUP_PROVIDER_ID];
    enum setup_status peer;
    if (r != REASON_NONE)
        return result(EXIT_REFUSED, r);
    peer = peers(p, s, owner);
    if (peer == PORT_PENDING)
        return named_result(EXIT_PENDING, REASON_PENDING, owner, 0);
    if (peer != PORT_OK)
        return named_result(EXIT_REFUSED, REASON_RECORD, owner, 0);
    if (s->dependency_owner[0])
        return named_result(EXIT_OWNER, REASON_OWNER, s->dependency_owner, 0);
    if (w->progress[w->active].sequence && w->saved.version)
        return result(EXIT_PENDING, REASON_PENDING);
    if ((r = setup_authorize(a, d, s->observation, w->inventory.generation)) != REASON_NONE ||
        !same_text(a->root, s->root) || a->identity != s->identity ||
        a->control_set != s->control_set || a->boot != s->boot ||
        !ok(p->revalidate(p->context, a, 0)))
        return result(EXIT_REFUSED, r == REASON_NONE ? REASON_STALE : r);
    if (!setup_provider_plan_valid(s, a))
        return result(EXIT_REFUSED, REASON_REQUEST);
    if (a->provider.owner[0]) {
        r = provider_start_check(p, a, &fresh);
        if (r != REASON_NONE)
            return result(r == REASON_OWNER ? EXIT_OWNER : EXIT_REFUSED, r);
    }
    {
        struct setup_result notices = result(EXIT_DONE, REASON_NONE);
        r = collect_cleanup(p, w, a, &notices);
        if (r != REASON_NONE)
            return result(EXIT_REFUSED, r);
    }
    if (!uninstall_membership(a, &w->inventory))
        return result(EXIT_REFUSED, REASON_REQUEST);
    if (!a->count) {
        w->saved.plan = *a;
        return report(w, a->result, a->reason, NULL, 0);
    }
    if (a->count > SETUP_LIMIT || a->generation >= U32_MAXIMUM)
        return result(EXIT_REFUSED, REASON_CAPACITY);
    if (a->request.previous != w->inventory.components ||
        (s->record_present && (!s->record_valid || !w->inventory.generation)))
        return result(EXIT_REFUSED, REASON_RECORD);
    clear(&j, sizeof(j));
    j.calibration = w->progress[w->active].calibration;
    for (i = 0; i < SETUP_CALIBRATION_LIMIT - 1; ++i)
        j.calibration_waiting[i] = w->progress[w->active].calibration_waiting[i];
    j.calibration_consumed = w->progress[w->active].calibration_consumed;
    j.reservation.scope = p->calibration_scope & a->selected & ~w->inventory.components;
    if (j.reservation.scope &&
        finish_slot(&j, SETUP_CALIBRATION_LIMIT - finish_producers(j.reservation.scope))->stage)
        return result(EXIT_REFUSED, REASON_CALIBRATION_CAPACITY);
    clear(stored, sizeof(*stored));
    stored->version = SETUP_PLAN_FORMAT;
    stored->length = sizeof(*stored);
    stored->plan = *a;
    stored->plan.steps = 0;
    stored->plan.root = 0;
    stored->transaction = a->generation + 1;
    stored->serial = w->progress[w->active].sequence;
    stored->base_digest = w->inventory.checksum;
    if (!s->identity) {
        if (!p->new_identity)
            return result(EXIT_REFUSED, REASON_EVIDENCE);
        stored->new_identity = p->new_identity(p->context);
#if ULONG_MAX > U32_MAXIMUM
        if (stored->new_identity > U32_MAXIMUM)
            return result(EXIT_REFUSED, REASON_EVIDENCE);
#endif
        if (!stored->new_identity)
            return result(EXIT_REFUSED, REASON_EVIDENCE);
    }
    if (stored->new_identity) {
        struct setup_step *id = &stored->bootstrap;
        struct setup_affected set;
        if (!setup_record_identity(a->provider.owner, &id->object))
            return result(EXIT_REFUSED, REASON_REQUEST);
        id->action = STEP_WRITE;
        id->component = CMP_COMMON;
        id->expected = id->inverse = id->first_original = absent;
        id->intended = identity_snapshot(stored->new_identity);
        if (p->targets->registry.describe_keys) {
            if (p->targets->registry.describe_keys(p->targets->context, id, 0, &set) != PORT_OK ||
                set.count > SETUP_RELATED_LIMIT)
                return result(EXIT_REFUSED, REASON_UNQUALIFIED);
            id->related_count = set.count;
            for (i = 0; i < set.count; ++i) {
                id->related[i] = set.related[i];
                id->related[i].owners_after = CMP_COMMON;
            }
        }
        if (!setup_key_effects_valid(id) ||
            (id->related_count && !p->targets->registry.remove_key))
            return result(EXIT_REFUSED, REASON_UNQUALIFIED);
    }
    copy_root(stored->root, a->root);
    for (i = 0; i < stored->plan.count; ++i) {
        const struct setup_step *step = &a->steps[i];
        if (a->provider.owner[0] && step->object.kind == OBJ_PACKAGE &&
            !p->targets->inf.association)
            return result(EXIT_REFUSED, REASON_UNQUALIFIED);
        if (step->action == STEP_PROVIDER_REGISTRATION && !p->arm_retirement &&
            (step->retirement || step->related[0].inverse.presence == STATE_ABSENT))
            return result(EXIT_REFUSED, REASON_UNQUALIFIED);
        if (key_retirement(step) && !p->targets->registry.remove_key)
            return result(EXIT_REFUSED, REASON_UNQUALIFIED);
        if (!shell_item_step(step) && !images_ok(p, step, a->provider.owner[0] ? &fresh : NULL))
            return result(EXIT_REFUSED, REASON_EVIDENCE);
        stored->steps[i] = *step;
    }
    stored->plan.steps = stored->steps;
    stored->plan.root = stored->root;
    digest = setup_plan_digest(&stored->plan);
    stored->plan.steps = NULL;
    stored->plan.root = NULL;
    if (digest != d->plan_digest)
        return result(EXIT_REFUSED, REASON_STALE);
    for (i = 0; i <= stored->plan.count; ++i) {
        struct setup_step *step = i == stored->plan.count ? &stored->bootstrap : &stored->steps[i];
        unsigned k, n;
        unsigned long nonce;
        if (!value_keys(step))
            continue;
        if (!p->new_identity || !(nonce = p->new_identity(p->context)))
            return result(EXIT_REFUSED, REASON_EVIDENCE);
        for (k = 0; k < step->related_count; ++k) {
            struct setup_snapshot *tag = &step->related[k].intended;
            unsigned long fields[6];
            fields[0] = nonce;
            fields[1] = stored->new_identity ? stored->new_identity : a->identity;
            fields[2] = a->boot;
            fields[3] = stored->transaction;
            fields[4] = stored->serial;
            fields[5] = step->id * SETUP_RELATED_LIMIT + k;
            clear(tag->bytes, SETUP_DATA);
            tag->length = 4 * (sizeof(fields) / sizeof(fields[0]));
            for (n = 0; n < tag->length; ++n)
                tag->bytes[n] = (unsigned char)(fields[n / 4] >> ((n % 4) * 8));
        }
    }
    if (!build_generation(w, NULL))
        return result(EXIT_REFUSED, REASON_RECORD);
    if (j.reservation.scope) {
        if (p->reserve_calibration) {
            if (!p->reserve_calibration(&j.reservation, stored->transaction))
                return result(EXIT_REFUSED, REASON_EVIDENCE);
        } else {
            j.reservation.generation = stored->transaction;
            j.reservation.stage = 1; /* CAL_FINISH_PENDING */
        }
        /* Each issued permit advances progress. The earlier journal
         * sequence is therefore at least as large as any prior attempt. */
        j.reservation.last_attempt = w->progress[w->active].sequence;
        if (!valid_calibration(&j.reservation))
            return result(EXIT_REFUSED, REASON_EVIDENCE);
    }
    if (p->invalidate_calibration && !p->invalidate_calibration(p->context))
        return result(EXIT_REFUSED, REASON_ACCESS);
    digest = stored->checksum = plan_checksum(stored);
    if (!persist(p, STORE_PLAN, stored, sizeof(*stored)) ||
        p->read(p->context, STORE_PLAN, stored, sizeof(*stored)) != PORT_OK ||
        stored->version != SETUP_PLAN_FORMAT || stored->length != sizeof(*stored) ||
        stored->plan.count > SETUP_LIMIT || stored->checksum != plan_checksum(stored) ||
        stored->checksum != digest)
        return result(EXIT_FAILED, REASON_RECOVERY);
    j.phase = stored->new_identity ? BOOTSTRAP : FORWARD;
    j.boot = s->boot;
    j.trigger_value = absent;
    if (!intent(p, w, &j))
        return report(w, EXIT_FAILED, REASON_RECOVERY, &j, 0);
    return execute(p, w, j, stored->plan.request.mode, 0, 0, ~0U);
}

struct setup_result setup_apply(const struct setup_apply_port *p, struct setup_workspace *w,
                                const struct setup_plan *a, const struct setup_decision *d)
{
    struct setup_result r;
    enum setup_reason gate;
    enum setup_status lock;
    if (!w || !a)
        return result(EXIT_REFUSED, REASON_EVIDENCE);
    if (!valid_arrays(a))
        return result(EXIT_REFUSED, a->provider.owner[0] ? REASON_REQUEST : REASON_EVIDENCE);
    if (a->preview) {
        unsigned i;
        w->saved.plan = *a;
        for (i = 0; i < a->count; ++i)
            w->saved.steps[i] = a->steps[i];
        return report(w, a->result, a->reason, NULL, 0);
    }
    gate = setup_authorize(a, d, a->observation, a->generation);
    if (gate != REASON_NONE && !a->count && a->blocked_count) {
        w->saved.plan = *a;
        return report(w, a->result, gate, NULL, 0);
    }
    if (gate == REASON_CONSENT)
        return result(a->consent & ~CMP_COMMON ? EXIT_OWNER : EXIT_REFUSED, gate);
    if (gate != REASON_NONE)
        return named_result(a->result == EXIT_OWNER || a->result == EXIT_PENDING ?
                            a->result : EXIT_REFUSED, gate, a->other_owner, 0);
    if (!apply_port(p))
        return result(EXIT_REFUSED, REASON_UNQUALIFIED);
    lock = p->lock(p->context);
    if (lock != PORT_OK && lock != PORT_PENDING)
        return result(EXIT_REFUSED, REASON_CONCURRENT);
    r = lock == PORT_PENDING && !p->peer_record ?
        result(EXIT_REFUSED, REASON_RECORD) : begin(p, w, a, d);
    p->unlock(p->context);
    return r;
}

static struct setup_result continue_locked(const struct setup_apply_port *p,
                                           struct setup_workspace *w,
                                           const struct setup_resume *r)
{
    enum setup_reason reason = inspect_local(p, w);
    const struct setup_progress *j;
    struct setup_result undone;
    char owner[SETUP_PROVIDER_ID];
    enum setup_status peer;
    if (reason != REASON_NONE)
        return result(EXIT_REFUSED, reason);
    j = &w->progress[w->active];
    peer = peers(p, &w->facts, owner);
    if (peer != PORT_OK && peer != PORT_PENDING)
        return named_result(EXIT_REFUSED, REASON_RECORD, owner, 0);
    if (peer == PORT_PENDING &&
        !(j->sequence && w->saved.version && r && r->cancel &&
          (j->phase != FINAL || w->inventory.generation != w->saved.transaction)))
        return named_result(EXIT_PENDING, REASON_PENDING, owner, 0);
    if (!j->sequence || !w->saved.version)
        return result(EXIT_REFUSED, REASON_RECORD);
    if (!r || !r->accepted || r->mode < SETUP_INTERACTIVE || r->mode >= SETUP_PREVIEW)
        return result(EXIT_REFUSED, REASON_CANCELLED);
    if (r->displayed.sequence != j->sequence || r->displayed.checksum != j->checksum ||
        r->operation != w->saved.plan.request.operation)
        return result(EXIT_REFUSED, REASON_STALE);
    if (w->prepared_bootstrap && r->cancel) {
        if (!ok(p->erase(p->context, STORE_PLAN)) || !ok(p->flush(p->context, STORE_PLAN)))
            return result(EXIT_FAILED, REASON_RECOVERY);
        /* Nothing of the plan was on the computer yet. */
        undone = recovery_result(w, j, 0);
        undone.undone = 2;
        return undone;
    }
    if (!r->cancel && w->facts.dependency_owner[0])
        return guard_result(p, w, j, REASON_OWNER, 1);
    /* Forward consent was bound to the saved plan at admission. */
    if ((r->cancel || j->phase == REVERSE || j->phase == WAIT_REVERSE ||
         j->phase == WAIT_FILE) &&
        (setup_inverse_consent(w) &
         ~(r->mode == SETUP_INTERACTIVE ? r->recovery_consent : 0)))
        return result(EXIT_REFUSED, REASON_CONSENT);
    if (w->prepared_bootstrap) {
        struct setup_progress bootstrap = *j;
        w->progress[w->active].sequence = 0;
        if (!intent(p, w, &bootstrap))
            return result(EXIT_FAILED, REASON_RECOVERY);
        j = &w->progress[w->active];
    } else if (!ok(p->flush(p->context, progress_slot(w->active))))
        return result(EXIT_FAILED, REASON_RECOVERY);
    return execute(p, w, *j, r->mode, 1, r->cancel,
                   r->mode == SETUP_INTERACTIVE ? r->recovery_consent : 0);
}

struct setup_result setup_continue(const struct setup_apply_port *p, struct setup_workspace *w,
                                   const struct setup_resume *r)
{
    struct setup_result out;
    enum setup_status lock;
    if (!w || !apply_port(p))
        return result(EXIT_REFUSED, REASON_UNQUALIFIED);
    lock = p->lock(p->context);
    if (lock != PORT_OK && lock != PORT_PENDING)
        return result(EXIT_REFUSED, REASON_CONCURRENT);
    out = lock == PORT_PENDING && !p->peer_record ?
          result(EXIT_REFUSED, REASON_RECORD) : continue_locked(p, w, r);
    p->unlock(p->context);
    return out;
}
