/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A page of the Setup window as a list of things to draw and to press, built
 * from the engine's codes. No window: a test builds and draws every page. */
#ifndef RDC_WIZPAGE_H
#define RDC_WIZPAGE_H
#include "../ui/uikit.h"
#include "wizwin.h"

/* ---- wizart.c ---- */
enum wz_art {
    WZ_ART_START, WZ_ART_DEVICES, WZ_ART_FOLDER, WZ_ART_CHECK, WZ_ART_WORK, WZ_ART_REMOVE,
    WZ_ART_DONE, WZ_ART_WARN, WZ_ART_STOP, WZ_ART_ASK, WZ_ART_RESTART, WZ_ART_CALIB
};
void wz_draw_art(const struct ui_paint *, int x, int y, int art);
void wz_draw_device(const struct ui_paint *, int x, int y, int kind);
void wz_draw_folder(const struct ui_paint *, int x, int y);

/* ---- what is on the window ---- */
enum wz_type {
    WZ_TEXT, WZ_LABEL /* its letter goes to id */, WZ_BOLD, WZ_WARN, WZ_GROUP, WZ_TICK, WZ_RADIO, WZ_BUTTON, WZ_EDIT, WZ_COMBO, WZ_LIST,
    WZ_DOC, WZ_BAR, WZ_FOLDERS
};
#define WZF_ON 1
#define WZF_OFF 2
#define WZF_DEFAULT 4
enum wz_id {
    ID_NONE, ID_BACK = 1000, ID_NEXT, ID_CANCEL, ID_LEFT, ID_LIST, ID_SELECT, ID_DETAILS, ID_LOOK,
    ID_PORT, ID_CONTROLLER, ID_FOLDER, ID_BROWSE, ID_SUGGESTED, ID_RISK, ID_DOC, ID_AGREE_MAKER,
    ID_AGREE_SPARE, ID_PURGE, ID_NOW, ID_LATER, ID_OPEN, ID_DISK, ID_FOLDERS, ID_NAME,
    ID_TASK                     /* ID_TASK + n: the n-th choice of the first page */
};
struct wz_item {
    BYTE type, flags;
    WORD id;
    short x, y, w, h;
    const char *text;
};
struct wz_line {
    char kind;                  /* h heading, t plain, ! warning, c done or plus, x not or minus, i set in, p, g gap;
                                 * steps: > now, v done, f failed, . not yet, d device */
    const char *text;
};
#define WZ_ITEMS 64
#define WZ_LINES 512
#define WZ_POOL 49152
struct wz_page {
    const struct ui_paint *p;   /* for measuring, while the page is built */
    unsigned items, lines, used, overflow;
    struct wz_item item[WZ_ITEMS];
    struct wz_line line[WZ_LINES];
    const char *const *steps;   /* NULL: no list of steps */
    unsigned step, step_count;
    int art, art_x, art_y;
    const char *title;
    BYTE plan;                  /* the box shows what will be done: plus and minus */
    BYTE closed;                /* the window cannot be closed now */
    BYTE focus_first;           /* the focus starts here, not at the first thing */
    WORD focus;
    char pool[WZ_POOL];
};

/* What the user did that the engine is told only with the answer. */
struct wz_view {
    unsigned list_line, list_top;
    BYTE shut[3];
    BYTE touched;
    int doc_top, doc_most;
    BYTE agree_maker, agree_spare;
    BYTE later;
    int folder_code;
    unsigned task_count;
    BYTE task[4];
    unsigned at, busy_from;     /* the bar's place */
    BYTE asks;
    BYTE again, only_add;       /* Devices of a second run; its installed rows are fixed */
    BYTE from_start;            /* the first page was shown */
};

enum wz_mode {
    WZ_NONE, WZ_START, WZ_SEARCH, WZ_CHOOSE, WZ_FOLDER, WZ_CHECK, WZ_WORK_PAGE, WZ_CALIBRATE,
    WZ_FINISH, WZ_STOP, WZ_POINTER
};
struct wz_work {
    BYTE task;
    unsigned steps;
    int now, kind, twin;
    int failed;                 /* with WZ_UNDO: the step before it, or -1 */
};

void wz_build_start(struct wz_page *, struct wz_view *, const struct wiz_state *);
void wz_build_search(struct wz_page *, const struct wz_view *);
void wz_build_devices(struct wz_page *, struct wz_view *, const struct wiz_devices *);
void wz_build_folder(struct wz_page *, const struct wz_view *, const struct wiz_folder *);
void wz_build_check(struct wz_page *, const struct wz_view *, const struct wiz_plan *);
void wz_build_work(struct wz_page *, const struct wz_view *, const struct wz_work *);
void wz_build_calibrate(struct wz_page *);
void wz_build_finish(struct wz_page *, const struct wz_view *, const struct wiz_result *);
void wz_build_stop(struct wz_page *, const struct wiz_stop *);
void wz_build_pointer(struct wz_page *, int what);
/* Boxes in front of the window; their sizes. */
void wz_build_details(struct wz_page *, const struct wiz_row *, int *w, int *h);
void wz_build_plan_text(struct wz_page *, const char *text, int *w, int *h);
void wz_build_cancel(struct wz_page *, int *w, int *h);
void wz_build_changed(struct wz_page *, int *w, int *h);
void wz_build_browse(struct wz_page *, const char *disk, const char *name,
                     const char *result, int *w, int *h);

/* Draws all but the rows of WZ_FOLDERS and the text of WZ_EDIT. */
void wz_draw(const struct ui_paint *, const struct wz_page *, const struct wz_view *,
             const struct wiz_devices *, WORD focus, WORD down);

/* A name as it is: "&" is a letter of it. */
void wz_draw_name(const struct ui_paint *, int x, int y, const char *, int chosen, int room);
int wz_name_width(const struct ui_paint *, const char *);

/* The bar alone, while Setup works. */
void wz_draw_bar(const struct ui_paint *, const struct wz_page *, const struct wz_view *);

/* How high the lines of the box are, with or without a scroll bar beside them. */
int wz_doc_height(const struct ui_paint *, const struct wz_page *, const struct wz_item *, int bar);

/* The lines of the device list as they are shown: a heading (row -1) or a row. */
struct wz_row { signed char group; short row; };
unsigned wz_list(const struct wz_view *, const struct wiz_devices *, struct wz_row *, unsigned most);
int wz_list_height(const struct wz_row *);
/* How many lines from top fit in height; the top that brings line into view. */
unsigned wz_list_fit(const struct wz_row *, unsigned lines, unsigned top, int height);
/* The last top: from there on all lines are seen. */
unsigned wz_list_most(const struct wz_row *, unsigned lines, int height);
unsigned wz_list_show(const struct wz_row *, unsigned lines, unsigned top, unsigned line, int height);
int wz_can_tick(const struct wiz_row *);
/* 1 when "Next" can go on. */
int wz_ready(const struct wz_view *, const struct wiz_devices *);

/* ---- wiztext.c ---- */
int wz_early_nt(void);          /* NT 3.1 to 3.51: no clock with icons */
const char *wz_device_name(int kind);
const char *wz_device_use(const struct wiz_row *);
const char *wz_reason(int);
const char *wz_cause(int);
const char *wz_folder_text(int);
const char *wz_programs(void);
const char *wz_controller_name(unsigned);
struct wz_stop_text { const char *head, *why, *act[3]; };
void wz_stop_say(int code, struct wz_stop_text *);
/* Text of the page: %s is a, then b. */
const char *wz_say(struct wz_page *, const char *form, const char *a, const char *b);
#endif
