/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "recover.h"

#define BIT(n) (1u << (n))
#define JOURNAL (BIT(RDCH_B00) - 1u)
#define ARCHIVES ((BIT(RDCH_NAMES) - 1u) & ~JOURNAL)
#define XAR (ARCHIVES & ~(BIT(RDCH_X00) - 1u))

static struct rdch_recover_decision decision(
    unsigned row, enum rdch_recover_action action,
    enum rdch_recover_phase next, unsigned arg)
{
    struct rdch_recover_decision d;

    d.action = action;
    d.row = row;
    d.next = next;
    d.arg = arg;
    d.first = d.second = 0;
    return d;
}

#define DONE(row, action) decision(row, action, RDCH_NORMAL, 0)
#define READ(row, field) decision(row, RDCH_OBSERVE, o->phase, field)

static unsigned present(const struct rdch_recover_observation *o)
{
    unsigned i;
    unsigned names;

    names = 0;
    for (i = 0; i < RDCH_NAMES; ++i)
        if (o->file[i] != RDCH_A)
            names |= BIT(i);
    return names;
}

static enum rdch_recover_fact authority(
    const struct rdch_recover_observation *o, unsigned damaged_only)
{
    unsigned i;
    unsigned covered;
    enum rdch_recover_fact result;
    enum rdch_recover_fact fact;

    result = RDCH_OK;
    covered = 0;
    for (i = 0; i < o->binding_count; ++i) {
        if (damaged_only ? !o->bindings[i].damaged : !o->bindings[i].affected)
            continue;
        covered = 1;
        fact = o->bindings[i].authority;
        if (fact == RDCH_ERROR || fact == RDCH_UNCERTAIN)
            return fact;
        if (fact == RDCH_NO || (fact == RDCH_PENDING && result == RDCH_OK))
            result = fact;
    }
    return damaged_only && !covered ? RDCH_NO : result;
}

static struct rdch_recover_decision require(
    const struct rdch_recover_observation *o, unsigned row,
    enum rdch_recover_fact fact, enum rdch_recover_read read)
{
    if (fact == RDCH_PENDING)
        return READ(row, read);
    if (fact == RDCH_ERROR)
        return DONE(o->registry ? 16 : 1, RDCH_UNAVAILABLE);
    if (fact == RDCH_UNCERTAIN)
        return DONE(row, RDCH_UNCONFIRMED);
    if (fact == RDCH_NO)
        return DONE(row, RDCH_DAMAGED);
    if (fact == RDCH_LIMIT)
        return DONE(row, RDCH_TOO_LARGE);
    return DONE(row, RDCH_CANONICAL);
}

static struct rdch_recover_decision finish(
    const struct rdch_recover_observation *o, unsigned row, unsigned absent)
{
    if (o->terminal_checked && o->final == RDCH_OK)
        return DONE(row, absent ? RDCH_ABSENT : RDCH_CANONICAL);
    if (o->final == RDCH_OK)
        return READ(row, RDCH_READ_FINAL);
    return decision(row, RDCH_BARRIER, o->phase,
                    absent ? RDCH_FINAL_ABSENT : RDCH_FINAL_CANONICAL);
}

static enum rdch_recover_fact check_sources(
    const struct rdch_recover_observation *o, unsigned row)
{
    const struct rdch_recover_source *source;
    enum rdch_recover_name selected;
    unsigned i;

    if (row != 9 && row != 10 && row != 13)
        return RDCH_OK;
    for (i = 0; i < o->binding_count; ++i) {
        if (row == 9 ? !o->bindings[i].damaged : !o->bindings[i].affected)
            continue;
        if (!o->binding_sources)
            return RDCH_ERROR;
        source = &o->binding_sources[i];
        if (row != 9 && (source->verified & BIT(RDCH_INI)))
            selected = RDCH_INI;
        else if (row != 9 && (source->verified & BIT(RDCH_BAD)))
            selected = RDCH_BAD;
        else if (source->verified & BIT(RDCH_BAK))
            selected = RDCH_BAK;
        else
            selected = RDCH_NAMES;
        if (source->selected != selected)
            return RDCH_NO;
        if (selected != RDCH_NAMES &&
            (o->file[selected] == RDCH_A || o->file[selected] == RDCH_L))
            return RDCH_ERROR;
    }
    return RDCH_OK;
}

static struct rdch_recover_decision stage(
    const struct rdch_recover_observation *o, unsigned row,
    enum rdch_recover_action action, unsigned archive)
{
    struct rdch_recover_decision d;
    enum rdch_recover_fact sources;
    unsigned i;
    unsigned limit;
    unsigned oversized;

    limit = o->registry ? 1 : 8;
    oversized = 0;
    for (i = 0; i < limit; ++i) {
        if (o->candidate[i] == RDCH_UNKNOWN) {
            d = READ(row, RDCH_READ_CANDIDATE);
            d.first = i + 1;
            d.second = action;
            return d;
        }
        if (o->candidate[i] == RDCH_COMPARE_FAILED)
            return DONE(o->registry ? 16 : 1, RDCH_UNAVAILABLE);
        if (o->candidate[i] == RDCH_DISTINCT_OVERSIZE)
            oversized = 1;
        if (o->candidate[i] == RDCH_DISTINCT)
            break;
    }
    if (i == limit)
        return DONE(row, oversized ? RDCH_TOO_LARGE : RDCH_UNAVAILABLE);
    sources = check_sources(o, row);
    if (sources != RDCH_OK)
        return sources == RDCH_NO ? DONE(row, RDCH_DAMAGED) :
                                    DONE(1, RDCH_UNAVAILABLE);
    /* An archive changes the observations and invalidates candidate
       preflight. Reserve the space before asking for a live write token. */
    if (archive != RDCH_NAMES)
        return decision(row, RDCH_ARCHIVE_BAD, RDCH_CHANGED, archive);
    d = require(o, row, o->authorization, RDCH_READ_AUTHORIZATION);
    if (d.action != RDCH_CANONICAL) {
        d.first = i + 1;
        d.second = action;
        return d;
    }
    return decision(row, action, o->registry ? RDCH_PROMOTED : RDCH_CREATED,
                    i + 1);
}

static struct rdch_recover_decision registry(
    const struct rdch_recover_observation *o)
{
    struct rdch_recover_decision d;
    unsigned row;

    if (o->file[RDCH_INI] == RDCH_V)
        return finish(o, 17, 0);
    if (o->file[RDCH_INI] == RDCH_A && o->file[RDCH_BAK] == RDCH_A)
        return finish(o, 18, 1);
    row = o->file[RDCH_BAK] == RDCH_V ? 19 : 20;
    d = require(o, row, o->binding_scope, RDCH_READ_AUTHORITY);
    if (d.action == RDCH_DAMAGED && row == 20)
        return DONE(21, RDCH_DAMAGED);
    if (d.action != RDCH_CANONICAL)
        return d;
    d = require(o, row, authority(o, 0), RDCH_READ_AUTHORITY);
    if (d.action != RDCH_CANONICAL)
        return d;
    return stage(o, row, row == 19 ? RDCH_STAGE_RESTORE : RDCH_STAGE_RESET,
                 RDCH_NAMES);
}

static unsigned archive_slot(unsigned names, unsigned need)
{
    unsigned first;
    unsigned i;

    first = RDCH_NAMES;
    for (i = RDCH_B00; i <= RDCH_B03; ++i) {
        if (names & BIT(i))
            continue;
        if (first == RDCH_NAMES)
            first = i;
        if (--need == 0)
            return first;
    }
    return RDCH_NAMES;
}

static struct rdch_recover_decision quarantine(
    unsigned row, unsigned names, enum rdch_recover_action action,
    enum rdch_recover_phase next)
{
    unsigned slot;

    slot = archive_slot(names, names & BIT(RDCH_BAD) ? 2 : 1);
    if (slot == RDCH_NAMES)
        return DONE(row, RDCH_CAP);
    if (names & BIT(RDCH_BAD))
        return decision(row, RDCH_ARCHIVE_BAD, RDCH_CHANGED, slot);
    return decision(row, action, next, slot);
}

static struct rdch_recover_decision clear_rdy(
    const struct rdch_recover_observation *o, unsigned row, unsigned names)
{
    struct rdch_recover_decision d;

    if (o->file[RDCH_RDY] != RDCH_V) {
        d = require(o, row, o->rdy_evidence, RDCH_READ_EVIDENCE);
        if (d.action == RDCH_CANONICAL)
            return quarantine(row, names, RDCH_QUARANTINE_RDY, RDCH_CHANGED);
        if (d.action != RDCH_DAMAGED)
            return d;
    }
    return decision(row, RDCH_DELETE_RDY, RDCH_CHANGED, 0);
}

static struct rdch_recover_decision setup_image(
    const struct rdch_recover_observation *o, unsigned names, unsigned resumed)
{
    struct rdch_recover_decision d;

    d = require(o, 13, o->setup_plan, RDCH_READ_SETUP);
    if (d.action == RDCH_DAMAGED && !resumed)
        return DONE(14, RDCH_DAMAGED);
    if (d.action != RDCH_CANONICAL)
        return d;
    if (names & BIT(RDCH_RDY))
        return clear_rdy(o, 13, names);
    d = require(o, 13, authority(o, 0), RDCH_READ_AUTHORITY);
    if (d.action != RDCH_CANONICAL)
        return d;
    return stage(o, 13, RDCH_STAGE_IMAGE, RDCH_NAMES);
}

static struct rdch_recover_decision file_table(
    const struct rdch_recover_observation *o, unsigned names)
{
    struct rdch_recover_decision d;
    unsigned row, slot;
    enum rdch_recover_fact scope;

    if (names & BIT(RDCH_NEW))
        return decision(3, RDCH_DELETE_NEW, RDCH_CHANGED, 0);
    if (o->file[RDCH_INI] == RDCH_V) {
        if (names & BIT(RDCH_RDY))
            return decision(4, RDCH_DELETE_RDY, RDCH_CHANGED, 0);
        if (names & BIT(RDCH_BAD)) {
            row = archive_slot(names, 1);
            if (row == RDCH_NAMES)
                return DONE(5, RDCH_CAP);
            return decision(5, RDCH_ARCHIVE_BAD, RDCH_CHANGED, row);
        }
        return finish(o, 6, 0);
    }
    if (o->file[RDCH_INI] == RDCH_D) {
        if (names & BIT(RDCH_RDY))
            return clear_rdy(o, 7, names);
        if (o->framing == RDCH_PENDING)
            return READ(8, RDCH_READ_FRAMING);
        if (o->framing != RDCH_OK && o->framing != RDCH_NO)
            return require(o, 8, o->framing, RDCH_READ_FRAMING);
        row = o->framing == RDCH_OK ? 10 : 9;
        scope = row == 10 ? o->setup_plan : o->binding_scope;
        d = require(o, 8, scope,
                    row == 10 ? RDCH_READ_SETUP : RDCH_READ_AUTHORITY);
        if (d.action != RDCH_CANONICAL)
            return d;
        d = require(o, 8, authority(o, row == 9), RDCH_READ_AUTHORITY);
        if (d.action != RDCH_CANONICAL)
            return d;
        slot = archive_slot(names, names & BIT(RDCH_BAD) ? 2 : 1);
        if (slot == RDCH_NAMES)
            return DONE(row, RDCH_CAP);
        return stage(o, row, row == 9 ? RDCH_STAGE_BINDINGS : RDCH_STAGE_IMAGE,
                     names & BIT(RDCH_BAD) ? slot : RDCH_NAMES);
    }
    if (o->file[RDCH_RDY] == RDCH_V)
        return decision(11, RDCH_PROMOTE_RDY, RDCH_PROMOTED, 0);
    if (o->setup_resumed)
        return setup_image(o, names, 1);
    if (o->file[RDCH_BAK] == RDCH_V &&
        !(names & (BIT(RDCH_RDY) | BIT(RDCH_BAD)))) {
        d = require(o, 12, o->inventory, RDCH_READ_INVENTORY);
        if (d.action == RDCH_CANONICAL)
            d = require(o, 12, o->bak_covers, RDCH_READ_COVERAGE);
        if (d.action == RDCH_CANONICAL) {
            d = require(o, 12, authority(o, 0), RDCH_READ_AUTHORITY);
            if (d.action != RDCH_CANONICAL)
                return d;
            return stage(o, 12, RDCH_STAGE_RESTORE, RDCH_NAMES);
        }
        if (d.action != RDCH_DAMAGED)
            return d;
    }
    if (names & (BIT(RDCH_RDY) | BIT(RDCH_BAK) | BIT(RDCH_BAD)))
        return setup_image(o, names, 0);
    return finish(o, 15, 1);
}

static unsigned comparison_targets(const struct rdch_recover_observation *o,
                                   unsigned names, unsigned source,
                                   enum rdch_recover_action action)
{
    unsigned retained;
    unsigned i;

    retained = o->salvage | BIT(RDCH_BAD);
    for (i = RDCH_RDY; i <= RDCH_BAK; ++i)
        if (o->file[i] == RDCH_V)
            retained |= BIT(i);
    if (source == RDCH_INI)
        return names;
    if (!(BIT(source) & JOURNAL))
        return 0;
    if (source == RDCH_BAD && action == RDCH_ARCHIVE_BAD)
        retained |= ARCHIVES;
    else if (source == RDCH_RDY && action == RDCH_PROMOTE_RDY)
        retained |= names & ~BIT(RDCH_NEW);
    else if (source == RDCH_RDY && action == RDCH_QUARANTINE_RDY)
        retained |= ARCHIVES;
    else if (!((source == RDCH_NEW && action == RDCH_DELETE_NEW) ||
               (source == RDCH_RDY && action == RDCH_DELETE_RDY)))
        retained = 0;
    return (retained | XAR) & names;
}

static int allowed_equal(const struct rdch_recover_cross *p,
                         unsigned a, unsigned b)
{
    unsigned first;
    unsigned second;
    unsigned i;

    if (p->confirmed != RDCH_OK || p->count < 2 || p->count > 3)
        return 0;
    first = p->first;
    second = p->second;
    for (i = 0; i < p->count; ++i) {
        if (!(p->moved & BIT(i)))
            continue;
        if (p->source[i] == p->first)
            first = p->target[i];
        if (p->source[i] == p->second)
            second = p->target[i];
    }
    return (a == first && b == second) || (a == second && b == first);
}

static struct rdch_recover_decision guard(
    const struct rdch_recover_observation *o, unsigned names,
    struct rdch_recover_decision next)
{
    unsigned targets[RDCH_BAD + 1];
    unsigned a;
    unsigned b;
    unsigned blocked;
    struct rdch_recover_decision read;

    read = next;
    blocked = 0;
    for (a = RDCH_INI; a <= RDCH_BAD; ++a)
        targets[a] = comparison_targets(o, names, a, next.action);
    for (a = RDCH_INI; a <= RDCH_BAD; ++a) {
        if (!(names & BIT(a)))
            continue;
        for (b = a + 1; b < RDCH_NAMES; ++b) {
            if (!(names & BIT(b)))
                continue;
            if (!(targets[a] & BIT(b)) &&
                (b > RDCH_BAD || !(targets[b] & BIT(a))))
                continue;
            switch (o->compare[a][b]) {
            case RDCH_COMPARE_FAILED:
                return DONE(1, RDCH_UNAVAILABLE);
            case RDCH_UNKNOWN:
                if (read.action != RDCH_OBSERVE ||
                    read.arg != RDCH_READ_COMPARE) {
                    read = READ(2, RDCH_READ_COMPARE);
                    read.first = a;
                    read.second = b;
                }
                break;
            case RDCH_IDENTICAL:
                if (!allowed_equal(&o->cross, a, b))
                    blocked = 1;
                break;
            default:
                break;
            }
        }
    }
    if (read.action == RDCH_OBSERVE && read.arg == RDCH_READ_COMPARE)
        return read;
    if (blocked)
        return DONE(2, RDCH_UNRESOLVED);
    return next;
}

static struct rdch_recover_decision cross_plan(
    const struct rdch_recover_observation *o, unsigned names, unsigned ready)
{
    const struct rdch_recover_cross *p;
    unsigned i;
    unsigned source;
    unsigned sources;
    unsigned targets;
    unsigned move;
    unsigned old_ini;
    unsigned published;
    struct rdch_recover_decision staged;

    p = &o->cross;
    if (p->confirmed == RDCH_ERROR || p->directory == RDCH_ERROR)
        return DONE(1, RDCH_UNAVAILABLE);
    if (p->confirmed == RDCH_PENDING)
        return READ(2, RDCH_READ_CROSS);
    if (p->confirmed != RDCH_OK || p->count < 2 || p->count > 3 ||
        p->first == p->second || p->first >= RDCH_X00 || p->second >= RDCH_X00)
        return DONE(2, RDCH_UNRESOLVED);
    published = p->published;
    if (published &&
        (o->file[RDCH_INI] != RDCH_V || ready ||
         (names & (BIT(RDCH_NEW) | BIT(RDCH_RDY))) ||
         p->moved != BIT(p->count) - 1u))
        return DONE(2, RDCH_UNRESOLVED);
    sources = targets = 0;
    move = p->count;
    old_ini = 0;
    for (i = 0; i < p->count; ++i) {
        source = p->source[i];
        if (source >= RDCH_X00 || p->target[i] < RDCH_X00 ||
            p->target[i] > RDCH_X03 || (sources & BIT(source)) ||
            (targets & BIT(p->target[i])))
            return DONE(2, RDCH_UNRESOLVED);
        sources |= BIT(source);
        targets |= BIT(p->target[i]);
        if (p->moved & BIT(i)) {
            if (!(names & BIT(p->target[i])) ||
                ((names & BIT(source)) && !(ready && source == RDCH_RDY) &&
                 !(published && source == RDCH_INI)))
                return DONE(2, RDCH_UNRESOLVED);
            continue;
        }
        if (names & BIT(p->target[i]))
            return DONE(2, RDCH_CAP);
        if (!(names & BIT(source)))
            return DONE(2, RDCH_UNRESOLVED);
        if (source == RDCH_INI)
            old_ini = 1;
        if ((source == RDCH_NEW || source == RDCH_RDY) ? !ready : ready) {
            if (move == p->count)
                move = i;
        }
    }
    if (!(sources & BIT(p->first)) || !(sources & BIT(p->second)) ||
        ((names & BIT(RDCH_INI)) && !old_ini && !published))
        return DONE(2, RDCH_UNRESOLVED);
    if (published) {
        if (p->directory == RDCH_PENDING)
            return READ(2, RDCH_READ_XAR);
        if (p->directory != RDCH_OK)
            return DONE(2, RDCH_UNRESOLVED);
        return file_table(o, names);
    }
    staged = DONE(2, RDCH_UNRESOLVED);
    if (!ready) {
        if (names & (BIT(RDCH_NEW) | BIT(RDCH_RDY)) & ~sources)
            return staged;
        staged = stage(o, 2, RDCH_STAGE_COPY, RDCH_NAMES);
        if (staged.action != RDCH_STAGE_COPY)
            return staged;
    }
    if (p->directory == RDCH_PENDING)
        return READ(2, RDCH_READ_XAR);
    if (p->directory == RDCH_NO)
        return decision(2, RDCH_CREATE_XAR, RDCH_CHANGED, 0);
    if (move != p->count)
        return decision(2, RDCH_MOVE_XAR,
                        ready ? RDCH_MOVED : RDCH_CHANGED, move);
    if (ready) {
        if (o->file[RDCH_RDY] != RDCH_V)
            return DONE(2, RDCH_UNRESOLVED);
        return decision(2, RDCH_PROMOTE_RDY, RDCH_PROMOTED, 0);
    }
    if (names & (BIT(RDCH_NEW) | BIT(RDCH_RDY)))
        return DONE(2, RDCH_UNRESOLVED);
    return staged;
}

static struct rdch_recover_decision rollback(
    const struct rdch_recover_observation *o, unsigned names)
{
    if (o->displaced || (o->baseline_absent && (names & BIT(RDCH_INI))) ||
        (!o->baseline_absent && !(names & BIT(RDCH_INI))))
        return DONE(o->row, RDCH_UNCONFIRMED);
    if (names & BIT(RDCH_NEW))
        return decision(o->row, RDCH_DELETE_NEW, RDCH_ROLLBACK_SYNC, 0);
    if (names & BIT(RDCH_RDY))
        return decision(o->row, RDCH_DELETE_RDY, RDCH_ROLLBACK_SYNC, 0);
    if (o->final != RDCH_OK || !o->terminal_checked)
        return finish(o, o->row, o->baseline_absent);
    return DONE(o->row, RDCH_ROLLED_BACK);
}

static struct rdch_recover_decision mutation_barrier(
    const struct rdch_recover_observation *o)
{
    unsigned row = o->row;

    switch (o->phase) {
    case RDCH_MARKED:
        return decision(row, RDCH_BARRIER, RDCH_READY, RDCH_NAMESPACE);
    case RDCH_CHANGED:
        return decision(row, RDCH_BARRIER, RDCH_SYNCED, RDCH_NAMESPACE);
    case RDCH_MOVED:
        return decision(row, RDCH_BARRIER, RDCH_CROSS_READY, RDCH_NAMESPACE);
    case RDCH_PROMOTED:
    case RDCH_RETRIED:
        return decision(row, RDCH_BARRIER, RDCH_SYNCED, RDCH_NAMESPACE);
    case RDCH_ROLLBACK_SYNC:
        return decision(row, RDCH_BARRIER, RDCH_ROLLBACK_CHECK, RDCH_NAMESPACE);
    default:
        return DONE(row, RDCH_UNCONFIRMED);
    }
}

static struct rdch_recover_decision advance(
    const struct rdch_recover_observation *o, unsigned names)
{
    unsigned row;

    row = o->row;
    if (o->result == RDCH_PENDING)
        return READ(row, RDCH_READ_RESULT);
    if (o->result != RDCH_OK) {
        if (o->rollback && o->result == RDCH_NO &&
            (o->phase == RDCH_CREATED || o->phase == RDCH_FLUSHED ||
             o->phase == RDCH_CLOSED)) {
            if (o->match == RDCH_PENDING)
                return READ(row, RDCH_READ_MATCH);
            if (o->match == RDCH_OK)
                return rollback(o, names);
        }
        if (o->phase != RDCH_PROMOTED || o->registry || o->result != RDCH_NO)
            return DONE(row, RDCH_UNCONFIRMED);
        if (o->match == RDCH_PENDING)
            return READ(row, RDCH_READ_MATCH);
        if (o->match != RDCH_OK || (names & BIT(RDCH_INI)) ||
            o->file[RDCH_RDY] != RDCH_V)
            return DONE(row, RDCH_UNCONFIRMED);
        return decision(row, RDCH_BARRIER, RDCH_RETRY_READY, RDCH_NAMESPACE);
    }
    if (o->match == RDCH_PENDING)
        return READ(row, RDCH_READ_MATCH);
    if (o->match != RDCH_OK)
        return DONE(row, row == 2 ? RDCH_UNRESOLVED : RDCH_UNCONFIRMED);

    if (o->registry && o->phase == RDCH_PROMOTED)
        return decision(row, RDCH_BARRIER, RDCH_SYNCED, RDCH_NAMESPACE);
    if (o->rollback || o->phase == RDCH_ROLLBACK_CHECK)
        return rollback(o, names);
    switch (o->phase) {
    case RDCH_CREATED:
        return decision(row, RDCH_FLUSH_NEW, RDCH_FLUSHED, 0);
    case RDCH_FLUSHED:
        return decision(row, RDCH_CLOSE_NEW, RDCH_CLOSED, 0);
    case RDCH_CLOSED:
        if (!(names & BIT(RDCH_NEW)) || (names & BIT(RDCH_RDY)))
            return DONE(row, RDCH_UNCONFIRMED);
        return decision(row, RDCH_MARK_RDY, RDCH_MARKED, 0);
    case RDCH_READY:
    case RDCH_CROSS_READY:
        if (row == 2)
            return cross_plan(o, names, 1);
        if (o->file[RDCH_RDY] != RDCH_V)
            return DONE(row, RDCH_UNCONFIRMED);
        if (o->file[RDCH_INI] == RDCH_D)
            return quarantine(row, names, RDCH_QUARANTINE_INI, RDCH_MOVED);
        if (names & BIT(RDCH_INI))
            return DONE(row, RDCH_UNCONFIRMED);
        return decision(row, RDCH_PROMOTE_RDY, RDCH_PROMOTED, 0);
    case RDCH_RETRY_READY:
        if ((names & BIT(RDCH_INI)) || o->file[RDCH_RDY] != RDCH_V)
            return DONE(row, RDCH_UNCONFIRMED);
        return decision(row, RDCH_PROMOTE_RDY, RDCH_RETRIED, 0);
    case RDCH_SYNCED:
        if (o->registry)
            return registry(o);
        if (row == 2 && o->cross.confirmed != RDCH_OK)
            return DONE(2, RDCH_UNRESOLVED);
        if (row == 2 && o->file[RDCH_INI] != RDCH_V)
            return cross_plan(o, names, o->cross.staged);
        if (row == 2 && (o->cross.count > 3 ||
                         o->cross.moved != (BIT(o->cross.count) - 1u)))
            return cross_plan(o, names, o->cross.staged);
        /* Cleanup can make BAK eligible for row 12. Revalidate the Setup
           selection before staging anything under the original row. */
        if (row == 13 && o->file[RDCH_INI] == RDCH_A &&
            o->file[RDCH_RDY] != RDCH_V)
            return setup_image(o, names, 1);
        return file_table(o, names);
    default:
        return DONE(row, RDCH_UNCONFIRMED);
    }
}

struct rdch_recover_decision rdch_recover(
    const struct rdch_recover_observation *o)
{
    unsigned i;
    unsigned row;
    unsigned names;
    struct rdch_recover_decision next;

    /* Successful namespace changes need a barrier even if the new
       observations are unreadable, mismatched or unsafe to act on. */
    if (!o->registry && o->result == RDCH_OK) {
        next = mutation_barrier(o);
        if (next.action == RDCH_BARRIER)
            return next;
    }

    row = o->registry ? 16 : 1;
    if (o->entry == RDCH_PENDING)
        return decision(0, RDCH_BARRIER, RDCH_NORMAL, RDCH_ENTRY);
    for (i = RDCH_INI; i < RDCH_NAMES; ++i)
        if ((!o->registry || i == RDCH_INI || i == RDCH_BAK) &&
            o->file[i] == RDCH_U)
            return DONE(row, RDCH_UNAVAILABLE);
    if (o->entry != RDCH_OK ||
        (o->final != RDCH_OK && o->final != RDCH_PENDING))
        return DONE(row, RDCH_UNCONFIRMED);
    if (!o->registry && o->file[RDCH_INI] == RDCH_L)
        return DONE(1, RDCH_TOO_LARGE);
    names = present(o);
    if (o->phase != RDCH_NORMAL)
        next = advance(o, names);
    else if (o->registry)
        next = registry(o);
    else if (o->cross.count)
        next = cross_plan(o, names, o->cross.staged);
    else
        next = file_table(o, names);
    if (o->registry || next.action == RDCH_UNCONFIRMED ||
        next.action == RDCH_UNAVAILABLE)
        return next;
    return guard(o, names, next);
}
