/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_REPORT_H
#define CF_REPORT_H
#include <stddef.h>
#include "rdchdiag.h"

typedef int (*cf_write_fn)(void *, const void *, unsigned);
typedef int (*cf_flush_fn)(void *);

struct cf_output {
    cf_write_fn write;
    void *context;
    int failed;
};

void cf_bytes(struct cf_output *, const void *, unsigned);
void cf_text(struct cf_output *, const char *);
rdch_u32 cf_output_room(const struct cf_output *);
void cf_number(struct cf_output *, rdch_u32);
void cf_device_number(struct cf_output *, unsigned);
int cf_reg_number(rdch_u32, const rdch_u8 *, rdch_u32, rdch_u32 *);
void cf_hex(struct cf_output *, rdch_u32, unsigned);
void cf_dump(struct cf_output *, const rdch_u8 *, unsigned);

enum cf_result { CF_DONE, CF_REFUSED, CF_FAILED, CF_INCOMPLETE };
enum cf_part {
    CF_SYSTEM, CF_DEVICES, CF_DETAIL, CF_OTHER_USB, CF_INVENTORY,
    CF_REFUSALS, CF_DRIVERS, CF_SETTINGS, CF_CAL_STORE,
    CF_COEXISTENCE, CF_SETUP, CF_PARTS
};

enum cf_reader {
    CF_READ_SYSTEM, CF_READ_DEVICES, CF_READ_DETAIL, CF_READ_OTHER_USB,
    CF_READ_INVENTORY, CF_READ_REFUSALS, CF_READ_DRIVERS,
    CF_READ_SETTINGS, CF_READ_CAL_STORE, CF_READ_COEXISTENCE, CF_READ_SETUP, CF_READ_LOG
};

typedef int (*cf_part_fn)(void *, enum cf_reader, struct cf_output *);
int cf_report(struct cf_output *, cf_part_fn, cf_flush_fn, void *);
int cf_redirected(int valid_handle, unsigned file_type);
int cf_hardware_key_matches(const char *, const char *);

const char *cf_driver(rdch_u32);
const char *cf_reason(rdch_u32);
int cf_version(const rdch_u8 *, unsigned, rdch_u32 *, rdch_u32 *);
struct cf_private_paths;
int cf_log_level(const rdch_u8 *, unsigned, rdch_u32 *);
enum cf_export_mode { CF_EXPORT_ORDINARY, CF_EXPORT_LEVEL2 };

int cf_snapshot_request(rdch_u32, rdch_u32, rdch_u32);
int cf_evidence_after(const struct rdch_evidence *, const struct rdch_evidence *);
rdch_u32 cf_export_level(enum cf_export_mode);
int cf_export_log(struct cf_output *, const rdch_u8 *, unsigned,
                  const struct cf_private_paths *, enum cf_export_mode);
int cf_log(struct cf_output *, const rdch_u8 *, unsigned, const struct cf_private_paths *);
int cf_refusal_decode(struct rdch_refusal *, const rdch_u8 *, unsigned);
int cf_refusal_summary(struct cf_output *, const rdch_u8 *, unsigned, int current);
int cf_refusal(struct cf_output *, const rdch_u8 *, unsigned, int current);
struct rdch_evidence;
struct cf_usb_route;
void cf_usb_route_text(struct cf_output *, const struct cf_usb_route *);
int cf_device_detail(struct cf_output *, unsigned, rdch_u32, rdch_u32,
                     const struct rdch_evidence *, const rdch_u8 *, unsigned, rdch_u32, const struct cf_usb_route *);
int cf_refused_detail(struct cf_output *, const struct rdch_snapshot_block *);
/* A NULL output validates the answer without writing it. */
int cf_snapshot(struct cf_output *, const rdch_u8 *, unsigned,
                rdch_u32 driver, rdch_u32 function, rdch_u32 index);

/* reserve returns 1 if it owns the set, 0 on a collision, -1 on failure. */
typedef int (*cf_reserve_fn)(void *, const char *);
int cf_snapshot_base(char *, unsigned month, unsigned day, unsigned hour,
                     unsigned minute, cf_reserve_fn, void *);
int cf_snapshot_name(char *, const char *, unsigned index, int raw);
void cf_snapshot_settings_name(char *, const char *);
/* exists returns 1 for an occupied name, 0 for absence, -1 on lookup failure.
 * The set check takes a candidate base from cf_snapshot_base and returns
 * 1 for a free set, 0 on a collision, -1 on lookup failure. */
typedef int (*cf_exists_fn)(void *, const char *);
int cf_snapshot_set_available(const char *, cf_exists_fn, void *);
#endif
