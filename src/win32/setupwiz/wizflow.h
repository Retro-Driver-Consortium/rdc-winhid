/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The pages of the Setup wizard and the text its pages take, with no call of
 * Windows, so that a host test reads them (test/t_wizflow.c). */
#ifndef RDC_WIZFLOW_H
#define RDC_WIZFLOW_H

/* What the caller asks for. */
enum { SETUPWIZ_CHOOSE, SETUPWIZ_ASK, SETUPWIZ_NOTE, SETUPWIZ_FINISH };
/* What it is told. SETUPWIZ_STAY stays inside the window. */
enum {
    SETUPWIZ_ERROR = -1, SETUPWIZ_CANCEL, SETUPWIZ_OK, SETUPWIZ_CHANGE, SETUPWIZ_BACK,
    SETUPWIZ_RESTART, SETUPWIZ_STAY
};
enum {
    WIZ_WELCOME, WIZ_DEVICES, WIZ_SUMMARY, WIZ_NOTE, WIZ_PROGRESS, WIZ_FINISH
};

struct wizflow {
    int page;
    int welcomed;  /* the Welcome page was left once */
    int advance;   /* the plan is being made again: the Summary comes next */
    int touched;   /* something was changed: Cancel asks first */
    int request;   /* what the caller asked for */
    int question;  /* the request asks before something is changed */
    int can_back;  /* a question that came after the Devices page */
};

/* SETUPWIZ_STAY with the page set, or the answer at once. */
int wizflow_enter(struct wizflow *, int request, int question, int can_back);
/* "Next >". changed: the Devices page differs from what was planned. */
int wizflow_next(struct wizflow *, int changed);
int wizflow_back(struct wizflow *);
/* Whether "< Back" is there, and whether Cancel is. */
int wizflow_has_back(const struct wizflow *);
/* 1 when the page's window takes the foreground back as it is shown. */
int wizflow_takes_front(int page);
int wizflow_has_cancel(const struct wizflow *);

/* A plan without the device codes and the present drivers, which the Devices
 * page shows. 0 when it does not fit. */
int wiz_summary_text(const char *plan, char *out, unsigned size);
/* Takes the "Install?" line, or the "Continue?" of a plan that installs, off
 * the end of the text. 1 when it did: the button says Install then. */
int wiz_install_question(char *plan);
/* Rows of the given heights in a view of room: how many are whole from top. */
unsigned wiz_rows_fit(const int *height, unsigned count, unsigned top, int room);
/* The first row to show, so that the row focus is in view. */
unsigned wiz_rows_top(const int *height, unsigned count, unsigned top, unsigned focus, int room);
/* Every line end as CR LF, as an edit control wants it. 0 when cut. */
int wiz_crlf(const char *text, char *out, unsigned size);
/* A copy of a dialog template (not DIALOGEX) with another font and more
 * style bits. The new length, or 0 when the template is not one this reads. */
unsigned wiz_template(const unsigned char *in, unsigned length, unsigned char *out,
                      unsigned size, const char *face, unsigned points,
                      unsigned long style);
#endif
