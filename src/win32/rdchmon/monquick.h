/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_MONQUICK_H
#define RDCH_MONQUICK_H

#define MON_QUICK_PATH 260
#define MON_QUICK_LIMIT 600000U

enum mon_quick_state { QUICK_IDLE, QUICK_RUNNING, QUICK_DONE, QUICK_TIMED_OUT };
enum mon_quick_result { QUICK_FAILED, QUICK_SAVED, QUICK_INCOMPLETE };

struct mon_quick {
    enum mon_quick_state state;
    enum mon_quick_result result;
    char path[MON_QUICK_PATH];
};

struct mon_quick_process {
    int (*create)(void *);
    /* Wait returns 1 for exit, 0 for still running, -1 on error. */
    int (*wait)(void *, unsigned ms, unsigned *code);
    unsigned (*now)(void *);
    int (*cancelled)(void *);
    /* Read returns immediately, including when the pipe is empty. */
    unsigned (*read)(void *, char *, unsigned);
    void (*terminate)(void *);
    void (*close)(void *, int retain);
};

int mon_quick_begin(struct mon_quick *);
void mon_quick_run(struct mon_quick *, const struct mon_quick_process *, void *);
void mon_quick_finish(struct mon_quick *, int child_pending);

struct mon_quick_key {
    unsigned setting;
    int registered;
};

int mon_quick_key_update(struct mon_quick_key *, unsigned, void *,
                         int (*)(void *, unsigned, unsigned), void (*)(void *));
/* Takes the WM_HOTKEY lParam: modifiers in the low word, the key in the high word. */
int mon_quick_key_match(const struct mon_quick_key *, unsigned long);

/* Retries a post into a full queue for five seconds, pausing 100 ms between
 * tries; returns 0 if it never posts. */
#define MON_QUICK_POST_LIMIT 5000U
int mon_quick_post(void *, int (*post)(void *), unsigned (*now)(void *),
                   void (*pause)(void *, unsigned));

#endif
