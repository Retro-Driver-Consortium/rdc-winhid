/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PORTINF_X86_H
#define RDC_PORTINF_X86_H
#include "setupcore.h"
#include "portinf_logic.h"

/* Interface of the device selectors (portinf_select.c) and the package
 * checks (portinf_trust.c) that infsetup.c uses (record 0011, section
 * 7.6.8). Each module resolves its own exports through real_resolve. */

/* Component bit of the game pads, the one of the early-NT planner. */
#define SETUP_CMP_PAD ((unsigned)CMP_PAD)
#define SETUP_CMP_TOUCH 128u
#define SETUP_CMP_TPAD 256u
#define SETUP_CMP_UNTRIED 512u

/* One role per shipped nt-x86 INF.
 * X86_PAD2 and X86_PADX are the game pad roles: RDCUPAD2.INF
 * on Windows 2000 only and RDCUPADX.INF on XP and later. X86_I2C is the
 * I2C bus driver of rdc-platform-drivers, the parent of X86_HIDI.
 * X86_TOUCH and X86_TOUCH7 are the USB touch driver, whose INF has an
 * install section of its own for Windows 7. X86_TPAD is the USB touch
 * pad driver, whose INF names no device (record 0034, section 4).
 * X86_UTOUCH and X86_UTOUCH7 are the USB touch driver on the untried ids
 * (record 0030), from an INF of its own, taken only when the user asks;
 * X86_UAPPLE is the touch pad driver on the untried Apple trackpads (record
 * 0032), likewise. */
enum x86_role { X86_PS2, X86_SMB, X86_SMOU, X86_HIDI, X86_HIDK, X86_HIDM,
                X86_PAD2, X86_PADX, X86_I2C, X86_TOUCH, X86_TOUCH7, X86_TPAD,
                X86_UTOUCH, X86_UTOUCH7, X86_UAPPLE,
                X86_UELAN, X86_ROLE_COUNT };

/* Most game pad instances one plan binds; more is PORT_CONFLICT. */
#define X86_PAD_LIMIT 8

/* The longest filter list of an instance that Setup reads. A removal can
 * merge two lists, so it is well over what one driver's INF writes. */
#define X86_FILTERS 1024

/* One shipped INF row. inf, catalog and sys are file names in the nt-x86
 * package folder; section is the undecorated install section named by the
 * models line. hardware_id is NULL when the INF lists several IDs (PS2,
 * SMB, the game pads). parent is X86_ROLE_COUNT for a parent row. os_low
 * and os_high bound the systems the row applies to, as major * 256 +
 * minor, both inclusive; os_high 0xffff is open. */
struct x86_package {
    enum x86_role role;
    unsigned component;         /* CMP_PS2, CMP_SMB, CMP_HIDI or SETUP_CMP_PAD */
    const char *inf, *catalog, *sys, *section;
    const char *hardware_id;
    enum x86_role parent;
    unsigned os_low, os_high;
    const char *catalog64;      /* the nt-x64 catalog when it has another name */
};
/* The production table is in infsetup.c. Host fixtures that do not link
 * it define their own. */
extern const struct x86_package x86_packages[X86_ROLE_COUNT];

#define X86_ID_LIST 512             /* REG_MULTI_SZ bytes, final NUL included */
#define X86_CHAIN 1024              /* a device behind five hubs has a dozen parents */
#define X86_GUID 39                 /* "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}" */

/* Durable identity of one instance . parents is the instance
 * chain from the direct parent to the root, each ID NUL-terminated and the
 * list ended by an empty string. hardware and compatible are the exact
 * REG_MULTI_SZ bytes with their lengths; an absent list has length 0. */
struct x86_instance {
    char id[SETUP_ROOT], parents[X86_CHAIN];
    char hardware[X86_ID_LIST], compatible[X86_ID_LIST];
    unsigned hardware_len, compatible_len;
    char class_guid[X86_GUID];
    unsigned long cm_status, cm_problem;
    enum inf_presence presence;
};

/* DIREG_DRV values, filters and service of one instance . inf_path
 * is the InfPath value (a name in %SystemRoot%\Inf). section is InfSection,
 * the undecorated name the models line gives and the driver node reports;
 * extension is InfSectionExt, the decoration Windows added, or empty. upper and lower are the instance filter values as exact
 * REG_MULTI_SZ bytes; *_present says whether the value exists at all.
 * unbound is nonzero when the instance has no driver key. */
struct x86_binding {
    char inf_path[SETUP_ROOT], section[64], extension[32], matching_id[SETUP_ROOT], provider[64];
    unsigned long version_low, version_high;
    unsigned char upper[X86_FILTERS], lower[X86_FILTERS];
    unsigned upper_len, lower_len;
    int upper_present, lower_present;
    char service[32];
    int unbound;
};

struct real_system;
/* State of the selectors, written by portinf_select.c only. */
struct x86_state {
    struct real_system *r;
    unsigned selected;                  /* bit (1 << role) when selection[role] holds */
    struct x86_instance selection[X86_ROLE_COUNT];
    /* Every present supported game pad of the role that applies to this
     * system; selection[] is unused for them. */
    unsigned pad_count;
    struct x86_instance pads[X86_PAD_LIMIT];
};

/* portinf_select.c: identity, binding, selectors. */
enum setup_status x86_identity(struct x86_state *, const char *instance, struct x86_instance *);
enum setup_status x86_binding_read(struct x86_state *, const char *instance, struct x86_binding *);
/* Exact and unique, else PORT_CONFLICT. parent is NULL for a parent row. */
enum setup_status x86_select(struct x86_state *, enum x86_role, const struct x86_instance *parent,
                             struct x86_instance *out);
/* Every present instance with one of the IDs in ids (each
 * NUL-terminated, an empty one last) in its hardware or compatible list;
 * with parent, only its direct children. More than limit or an unreadable
 * device is PORT_CONFLICT. */
enum setup_status x86_list(struct x86_state *, const char *ids, const char *parent,
                           struct x86_instance *out, unsigned limit, unsigned *count);
/* Nonzero when the role's INF in dir names the instance for this system. */
enum setup_status x86_list_models(struct x86_state *, enum x86_role, const char *dir,
                                  struct x86_instance *out, unsigned limit, unsigned *count);
/* Game pads and USB touch: every present instance whose hardware ID list
 * holds an ID of the role's models section for this system, read from the
 * shipped INF in dir. Zero instances is success. More than limit, an
 * unreadable list or a role that does not apply to this system is
 * PORT_CONFLICT. */
enum setup_status x86_select_pads(struct x86_state *, enum x86_role, const char *dir,
                                  struct x86_instance *out, unsigned limit, unsigned *count);

/* Every present USB device, or function of one, with a HID collection of the
 * role's kind: X86_TPAD a touch pad, else a touch screen or pen. One that runs
 * our driver shows a mouse instead and is not among them. More than limit is
 * PORT_CONFLICT. */
enum setup_status x86_select_hid(struct x86_state *, enum x86_role role, struct x86_instance *out,
                                 unsigned limit, unsigned *count);

/* The version of the package INF in dir; zero when it cannot be read. */
int x86_package_version(struct x86_state *, const struct x86_package *, const char *dir,
                        unsigned long *high, unsigned long *low);

/* portinf_trust.c: package inspection, catalog, trust, prompt evidence. */
/* The catalog and trust evidence of the package in dir; zero when it is
 * incomplete. */
int x86_evidence(const struct x86_state *, const struct x86_package *, const char *dir,
                 struct inf_catalog *, struct inf_admission *);
/* What Windows said to the last signature it refused. */
unsigned long x86_trust_error(void);
/* A driver file of the package in dir. On x64 it can be in AMD64 there. */
int x86_payload(const struct real_system *, const char *dir, const char *name, char out[SETUP_ROOT]);
/* The prompt Windows shows for the package beside Setup, or INF_REFUSE. */
enum inf_prompt x86_plan_prompt(struct x86_state *, const struct x86_package *, int unattended);
#endif
