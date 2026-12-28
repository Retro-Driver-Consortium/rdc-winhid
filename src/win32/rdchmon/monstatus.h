/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONSTATUS_H
#define RDCH_MONSTATUS_H
#include "rdchdiag.h"
/* By path: the VxD fixtures include this header without the status folder. */
#include "../../core/status/rdchstat.h"

enum { TOUCHING, PEN, READY, DISABLED, FAULT, NOT_READY, NO_DEVICE, UNAVAILABLE };

unsigned mon_9x_source_count(unsigned minor);
int mon_9x_hosted(unsigned minor, unsigned index);
const char *mon_9x_source(unsigned index);
int mon_status_cap(const rdch_u8 *, unsigned);
unsigned mon_status_rank(unsigned rank, int present, int incomplete);
void mon_status_row(const rdch_u8 *, unsigned *, int *, int *, int *);

/* Record 0013, section 14.5: device types for the icon, menu and tooltip. */
struct mon_kinds {
    unsigned char present[RDCH_ST_KIND_LAST + 1]; /* present rows by kind */
    unsigned char ready[RDCH_ST_KIND_LAST + 1];   /* present and enabled */
    unsigned touched;   /* first kind seen touching or in range, zero if none */
    unsigned active;    /* bit per kind touching or in range now */
    int capture;        /* a present screen or pen offers capture */
};

void mon_kinds_row(const rdch_u8 *, struct mon_kinds *);
/* Kinds may be null. */
int mon_status_reply(const rdch_u8 *, unsigned, unsigned *, int *, int *, int *, int *,
                     struct mon_kinds *);
/* When each kind in use began to be. */
struct mon_use {
    unsigned active;
    unsigned long count, since[RDCH_ST_KIND_LAST + 1];
};
/* The kind the icon shows as in use, zero when none is: of the kinds in the
   active mask, the one that started last.  It changes only when a kind starts
   or stops. */
unsigned mon_in_use(struct mon_use *, unsigned active);
/* Keeps the last touched kind in *kept (reset only by a complete census
   without it) and returns the kind the Ready icon shows: the kept kind
   while it is ready, else the first ready kind, else zero. */
unsigned mon_last_used(unsigned *kept, const struct mon_kinds *, int complete);
/* Calibrate is offered only with a screen or pen that offers capture. */
int mon_menu_calibrate(const struct mon_kinds *);
/* The resource of the icon for a rank and a kind: the kind in use while
   touching or in range, else the last-used kind. */
unsigned mon_icon(unsigned rank, unsigned kind);
/* Present types in menu order; returns their number (at most 4). */
unsigned mon_menu_kinds(const struct mon_kinds *, unsigned out[4]);
const char *mon_kind_label(unsigned kind);
/* Copies head and appends the device line within size bytes, NUL included,
   cutting the device line with "..." and never the head. */
void mon_tip(char *out, unsigned size, const char *head, const struct mon_kinds *);
/* The tray tooltip, one line: the state that needs attention, else the
   present kinds (counts left out where they would not fit), else state. */
void mon_line(char *out, unsigned size, const char *attention, const char *state,
              const struct mon_kinds *);
#endif
