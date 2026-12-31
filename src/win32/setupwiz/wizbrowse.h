/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The folders of the Browse box: the way from the disk to the open folder,
 * and below it the folders in it. Windows NT 3.1 has no such box of its own. */
#ifndef RDC_WIZBROWSE_H
#define RDC_WIZBROWSE_H
#include "wizdata.h"

#define WIZ_FOLDERS 4096
#define WIZ_BROWSE_FIT 8       /* the rows that are seen */
struct wiz_browse {
    char base[WIZ_LONG];                /* the open folder, "D:\" or "D:\Tools" */
    char name[WIZ_LONG];                /* what is new below the chosen one */
    char result[WIZ_PATH];
    char disk[26];
    unsigned disks;
    int chosen, top;                    /* rows */
    int count;
    char *text;                         /* the names, one behind the other */
    unsigned used;
    const char *child[WIZ_FOLDERS];
};

/* A copy that ends; Windows NT 3.1 has no lstrcpynA. */
void wiz_copy(char *to, const char *from, unsigned size);

void wiz_browse_begin(struct wiz_browse *, const char *path);
void wiz_browse_end(struct wiz_browse *);
void wiz_browse_disk(struct wiz_browse *, char letter);
int wiz_browse_rows(const struct wiz_browse *);
int wiz_browse_depth(const struct wiz_browse *);       /* the row of the open folder */
const char *wiz_browse_name(const struct wiz_browse *, int row, int *level);
void wiz_browse_choose(struct wiz_browse *, int row, int fit);
void wiz_browse_open(struct wiz_browse *);
void wiz_browse_up(struct wiz_browse *);
void wiz_browse_named(struct wiz_browse *, const char *);
const char *wiz_browse_result(const struct wiz_browse *);
#endif
