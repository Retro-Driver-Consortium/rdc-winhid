/* SPDX-License-Identifier: GPL-2.0-or-later
 * Contact interface for the direct-touch engine (record 0002, section 5).
 *
 * TouchInit(State, Config, Out, Log, Ctx)
 *     State is caller-owned storage. Config is copied; NULL selects the
 *     core defaults. Out and Log are optional, synchronous callbacks that
 *     receive Ctx. The output record is valid only during the callback.
 *     It carries held buttons and keys, absolute or relative pointer
 *     motion, and wheel/pan in detents (positive pan is to the right).
 * TouchFrame(State, Frame, Now)
 *     Submit one complete frame, including an empty frame on lift.
 *     Set the collection kind and supply at most TW_MAXSLOTS contacts with
 *     stable identifiers and normalized coordinates (0..65535, Y down).
 *     Omit rejected contacts before submission. The HID decoder filters
 *     low-confidence contacts before this seam. In the default pen mode
 *     the first contact can move the pointer with either tip or range set.
 * TouchTick(State, Now)
 *     Call every 10..16 ms while tw_engine_busy(State) is true, including
 *     after lift while button releases or keyboard steps are pending.
 *
 * Use the same millisecond clock for frames and ticks. Serialize calls
 * for each state, including any calls made while delivering output.
 * These aliases use the portable core directly and require no host glue.
 */
#ifndef RDC_TOUCH_H
#define RDC_TOUCH_H

#include "../core/touch/core/twcore.h"

typedef struct tw_engine TOUCH_STATE;
typedef struct tw_frame TOUCH_FRAME;
typedef struct tw_out TOUCH_OUTPUT;
typedef tw_emit_fn TOUCH_OUT;

#define TouchInit  tw_engine_init
#define TouchFrame tw_engine_frame
#define TouchTick  tw_engine_tick

#endif
