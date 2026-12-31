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
int cf_save_beside(const char *, char [CF_PATH]);
int cf_save_place(const char *, const char *, int);
int cf_message(void *, const void *, unsigned);

int cf_read_log(struct cf_output *);
int cf_view_log(struct cf_output *);
int cf_one_output(const char *, int (*)(struct cf_output *));
int cf_read_settings(struct cf_output *);
int cf_windows_devices(struct cf_output *);

/* What the Devices list learns of one device Windows has. */
struct cf_seen {
    const char *name, *cls, *service, *provider;
    const char *filters;            /* upper filters, one after another */
    /* Windows 95 to Me: DevLoader and NTMPDriver of the class key. NULL or
     * empty elsewhere. */
    const char *loader, *minidriver;
    /* 1 it has a driver key, or is no node of Windows; 0 it has none; -1
     * that could not be read. */
    int keyed;
    int state;                      /* CF_WORKING, a problem code, or one of the two below */
};
#define CF_WORKING 0
#define CF_STATE_UNKNOWN (-1)
#define CF_NOT_WORKING (-2)
/* Where set, cf_windows_devices gives each device here and writes no line for
 * it: the report's lines stay as they are. */
extern void (*cf_device_seen)(const struct cf_seen *);
/* The Devices list of the window. */
int cf_view_devices(struct cf_output *);
/* The same list for a program that draws its lines itself. */
enum cf_by { CF_BY_RDC, CF_BY_WINDOWS, CF_BY_OTHER, CF_BY_NONE, CF_BY_UNKNOWN };
#define CF_NO_SOURCE 10
struct cf_viewed {
    const char *name;
    enum cf_by who;
    int state;                      /* as in cf_seen */
    int off;                        /* a setting switched its input off */
    unsigned source;                /* enum cal_source, 7 rdcutpad, 8 rdcupad, CF_NO_SOURCE */
    int pointer, keyboard;
    rdch_u32 row;                   /* the Status row it stands for, 0 none */
    unsigned kind;                  /* of a Status row: said is what it says, name is NULL */
    const char *said;
};
int cf_view_list(void (*)(void *, const struct cf_viewed *), void *);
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
/* The settings window (record 0049). action: UA_REPORT or the like to begin
 * with, 0xff for none. */
int cf_window(unsigned action);
/* /padsettings P[.T[.U]]: the pad or stick of that storage place (padmodel.h),
 * page T of the window, and whose program asked for it. */
int cf_window_page(const char *text);
/* The window at the device of a Status kind. */
int cf_window_select(unsigned kind);
/* The status program beside this one. A second start ends at once. */
void cf_start_status_program(void);
/* The Status kind of /touchpad, /trackpoint, /touchscreen or /pen, zero for
 * another option. */
unsigned cf_type_switch(const char *option);
/* The list line of the first device of each Status kind, -1 for none, set by
 * cf_view_devices. */
extern int cf_devices_row[];
/* Set by cf_view_devices when a Status source could not be read. */
extern int cf_devices_incomplete;
/* A bit per Status kind, set by cf_view_devices where the first entry of the
 * kind can be calibrated. */
extern unsigned cf_devices_capture;
#endif
