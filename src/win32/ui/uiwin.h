/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The settings window (record 0049). */
#ifndef UIWIN_H
#define UIWIN_H
#include "uilive.h"

struct ui_start {
    HINSTANCE instance;
    const struct ui_env *env;
    const char *title;
    /* What to open: a device kind and a page (P_NONE: the device's last or
     * first); UD_KINDS: the page used last. */
    unsigned kind, page;
    unsigned place;             /* PADSET_* of the pad wanted, 0xff any */
    const char *say;            /* a message once the window is there */
    const char *(*found)(void); /* asked once the devices are read: what to say, NULL nothing */
    const char *missing;        /* said when no device of kind is there */
    int hidden;                 /* the pictures': not on the screen */
    unsigned action;            /* an action to begin with, UA_NONE */
    const char *version, *windows, *folder;
    unsigned files;
    const char *const (*file)[3];
    /* The page used last, kept by the caller for the next start. */
    unsigned (*recall)(unsigned device_kind);
    void (*keep)(unsigned device_kind, unsigned page);
};
#define UA_NONE 0xff

HWND ui_open(const struct ui_start *);
/* The message loop; the exit code. ui_dialog: another window of the program
 * that has controls of Windows, NULL for none. */
extern HWND ui_dialog;
int ui_run(void);
/* An action that disabled the window has ended. */
void ui_action_done(void);
void ui_refresh_devices(void);

/* For the pictures and the tests. */
extern DWORD (*ui_clock)(void);
extern int ui_other_dpi;
extern RECT ui_other_area;
extern void (*ui_say)(const char *);       /* in place of a message box */
unsigned ui_window_focus(DWORD *value);
int ui_window_in_view(void);                /* the control with the focus is */
struct ui_model *ui_window_model(void);
void ui_show_page(unsigned device, unsigned page);
void ui_show_live(const struct ui_live *);
void ui_paint_all(const struct ui_paint *);
const struct ui_page *ui_window_page(void);
struct ui_view *ui_window_view(void);
void ui_ask_direction(void);
HWND ui_ask_window(void);
#endif
