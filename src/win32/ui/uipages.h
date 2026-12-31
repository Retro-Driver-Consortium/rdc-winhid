/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What stands on each page (record 0049). */
#ifndef UIPAGES_H
#define UIPAGES_H
#include "uimodel.h"
#include "uikit.h"
#include "rdchlive.h"

enum ui_page_id {
    P_PAD_LIVE, P_PAD_TAP, P_PAD_SCROLL, P_PAD_SPEED, P_PAD_GESTURES,
    P_STICK_LIVE, P_STICK_MAIN, P_STICK_FINE,
    P_SCREEN_LIVE, P_SCREEN_TAP, P_SCREEN_SCROLL, P_SCREEN_FINGERS, P_SCREEN_CALIBRATE,
    P_SCREEN_DIRECTION, P_SCREEN_SOUND, P_SCREEN_PORT, P_SCREEN_FINE,
    P_PEN_LIVE, P_PEN_HOLD,
    P_MOUSE_LIVE, P_MOUSE_POINTER, P_MOUSE_WHEEL, P_MOUSE_MIDDLE, P_MOUSE_SIDE,
    P_GAME_LIVE, P_GAME_SETTINGS,
    P_KEYS_LIVE,
    P_DEVICES, P_ICON, P_LOG, P_START, P_ABOUT,
    P_COUNT
};
#define P_NONE P_COUNT

enum ui_live_state {
    UL_NONE,            /* the driver has no Live call */
    UL_SILENT,          /* no answer */
    UL_WITHHELD, UL_GONE, UL_BUSY, UL_OFF, UL_WAITING, UL_DATA
};
#define UI_TRAIL 256
struct ui_live {
    int state;
    struct rdch_live_row row;
    char last[48];
    unsigned trail, trail_next;
    struct { short x, y; } point[UI_TRAIL];     /* 0 to 1000 of the surface; x -1: a new stroke */
    DWORD keys;                 /* a keyboard's count since the page opened */
    int key_now;
    DWORD hold;                 /* 0 to 1000 */
};

enum ui_item_kind {
    UI_TEXT, UI_RIGHT, UI_PARA, UI_GROUP, UI_RULE, UI_ART, UI_ICON,
    UI_TICK, UI_RADIO, UI_COMBO, UI_SLIDER, UI_EDIT, UI_BUTTON, UI_LIST,
    UI_LIVE, UI_TRY
};
#define UI_CONTROL(kind) ((kind) >= UI_TICK && (kind) <= UI_LIST)
#define UI_F_OFF 1
#define UI_F_BOLD 2
#define UI_F_DEFAULT 4

/* Ids: a field, UI_FAULT_TEXT + a text, or one of these. */
enum ui_id {
    ID_TREE = 0x1ff,            /* the list of pages: no control of the page */
    ID_OK = 0x200, ID_CANCEL, ID_APPLY, ID_DEFAULTS, ID_ELEVATE,
    ID_RESET_SENSITIVITY, ID_RESET_SPEED, ID_OWN,
    ID_CLEAR, ID_CALIBRATE, ID_UNCALIBRATE, ID_PLAY,
    ID_ADD, ID_REMOVE, ID_NAME,
    ID_GOTO, ID_AGAIN, ID_SERIAL,
    ID_QUICK, ID_REPORT, ID_SNAPSHOT, ID_VIEWLOG, ID_README, ID_SETTINGSLIST,
    ID_KEEP, ID_BACK,
    ID_LIST_FINE = 0x300, ID_LIST_ACTIONS, ID_LIST_PROGRAMS, ID_LIST_DEVICES, ID_LIST_START,
    ID_LIST_FILES,
    UI_LISTS_END
};
#define UI_LISTS (UI_LISTS_END - ID_LIST_FINE)

/* The live parts and the places to try. */
enum ui_live_part {
    LV_PAD, LV_PAD_BIG, LV_STICK, LV_STICK_BIG, LV_SCREEN, LV_SCREEN_BIG, LV_PEN, LV_PEN_BIG,
    LV_MOUSE, LV_MOUSE_BIG, LV_GAME, LV_GAME_BIG, LV_KEYS, LV_ALIGN, LV_PORT
};
enum ui_try { TRY_AREA, TRY_SCROLL, TRY_DOUBLE, TRY_TARGETS };

struct ui_item {
    BYTE kind, ink, flags, pad;
    short x, y, w, h;
    WORD id;
    DWORD value;                /* a radio's choice, an art, a part */
    const char *text;
};
#define UI_ITEMS 96
#define UI_POOL 3072
struct ui_page {
    struct ui_item item[UI_ITEMS];
    unsigned items, used, full;
    char pool[UI_POOL];
    int end;                    /* the lowest line of the live part */
};

/* What the builder needs besides the model. */
struct ui_view {
    struct ui_model *model;
    unsigned device, page;
    unsigned focus;             /* the id whose explanation is shown */
    DWORD focus_value;
    int row[UI_LISTS];          /* chosen line of each list */
    int top[UI_LISTS];
    const char *note;           /* the bottom line, the page's own when NULL */
    const char *version, *windows, *folder;     /* About */
    unsigned files;
    const char *const (*file)[3];
    const char *value_text;     /* what the edit field holds, NULL: the value */
    int align_x, align_y, aligned;      /* the alignment test's last touch */
    int tried;                  /* TRY_DOUBLE: a double tap came */
};

unsigned ui_topics(const struct ui_model *, unsigned device, BYTE topic[P_COUNT]);
const char *ui_topic_name(unsigned page);
unsigned ui_page_kind(unsigned page);
/* The page a device opens with. */
unsigned ui_first_topic(unsigned device_kind);
int ui_page_live(unsigned page);

void ui_build(struct ui_page *, const struct ui_paint *, const struct ui_view *);
void ui_draw_items(const struct ui_page *, const struct ui_paint *, const struct ui_view *,
                   const struct ui_live *, unsigned focus_id, DWORD focus_value, unsigned down_id,
                   const RECT *part);
/* The fields of the page, for Page defaults. */
unsigned ui_page_fields(const struct ui_view *, WORD field[U_FIELDS]);
struct ui_store *ui_page_store(const struct ui_view *);
/* A list's lines. */
unsigned ui_list_rows(const struct ui_view *, unsigned list);
void ui_list_cell(const struct ui_view *, unsigned list, unsigned row, unsigned column, char *out);
/* The field of a line of Fine settings, Start-up or the gestures. */
unsigned ui_list_field(const struct ui_view *, unsigned list, unsigned row);
#define UI_ROW 16
int ui_list_seen(const struct ui_item *);
int ui_list_heads(unsigned list);
void ui_draw_live(const struct ui_paint *, const struct ui_item *, const struct ui_view *,
                  const struct ui_live *);
/* The surface of a live part, for the drawing area and the trail. */
int ui_live_surface(const struct ui_item *, RECT *);
/* A name of the programs left out. */
unsigned ui_names(const char *list, unsigned index, char *out, unsigned size);
/* Takes one out; the others stay as they were written. */
void ui_name_cut(char *list, unsigned index);
#endif
