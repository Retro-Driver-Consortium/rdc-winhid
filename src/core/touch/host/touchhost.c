/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "touchhost.h"

struct touchhost {
    struct tw_hid hid;
    TOUCH_STATE engine;
    TOUCHHOST_SINK sink;
    void *ctx;
    TOUCHHOST_GATE gate;
    void *gate_ctx;
    TOUCHHOST_SEEN seen;
    void *seen_ctx;
    tw_u32 gate_epoch;
    int active;
    tw_u16 x, y;
    tw_u8 buttons, modifiers, key, app, activity;
};

static void emit_key(struct touchhost *host, tw_u16 scan, tw_u8 make)
{
    struct touchhost_event event;
    event.kind = TOUCHHOST_KEY;
    event.data.key.modifiers = host->modifiers;
    event.data.key.scan = scan;
    event.data.key.make = make;
    host->sink(host->ctx, &event);
}

static void emit_modifiers(struct touchhost *host, tw_u8 modifiers, tw_u8 make)
{
    static const tw_u8 bits[] = { TW_KEY_CTRL, TW_KEY_SHIFT, TW_KEY_ALT, TW_KEY_WIN };
    unsigned i;
    for (i = 0; i < sizeof(bits) / sizeof(bits[0]); i++) {
        tw_u8 bit = bits[i];
        if (!(modifiers & bit)) continue;
        host->modifiers ^= bit;
        emit_key(host, tw_mod_scan(bit), make);
    }
}

static void emit(void *ctx, const struct tw_out *out)
{
    struct touchhost *host = ctx;
    struct touchhost_event event;
    int key_changed = host->key != out->key;

    /* Bracket the key with its modifiers, even when a new combo replaces it. */
    if (key_changed && host->key) emit_key(host, tw_key_scan(host->key), 0);
    emit_modifiers(host, (tw_u8)(host->modifiers & ~out->keys), 0);
    emit_modifiers(host, (tw_u8)(out->keys & ~host->modifiers), 1);
    host->key = out->key;
    if (key_changed && host->key) emit_key(host, tw_key_scan(host->key), 1);

    if (!(out->flags & TW_OUT_ABS)) return;
    if (host->x == out->x && host->y == out->y && host->buttons == out->buttons &&
        !out->wheel && !out->hwheel) return;
    host->x = event.data.pointer.x = out->x;
    host->y = event.data.pointer.y = out->y;
    host->buttons = event.data.pointer.buttons = out->buttons;
    event.kind = TOUCHHOST_POINTER;
    event.data.pointer.wheel = out->wheel;
    event.data.pointer.hwheel = out->hwheel;
    host->sink(host->ctx, &event);
}

static int touch_collection(int app)
{
    return app == TW_APP_TOUCHSCREEN || app == TW_APP_PEN;
}

unsigned TouchHostSize(void)
{
    return sizeof(struct touchhost);
}

static void init_engine(struct touchhost *host, const struct tw_config *cfg,
                        TOUCHHOST_SINK sink, void *ctx)
{
    TouchInit(&host->engine, cfg, emit, NULL, host);
    host->sink = sink;
    host->ctx = ctx;
    host->gate = NULL;
    host->gate_ctx = NULL;
    host->seen = NULL;
    host->seen_ctx = NULL;
    host->x = host->engine.px;
    host->y = host->engine.py;
    host->buttons = host->modifiers = host->key = host->app = host->activity = 0;
    host->active = 1;
}

int TouchHostInitFrames(void *state, const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx)
{
    struct touchhost *host = state;
    if (!host || !sink) return 0;
    host->hid.ndigi = host->hid.anyid = 0;
    init_engine(host, cfg, sink, ctx);
    return 1;
}

const TOUCH_STATE *TouchHostEngine(const void *state)
{
    const struct touchhost *host = state;
    return &host->engine;
}

void TouchHostConfigure(void *state, const struct tw_config *cfg)
{
    struct touchhost *host = state;
    if (host->active) tw_engine_config(&host->engine, cfg);
}

static int accept_frame(struct touchhost *host, const struct tw_frame *frame, tw_u32 now_ms)
{
    if (!host->active || !frame || !touch_collection(frame->app)) return 0;
    if (host->gate && host->gate(host->gate_ctx, frame)) {
        /* The other collection's activity is not the consumed one's. */
        if (host->app == frame->app) host->activity = 0;
        return 0;
    }
    if (host->app != frame->app) {
        /* Empty frames (including palms) cannot take over from the pen. */
        if (!frame->n) return 0;
        if (TouchHostBusy(host)) tw_engine_reset(&host->engine);
        host->app = frame->app;
    }
    if (host->seen) host->seen(host->seen_ctx, frame);
    TouchFrame(&host->engine, frame, now_ms);
    host->activity = 0;
    if (frame->app == TW_APP_TOUCHSCREEN) {
        int slot;
        for (slot = 0; slot < TW_MAXSLOTS; ++slot)
            if (host->engine.t[slot].used) host->activity = TOUCHHOST_FINGER_DOWN;
    } else if (frame->app == TW_APP_PEN && frame->n) {
        host->activity = TOUCHHOST_PEN_IN_RANGE;
        if (frame->c[0].flags & TW_CF_TIP) host->activity |= TOUCHHOST_PEN_DOWN;
    }
    return 1;
}

void TouchHostFrame(void *state, const struct tw_frame *frame, tw_u32 now_ms)
{
    accept_frame(state, frame, now_ms);
}

int TouchHostInit(void *state, const unsigned char *rd, int rdlen,
                  const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx,
                  unsigned char *modeRep, int modeMax, unsigned char *modeId)
{
    struct touchhost *host = state;
    int i, n;
    if (!host) return -1;
    host->active = 0;
    if (!rd || rdlen <= 0 || !sink) return -1;

    tw_hid_parse(&host->hid, rd, rdlen);
    for (i = 0; i < host->hid.ndigi; i++)
        if (touch_collection(host->hid.d[i].app)) break;
    if (i == host->hid.ndigi) return 0;

    if (modeId) *modeId = 0;
    if (host->hid.mode.off < 0) {
        if (tw_hid_find(&host->hid, TW_APP_MOUSE) >= 0) return -1;
        n = TOUCHHOST_NOMODE;
    } else {
        if (!modeRep) return -1;
        n = tw_hid_mode_report(&host->hid, 2, modeRep, modeMax);
        if (n <= 0) return -1;
        if (modeId && host->hid.anyid) *modeId = host->hid.mode_id;
    }

    init_engine(host, cfg, sink, ctx);
    return n;
}

int TouchHostReportEpoch(void *state, const unsigned char *rep, int len, tw_u32 now_ms,
                         tw_u32 epoch, tw_u32 *frame_epoch)
{
    struct touchhost *host = state;
    struct tw_frame frame;
    int i, has_id;
    if (!host->active || !rep || len <= 0) return 0;

    /* A truncated continuation could otherwise complete a hybrid frame. */
    has_id = host->hid.anyid != 0;
    for (i = 0; i < host->hid.ndigi; i++) {
        const struct tw_digi *digi = &host->hid.d[i];
        if (!has_id || rep[0] == digi->repid) {
            if (!touch_collection(digi->app) ||
                len - has_id < (digi->inbits + 7L) / 8) return 0;
            if (tw_hid_input_epoch(&host->hid, rep, (tw_u32)len, &frame, epoch, frame_epoch)) {
                host->gate_epoch = frame_epoch ? *frame_epoch : epoch;
                return accept_frame(host, &frame, now_ms);
            }
            return 0;
        }
    }
    return 0;
}

int TouchHostReport(void *state, const unsigned char *rep, int len, tw_u32 now_ms)
{
    return TouchHostReportEpoch(state, rep, len, now_ms, 0, 0);
}

int TouchHostHasPen(const void *state)
{
    const struct touchhost *host = state;
    return tw_hid_find(&host->hid, TW_APP_PEN) >= 0;
}

unsigned TouchHostActivity(const void *state)
{
    const struct touchhost *host = state;
    return host->activity;
}

#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
int TouchHostReportId(const void *state, int screen)
{
    const struct touchhost *host = state;
    int i = tw_hid_find(&host->hid, screen ? TW_APP_TOUCHSCREEN : TW_APP_PEN);
    return i < 0 ? -1 : host->hid.d[i].repid;
}
#endif

unsigned TouchHostScreenContacts(const void *state)
{
    const struct touchhost *host = state;
    int i = tw_hid_find(&host->hid, TW_APP_TOUCHSCREEN);
    const struct tw_digi *d;

    if (i < 0) return 0;
    d = &host->hid.d[i];
    /* A hybrid report can describe more contacts than it carries at once. */
    if (d->count.off >= 0 && d->count.lmax > d->nslots)
        return d->count.lmax > TW_MAXSLOTS ? TW_MAXSLOTS : (unsigned)d->count.lmax;
    return d->nslots;
}

int TouchHostBusy(const void *state)
{
    const struct touchhost *host = state;
    return host->active && (tw_engine_busy(&host->engine) ||
                            host->buttons || host->modifiers || host->key);
}

void TouchHostTick(void *state, tw_u32 now_ms)
{
    struct touchhost *host = state;
    if (TouchHostBusy(host)) TouchTick(&host->engine, now_ms);
}

void TouchHostSetGate(void *state, TOUCHHOST_GATE gate, void *ctx)
{
    struct touchhost *host = state;
    host->gate = gate;
    host->gate_ctx = ctx;
}

void TouchHostSetSeen(void *state, TOUCHHOST_SEEN seen, void *ctx)
{
    struct touchhost *host = state;
    host->seen = seen;
    host->seen_ctx = ctx;
}

/* Empty for a host of decoded frames. */
const struct tw_hid *TouchHostHid(const void *state)
{
    const struct touchhost *host = state;
    return &host->hid;
}

int TouchHostSetFit(void *state, const struct rdch_cal_record *record)
{
    struct touchhost *host = state;
    if (!host->active) return 0;
    if (record) return tw_cal_set_fit(&host->engine, record);
    host->engine.fit_mode = 0;
    return 1;
}

tw_u32 TouchHostGateEpoch(const void *state)
{
    const struct touchhost *host = state;
    return host->gate_epoch;
}

void TouchHostBreakPartial(void *state)
{
    struct touchhost *host = state;
    int i;

    for (i = 0; i < host->hid.ndigi; i++)
        if (host->hid.partial[i].expect > host->hid.partial[i].got)
            host->hid.partial[i].frame.physical_flags |= TW_CF_CUT;
}

void TouchHostRelease(void *state)
{
    struct touchhost *host = state;
    if (!host->active) return;
    tw_engine_reset(&host->engine);
    host->app = host->activity = 0;
}

void TouchHostReset(void *state)
{
    struct touchhost *host = state;
    if (!host->active) return;
    tw_engine_reset(&host->engine);
    host->app = host->activity = 0;
    tw_hid_restart(&host->hid);
}

int TouchHostConfigSet(void *state, const char *name, long value)
{
    struct touchhost *host = state;
    if (!host->active || !name) return 0;
    if (!value && !tw_stricmp(name, "HoldTime"))
        return tw_config_set(&host->engine.cfg, "RightClickHold", 0);
    return tw_config_set(&host->engine.cfg, name, value);
}

/* Record 0002, sections 9 and 21.3. Ranges come from touch-settings.tsv. */
static const struct {
    const char *name;
    const char *core;
    long min, max;
} settings[] = {
    { "TouchHoldTime", "HoldTime", 200, 5000 },
    { "TouchTwoFingerTapTime", "TwoFingerTapTime", 50, 2000 },
    { "TouchDoubleTapTime", "DoubleTapTime", 100, 2000 },
    { "TouchTapSlop", "TapSlop", 50, 20000 },
    { "TouchDoubleTapSlop", "DoubleTapSlop", 0, 20000 },
    { "TouchScrollStep", "ScrollStep", 200, 30000 },
    { "TouchZoomStep", "ZoomStep", 2, 200 },
    { "TouchRotation", "Rotation", 0, 270 },
    { "TouchSwapXY", "SwapXY", 0, 1 },
    { "TouchInvertX", "InvertX", 0, 1 },
    { "TouchInvertY", "InvertY", 0, 1 },
    { "TouchXMin", "XMin", 0, 65535 },
    { "TouchXMax", "XMax", 0, 65535 },
    { "TouchYMin", "YMin", 0, 65535 },
    { "TouchYMax", "YMax", 0, 65535 },
    { "TouchHold", "RightClickHold", 0, 1 },
    { "TouchTwoFingerTap", "TwoFingerTap", 0, 1 },
    { "TouchTwoFingerScroll", "TwoFingerScroll", 0, 1 },
    { "TouchPinchZoom", "PinchZoom", 0, 1 },
    { "TouchNaturalScroll", "NaturalScroll", 0, 1 },
    { "TouchHorizontalScroll", "HorizontalScroll", 0, 1 },
    { "TouchDoubleTapSnap", "DoubleTapSnap", 0, 1 },
    { "TouchPenHold", "PenHold", 0, 1 },
    { "TouchMultiFinger", "MultiFinger", 0, 1 },
    { "TouchThreeFingerTap", "ThreeFingerTap", 0, 10 },
    { "TouchThreeFingerLeft", "ThreeFingerLeft", 0, 10 },
    { "TouchThreeFingerRight", "ThreeFingerRight", 0, 10 },
    { "TouchThreeFingerUp", "ThreeFingerUp", 0, 10 },
    { "TouchThreeFingerDown", "ThreeFingerDown", 0, 10 },
    { "TouchFourFingerTap", "FourFingerTap", 0, 10 },
    { "TouchFourFingerLeft", "FourFingerLeft", 0, 10 },
    { "TouchFourFingerRight", "FourFingerRight", 0, 10 },
    { "TouchFourFingerUp", "FourFingerUp", 0, 10 },
    { "TouchFourFingerDown", "FourFingerDown", 0, 10 },
    { "TouchFeedback", "Feedback", 0, 1 },
    { "TouchNative", "Native", 0, 2 },
    { "TouchZoomCtrlHold", "ZoomCtrlHold", 0, 10000 }
};

void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER reader, void *ctx)
{
    unsigned i;
    int disable_hold = 0;
    tw_config_default(cfg);
    if (!reader) return;
    for (i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
        const char *name = settings[i].core;
        int found = 0;
        long value = reader(ctx, settings[i].name, tw_config_get(cfg, name), &found);
        if (!found) continue;
        /* HoldTime=0 overrides TouchHold, regardless of the read order. */
        if (value == 0 && !tw_stricmp(name, "HoldTime")) disable_hold = 1;
        if (value < settings[i].min || value > settings[i].max) continue;
        if (!tw_stricmp(name, "Rotation") && value % 90) continue;
        tw_config_set(cfg, name, value);
    }
    if (disable_hold) tw_config_set(cfg, "RightClickHold", 0);
}

int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx)
{
    int found = 0;
    long value = reader ? reader(ctx, "TouchEnable", 1, &found) : 1;
    return !found || value != 0;
}
