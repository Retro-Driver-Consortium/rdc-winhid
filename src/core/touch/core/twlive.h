/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A touch screen's or pen's part of the live data (record 0047): the last
 * frame of each kind, kept only while a program asks. Static, for the one
 * file of a driver that delivers the frames. */
#ifndef TWLIVE_H
#define TWLIVE_H

#include "rdchlive.h"

struct tw_live {
    rdch_u32 period;
    struct tw_frame screen, pen;
    struct rdch_live_data screen_count, pen_count;  /* a finger and a pen may take turns */
    int tool;                       /* the TW_APP_* whose input the engine turns into output now */
};

/* Where the output counts. */
static struct rdch_live_data *tw_live_sent(struct tw_live *L)
{
    return L->tool == TW_APP_PEN ? &L->pen_count : &L->screen_count;
}

/* The engine takes a frame of App with N contacts next: what it gives is that
 * tool's. An empty frame does not take over from the other tool. */
static void tw_live_tool(struct tw_live *L, int App, int N)
{
    int tool = App == TW_APP_PEN ? TW_APP_PEN : TW_APP_TOUCHSCREEN;

    if (tool == L->tool || (!N && L->tool)) return;
    tw_live_sent(L)->sent = 0;
    L->tool = tool;
}

/* Only behind RDCH_LIVE_ON. */
static void tw_live_frame(struct tw_live *L, const struct tw_frame *Frame, rdch_u32 Now)
{
    if (L->period != rdch_live.period) {
        L->period = rdch_live.period;
        L->screen.n = L->pen.n = 0;
        L->screen.app = L->pen.app = TW_APP_NONE;
    }
    if (Frame->app == TW_APP_TOUCHSCREEN) {
        L->screen = *Frame;
        rdch_live_touch(&rdch_live, &L->screen_count, Now, (rdch_u32)Frame->n);
    } else if (Frame->app == TW_APP_PEN) {
        L->pen = *Frame;
        /* A pen in range is not a touch. */
        rdch_live_touch(&rdch_live, &L->pen_count, Now, Frame->n && (Frame->c[0].flags & TW_CF_TIP));
    }
}

static void tw_live_point(struct rdch_live_contact *c, const struct tw_contact *from, rdch_u16 *flags,
                          const struct tw_engine *Engine)
{
    c->x = from->x;
    c->y = from->y;
    c->screen_x = from->x;
    c->screen_y = from->y;
    if (Engine) {
        if (Engine->fit_mode == 2) {
            struct rdch_cal_point source, mapped;

            source.x = from->x;
            source.y = from->y;
            rdch_cal_apply_affine(Engine->fit_q, source, &mapped);
            c->screen_x = mapped.x;
            c->screen_y = mapped.y;
        } else {
            tw_u16 x = from->x, y = from->y;

            tw_cal_orient(&Engine->cfg, &x, &y);
            tw_cal_scale(&Engine->cfg, &x, &y);
            c->screen_x = x;
            c->screen_y = y;
        }
    }
    c->width = from->w;
    c->height = from->h;
    c->pressure = from->press;
    c->id = from->id;
    c->flags = (rdch_u16)((from->flags & TW_CF_TIP) ? RDCH_LV_C_TOUCH : 0);
    if (from->w || from->h) *flags = 1;
}

/* Kind: screen or pen. Active: Status shows the row touched or in range.
 * Engine: NULL where Windows places the contacts itself. Hid: NULL for a
 * decoder without a report descriptor. */
static void tw_live_row(struct rdch_live_row *Row, const struct tw_live *L, rdch_u32 Now, int Active,
                        const struct tw_engine *Engine, const struct tw_hid *Hid)
{
    int pen = Row->kind == RDCH_LV_KIND_PEN, i, k;
    const struct tw_frame *frame = pen ? &L->pen : &L->screen;
    rdch_u16 size = 0;

    rdch_live_fill(Row, &rdch_live, pen ? &L->pen_count : &L->screen_count, Now);
    Row->x_max = Row->y_max = 65535L;
    Row->flags |= RDCH_LV_S_RANGE | RDCH_LV_S_SCREEN_POS | RDCH_LV_S_CONTACTS;
    if (!Engine) Row->flags |= RDCH_LV_S_NATIVE;
    if (pen) Row->flags |= RDCH_LV_S_HW_BUTTONS;
    if (Hid)
        for (i = 0; i < Hid->ndigi; i++)
            if (Hid->d[i].app == (pen ? TW_APP_PEN : TW_APP_TOUCHSCREEN) && Hid->d[i].nslots &&
                Hid->d[i].s[0].press.off >= 0) {
                Row->flags |= RDCH_LV_S_PRESSURE;
                Row->pressure_max = 255;
            }
    if (!pen && Engine) {
        Row->gesture = Engine->ev;
        Row->gesture_seq = Engine->evseq;
    }
    if (!Active) return;
    if (L->period != rdch_live.period || frame->app == TW_APP_NONE) {
        /* It is touched, and no report has come since the program asked. */
        Row->flags &= ~(rdch_u32)(RDCH_LV_S_CONTACTS | RDCH_LV_S_HW_BUTTONS);
        return;
    }
    for (i = k = 0; i < frame->n && k < (int)RDCH_LV_CONTACTS; i++) {
        if (frame->c[i].flags & TW_CF_NOCONF) continue;
        tw_live_point(&Row->c[k++], &frame->c[i], &size, Engine);
        if (pen) {
            if (frame->c[i].flags & TW_CF_BARREL) Row->hw_buttons |= RDCH_LV_PEN_BARREL;
            if (frame->c[i].flags & TW_CF_ERASER) Row->hw_buttons |= RDCH_LV_PEN_ERASER;
        }
    }
    Row->contacts = Row->fingers = (rdch_u16)k;
    if (size) Row->flags |= RDCH_LV_S_SIZE;
}

#endif
