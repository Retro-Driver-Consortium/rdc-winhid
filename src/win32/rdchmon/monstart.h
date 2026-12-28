/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A driver that Windows did not start after a restart (record 0009, 4.4). */
#ifndef RDCH_MONSTART_H
#define RDCH_MONSTART_H

/* A USB device that is still being started at the logon, on a slow PC or
 * behind a hub, has settled after a minute; the second look is far enough
 * behind the first to leave out one that is just being restarted. Both count
 * from the start of the program. */
#define MON_START_FIRST  60000U
#define MON_START_SECOND 90000U
#define MON_START_ID 256        /* MAX_DEVICE_ID_LEN is 200 */
#define MON_START_MAX 8

enum mon_start_result {
    START_SHOWN, START_TOLD, START_CLOSED, START_RECOVERED, START_UNREADABLE, START_BUSY, START_NONE
};

struct mon_start_device {
    char service[64], id[MON_START_ID], name[MON_START_ID];
    int readable;               /* Windows gave the problem code */
    unsigned long problem;      /* 0 for a device without a problem */
};

struct mon_start_ops {
    /* Until so long after the start of the program; 0 when it ends. */
    int (*wait)(void *, unsigned ms);
    int (*busy)(void *);        /* Setup or Windows' installation, or unknown */
    /* 1 for the present device of this index, 0 after the last one, -1 when
     * the list cannot be read. Only our devices need more than the service. */
    int (*device)(void *, unsigned index, struct mon_start_device *);
    void (*done)(void *);       /* after each walk */
    int (*told)(void *, const char *id);    /* marks it; 1 if this logon knew */
    void (*untell)(void *, const char *id); /* takes the mark back */
    /* 0 when the box did not come up, or was closed by anything but the
     * user: Setup, Windows' installation or the end of the program. */
    int (*show)(void *, const struct mon_start_device *);
    /* The device is set for SHOWN, TOLD and CLOSED, else it may be null. */
    void (*log)(void *, enum mon_start_result, const struct mon_start_device *);
};

int mon_start_system(unsigned major, unsigned minor);
int mon_start_ours(const char *service);
void mon_start_run(const struct mon_start_ops *, void *);
#endif
