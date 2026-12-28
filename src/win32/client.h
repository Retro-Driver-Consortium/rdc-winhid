/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_CLIENT_H
#define CF_CLIENT_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "report.h"
#include "privacy.h"
#include "rdchctl.h"
#include "rdchver.h"

#define CF_TITLE "RDC WinHID Settings " RDCH_PRODUCT_VERSION
#define CF_UNAVAILABLE "Not read on this version of the driver.\r\n"
#define CF_MACHINE_KEY "Software\\RDC\\WinHid"
#define CF_SERVICES "System\\CurrentControlSet\\Services"
#define CF_LOG_MAX (RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_VXD_RING_SIZE)
#define CF_PATH MAX_PATH

struct cf_app {
    HINSTANCE instance;
    OSVERSIONINFOA os;
    HANDLE device;
    rdch_u32 version, caps;
    int vxd;
    char program[CF_PATH], windows[CF_PATH], system[CF_PATH];
    char profile[CF_PATH], user[256], computer[256], domain[256];
    struct cf_private_paths privacy;
};

extern struct cf_app app;
extern const char *const cf_services[];

void cf_zero(void *, unsigned);
#ifdef CAL_NT31
void cf_nt31_copy(char *, const char *, unsigned);
#define lstrcpynA cf_nt31_copy
#endif
int cf_join(char *, const char *, const char *);
const char *cf_path_next(const char *);
const char *cf_basename(const char *);
void cf_parent(char *);
int cf_docs(char *);
LONG cf_dword(HKEY, const char *, DWORD *);
LONG cf_reg_text_result(HKEY, const char *, char *, DWORD);
int cf_reg_text(HKEY, const char *, char *, DWORD);
int cf_service_key(const char *, const char *, HKEY *);
SC_HANDLE cf_open_scm(void);
int cf_service_status(SC_HANDLE, const char *, DWORD *);
void cf_close_scm(SC_HANDLE);
int cf_ioctl(DWORD, const DWORD *, void *, DWORD, DWORD *);
int cf_legacy_log_scale(const char *);
int cf_level(DWORD *);
int cf_set_level(DWORD);
int cf_file_write(void *, const void *, unsigned);
int cf_file_flush(void *);
int cf_finish(HANDLE, int);
HANDLE cf_output_file(const char *, DWORD);
int cf_message(void *, const void *, unsigned);

int cf_read_log(struct cf_output *);
int cf_view_log(struct cf_output *);
int cf_one_output(const char *, int (*)(struct cf_output *));
int cf_read_settings(struct cf_output *);
int cf_read_devices(struct cf_output *);
int cf_read_refusals(struct cf_output *);
int cf_windows_devices(struct cf_output *);
int cf_save_report(const char *, const char *, DWORD);
typedef int (*cf_detail_fn)(void *, unsigned, rdch_u32, rdch_u32,
                            const struct rdch_evidence *, const BYTE *, unsigned, rdch_u32,
                            const struct cf_usb_route *);
int cf_save_report_details(const char *, const char *, DWORD, cf_detail_fn, void *);
int cf_export_report(const char *, const char *, DWORD, cf_detail_fn, void *, enum cf_export_mode);
int cf_visit_details(cf_detail_fn, void *, unsigned *, enum cf_export_mode);
int cf_snapshots(const char *, char *, DWORD);
int cf_snapshot_present(void);
int cf_quicksave(char *);
int cf_window(int diagnostics);
/* The window with the touch pad page open over it, at the device of that
   storage place (padmodel.h) where there is one. */
int cf_window_pad(unsigned place);
/* Record 0013, section 14.4: the Devices page with the first entry of a
   Status kind selected. */
int cf_window_select(unsigned kind);
/* The Status kind of /touchpad, /trackpoint, /touchscreen or /pen, zero for
 * another option. */
unsigned cf_type_switch(const char *option);
/* Set by cf_read_devices when a Status source could not be read. */
extern int cf_devices_incomplete;
/* A bit per Status kind, set by cf_read_devices where the first entry of the
 * kind can be calibrated. */
extern unsigned cf_devices_capture;
#endif
