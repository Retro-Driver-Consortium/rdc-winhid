/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_SERTOUCH_H
#define RDC_SERTOUCH_H

#include "rdchctl.h"
#include "../core/touch/core/twproto.h"

/* rdchctl.h supplies 810h through 813h. All four calls use four LE dwords
 * (size, version, index, result), followed by the function's tw_* payload.
 * 813h returns a tw_cmd with TWC_GETCFG. */
#define SER_HEADER_SIZE 16U
#define SER_HEADER_VERSION 1U

/* The transport can validate the request header and size before locking. */
int sertouch_valid_request(u32 code, const void *in, u32 in_size);

/* The caller serializes these with core_pointer_enter/leave. */
void sertouch_init(void);
int sertouch_configured(void);
int sertouch_com1(void);
u32 sertouch_settings_generation(void);
int sertouch_serving(void);
int sertouch_port_held(void); /* Nonzero until VCOMM has released the port. */
int sertouch_due(u32 now);
int sertouch_options_due(void);
/* Restart a waiting check when polling starts, with interrupts disabled. */
void sertouch_resume_options_wait(void);
int sertouch_expire_options_wait(void);
/* Apply the coexistence decision if the work sample is still current. */
int sertouch_open(u32 own_opts, u32 platform_opts, int legacy, int options_known, int new_arrival);
/* Suspension can owe a release while the pointer lock is busy. */
void sertouch_owe_release(void);
/* Both run with interrupts disabled: the sample in the step that tests admission,
   by the owner of the pointer lock, and the other while admission closes. */
void sertouch_sample_work(void);
void sertouch_invalidate_work(void);
int sertouch_release_pending(void);
void sertouch_release(void);
int sertouch_stop(void); /* Nonzero once VCOMM has released the port. */
int sertouch_unload_blocked(void); /* A callback may outlive a lost handle. */
void sertouch_event(void);
int sertouch_reload(void); /* Zero if the work was out of date before it began. */
void sertouch_tick(void);
/* A gesture timer of a serial screen can be running. */
int sertouch_tick_wanted(u32 now);
/* On an insufficient output buffer, written receives the required size. */
u32 sertouch_control(u32 code, const void *in, u32 in_size, void *out,
                    u32 out_size, u32 *written, int defer_reload);

int core_pointer_enter(void);
void core_pointer_leave(void);
int vxd_core_up(void);
int vxd_serial_ready(void);
int vxd_serial_route_blocked(void);
void plat_serial_mouse_abs(int x, int y, int dz, int dw, int buttons);
void plat_serial_mouse_release(void);
int vxd_serial_system_exit(void);
int vxd_serial_open_allowed(int from_check, u32 number);
int vxd_serial_check_pending(void); /* Called with interrupts disabled. */
/* The caller owns the pointer lock (record 0002, section 26.6). Zero leaves
 * the step owed: port_time has requested application time, open_begin has seen
 * another open in progress. Negative: the open cannot be protected. */
int vxd_serial_port_time(int closing);
int vxd_serial_port_wait(void);
int vxd_serial_open_begin(void);
void vxd_serial_open_end(void);
void vxd_queue_serial(void);
int vxd_request_serial_reload(void);
void retry_keys(void);
/* 1 for a value, 0 if absent, -1 on a read error. The caller closes an opened key. */
int vxd_serial_setting(char *out, u32 size, u32 *opened);
long vxd_touch_config_key(u32 key, const char *name, long dflt, int *found);
u32 __cdecl vmm_reg_close(u32 key);

#endif
