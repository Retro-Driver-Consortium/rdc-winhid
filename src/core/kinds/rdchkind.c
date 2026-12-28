/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Setup driver choice by device kind (record 0011 section 3.5). */
#define RK_TABLES
#include "rdchkind.h"

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* Case-insensitive compare of len bytes of a with the whole of b. */
static int same(const char *a, unsigned len, const char *b)
{
    unsigned i;
    for (i = 0; i < len; i++)
        if (!b[i] || lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return 0;
    return b[len] == 0;
}

static int prefix(const char *a, const char *p)
{
    unsigned i;
    for (i = 0; p[i]; i++)
        if (lower((unsigned char)a[i]) != lower((unsigned char)p[i]))
            return 0;
    return (int)i;
}

static int kind_of(const char *token, unsigned len)
{
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (same(token, len, rk_kind_tokens[k]))
            return k;
    return -1;
}

int rk_parse_switch(struct rk_switches *s, const char *arg)
{
    static const char *const retired[] = { "/usb", "/nousb", "/i2c", "/noi2c" };
    unsigned i, n;
    int adding, all = 0;
    unsigned kinds = 0;
    const char *p;

    for (i = 0; i < sizeof(retired) / sizeof(retired[0]); i++) {
        for (n = 0; arg[n]; n++)
            ;
        if (same(arg, n, retired[i])) {
            s->bad = arg;
            s->bad_len = n;
            return RK_E_RETIRED;
        }
    }
    if ((n = (unsigned)prefix(arg, "/add:")) != 0)
        adding = 1;
    else if ((n = (unsigned)prefix(arg, "/drop:")) != 0)
        adding = 0;
    else
        return RK_SW_NOT_OURS;
    s->bad = arg;
    for (s->bad_len = 0; arg[s->bad_len]; s->bad_len++)
        ;
    if (adding ? s->seen_add : s->seen_drop)
        return RK_E_REPEATED;
    p = arg + n;
    if (!*p)
        return RK_E_EMPTY;
    for (;;) {
        unsigned len = 0;
        int k;
        while (p[len] && p[len] != ',')
            len++;
        if (!len)
            return RK_E_EMPTY;
        if (same(p, len, "all")) {
            if (all)
                return RK_E_REPEATED;
            all = 1;
        } else {
            k = kind_of(p, len);
            if (k < 0) {
                s->bad = p;
                s->bad_len = len;
                return RK_E_UNKNOWN_KIND;
            }
            if (kinds & RK_BIT(k))
                return RK_E_REPEATED;
            kinds |= RK_BIT(k);
        }
        p += len;
        if (!*p)
            break;
        p++;
        if (!*p)
            return RK_E_EMPTY;
    }
    if (all && kinds)
        return RK_E_REPEATED;
    if (adding) {
        s->seen_add = 1;
        s->add = kinds;
        s->add_all = all;
    } else {
        s->seen_drop = 1;
        s->drop = kinds;
        s->drop_all = all;
    }
    s->bad = 0;
    s->bad_len = 0;
    return RK_SW_OK;
}

int rk_switches_finish(struct rk_switches *s)
{
    if ((s->add & s->drop) || (s->add_all && s->drop_all))
        return RK_E_BOTH;
    return RK_SW_OK;
}

/* The kinds a role serves. */
static unsigned rk_role_kinds(int role)
{
    unsigned m = 0;
    int k;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (rk_kind_role_masks[k] & RK_BIT(role))
            m |= RK_BIT(k);
    return m;
}

int rk_role_absent(int family, int role)
{
    return rk_routes[family][role].absent != 0;
}

static int route_state(const struct rk_input *in, int role)
{
    if (rk_routes[in->family][role].absent)
        return RK_ABSENT;
    return in->route[role] <= RK_NO_PORT ? in->route[role] : RK_REFUSED;
}

/* Every kind the role's devices were identified as or could be; 0 when
 * the detection names no kind. */
static unsigned role_named(const struct rk_input *in, int role)
{
    return (in->ident[role] | in->maybe[role]) & rk_role_kinds(role);
}

/* The detection the role gives kind k. With kinds named (ident, maybe),
 * the evidence counts for those kinds only. */
static int role_detect(const struct rk_input *in, int role, int k)
{
    int d = in->detect[role];
    if (d > RK_FOUND)
        return RK_NOT_FOUND;
    if (d < RK_POSSIBLE || !role_named(in, role))
        return d;
    if (in->ident[role] & RK_BIT(k))
        return RK_FOUND;
    return (in->maybe[role] & RK_BIT(k)) ? RK_POSSIBLE : RK_NOT_FOUND;
}

/* The one device of a single-device role was identified as another kind. */
static int single_other(const struct rk_input *in, int role, int k)
{
    unsigned m = role_named(in, role);
    return (RK_SINGLE_ROLES & RK_BIT(role)) && in->detect[role] >= RK_POSSIBLE &&
           in->detect[role] <= RK_FOUND && m && !(m & RK_BIT(k));
}

/* For each ticked kind: its usable routes with evidence or in effect by
 * the record; with neither, its usable plug routes (the device is to
 * come) and fixed routes that cannot be detected. A usable route the
 * record shows installed for the kind stays planned in both cases. A fixed bus found empty
 * is not planned, nor a single-device route whose device is another kind.
 * Follow roles join any planned role of the kind (3.5.5). */
static unsigned plan_roles(const struct rk_input *in, unsigned ticked, unsigned blocked,
                           const unsigned *kind_block, unsigned *kind_roles)
{
    unsigned roles = 0;
    int k, r;
    for (k = 0; k < RK_KIND_COUNT; k++) {
        unsigned cand = 0, known = 0, stay = 0, pick;
        kind_roles[k] = 0;
        if (!(ticked & RK_BIT(k)))
            continue;
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            if (!(rk_kind_role_masks[k] & RK_BIT(r)) || (RK_FOLLOW_ROLES & RK_BIT(r)) ||
                ((blocked | kind_block[k]) & RK_BIT(r)) || route_state(in, r) != RK_USABLE)
                continue;
            if (single_other(in, r, k))
                continue;
            if ((in->record && (in->rec_owned[r] & RK_BIT(k))) || (in->on_roles & RK_BIT(r)))
                stay |= RK_BIT(r);
            if ((RK_PLUG_ROLES & RK_BIT(r)) || in->detect[r] == RK_UNDETECTABLE)
                cand |= RK_BIT(r);
            if (role_detect(in, r, k) >= RK_POSSIBLE ||
                (in->record && (in->rec_live[r] & RK_BIT(k))))
                known |= RK_BIT(r);
        }
        pick = (known ? known : cand) | stay;
        if (!pick)
            continue;
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((rk_kind_role_masks[k] & RK_FOLLOW_ROLES & RK_BIT(r)) &&
                !(blocked & RK_BIT(r)) && route_state(in, r) == RK_USABLE)
                pick |= RK_BIT(r);
        kind_roles[k] = pick;
        roles |= pick;
    }
    return roles;
}

/* A program row can be planned: its own role has a usable route. Left out
 * of this run, the program counts only when it is installed already. */
static int program_usable(const struct rk_input *in, int program)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++) {
        if (!(rk_kind_role_masks[program] & RK_BIT(r)))
            continue;
        if (in->mask_roles & RK_BIT(r)) {
            if (in->record && (in->rec_live[r] & RK_BIT(program)))
                return 1;
        } else if (route_state(in, r) == RK_USABLE) {
            return 1;
        }
    }
    return 0;
}

/* The per-target results joined in place of this call's own plan (the
 * last call of 3.5.2). */
static void join_targets(const struct rk_input *in, struct rk_result *out)
{
    unsigned t;
    int k, r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        out->routes[r] = 0;
    out->roles = 0;
    for (k = 0; k < RK_KIND_COUNT; k++)
        out->kind_roles[k] = 0;
    for (t = 0; t < in->target_count; t++) {
        out->roles |= in->targets[t].roles;
        out->missing |= in->targets[t].missing;
        for (k = 0; k < RK_KIND_COUNT; k++)
            out->kind_pending[k] |= in->targets[t].kind_pending[k];
        for (r = 0; r < RK_ROLE_COUNT; r++)
            out->routes[r] |= in->targets[t].routes[r];
        for (k = 0; k < RK_KIND_COUNT; k++)
            out->kind_roles[k] |= in->targets[t].kind_roles[k];
    }
}

/* The kinds, among kinds, whose binding on route r the record owns. */
static unsigned owned(const struct rk_input *in, int r, unsigned kinds)
{
    return in->record ? (in->rec_live[r] | in->rec_owned[r]) & rk_role_kinds(r) & kinds : 0;
}

/* The same, where the route cannot be planned now, so that the binding is
 * held. blocked: routes whose needed program cannot be had. A serial route
 * without a port is taken out, not held, and so is a single-device route
 * for a kind its device is not. */
static unsigned held_kinds(const struct rk_input *in, int r, unsigned kinds, unsigned blocked)
{
    int st = route_state(in, r), k;
    if ((RK_FOLLOW_ROLES & RK_BIT(r)) || st == RK_NO_PORT ||
        (st == RK_USABLE && !(blocked & RK_BIT(r))))
        return 0;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (single_other(in, r, k))
            kinds &= ~RK_BIT(k);
    /* A program is held only when it is verified, not from an old pair. */
    if (rk_role_kinds(r) & RK_PROGRAM_KINDS)
        return in->record ? in->rec_live[r] & rk_role_kinds(r) & kinds : 0;
    return owned(in, r, kinds);
}

static int lock_family(const struct rk_lock *l, int family)
{
    return l->family == RK_FAMILY_COUNT || l->family == family;
}

/* The lock's condition holds for a planned route. */
static int lock_planned(const struct rk_lock *l, const struct rk_result *o)
{
    return l->kind >= 0 ? o->kind_roles[l->kind] != 0 : (o->roles & RK_BIT(l->role)) != 0;
}

/* The lock's condition holds for a binding that is held. */
static int lock_held(const struct rk_input *in, const struct rk_lock *l, unsigned kinds,
                     int usable)
{
    unsigned t, any = 0;
    int r;
    /* A lock of any target stands for the run. What is installed for it
     * comes from each target's own result. */
    for (t = 0; t < in->target_count; t++)
        any |= in->targets[t].locked & RK_BIT(l->program);
    if (in->target_count)
        return any != 0;
    if (l->kind >= 0)
        kinds &= RK_BIT(l->kind);
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if ((l->kind >= 0 || l->role == r) && !(in->mask_roles & RK_BIT(r)))
            any |= held_kinds(in, r, kinds, usable ? 0 : RK_BIT(r));
    return any != 0;
}

/* The lock's condition holds on a DOS-line target this run did not
 * select. */
static int lock_elsewhere(const struct rk_input *in, const struct rk_lock *l)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (l->kind >= 0 ? (in->keep_routes[r] & RK_BIT(l->kind)) != 0 :
                           l->role == r && in->keep_routes[r])
            return 1;
    return 0;
}

/* A driver the exclusion turns off serves the kind: by a planned route, by
 * a binding that is live or held as it is, or for an unselected target. A
 * route that waits for a prerequisite does not, even when its package was
 * installed for a device to come. On the DOS line every pair counts: the
 * option is one line for all targets, and one of them may hold the pair
 * while another waits. */
static int served_on(const struct rk_input *in, const struct rk_result *o, const struct rk_excl *e)
{
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if ((rk_routes[in->family][r].comps & e->comps) &&
            ((o->kind_roles[e->kind] & RK_BIT(r)) ||
             (((o->routes[r] & in->rec_live[r]) | in->keep_routes[r]) & RK_BIT(e->kind)) ||
             ((o->routes[r] & RK_BIT(e->kind)) &&
              (in->family == RK_F_DOS || !(o->kind_pending[e->kind] & RK_BIT(r))))))
            return 1;
    return 0;
}

/* A driver that reads the row's setting is installed already. */
static int reader_present(const struct rk_input *in, const struct rk_excl *e)
{
    int r;
    if (!in->record)
        return 0;
    if (in->installed & e->comps)
        return 1;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if ((rk_routes[in->family][r].comps & e->comps) && owned(in, r, RK_ALL_KINDS))
            return 1;
    return 0;
}

/* A reduced retry of an installation changes no setting an installed
 * driver reads. A route of the kind that is not live on such a driver may
 * need the setting changed, so it waits for a full run: kind_block has
 * those routes per kind. */
static void retry_blocks(const struct rk_input *in, unsigned *kind_block)
{
    unsigned i;
    int r;
    for (i = 0; rk_excls[i].family != RK_FAMILY_COUNT; i++) {
        const struct rk_excl *e = &rk_excls[i];
        if (e->family != in->family || !e->setting || !reader_present(in, e))
            continue;
        for (r = 0; r < RK_ROLE_COUNT; r++)
            if ((rk_kind_role_masks[e->kind] & RK_BIT(r)) &&
                (rk_routes[in->family][r].comps & e->comps) &&
                !(in->rec_live[r] & RK_BIT(e->kind)))
                kind_block[e->kind] |= RK_BIT(r);
    }
}

/* The program a held binding needs is installed, verified for this very
 * target, and can stay with it. A shared component is no proof. */
static int program_kept(const struct rk_input *in, int program)
{
    int r;
    for (r = 0; in->record && r < RK_ROLE_COUNT; r++)
        if ((rk_kind_role_masks[program] & RK_BIT(r)) && (in->rec_live[r] & RK_BIT(program)))
            return 1;
    return 0;
}

void rk_resolve(const struct rk_input *in, struct rk_result *out)
{
    unsigned detected = 0, base, ticks, drop_mask, add_mask, named_drop, cleared;
    unsigned blocked = 0, waiting = 0, programs = 0, mask, active, kept, request;
    unsigned held = 0, work = 0, others = 0, shown = 0, planned;
    unsigned kind_block[RK_KIND_COUNT], kind_wait[RK_KIND_COUNT];
    int frozen;
    unsigned char *p;
    int k, r;
    unsigned i, row, t;

    for (p = (unsigned char *)out, i = 0; i < sizeof(*out); i++)
        p[i] = 0;
    for (k = 0; k < RK_KIND_COUNT; k++)
        kind_block[k] = kind_wait[k] = 0;
    if (in->family < 0 || in->family >= RK_FAMILY_COUNT) {
        out->status = RK_NOTHING;
        return;
    }

    /* Rows: greyed, state and default (3.5.5, 3.5.6). */
    for (k = 0; k < RK_KIND_COUNT; k++) {
        int usable = 0, missing = 0, waits = 0, best = RK_NOT_FOUND;
        const char *refused = 0, *absent = 0, *noport = 0;
        for (r = 0; r < RK_ROLE_COUNT; r++) {
            int st;
            if (!(rk_kind_role_masks[k] & RK_BIT(r)) || (RK_FOLLOW_ROLES & RK_BIT(r)))
                continue;
            st = route_state(in, r);
            if (st == RK_USABLE) {
                int d = role_detect(in, r, k);
                usable = 1;
                if (d > best)
                    best = d;
            } else if (st == RK_MISSING) {
                missing = 1;
                if (role_detect(in, r, k) >= RK_POSSIBLE)
                    waits = 1;
            } else if (st == RK_NO_PORT) {
                noport = in->why[r] ? in->why[r] : "WHY_NO_PORT";
            } else if (st == RK_REFUSED) {
                if (!refused)
                    refused = in->why[r] ? in->why[r] : "WHY_REFUSED";
            } else if (!absent) {
                absent = rk_routes[in->family][r].absent;
                if (!absent)
                    absent = in->why[r] ? in->why[r] : "WHY_NO_PROGRAM";
            }
        }
        if (!usable && !missing) {
            out->greyed |= RK_BIT(k);
            out->state[k] = RK_ST_GREYED;
            out->why[k] = noport ? noport : refused ? refused : absent;
        } else if (!usable) {
            out->state[k] = RK_ST_MISSING;
        } else {
            out->state[k] = (unsigned char)best;
        }
        /* A device whose route waits for a prerequisite is ticked too: it
         * becomes pending work (Q87). */
        if ((RK_DEVICE_KINDS & RK_BIT(k)) && (best >= RK_POSSIBLE || waits))
            detected |= RK_BIT(k);
    }
    out->defaults = detected;
    if (detected)
        out->defaults |= RK_PROGRAM_KINDS & ~out->greyed;

    /* Later runs start from the record (3.5.9). */
    if (in->record) {
        base = in->rec_kinds & RK_ALL_KINDS;
        ticks = in->upgrade || in->mask_roles ? base : base | (detected & ~in->rec_declined);
        out->new_found = detected & ~base;
    } else {
        base = 0;
        ticks = out->defaults;
    }

    /* Switches: drop, then add; named kinds win over ALL (3.5.8). */
    /* A reduced retry of an installation has no choice of its own. */
    frozen = in->record && in->mask_roles;
    drop_mask = frozen ? 0 : in->sw.drop_all ? RK_ALL_KINDS & ~in->sw.add : in->sw.drop;
    add_mask = frozen ? 0 : in->sw.add_all ? RK_ALL_KINDS & ~in->sw.drop : in->sw.add;
    ticks = (ticks & ~drop_mask) | add_mask;
    out->skipped = in->sw.add & out->greyed;
    /* What the user ticked again in the dialog or menu is not dropped. */
    named_drop = frozen ? 0 : in->sw.drop & ~(in->choice_given ? in->choice : 0);
    cleared = (drop_mask & ~(in->choice_given ? in->choice : 0)) | (frozen ? 0 : in->cleared);

    if (in->choice_given && !frozen) {
        cleared |= ticks & ~in->choice & ~out->greyed;
        ticks = in->choice & RK_ALL_KINDS;
    }

    /* A recorded kind that is greyed now stays requested unless this run
     * clears it. It is unfinished work only where a binding of it is held,
     * found below. So does a kind the first call accepted that is greyed
     * on this DOS-line target but has its binding there; an /ADD the first
     * call skipped is not one. */
    request = base;
    for (r = 0; r < RK_ROLE_COUNT && !frozen && in->choice_given && !in->target_count; r++)
        request |= owned(in, r, ticks);
    if (!frozen)
        request &= out->greyed & ~cleared;
    ticks &= ~out->greyed;
    out->requested = ticks;
    out->cleared = cleared & ~ticks;

    /* Locked program rows (3.5.3). A lock whose program has no usable route
     * blocks every route that needs it; those that would have been planned
     * wait as a missing prerequisite. */
    mask = in->mask_roles | in->off_roles;
    out->roles = plan_roles(in, ticks & RK_DEVICE_KINDS, mask, kind_block, out->kind_roles);
    if (frozen) {
        retry_blocks(in, kind_block);
        for (k = 0; k < RK_KIND_COUNT; k++)
            kind_wait[k] = out->kind_roles[k] & kind_block[k] & ~RK_FOLLOW_ROLES;
        out->roles = plan_roles(in, ticks & RK_DEVICE_KINDS, mask, kind_block, out->kind_roles);
    }
    for (i = 0; rk_locks[i].family >= 0; i++) {
        const struct rk_lock *l = &rk_locks[i];
        int usable = program_usable(in, l->program), hold;
        if (!lock_family(l, in->family))
            continue;
        /* Needed on an unselected target: a drop is refused, and the
         * selected targets plan nothing for it. */
        if (lock_elsewhere(in, l)) {
            shown |= RK_BIT(l->program);
            out->locked |= RK_BIT(l->program);
            if (!out->why[l->program])
                out->why[l->program] = l->reason;
            if (named_drop & RK_BIT(l->program))
                out->status = RK_LOCKED_DROP;
        }
        hold = lock_held(in, l, ticks | request, usable);
        if (!hold && (in->target_count || !lock_planned(l, out)))
            continue;
        if (!usable) {
            blocked |= l->kind >= 0 ? rk_kind_role_masks[l->kind] : RK_BIT(l->role);
            waiting |= l->kind >= 0 ? out->kind_roles[l->kind] : RK_BIT(l->role) & out->roles;
            /* The lock stands while its route waits or is held. A held
             * binding also keeps the program it has, and its request. */
            if (frozen) {
                /* A retry shows it and changes nothing for it. */
                out->locked |= RK_BIT(l->program);
                out->lock_waits |= RK_BIT(l->program);
                if (!out->why[l->program])
                    out->why[l->program] = l->reason;
            } else {
                /* In the last DOS-line call the targets' results say what
                 * is held; here the lock is only shown. */
                if (in->target_count)
                    hold = 0;
                if (hold)
                    programs |= RK_BIT(l->program);
                if (!in->target_count && (!hold || !program_kept(in, l->program)))
                    out->lock_waits |= RK_BIT(l->program);
                if (!(out->greyed & RK_BIT(l->program)))
                    ticks |= RK_BIT(l->program);
                else if (hold)
                    out->missing |= RK_BIT(l->program);
                out->locked |= RK_BIT(l->program);
                if (!out->why[l->program])
                    out->why[l->program] = l->reason;
                if (named_drop & RK_BIT(l->program))
                    out->status = RK_LOCKED_DROP;
            }
            continue;
        }
        if (named_drop & RK_BIT(l->program))
            out->status = RK_LOCKED_DROP;
        if (!(out->locked & RK_BIT(l->program))) {
            out->locked |= RK_BIT(l->program);
            out->why[l->program] = l->reason;
        }
        if (!frozen)
            ticks |= RK_BIT(l->program);
    }
    blocked &= ~RK_FOLLOW_ROLES;
    out->roles = plan_roles(in, ticks, blocked | mask, kind_block, out->kind_roles);
    if (in->target_count)
        join_targets(in, out);
    /* A lock from an unselected target only shows its tick. */
    out->ticked = ticks | (shown & ~out->greyed);

    /* Q87: routes of ticked kinds that wait on a prerequisite, even when
     * a sibling route of the kind is planned. The single-device route of
     * a device of another kind is no route of this one. */
    for (k = 0; k < RK_KIND_COUNT; k++) {
        if (!(ticks & RK_BIT(k)))
            continue;
        for (r = 0; r < RK_ROLE_COUNT && !in->target_count; r++)
            if ((rk_kind_role_masks[k] & ~mask & RK_BIT(r)) && !single_other(in, r, k) &&
                (route_state(in, r) == RK_MISSING ||
                 ((waiting | kind_wait[k]) & ~RK_FOLLOW_ROLES & RK_BIT(r))))
                out->kind_pending[k] |= RK_BIT(r);
        out->pending |= out->kind_pending[k];
        if (out->kind_pending[k])
            out->missing |= RK_BIT(k);
    }

    /* Components: planned routes, then background needs. The kept set adds
     * what unselected targets need and the bindings that are held, each for
     * its own kind, with their wheel helper, background parts and program
     * (3.5.9). A reduced retry removes nothing. */
    active = ticks | request | programs;
    kept = ticks | out->missing | request;
    for (r = 0; r < RK_ROLE_COUNT && !in->target_count; r++) {
        unsigned h = frozen ? owned(in, r, RK_ALL_KINDS) : held_kinds(in, r, active, blocked);
        if (out->roles & RK_BIT(r))
            out->comps |= rk_routes[in->family][r].comps;
        planned = 0;
        for (k = 0; k < RK_KIND_COUNT; k++)
            if (out->kind_roles[k] & RK_BIT(r))
                planned |= RK_BIT(k);
        out->routes[r] |= planned;
        out->routes[r] |= h;
        held |= h;
        /* A retry also keeps, and reports, what a full run would take out:
         * a serial route without a port, a port whose device is another
         * kind. */
        if (!frozen)
            work |= h;
        else if (!(mask & RK_BIT(r)))
            work |= h & ~planned;
    }
    for (r = 0; r < RK_ROLE_COUNT; r++) {
        if (!in->target_count) {
            if (RK_FOLLOW_ROLES & RK_BIT(r))
                out->routes[r] |= owned(in, r, held);
            /* What is installed of the program a held binding needs stays.
             * Its pair is recorded only from rec_live (held above). */
            if (rk_role_kinds(r) & programs)
                out->keep |= in->installed & rk_routes[in->family][r].comps;
            if (out->routes[r])
                out->keep |= rk_routes[in->family][r].comps;
        }
        others |= in->keep_routes[r];
        if (in->keep_routes[r])
            out->keep |= rk_routes[in->family][r].comps;
    }
    /* A held binding is unfinished work even beside a planned sibling; a
     * route left out of this run is not. */
    out->missing |= work & active;
    for (k = 0; k < RK_KIND_COUNT; k++)
        if ((ticks & RK_BIT(k)) && !out->kind_roles[k] &&
            !(out->missing & RK_BIT(k)) && !(mask & rk_kind_role_masks[k]))
            out->idle |= RK_BIT(k);
    for (i = 0; rk_needs[i].family != RK_FAMILY_COUNT; i++) {
        const struct rk_need *n = &rk_needs[i];
        if (n->family == in->family && out->kind_roles[n->kind] && !in->target_count)
            out->comps |= n->comps;
        if (n->family == in->family && ((others | held) & RK_BIT(n->kind)))
            out->keep |= n->comps;
    }
    if (frozen)
        out->keep |= in->installed;
    for (t = 0; t < in->target_count; t++) {
        out->comps |= in->targets[t].comps;
        out->keep |= in->targets[t].keep;
    }
    out->keep |= out->comps;

    for (t = 0; t < in->target_count; t++)
        out->lock_waits |= in->targets[t].lock_waits;

    /* Exclusions and coupling notes for cleared kinds (3.5.4). */
    for (i = 0, row = 0; rk_excls[i].family != RK_FAMILY_COUNT; i++) {
        const struct rk_excl *e = &rk_excls[i];
        int note;
        if (e->family != in->family)
            continue;
        row++;
        if (!(out->keep & e->comps))
            continue;
        if (frozen && e->setting && reader_present(in, e)) {
            out->excl_leave |= 1UL << (row - 1);
            continue;
        }
        if (served_on(in, out, e))
            continue;
        note = !e->setting;
        if (e->when == RK_WHEN_PS2_NOT_MOUSE &&
            role_detect(in, RK_R_PS2_POINTER, RK_K_TOUCHPAD) == RK_NOT_FOUND &&
            role_detect(in, RK_R_PS2_POINTER, RK_K_MOUSE) == RK_FOUND)
            continue;
        if (e->when == RK_WHEN_NO_PINCH && in->pinch_keyboard)
            note = 1;
        /* A setting follows what is served, whatever the tick says: a kind
         * selected for another driver, or still waiting, is not served by
         * this one. A note is for cleared kinds only. */
        if (note && (kept & RK_BIT(e->kind)))
            continue;
        if (note) {
            /* Only when a route of the cleared kind on the kept driver
             * may carry a device or served the kind until now. */
            for (r = 0; r < RK_ROLE_COUNT; r++)
                if ((rk_kind_role_masks[e->kind] & RK_BIT(r)) &&
                    (rk_routes[in->family][r].comps & e->comps) &&
                    (role_detect(in, r, e->kind) != RK_NOT_FOUND ||
                     (in->record && (in->rec_live[r] & RK_BIT(e->kind)))))
                    out->coupled |= RK_BIT(e->kind);
        } else {
            out->excl |= 1UL << (row - 1);
        }
    }

    /* Kinds= is what the user asked for. A tick only a lock added is not:
     * each run finds the lock again, per target. A program asked for before
     * stays asked for while a lock refuses to clear it. */
    out->rec_kinds = out->requested | request | (out->locked & base);
    /* Cleared now or on an earlier run, and still installed elsewhere. */
    out->still_used = others & ~out->rec_kinds & ~out->locked;
    out->rec_declined = ((in->record ? in->rec_declined : 0) | cleared) &
                        RK_DEVICE_KINDS & ~out->rec_kinds;
    if (frozen) {
        out->rec_kinds = in->rec_kinds;
        out->rec_declined = in->rec_declined;
    }

    /* All rows off is a removal only when recorded rows were cleared. */
    if (out->status == RK_OK && !ticks && !out->missing && !request && !frozen)
        out->status = !base ? RK_NOTHING :
                      in->family == RK_F_DOS ? RK_DOS_ALL_OFF : RK_REMOVE_ALL;
}

unsigned rk_legacy_kinds(const unsigned *rec_live)
{
    unsigned kinds = 0;
    int r;
    for (r = 0; r < RK_ROLE_COUNT; r++)
        if (!(RK_FOLLOW_ROLES & RK_BIT(r)))
            kinds |= rec_live[r] & rk_role_kinds(r);
    return kinds;
}

const char *rk_family_name(int family)
{
    return family >= 0 && family < RK_FAMILY_COUNT ? rk_family_names[family] : 0;
}

const char *rk_kind_token(int kind)
{
    return kind >= 0 && kind < RK_KIND_COUNT ? rk_kind_tokens[kind] : 0;
}

const char *rk_role_name(int role)
{
    return role >= 0 && role < RK_ROLE_COUNT ? rk_role_names[role] : 0;
}

unsigned rk_component_count(int family)
{
    return family >= 0 && family < RK_FAMILY_COUNT ? rk_comp_counts[family] : 0;
}

const char *rk_component_name(int family, unsigned index)
{
    return index < rk_component_count(family) ? rk_comp_names[family][index] : 0;
}

int rk_component_index(int family, const char *name)
{
    unsigned i, n;
    for (n = 0; name[n]; n++)
        ;
    for (i = 0; i < rk_component_count(family); i++)
        if (same(name, n, rk_comp_names[family][i]))
            return (int)i;
    return -1;
}

const struct rk_excl *rk_excl_row(int family, unsigned i)
{
    unsigned j, n = 0;
    for (j = 0; rk_excls[j].family != RK_FAMILY_COUNT; j++)
        if (rk_excls[j].family == family && n++ == i)
            return &rk_excls[j];
    return 0;
}

unsigned rk_kind_roles(int kind)
{
    return kind >= 0 && kind < RK_KIND_COUNT ? rk_kind_role_masks[kind] : 0;
}

unsigned long rk_route_comps(int family, int role)
{
    return family >= 0 && family < RK_FAMILY_COUNT && role >= 0 && role < RK_ROLE_COUNT ?
           rk_routes[family][role].comps : 0;
}
