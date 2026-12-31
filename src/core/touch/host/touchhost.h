/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_TOUCHHOST_H
#define RDC_TOUCHHOST_H

#include "../../../include/touch.h"

#define TOUCHHOST_POINTER 1
#define TOUCHHOST_KEY     2
#define TOUCHHOST_SCAN_E0 0x100
#define TOUCHHOST_NOMODE  0x7FFF /* claimed, with zero feature report bytes */

struct touchhost_event {
    unsigned char kind;
    union {
        struct {
            tw_u16 x, y;           /* absolute, 0..65535 */
            tw_u8 buttons;         /* TW_BTN_* held */
            tw_s16 wheel, hwheel;   /* detents; one detent is 120 on Windows */
        } pointer;
        struct {
            tw_u8 modifiers;       /* TW_KEY_* held after this transition */
            tw_u16 scan;           /* set 1 make code with TOUCHHOST_SCAN_E0 */
            tw_u8 make;            /* 1 make, 0 break */
        } key;
    } data;
};

typedef void (*TOUCHHOST_SINK)(void *ctx, const struct touchhost_event *event);
typedef long (*TOUCHHOST_READER)(void *ctx, const char *name, long dflt, int *found);

/*
 * Use normally aligned caller-owned storage. Serialize calls for each
 * host. The sink runs synchronously and the event is valid for that call.
 *
 * Init returns the length of the multi-input feature report, including its
 * ID when present. ModeId, if supplied, receives the ID or zero. A device
 * with no mouse collection and no mode feature returns TOUCHHOST_NOMODE
 * and needs no SET_REPORT. Zero leaves the descriptor unclaimed. A negative
 * result means init failed. For a report length, send SET_REPORT before
 * using the host. Reset a live host before reuse or
 * disposal. NULL cfg selects the engine defaults.
 */
unsigned TouchHostSize(void);
int TouchHostInit(void *state, const unsigned char *rd, int rdlen,
                  const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx,
                  unsigned char *modeRep, int modeMax, unsigned char *modeId);

/* The frame path accepts already decoded, normalized contacts. */
int TouchHostInitFrames(void *state, const struct tw_config *cfg, TOUCHHOST_SINK sink, void *ctx);
void TouchHostFrame(void *state, const struct tw_frame *frame, tw_u32 now_ms);
const TOUCH_STATE *TouchHostEngine(const void *state);
void TouchHostConfigure(void *state, const struct tw_config *cfg);

/* Pass the HID payload including its ID, after the I2C length bytes. */
/* Returns true for a complete frame accepted by the touch engine. */
int TouchHostReportEpoch(void *state, const unsigned char *rep, int len, tw_u32 now_ms,
                         tw_u32 epoch, tw_u32 *frame_epoch);
int TouchHostReport(void *state, const unsigned char *rep, int len, tw_u32 now_ms);
/* Use the same clock as Report and tick every 10..16 ms while busy. */
void TouchHostTick(void *state, tw_u32 now_ms);
#define TOUCHHOST_FINGER_DOWN  1
#define TOUCHHOST_PEN_IN_RANGE 2
#define TOUCHHOST_PEN_DOWN     4
int TouchHostHasPen(const void *state);
unsigned TouchHostActivity(const void *state);
#if defined(PKG_HID) || defined(TEST_VXD_ENTRY)
int TouchHostReportId(const void *state, int screen);
#endif
unsigned TouchHostScreenContacts(const void *state);
int TouchHostBusy(const void *state);
void TouchHostReset(void *state);

/* Told of each frame the engine has taken; NULL ends it. Inits clear it. */
typedef void (*TOUCHHOST_SEEN)(void *ctx, const struct tw_frame *frame);
void TouchHostSetSeen(void *state, TOUCHHOST_SEEN seen, void *ctx);
const struct tw_hid *TouchHostHid(const void *state);

/* A gate sees each accepted finger or pen frame before it is mapped. A
 * nonzero return consumes the frame. */
typedef int (*TOUCHHOST_GATE)(void *ctx, const struct tw_frame *frame);
void TouchHostSetGate(void *state, TOUCHHOST_GATE gate, void *ctx);
/* Puts a validated mode 0 or 2 record in force; NULL removes the fit. */
struct rdch_cal_record;
int TouchHostSetFit(void *state, const struct rdch_cal_record *record);
/* Inside the gate: the epoch of the frame, 0 for a frame without one. */
tw_u32 TouchHostGateEpoch(const void *state);
/* Marks every incomplete frame of several reports: it completes with
 * TW_CF_CUT in physical_flags. A frame that replaces it is whole. */
void TouchHostBreakPartial(void *state);
/* Releases every button and key and keeps partial report state. */
void TouchHostRelease(void *state);

/* Uses engine setting names. Returns 1 for a known name. HoldTime=0 disables hold. */
int TouchHostConfigSet(void *state, const char *name, long value);

/* Readers set found for a supplied value. NULL reader selects defaults. */
void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER reader, void *ctx);
int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx);

#endif
