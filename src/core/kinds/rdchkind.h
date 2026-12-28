/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Setup driver choice by device kind (record 0011 section 3.5).
 * One C89 resolver for every winhid Setup: DOS, Win16 and Win32. It holds
 * no state and calls no library routine. Each family's Setup fills
 * struct rk_input from its facts and record, and maps the component
 * names of its family (rk_component_name) to its own identifiers. */
#ifndef RDCHKIND_H
#define RDCHKIND_H

struct rk_route { unsigned long comps; const char *absent; };
struct rk_need { int family, kind; unsigned long comps; };
struct rk_lock { int family, kind, role, program; const char *reason; };
struct rk_excl { int family, kind; unsigned long comps; int when; const char *setting; };
enum rk_when { RK_WHEN_ALWAYS, RK_WHEN_PS2_NOT_MOUSE, RK_WHEN_NO_PINCH };

#include "rdchkind_tab.h"

#define RK_BIT(n) (1u << (n))
#define RK_ALL_KINDS (RK_DEVICE_KINDS | RK_PROGRAM_KINDS)

/* Run-time state of one role's route (3.5.2). A route the table marks
 * absent is absent whatever the caller says. */
/* RK_NO_PORT: the route works but has no configured port that passes the
 * owner check (serial touch, 3.5.5): nothing is planned for it, and a row
 * with no other route is greyed with the reason that a port is needed. */
enum rk_route_state { RK_USABLE, RK_MISSING, RK_REFUSED, RK_ABSENT, RK_NO_PORT };

/* Detection of one route (3.5.5), ordered by strength. */
enum rk_detect { RK_NOT_FOUND, RK_UNDETECTABLE, RK_POSSIBLE, RK_FOUND };

/* Switch scheme (3.5.8). */
struct rk_switches {
    unsigned add, drop;         /* named kinds */
    int add_all, drop_all;
    int seen_add, seen_drop;
    const char *bad;            /* the offending token, for the message */
    unsigned bad_len;
};

enum rk_parse {
    RK_SW_NOT_OURS = 0, RK_SW_OK = 1,
    RK_E_UNKNOWN_KIND = -1, RK_E_EMPTY = -2, RK_E_REPEATED = -3,
    RK_E_RETIRED = -4, RK_E_BOTH = -5
};

/* Accepts /ADD:list, /DROP:list and the retired per-bus switches
 * (case-insensitive). Returns RK_SW_NOT_OURS for any other argument. */
int rk_parse_switch(struct rk_switches *s, const char *arg);
/* After the last argument: a kind named on both sides, or ALL on both. */
int rk_switches_finish(struct rk_switches *s);

struct rk_result;

struct rk_input {
    int family;                         /* enum rk_family */
    unsigned char route[RK_ROLE_COUNT]; /* enum rk_route_state */
    const char *why[RK_ROLE_COUNT];     /* reason key of a refused route */
    unsigned char detect[RK_ROLE_COUNT];/* enum rk_detect */
    /* Kinds (RK_BIT) the route's devices were identified as, one bit per
     * qualified instance kind, and the kinds an unidentified device of the
     * route could be. Both 0: a device that could be any kind the role
     * serves. Used with RK_POSSIBLE and RK_FOUND only. */
    unsigned ident[RK_ROLE_COUNT];
    unsigned maybe[RK_ROLE_COUNT];
    int pinch_keyboard;                 /* a kept pad uses a keyboard collection */
    int record;                         /* an install record exists */
    int record_has_kinds;
    unsigned rec_kinds, rec_declined;
    /* Per role, the kinds its recorded and live binding serves now, less
     * the kinds an exclusion in effect turns off on that route (/NOTP on
     * PS/2 leaves MOUSE). A shared client alone proves no kind until its
     * collections are known. For SETTINGS: the calibration program of this
     * very target is installed and verified. */
    unsigned rec_live[RK_ROLE_COUNT];
    /* Per role, the kinds its route is installed for: the routes result of
     * the run last committed, whether or not a device was ever seen. */
    unsigned rec_owned[RK_ROLE_COUNT];
    /* Components the record shows installed, whether or not a device uses
     * them now. */
    unsigned long installed;
    /* DOS line: the recorded routes (Routes=, per role the kinds) of the
     * targets this run did not select, joined (3.5.9). 0 in the
     * per-target calls and on the other families. */
    unsigned keep_routes[RK_ROLE_COUNT];
    /* DOS line, last of the three calls of 3.5.2: the per-target results.
     * Joined, they replace this call's own plan, pending work and locks,
     * so that nothing is planned or locked that no target qualified. */
    const struct rk_result *targets;
    unsigned target_count;
    /* Roles left out of this run only (a reduced retry such as
     * /vxdonly): not planned and not pending. With a record the recorded
     * kinds are used, switches and choice are ignored (the caller refuses
     * them) and the record pair comes back unchanged. */
    unsigned mask_roles;
    /* Roles the user left out: not planned, not held and not pending. The
     * caller clears their recorded bindings, so that they are removed. */
    unsigned off_roles;
    /* Roles the user ticked: planned for a ticked kind they serve, whether
     * or not a device is seen. */
    unsigned on_roles;
    int upgrade;                        /* /upgrade */
    struct rk_switches sw;
    /* The user's own ticks from the dialog or menu: requested as the user
     * changed it, never ticked, which has the ticks of the locks in it.
     * Ignored unless choice_given. Locked and greyed rows are forced. */
    int choice_given;
    unsigned choice;
    /* DOS line, per-target calls: the first call's cleared kinds, with
     * choice its requested kinds and sw empty (the last call judges the
     * switches). A kind the user cleared is not held where this target
     * greys it. */
    unsigned cleared;
};

enum rk_state {
    RK_ST_NOT_FOUND, RK_ST_UNDETECTABLE, RK_ST_POSSIBLE, RK_ST_FOUND,
    RK_ST_GREYED, RK_ST_MISSING
};

enum rk_status {
    RK_OK = 0,
    RK_NOTHING = 1,         /* no row ticked and none recorded: refuse */
    RK_REMOVE_ALL = 2,      /* later Windows run with no row: the uninstall */
    RK_DOS_ALL_OFF = 3,     /* DOS line: not a removal route, refuse */
    RK_LOCKED_DROP = 4      /* /DROP named a locked program row: refuse */
};

struct rk_result {
    int status;
    unsigned defaults;                  /* ticks before the switches */
    unsigned requested;                 /* ticks before the locks */
    unsigned cleared;                   /* kinds a switch or the choice cleared */
    unsigned ticked;                    /* final ticks */
    unsigned greyed, locked;
    unsigned lock_waits;                /* locked programs a route waits for, none installed to keep */
    unsigned char state[RK_KIND_COUNT]; /* enum rk_state */
    const char *why[RK_KIND_COUNT];     /* greyed reason or lock reason */
    unsigned roles;                     /* planned roles */
    unsigned kind_roles[RK_KIND_COUNT]; /* the same, per ticked kind */
    /* Per role, the kinds whose binding is planned or held: the Routes= to
     * record at the commit (per target on the DOS line). */
    unsigned routes[RK_ROLE_COUNT];
    unsigned pending;                   /* roles of ticked kinds waiting on a prerequisite */
    unsigned kind_pending[RK_KIND_COUNT]; /* the same, per ticked kind */
    /* Planned components. In the last call for DOS-line targets this is
     * their union: a target's own parts come from its own result only. */
    unsigned long comps;
    /* Everything that must stay or be installed: comps, what
     * keep_routes needs, and the held bindings with their parts. Installed
     * components outside it are the ones a kind change removes. */
    unsigned long keep;
    unsigned long excl;                 /* bit i: rk_excl_row(family, i) applies */
    unsigned long excl_leave;           /* rows a reduced retry leaves as they are, set or not */
    unsigned coupled;                   /* kinds with the coupling note */
    unsigned missing;                   /* kinds with pending (Q87) or held work: result 4 */
    unsigned still_used;                /* DOS line: kinds not requested that an unselected target uses: result 4 */
    unsigned idle;                      /* ticked kinds with nothing to plan now */
    unsigned skipped;                   /* /ADD kinds skipped because greyed */
    unsigned rec_kinds, rec_declined;   /* the record pair to publish: requests, not lock ticks */
    unsigned new_found;                 /* found now, not recorded (upgrade list) */
};

void rk_resolve(const struct rk_input *in, struct rk_result *out);
/* 1 where the family has no driver for the role. */
int rk_role_absent(int family, int role);

/* Legacy record migration (3.5.9): the kinds rec_live shows in effect.
 * rec_live has RK_ROLE_COUNT entries, as in struct rk_input. */
unsigned rk_legacy_kinds(const unsigned *rec_live);

const char *rk_family_name(int family);
const char *rk_kind_token(int kind);
const char *rk_role_name(int role);
unsigned rk_component_count(int family);
const char *rk_component_name(int family, unsigned index);
/* The index of a named component of the family, or -1. */
int rk_component_index(int family, const char *name);
/* Exclusion rows: index i of the family's rows, or 0 past the end. */
const struct rk_excl *rk_excl_row(int family, unsigned i);
unsigned rk_kind_roles(int kind);
/* The components of a role's route in the family; 0 when it is absent. */
unsigned long rk_route_comps(int family, int role);

#endif
