/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * uapple.c - the Apple USB trackpads as a family of the USB touch pad driver (ufam.h;
 * design records 0034 and 0032): which interfaces, the mode switch and the way back, and
 * reads to contacts. The packet layouts and request bytes are tapple.c's.
 *
 * The pad is never left without a pointer: a switch that fails does not fail the start,
 * and the reports of a pad in mouse mode are passed on.
 */
#include "ufam.h"
#include "../touch/apple/tapple.h"

/* A pad in mouse mode sends the mouse report of its report descriptor, and only that is
   taken when the descriptor was read. Without it, which layout a real pad sends is not read
   yet; taken then: a bcm5974 pad the boot layout (3 or 4 bytes) or report ID 2 in front (5 to 8
   bytes), the Magic Trackpad 2, whose reports all carry an ID, only ID 2 in front (4 to 8
   bytes), so that a right button (02h) is never read as an ID nor the reverse. A report is
   taken only when its button byte names no button past the third. No multitouch packet is
   this short, except the bcm5974 control response of 2 bytes. */
#define MOUSE_ID    2
#define MOUSE_BTNS  7

static int MouseReport(UPAD *p, int mt2, const UCHAR *rep, ULONG len)
{
    if (p->MouseLen) return upad_family_report(p, rep, len);
    if (len > 8) return 0;
    if (len >= (mt2 ? 4u : 5u) && rep[0] == MOUSE_ID) {
        rep++;
    } else if (mt2 || len < 3 || len > 4) {
        return 0;
    }
    if (rep[0] > MOUSE_BTNS) return 0;
    upad_mouse(p, rep[0], (LONG)(signed char)rep[1], (LONG)(signed char)rep[2]);
    return 1;
}

struct uapple {
    const struct ta_bcm_config *cfg;    /* NULL: Magic Trackpad 2 */
    UCHAR               Gestures;       /* TouchpadGestures: switch to contacts */
    UCHAR               Saved[TA_CTL_MAX];  /* the bcm5974 mode feature as last read */
    ULONG               SavedLen;
    struct ta_state     Ta;
    struct ta_frame     Frame[2];       /* a double report gives two */
    PTP_TOUCH           Touch[TA_MAX_CONTACTS];
};

static int Match(USHORT vid, USHORT pid, UCHAR cls, UCHAR subclass, UCHAR protocol)
{
    (void)subclass;
    return vid == TA_VID_APPLE && ta_match_interface(cls, protocol) &&
           (pid == TA_PID_MAGICTRACKPAD2 || ta_bcm_config_of(pid) != NULL);
}

static void Reset(struct uapple *a)
{
    if (a->cfg) ta_bcm_reset(&a->Ta, a->cfg);
    else ta_mt2_reset(&a->Ta);
}

static ULONG ReadLen(const void *state)
{
    const struct uapple *a = (const struct uapple *)state;

    return a->cfg ? a->cfg->tp_datalen : TA_MT2_READ;
}

static int Open(UPAD *p, void *state, USHORT vid, USHORT pid)
{
    struct uapple *a = (struct uapple *)state;
    struct ta_range r;

    (void)vid;
    a->cfg = NULL;
    if (pid != TA_PID_MAGICTRACKPAD2) {
        a->cfg = ta_bcm_config_of(pid);
        if (a->cfg == NULL) return -1;
    }
    a->Gestures = (UCHAR)(OsGetConfig("TouchpadGestures", 1) != 0);
    /* here and not at a later switch, which can run while reports come */
    Reset(a);
    ta_range_of(&a->Ta, &r);
    upad_open_pad(p, r.minx, r.maxx, r.miny, r.maxy,
                  (r.flags & TA_PAD_CLICKPAD) ? PTP_PAD_CLICKPAD : 0, r.xres, r.yres);
    return 0;
}

static void Setup(const struct ta_ctl *c, UCHAR flags, struct ufam_setup *s, UCHAR *data)
{
    ULONG i;

    s->bmRequestType = c->bmRequestType;
    s->bRequest = c->bRequest;
    s->wValue = c->wValue;
    s->wIndex = c->wIndex;
    s->wLength = c->wLength;
    s->flags = flags;
    if (!(c->bmRequestType & 0x80)) {
        for (i = 0; i < c->wLength; i++) data[i] = c->data[i];
    }
}

/* bcm5974: read the mode feature, write it back with the switch byte changed. With
   TouchpadGestures off the start writes "off" too, so that a pad left switched comes back.
   At stop a failed read falls back on the feature read at the start. */
static int Ctl(void *state, int op, int step, const UCHAR *reply, ULONG reply_len,
               struct ufam_setup *s, UCHAR *data)
{
    struct uapple *a = (struct uapple *)state;
    struct ta_ctl c;
    int on = op == UFAM_START && a->Gestures;
    ULONG i;

    if (a->cfg == NULL) {
        /* magicmouse_enable_multitouch; Linux sends nothing back at removal */
        if (!on || step != 0) return 0;
        ta_mt2_mode(0, &c);
        Setup(&c, UFAM_SF_STALL_OK | UFAM_SF_OWN_IFACE, s, data);
        return 1;
    }
    if (step == 0) {
        if (!ta_bcm_mode_read(a->cfg, &c)) return 0;
        /* the way back goes on with the feature read at the start */
        Setup(&c, (UCHAR)(op == UFAM_STOP ? UFAM_SF_OPTIONAL : 0), s, data);
        return 1;
    }
    if (step != 1) return 0;
    if (reply != NULL && reply_len == a->cfg->um_size) {
        for (i = 0; i < reply_len; i++) a->Saved[i] = reply[i];
        a->SavedLen = reply_len;
    } else if (op != UFAM_STOP) {
        return -1;
    }
    if (ta_bcm_mode_write(a->cfg, a->Saved, a->SavedLen, on, &c) != 1) return -1;
    Setup(&c, 0, s, data);
    return 1;
}

static void Frame(UPAD *p, struct uapple *a, const struct ta_frame *f)
{
    ULONG i;

    /* the pad sends contacts: what was held in mouse mode is let go */
    upad_mouse(p, 0, 0, 0);
    for (i = 0; i < f->n; i++) {
        a->Touch[i].Id = f->t[i].id;
        a->Touch[i].X = f->t[i].x;
        a->Touch[i].Y = f->t[i].y;
    }
    p->Taken |= 1;
    PtpFrame(&p->Ptp, a->Touch, f->n, f->buttons);
}

static void Input(UPAD *p, void *state, const UCHAR *rep, ULONG len)
{
    struct uapple *a = (struct uapple *)state;
    int i, n;

    /* Contacts are taken whatever TouchpadGestures says: a pad that sends them (TYPE3
       always does, a pad left switched may) would else have no pointer. */
    if (MouseReport(p, a->cfg == NULL, rep, len)) return;
    if (a->cfg) {
        if (ta_bcm_input(&a->Ta, a->cfg->tp_ep, rep, len, &a->Frame[0])) {
            Frame(p, a, &a->Frame[0]);
        }
    } else {
        n = ta_mt2_input(&a->Ta, rep, len, a->Frame, 2);
        for (i = 0; i < n; i++) Frame(p, a, &a->Frame[i]);
    }
}

static const struct ufam Apple = {
    Match,
    sizeof(struct uapple),
    TA_BCM_MAX_FINGERS * 30 + 46,       /* TYPE4, the largest */
    ReadLen,
    Open,
    Ctl,
    Input
};

const struct ufam *const UpadFamilies[] = { &Apple, NULL };
