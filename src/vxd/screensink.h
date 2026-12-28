/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The sources of HID_Screen_Touch: which are open and what each holds down
   (record 0040). No system call; the caller holds the pointer lock. */
#ifndef SCREENSINK_H
#define SCREENSINK_H

#define SCREENSINK_SOURCES 4

struct screensink {
    unsigned long last;                 /* the last id given; ids are not reused */
    unsigned long id[SCREENSINK_SOURCES];  /* 0: free */
    unsigned long buttons[SCREENSINK_SOURCES];
    unsigned long owes[SCREENSINK_SOURCES];    /* gave motion or a wheel not yet delivered */
};

/* The new id, 0 when every place is taken or the ids are used up. */
unsigned long screensink_open(struct screensink *s);
/* The place of an open id, -1 else. */
int screensink_find(const struct screensink *s, unsigned long source);
/* What all open sources hold, with place i holding buttons instead. */
unsigned long screensink_with(const struct screensink *s, int i, unsigned long buttons);
void screensink_close(struct screensink *s, int i);
/* Closes every source. */
void screensink_reset(struct screensink *s);
int screensink_busy(const struct screensink *s);
/* Every motion and wheel taken so far has gone to the mouse client. */
void screensink_delivered(struct screensink *s);

#endif
