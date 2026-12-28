/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "infsetup.h"
#include "portinf_api.h"
#include "portinf_x86.h"
#include "realsys.h"
#include "facthash.h"
#include "padnames.h"
#include "../../include/rdchver.h"
#include "../../include/rdchset.h"
#include "../../include/untried-ids.h"
#include "../../include/apple-id.h"

/* Setup on Windows 2000 to 7 through Windows' own installer (record 0011,
 * section 7.6.8). Every step looks at the system first and does nothing
 * when its result is there, so a run after an interruption is the same
 * code as the first one. The order of the installs, the exact driver node,
 * the repeated SetupCopyOEMInf, the choice of a driver that is not ours
 * and the withdrawal on Windows 2000 follow the installer of
 * rdc-usb-windows (rdcu_inst_eng.c). */

#define RECORD_KEY "Software\\RDC\\WinHid\\Setup"
/* A volatile key: there from a run that left an I2C controller for the next
 * start, and gone with that start. */
#define BOOT_MARK "SYSTEM\\CurrentControlSet\\Control\\RDCWinHidRestart"
/* I2C controllers that a run has looked at and found nothing on. */
#define EMPTY_KEY RECORD_KEY "\\Empty"
#define RETAINED_KEY "Software\\RDC\\WinHid\\Retained"
#define SERVICES_KEY "SYSTEM\\CurrentControlSet\\Services"
#define RECORD_FORMAT 1UL
/* Serial touch (section 7.5): what the RDCHMON reader reads, and what the
 * record keeps to give it back. */
#define SERIAL_KEY "Software\\RDC\\WinHid\\Serial"
#define SERIAL_STORE SERIAL_KEY "\\Parameters"
#define SERIAL_RECORD RECORD_KEY "\\Serial"
#define SERIAL_SEEDS SERIAL_RECORD "\\Defaults"
#define TOUCH_KEY "Software\\RDC\\WinHid"
#define SERIAL_TEXT INF_SERIAL_TEXT     /* holds "pm" written out as "penmount" */
#define DIGEST 65                       /* SHA-256 in hex, NUL included */
#define DIGEST_LIST 1024                /* published digests of one INF */
#define TARGETS 32
#define FOUND 16                        /* devices of one kind */
#define OWNED 32
#define NAME_LIST (OWNED * SETUP_OEM_NAME + 1)
#define WALK_LIMIT 65535U
#define COPY_TRIES 3
#define LEFT_ROWS 160                  /* left out, over all runs; one more is as new to an unattended run */
#define ELAN_NODE "SYSTEM\\CurrentControlSet\\Enum\\ACPI\\ELAN0001"
#define CHILD_TRIES 20                  /* half seconds until a started parent shows its children */
#define PLACED ".rdcnew"                /* a driver image on its way */
#define CRITICAL_KEY "SYSTEM\\CurrentControlSet\\Control\\CriticalDeviceDatabase"
#define PENDING_KEY "SYSTEM\\CurrentControlSet\\Control\\Session Manager"
#define PLATFORM_KEY "Software\\RDC\\Platform\\Setup"
#define PENDING_SIZE 65536UL
#define DI_DO_DEFAULT 0xE000020EUL      /* ERROR_DI_DO_DEFAULT */
#define FLAG_ENUMSINGLEINF 0x00010000UL
#define FLAG_QUIETINSTALL 0x00800000UL
#define FLAG_NOFILECOPY 0x01000000UL
#define CONFIG_REINSTALL 0x20UL         /* CONFIGFLAG_REINSTALL */
#define NULL_DRIVER_REFUSED 0xE0000219UL /* Windows XP, a node a removal left */
#define FORCE_DELETE 1UL                /* SUOI_FORCEDELETE */
#define NULL_DRIVER 4UL                 /* DIIDFLAG_INSTALLNULLDRIVER */
#define NO_FINISH_UI 2UL                /* DIIDFLAG_NOFINISHINSTALLUI, 7 */
#define FLAG_RESTART 0x00000180UL       /* DI_NEEDRESTART, DI_NEEDREBOOT */
#define FLAGEX_ALLOWEXCLUDED 0x00000800UL
#define MOVE_REPLACE 1UL
#define MOVE_DELAY 4UL
#define MOVE_THROUGH 8UL

enum { STATE_NONE, STATE_INSTALLING, STATE_INSTALLED, STATE_REMOVING };
#define ALL_ROLES ((1U << X86_ROLE_COUNT) - 1U)
enum { FROM_OURS, FROM_RECORD, FROM_OTHERS };

/* Roles whose guest reading passed. The others are not offered. */
#define QUALIFIED_X86 ((1U << X86_PS2) | (1U << X86_SMB) | (1U << X86_SMOU) | (1U << X86_I2C) | \
                       (1U << X86_HIDI) | (1U << X86_HIDK) | (1U << X86_HIDM) | (1U << X86_TOUCH) | \
                       (1U << X86_TOUCH7) | (1U << X86_PAD2) | (1U << X86_PADX) | (1U << X86_TPAD) | \
                       (1U << X86_UTOUCH) | (1U << X86_UTOUCH7) | (1U << X86_UAPPLE) | (1U << X86_UELAN))
#define QUALIFIED_X64 QUALIFIED_X86

unsigned inf_setup_roles;
int inf_setup_tablet = -1;

const struct x86_package x86_packages[X86_ROLE_COUNT] = {
    { X86_PS2, CMP_PS2, "RDCPS2.INF", "rdcps2.cat", "rdcps2.sys", "RDCPS2.Mouse",
      NULL, X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_SMB, CMP_SMB, "RDCSMB.INF", "rdcsmb.cat", "rdcsmb.sys", "RDCSMB.Install",
      NULL, X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_SMOU, CMP_SMB, "RDCSMOU.INF", "rdcsmou.cat", "rdcsmb.sys", "RDCSMOU.Install",
      "RDCSMB\\Mouse", X86_SMB, 0x500, 0xffff, "rdcsmb.cat" },
    { X86_HIDI, CMP_HIDI, "RDCHIDI.INF", "rdchidi.cat", "rdchidi.sys", "RDCHIDI.Install",
      "PLATI2C\\HID", X86_I2C, 0x500, 0xffff },
    { X86_HIDK, CMP_HIDI, "RDCHIDK.INF", "rdchidk.cat", "rdchidi.sys", "RDCHIDK.Install",
      "RDCHIDI\\Keyboard", X86_HIDI, 0x500, 0xffff, "rdchidi.cat" },
    { X86_HIDM, CMP_HIDI, "RDCHIDM.INF", "rdchidm.cat", "rdchidi.sys", "RDCHIDM.Install",
      "RDCHIDI\\Mouse", X86_HIDI, 0x500, 0xffff, "rdchidi.cat" },
    { X86_PAD2, SETUP_CMP_PAD, "RDCUPAD2.INF", "rdcupad2.cat", "rdcupad.sys", "RDCUPAD",
      NULL, X86_ROLE_COUNT, 0x500, 0x500 },
    { X86_PADX, SETUP_CMP_PAD, "RDCUPADX.INF", "rdcupadx.cat", "rdcupad.sys", "RDCUPAD",
      NULL, X86_ROLE_COUNT, 0x501, 0xffff },
    { X86_I2C, CMP_HIDI, "PLATI2C.INF", "plati2c.cat", "plati2c.sys", "Install",
      NULL, X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_TOUCH, SETUP_CMP_TOUCH, "RDCTOUCH.INF", "rdctouch.cat", "rdctouch.sys", "RDC_Install",
      NULL, X86_ROLE_COUNT, 0x500, 0x600 },
    { X86_TOUCH7, SETUP_CMP_TOUCH, "RDCTOUCH.INF", "rdctouch.cat", "rdctouch.sys", "RDC7_Install",
      NULL, X86_ROLE_COUNT, 0x601, 0xffff },
    { X86_TPAD, SETUP_CMP_TPAD, "RDCUTPAD.INF", "rdcutpad.cat", "rdcutpad.sys", "RDCUTPAD",
      NULL, X86_ROLE_COUNT, 0x500, 0xffff },
    /* Untried ids: no reading on any real unit; offered only when asked for. */
    { X86_UTOUCH, SETUP_CMP_UNTRIED, "RDCTCHU.INF", "rdctchu.cat", "rdctouch.sys", "RDC_Install",
      NULL, X86_ROLE_COUNT, 0x500, 0x600 },
    { X86_UTOUCH7, SETUP_CMP_UNTRIED, "RDCTCHU.INF", "rdctchu.cat", "rdctouch.sys", "RDC7_Install",
      NULL, X86_ROLE_COUNT, 0x601, 0xffff },
    { X86_UAPPLE, SETUP_CMP_UNTRIED, "RDCUTAPL.INF", "rdcutapl.cat", "rdcutpad.sys", "RDCUTPAD",
      NULL, X86_ROLE_COUNT, 0x500, 0xffff },
    /* The ELAN protocol node (record 0031): untried, and there only with the bus
     * driver's I2cProtocolNodes setting, which Setup writes for this row alone. */
    { X86_UELAN, CMP_HIDI, "RDCHIDU.INF", "rdchidu.cat", "rdchidi.sys", "RDCHIDI.Install",
      "PLATI2C\\ELAN0001", X86_I2C, 0x500, 0xffff, "rdchidi.cat" }
};
/* The service each role's driver runs as, and the name in the plan. */
static const char *const services[X86_ROLE_COUNT] = {
    "RDCPS2", "RDCSMB", "RDCSMB", "RDCHIDI", "RDCHIDI", "RDCHIDI", "RDCUPAD", "RDCUPAD",
    "plati2c", "RDCTOUCH", "RDCTOUCH", "RDCUTPAD", "RDCTOUCH", "RDCTOUCH", "RDCUTPAD", "RDCHIDI"
};
/* The Devices page's kind of each role. */
static const enum setup_device_kind role_kind[X86_ROLE_COUNT] = {
    DEVICE_PS2, DEVICE_SMBUS, DEVICE_SMBUS, DEVICE_I2C, DEVICE_I2C, DEVICE_I2C,
    DEVICE_USB_PAD, DEVICE_USB_PAD, DEVICE_I2C, DEVICE_USB_SCREEN, DEVICE_USB_SCREEN,
    DEVICE_USB_TOUCHPAD, DEVICE_USB_SCREEN, DEVICE_USB_SCREEN, DEVICE_USB_TOUCHPAD,
    DEVICE_I2C
};
static const char *const kind_names[DEVICE_KINDS] = {
    "PS/2 touch pad or mouse", "SMBus touch pad", "I2C touch pad, touch screen or keyboard",
    "USB game pad", "USB touch pad", "USB touch screen"
};

static const char *const names[X86_ROLE_COUNT] = {
    "PS/2 touch pad or mouse", "SMBus touch pad controller", "SMBus touch pad",
    "HID over I2C device", "HID over I2C keyboard", "HID over I2C pointer",
    "USB game pad", "USB game pad", "I2C controller",
    "USB touch screen", "USB touch screen", "USB touch pad",
    "Untried USB touch device", "Untried USB touch device", "Untried Apple USB trackpad", "Untried ELAN touch screen"
};

typedef LONG (WINAPI *P_CreateKey)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES,
                                   PHKEY, LPDWORD);
typedef LONG (WINAPI *P_SetValue)(HKEY, LPCSTR, DWORD, DWORD, const BYTE *, DWORD);
typedef LONG (WINAPI *P_EnumKey)(HKEY, DWORD, LPSTR, DWORD);
typedef LONG (WINAPI *P_EnumValue)(HKEY, DWORD, LPSTR, LPDWORD, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *P_DeleteKey)(HKEY, LPCSTR);
typedef LONG (WINAPI *P_DeleteValue)(HKEY, LPCSTR);
typedef LONG (WINAPI *P_FlushKey)(HKEY);
typedef SC_HANDLE (WINAPI *P_OpenManager)(LPCSTR, LPCSTR, DWORD);
typedef SC_HANDLE (WINAPI *P_OpenService)(SC_HANDLE, LPCSTR, DWORD);
typedef SC_HANDLE (WINAPI *P_CreateService)(SC_HANDLE, LPCSTR, LPCSTR, DWORD, DWORD, DWORD, DWORD,
                                            LPCSTR, LPCSTR, LPDWORD, LPCSTR, LPCSTR, LPCSTR);
typedef BOOL (WINAPI *P_ChangeConfig)(SC_HANDLE, DWORD, DWORD, DWORD, LPCSTR, LPCSTR, LPDWORD,
                                      LPCSTR, LPCSTR, LPCSTR, LPCSTR);
typedef BOOL (WINAPI *P_DeleteService)(SC_HANDLE);
typedef BOOL (WINAPI *P_CloseService)(SC_HANDLE);
typedef BOOL (WINAPI *P_MoveEx)(LPCSTR, LPCSTR, DWORD);
typedef HANDLE (WINAPI *P_OpenVolume)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD,
                                      HANDLE);
typedef BOOL (WINAPI *P_FlushVolume)(HANDLE);
typedef void (WINAPI *P_Sleep)(DWORD);
typedef BOOL (WINAPI *P_SetProperty)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, const BYTE *, DWORD);
typedef BOOL (WINAPI *P_Property)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *P_DriverParams)(HDEVINFO, PSP_DEVINFO_DATA, INF_DRIVER_NODE *,
                                      PSP_DRVINSTALL_PARAMS);
typedef DWORD (WINAPI *P_Locate)(PDWORD, PSTR, ULONG);
typedef DWORD (WINAPI *P_Reenumerate)(DWORD, ULONG);
typedef DWORD (WINAPI *P_WaitInstalls)(DWORD);
typedef DWORD (WINAPI *P_Parent)(PDWORD, DWORD, ULONG);
typedef DWORD (WINAPI *P_DeviceId)(DWORD, PSTR, ULONG, ULONG);
typedef DWORD (WINAPI *P_Status)(PULONG, PULONG, DWORD, ULONG);
#define PROBLEM_DISABLED 22UL

struct engine_api {
    struct inf_api inf;
    P_SelectDriver select;
    P_CallClassInstaller call;
    P_ClassParams class_params;
    P_DriverParams driver_params;
    P_SetProperty set_property;
    P_Property property;
    P_OpenDriverKey driver_key;
    P_Locate locate;
    P_Reenumerate reenumerate;
    P_WaitInstalls wait_installs;       /* NULL before XP */
    P_OpenPolicy open;
    P_QueryValue query;
    P_CloseKey close;
    P_CreateKey create;
    P_SetValue set;
    P_EnumKey enum_key;
    P_EnumValue enum_value;
    P_DeleteKey delete_key;
    P_DeleteValue delete_value;
    P_FlushKey flush;
    P_OpenManager manager;
    P_OpenService open_service;
    P_CreateService create_service;
    P_ChangeConfig change_config;
    P_DeleteService delete_service;
    P_CloseService close_service;
    P_MoveEx move;
    P_OpenVolume open_volume;
    P_FlushVolume flush_volume;
    P_Sleep sleep;                      /* resolved, so that a fixture need not wait */
};

struct target {
    enum x86_role role;
    struct x86_instance id;             /* id.id alone for a recorded or found device */
    struct x86_binding now;
    int readable;                       /* now is the whole binding */
    int ours;                           /* its driver key names one of our INFs */
    int recorded;                       /* the record holds its earlier driver */
    int empty;                          /* given back: it showed no child */
    int unseen;                         /* its devices are not all looked at in this run */
    int fresh;                          /* an I2C controller that got our driver in this run */
    int started;                        /* and runs it without a restart */
    int bare;                           /* a controller that showed nothing: judged at the end */
    int late;                           /* and that could not show anything yet */
    int dropped;                        /* its role's packages were judged without it */
    int taken;                          /* an I2C controller whose devices are bound next */
    int waits;                          /* it starts with Windows, and so do its children */
    int shared;                         /* another installation's bus driver: only its children */
    int leaving;                        /* removed: it can stay in use until the restart, not after */
    int nothing;                        /* a HID device that showed no keyboard and no pointer */
    int added;                          /* recorded in this run */
    int had_ours;                       /* our driver was on it in this run, or it cannot be told */
    int failed;                         /* and did not get the driver, with no restart owed for it */
    int changed;                        /* another maker's driver, installed since the record was written */
};

struct pack {
    char digest[DIGEST];                /* of the INF beside Setup, or empty */
    char published[SETUP_OEM_NAME];     /* its published copy, or empty */
    enum inf_prompt prompt;
};

struct owned {
    char name[SETUP_OEM_NAME];
    enum x86_role role;
    int current;                        /* the INF beside Setup, not an older one */
};

struct work {
    struct real_system *r;
    const struct setup_args *args;
    const struct inf_setup_ui *ui;
    struct inf_setup_result *out;
    struct engine_api a;
    struct x86_state st;
    unsigned qualified, wanted;         /* role bits */
    int state, unattended;
    int settled;                        /* every device runs on ours already */
    int bus_tries;                      /* waits left for the devices of all I2C controllers */
    int others;                         /* the I2C bus driver is not ours to change */
    int declined;                       /* the user refused Windows' question */
    int changed, bound;                 /* a file placed, a device given our driver */
    int unsettled;                      /* a device could not go back to its driver */
    int unwritten;                      /* a volume flush failed: nothing counts as done */
    int incomplete;                     /* a package that nothing needs stays */
    int unread;                         /* an oemN.inf could not be read */
    int pair_waits;                     /* the 64-bit part or its inventory is replaced at the next start */
    const char *missing;                /* INF without which a device was left out */
    unsigned kept;                      /* roles whose service another INF's device uses */
    int stopped;                        /* Windows does not take a package */
    char chosen[MAX_PATH];              /* INF of the node choose_node took */
    char serial[SERIAL_TEXT];           /* the SerialTouch text this run is for, or empty */
    int serial_off;                     /* /noserial: give the port back */
    int serial_write;                   /* the store gets serial */
    int serial_ask;                     /* /serial= or the window: 1, /noserial: -1 */
    char asked[SERIAL_TEXT];            /* the text for serial_ask 1 */
    int serial_bad;                     /* the port the window names cannot be used */
    int serial_purge;                   /* the settings and calibration go too */
    int serial_replay;                  /* the write is one that was cut */
    int serial_waits;                   /* a recorded write whose port is away */
    int detect;                         /* a device was removed for Windows to find again */
    int again;                          /* an I2C controller waits for the next start */
    struct target target[TARGETS];
    unsigned targets;
    int screens;                        /* also the touch screens Windows itself serves */
    unsigned windows;                   /* so many of the screens below are Windows' */
    int untried;                        /* take the untried USB touch devices */
    int untried_found, untried_recorded;
    int elan;                           /* take the ELAN protocol node */
    int elan_recorded;                  /* the record holds the tick or the setting's earlier value */
    int apple;                          /* take the untried Apple USB trackpads */
    int apple_found, apple_recorded;
    struct { char id[SETUP_ROOT]; int maker; } left[X86_PAD_LIMIT]; /* screens that keep their driver */
    unsigned lefts;
    struct pack pack[X86_ROLE_COUNT];
    struct owned owned[OWNED];
    unsigned owned_count;
    char text[SETUP_ROOT * 2];
    struct setup_devices rows;          /* the Devices page */
    char left_out[LEFT_ROWS][SETUP_DEVICE_ID];          /* instances the user left out */
    unsigned left_outs;
    char picked[SETUP_DEVICE_ROWS][SETUP_DEVICE_ID];     /* and those ticked in the window */
    unsigned picks;
    int answered;                       /* the user has changed the page */
};

/* --- text ------------------------------------------------------------- */

static void put(struct work *w, const char *text)
{
    w->ui->text(text);
}

/* --- detail lines for the log ------------------------------------------ */

/* One line for the log alone. Nothing is composed without a taker, and the
 * last error code stays for the caller. */
#define TRACE_LINE 1024

static void trace_add(char *line, const char *text)
{
    unsigned n = (unsigned)lstrlenA(line);
    while (text && *text && n + 1 < TRACE_LINE)
        line[n++] = *text++;
    line[n] = 0;
}

static void trace_number(char *line, DWORD v)
{
    char digits[11];
    unsigned i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    trace_add(line, digits + i);
}

static void trace(const struct work *w, const char *a, const char *b, const char *c)
{
    char line[TRACE_LINE];
    DWORD error;
    if (!w->ui->detail)
        return;
    error = GetLastError();
    line[0] = 0;
    trace_add(line, a);
    trace_add(line, b);
    trace_add(line, c);
    w->ui->detail(line);
    SetLastError(error);
}

/* The line with ": OK", or the failing Windows error. */
static void traced(const struct work *w, char *line, int ok, DWORD error)
{
    trace_add(line, ok ? ": OK" : ": failed");
    if (!ok && error) {
        trace_add(line, ", Windows error ");
        trace_number(line, error);
    }
    w->ui->detail(line);
}

static void trace_file(const struct work *w, char *line, const char *path)
{
    trace_add(line, path);
    if (w->ui->describe)
        w->ui->describe(path, line, TRACE_LINE);
}

static void trace_result(const struct work *w, const char *a, const char *b, int ok, DWORD error)
{
    char line[TRACE_LINE];
    DWORD last;
    if (!w->ui->detail)
        return;
    last = GetLastError();
    line[0] = 0;
    trace_add(line, a);
    trace_add(line, b);
    traced(w, line, ok, error);
    SetLastError(last);
}

/* A registry value as a line shows it: text, list, number or bytes. */
static void trace_value(char *line, DWORD type, const BYTE *data, DWORD size)
{
    DWORD i;
    char one[2];
    if (type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ) {
        trace_add(line, "\"");
        one[1] = 0;
        for (i = 0; i < size && data; ++i)
            if (data[i]) {
                one[0] = data[i] < ' ' ? '?' : (char)data[i];
                trace_add(line, one);
            } else if (i + 1 < size && data[i + 1])
                trace_add(line, "; ");
        trace_add(line, "\"");
    } else if (type == REG_DWORD && size == 4 && data) {
        trace_add(line, "dword ");
        trace_number(line, data[0] | ((DWORD)data[1] << 8) | ((DWORD)data[2] << 16) | ((DWORD)data[3] << 24));
    } else {
        /* Other data is not written out: it can hold anything. */
        trace_number(line, size);
        trace_add(line, " bytes");
    }
}

/* Whether a text that was there holds a path that is not Windows' own: it
 * can name a user, and is not written out. */
static int foreign_path(const struct work *w, DWORD type, const BYTE *data, DWORD size)
{
    const char *text = (const char *)data;
    unsigned i, n;
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || !size || data[size - 1])
        return 0;
    for (i = 0; text[i]; ++i)
        if ((text[i] == ':' && text[i + 1] == '\\') || (!i && text[0] == '\\' && text[1] == '\\'))
            break;
    if (!text[i])
        return 0;
    if (*text == '"')
        ++text;
    n = (unsigned)lstrlenA(w->r->system_root);
    for (i = 0; i < n && text[i]; ++i)
        if ((text[i] | 32) != (w->r->system_root[i] | 32))
            break;
    return !n || i != n;
}

/* "Registry: verb HKLM\path [name] was old" */
/* A device ID without its instance, which can hold a serial number. */
static void trace_id(char *line, const char *id)
{
    char one[2];
    unsigned parts = 0;
    one[1] = 0;
    for (; *id; ++id) {
        if (*id == '\\' && ++parts == 2)
            break;
        one[0] = *id;
        trace_add(line, one);
    }
}

/* "Device: what <id>rest" with the result. */
static void trace_device(const struct work *w, const char *what, const char *id, int ok, DWORD error)
{
    char line[TRACE_LINE];
    DWORD last;
    if (!w->ui->detail)
        return;
    last = GetLastError();
    line[0] = 0;
    trace_add(line, what);
    trace_id(line, id);
    traced(w, line, ok, error);
    SetLastError(last);
}

static void trace_registry(const struct work *w, char *line, const char *verb, const char *path,
                           const char *name)
{
    static BYTE old[2048];
    DWORD type = 0, bytes = sizeof(old);
    HKEY key;
    LONG error;
    line[0] = 0;
    trace_add(line, "Registry: ");
    trace_add(line, verb);
    trace_add(line, " HKLM\\");
    trace_add(line, path);
    trace_add(line, " [");
    /* A value can be named by a device's ID. */
    trace_id(line, name);
    trace_add(line, "] was ");
    error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_SUCCESS) {
        error = w->a.query(key, name, NULL, &type, old, &bytes);
        w->a.close(key);
    }
    if (error == ERROR_SUCCESS && bytes <= sizeof(old) && !lstrcmpiA(name, "Instance") && type == REG_SZ &&
        bytes && !old[bytes - 1])
        trace_id(line, (const char *)old);
    else if (error == ERROR_SUCCESS && bytes <= sizeof(old) && foreign_path(w, type, old, bytes))
        trace_add(line, "a path, not shown");
    else if (error == ERROR_SUCCESS && bytes <= sizeof(old))
        trace_value(line, type, old, bytes);
    else
        trace_add(line, error == ERROR_FILE_NOT_FOUND ? "absent" : "not read");
}

/* One line of the report: what and, when given, the object it is about. */
static void report(struct work *w, const char *what, const char *object)
{
    char *out = w->out->report;
    unsigned used = (unsigned)lstrlenA(out);
    unsigned need = (unsigned)lstrlenA(what) + (object ? (unsigned)lstrlenA(object) + 2 : 0) + 3;
    if (used + need > INF_SETUP_REPORT)
        return;
    lstrcpyA(out + used, what);
    if (object) {
        lstrcpyA(out + lstrlenA(out), ": ");
        lstrcpyA(out + lstrlenA(out), object);
    }
    lstrcpyA(out + lstrlenA(out), "\r\n");
    w->ui->clear();
    put(w, out + used);
    (void)w->ui->log();
}

static void note(struct work *w, const char *what, const char *object)
{
    w->ui->clear();
    put(w, what);
    if (object) {
        put(w, ": ");
        put(w, object);
    }
    put(w, "\r\n");
    (void)w->ui->log();
}

static void note_error(struct work *w, const char *what, DWORD error)
{
    static const char digits[] = "0123456789ABCDEF";
    char hex[9];
    unsigned i;
    for (i = 0; i < 8; ++i)
        hex[i] = digits[(error >> (28 - 4 * i)) & 15];
    hex[8] = 0;
    note(w, what, hex);
}

static int same(const char *a, const char *b)
{
    return !lstrcmpiA(a, b);
}

/* a\b, or a followed by b when b starts with a separator. */
static int join(char *out, unsigned size, const char *a, const char *b)
{
    unsigned n = (unsigned)lstrlenA(a);
    if (n + (unsigned)lstrlenA(b) + 2 > size)
        return 0;
    lstrcpyA(out, a);
    if (n && out[n - 1] != '\\')
        out[n++] = '\\';
    lstrcpyA(out + n, b);
    return 1;
}

static int package_path(const struct work *w, const char *name, char out[SETUP_ROOT])
{
    return join(out, SETUP_ROOT, w->r->package_dir, name);
}

/* Windows' own drivers of the mouse and of a USB HID device. */
static int stock_inf(const char *inf)
{
    return same(inf, "msmouse.inf") || same(inf, "input.inf");
}

/* The one Windows has for a role, or NULL. */
static const char *stock_name(enum x86_role role)
{
    return role == X86_PS2 ? "msmouse.inf" :
           role == X86_TOUCH || role == X86_TOUCH7 || role == X86_TPAD || role == X86_UAPPLE ? "input.inf" : NULL;
}

static int package_sys(const struct work *w, enum x86_role role, char out[SETUP_ROOT])
{
    return x86_payload(w->r, w->r->package_dir, x86_packages[role].sys, out);
}

static int inf_path(const struct work *w, const char *name, char out[SETUP_ROOT])
{
    char dir[SETUP_ROOT];
    return join(dir, sizeof(dir), w->r->system_root, "Inf") && join(out, SETUP_ROOT, dir, name);
}

static int driver_path(const struct work *w, const char *name, char out[SETUP_ROOT])
{
    char dir[SETUP_ROOT];
    return join(dir, sizeof(dir), w->r->system_root, "System32\\drivers") &&
           join(out, SETUP_ROOT, dir, name);
}

/* --- run-time names ---------------------------------------------------- */

static int load(struct work *w)
{
    struct engine_api *a = &w->a;
    real_zero(a, sizeof(*a));
    if (!real_inf_api_load(w->r, &a->inf))
        return 0;
    a->select = (P_SelectDriver)real_resolve("setupapi.dll", "SetupDiSetSelectedDriverA", OS_OTHER);
    a->call = (P_CallClassInstaller)real_resolve("setupapi.dll", "SetupDiCallClassInstaller",
                                                 OS_OTHER);
    a->class_params = (P_ClassParams)real_resolve("setupapi.dll", "SetupDiSetClassInstallParamsA",
                                                  OS_OTHER);
    a->driver_params = (P_DriverParams)real_resolve("setupapi.dll",
                                                    "SetupDiGetDriverInstallParamsA", OS_OTHER);
    a->set_property = (P_SetProperty)real_resolve("setupapi.dll",
                                                  "SetupDiSetDeviceRegistryPropertyA", OS_OTHER);
    a->property = (P_Property)real_resolve("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA",
                                           OS_OTHER);
    a->driver_key = (P_OpenDriverKey)real_resolve("setupapi.dll", "SetupDiOpenDevRegKey", OS_OTHER);
    a->locate = (P_Locate)real_resolve("cfgmgr32.dll", "CM_Locate_DevNodeA", OS_OTHER);
    a->reenumerate = (P_Reenumerate)real_resolve("cfgmgr32.dll", "CM_Reenumerate_DevNode", OS_OTHER);
    a->wait_installs = (P_WaitInstalls)real_resolve("setupapi.dll", "CMP_WaitNoPendingInstallEvents",
                                                    OS_OTHER);
    a->open = (P_OpenPolicy)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
    a->query = (P_QueryValue)real_resolve("advapi32.dll", "RegQueryValueExA", OS_OTHER);
    a->close = (P_CloseKey)real_resolve("advapi32.dll", "RegCloseKey", OS_OTHER);
    a->create = (P_CreateKey)real_resolve("advapi32.dll", "RegCreateKeyExA", OS_OTHER);
    a->set = (P_SetValue)real_resolve("advapi32.dll", "RegSetValueExA", OS_OTHER);
    a->enum_key = (P_EnumKey)real_resolve("advapi32.dll", "RegEnumKeyA", OS_OTHER);
    a->enum_value = (P_EnumValue)real_resolve("advapi32.dll", "RegEnumValueA", OS_OTHER);
    a->delete_key = (P_DeleteKey)real_resolve("advapi32.dll", "RegDeleteKeyA", OS_OTHER);
    a->delete_value = (P_DeleteValue)real_resolve("advapi32.dll", "RegDeleteValueA", OS_OTHER);
    a->flush = (P_FlushKey)real_resolve("advapi32.dll", "RegFlushKey", OS_OTHER);
    a->manager = (P_OpenManager)real_resolve("advapi32.dll", "OpenSCManagerA", OS_OTHER);
    a->open_service = (P_OpenService)real_resolve("advapi32.dll", "OpenServiceA", OS_OTHER);
    a->create_service = (P_CreateService)real_resolve("advapi32.dll", "CreateServiceA", OS_OTHER);
    a->change_config = (P_ChangeConfig)real_resolve("advapi32.dll", "ChangeServiceConfigA", OS_OTHER);
    a->delete_service = (P_DeleteService)real_resolve("advapi32.dll", "DeleteService", OS_OTHER);
    a->close_service = (P_CloseService)real_resolve("advapi32.dll", "CloseServiceHandle", OS_OTHER);
    a->move = (P_MoveEx)real_resolve("kernel32.dll", "MoveFileExA", OS_OTHER);
    a->open_volume = (P_OpenVolume)real_resolve("kernel32.dll", "CreateFileA", OS_OTHER);
    a->flush_volume = (P_FlushVolume)real_resolve("kernel32.dll", "FlushFileBuffers", OS_OTHER);
    a->sleep = (P_Sleep)real_resolve("kernel32.dll", "Sleep", OS_OTHER);
    return a->select && a->call && a->class_params && a->driver_params && a->set_property &&
           a->property && a->driver_key && a->locate && a->reenumerate && a->open && a->query && a->close &&
           a->create && a->set && a->enum_key && a->enum_value && a->delete_key && a->delete_value && a->flush &&
           a->manager && a->open_service && a->create_service && a->change_config &&
           a->delete_service &&
           a->close_service && a->move && a->open_volume && a->flush_volume && a->sleep;
}

/* --- registry ---------------------------------------------------------- */

static int key_exists(const struct work *w, const char *path)
{
    HKEY key;
    if (w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    w->a.close(key);
    return 1;
}

/* 1 with a terminated string or list, 0 when absent, -1 when unreadable. */
static int read_value(const struct work *w, const char *path, const char *name, DWORD want,
                      void *out, DWORD size, DWORD *length)
{
    HKEY key;
    DWORD type = 0, bytes = size;
    LONG error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
    real_zero(out, size);
    if (length)
        *length = 0;
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return 0;
    if (error != ERROR_SUCCESS)
        return -1;
    error = w->a.query(key, name, NULL, &type, out, &bytes);
    w->a.close(key);
    if (error == ERROR_FILE_NOT_FOUND)
        return 0;
    if (error != ERROR_SUCCESS || type != want || bytes > size ||
        (want != REG_DWORD && (!bytes || ((char *)out)[bytes - 1])))
        return -1;
    if (length)
        *length = bytes;
    return 1;
}

static int write_value(const struct work *w, const char *path, const char *name, DWORD type,
                       const void *data, DWORD size)
{
    char line[TRACE_LINE];
    DWORD last;
    HKEY key;
    LONG error;
    if (w->ui->detail) {
        last = GetLastError();
        trace_registry(w, line, "set", path, name);
        trace_add(line, ", now ");
        trace_value(line, type, data, size);
        SetLastError(last);
    }
    error = w->a.create(HKEY_LOCAL_MACHINE, path, 0, "", 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (error == ERROR_SUCCESS) {
        error = w->a.set(key, name, 0, type, data, size);
        w->a.close(key);
    }
    if (w->ui->detail) {
        last = GetLastError();
        traced(w, line, error == ERROR_SUCCESS, (DWORD)error);
        SetLastError(last);
    }
    return error == ERROR_SUCCESS;
}

static int mark_unbooted(const struct work *w)
{
    HKEY key;
    if (w->a.create(HKEY_LOCAL_MACHINE, BOOT_MARK, 0, "", REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL,
                    &key, NULL) != ERROR_SUCCESS)
        return 0;
    w->a.close(key);
    return 1;
}

static int write_text(const struct work *w, const char *path, const char *name, const char *text)
{
    return write_value(w, path, name, REG_SZ, text, (DWORD)lstrlenA(text) + 1);
}

static int delete_value(const struct work *w, const char *path, const char *name)
{
    char line[TRACE_LINE];
    DWORD last;
    HKEY key;
    LONG error;
    if (w->ui->detail) {
        last = GetLastError();
        trace_registry(w, line, "delete value", path, name);
        SetLastError(last);
    }
    error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_SET_VALUE, &key);
    if (error != ERROR_SUCCESS)
        return error == ERROR_FILE_NOT_FOUND;
    error = w->a.delete_value(key, name);
    w->a.close(key);
    if (w->ui->detail && error != ERROR_FILE_NOT_FOUND) {
        last = GetLastError();
        traced(w, line, error == ERROR_SUCCESS, (DWORD)error);
        SetLastError(last);
    }
    return error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND;
}

/* Everything written under the record so far is on disk on success. */
static int flush_record(const struct work *w)
{
    HKEY key;
    LONG error;
    if (w->a.open(HKEY_LOCAL_MACHINE, RECORD_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    error = w->a.flush(key);
    w->a.close(key);
    return error == ERROR_SUCCESS;
}

/* The hive with the services and the device entries. */
static int flush_system(const struct work *w)
{
    HKEY key;
    LONG error;
    if (w->a.open(HKEY_LOCAL_MACHINE, SERVICES_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    error = w->a.flush(key);
    w->a.close(key);
    return error == ERROR_SUCCESS;
}

/* Delete a key and everything below it. A key that is not there is done. */
static int delete_tree(const struct work *w, const char *path)
{
    char name[SETUP_ROOT], child[SETUP_ROOT];
    HKEY key;
    LONG error;
    for (;;) {
        error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key);
        if (error != ERROR_SUCCESS)
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        error = w->a.enum_key(key, 0, name, sizeof(name));
        w->a.close(key);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        if (error != ERROR_SUCCESS || !join(child, sizeof(child), path, name) ||
            !delete_tree(w, child))
            return 0;
    }
    error = w->a.delete_key(HKEY_LOCAL_MACHINE, path);
    if (error != ERROR_FILE_NOT_FOUND)
        trace_result(w, "Registry: delete key HKLM\\", path, error == ERROR_SUCCESS, (DWORD)error);
    return error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND;
}

/* Copy the values of one key to another. fill keeps values that exist. */
static int copy_values(const struct work *w, const char *from, const char *to)
{
    char name[SETUP_ROOT];
    BYTE data[1024];
    DWORD index, chars, type, bytes;
    HKEY key;
    LONG error = w->a.open(HKEY_LOCAL_MACHINE, from, 0, KEY_QUERY_VALUE, &key);
    int ok = 1;
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        return 1;
    if (error != ERROR_SUCCESS)
        return 0;
    for (index = 0; ok; ++index) {
        chars = sizeof(name);
        bytes = sizeof(data);
        error = w->a.enum_value(key, index, name, &chars, NULL, &type, data, &bytes);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        ok = error == ERROR_SUCCESS && write_value(w, to, name, type, data, bytes);
    }
    w->a.close(key);
    return ok;
}

/* --- the record -------------------------------------------------------- */

/* Present where the ELAN row was ticked. */
#define ELAN_TICK "UntriedElan"

static int record_state(struct work *w, const char *state)
{
    DWORD format = RECORD_FORMAT;
    return write_value(w, RECORD_KEY, "Format", REG_DWORD, &format, sizeof(format)) &&
           write_text(w, RECORD_KEY, "Version", RDCH_PRODUCT_VERSION) &&
           /* The tick is on disk before the first change: a rerun has no switch. */
           (!w->elan || write_value(w, RECORD_KEY, ELAN_TICK, REG_DWORD, &format, sizeof(format))) &&
           write_text(w, RECORD_KEY, "State", state) && flush_record(w);
}

/* 0 when a record is there that this Setup cannot read. */
static int record_load(struct work *w)
{
    char state[32];
    DWORD format = 0;
    int found;
    w->state = STATE_NONE;
    if (!key_exists(w, RECORD_KEY))
        return 1;
    found = read_value(w, RECORD_KEY, "State", REG_SZ, state, sizeof(state), NULL);
    /* Cut before the record was complete: nothing had changed, and the
     * drivers it names may be other ones by now. */
    if (!found)
        return w->args->request.mode == SETUP_PREVIEW || delete_tree(w, RECORD_KEY);
    if (found < 0 ||
        read_value(w, RECORD_KEY, "Format", REG_DWORD, &format, sizeof(format), NULL) != 1 ||
        format != RECORD_FORMAT)
        return 0;
    w->state = same(state, "installing") ? STATE_INSTALLING :
               same(state, "installed") ? STATE_INSTALLED :
               same(state, "removing") ? STATE_REMOVING : STATE_NONE;
    return w->state != STATE_NONE;
}

static int inf_key(enum x86_role role, char out[SETUP_ROOT])
{
    return join(out, SETUP_ROOT, RECORD_KEY "\\Infs", x86_packages[role].inf);
}

/* The digests recorded for the role's INF, oldest first. */
static int record_digests(const struct work *w, enum x86_role role, char list[DIGEST_LIST],
                          DWORD *length)
{
    char path[SETUP_ROOT];
    return inf_key(role, path) ?
           read_value(w, path, "Digests", REG_MULTI_SZ, list, DIGEST_LIST, length) : -1;
}

static int listed(const char *list, const char *text)
{
    for (; *list; list += lstrlenA(list) + 1)
        if (same(list, text))
            return 1;
    return 0;
}

static int record_add_digest(const struct work *w, enum x86_role role, const char *digest)
{
    char list[DIGEST_LIST], path[SETUP_ROOT];
    DWORD length;
    int found = record_digests(w, role, list, &length);
    if (found < 0 || !inf_key(role, path))
        return 0;
    if (listed(list, digest))
        return 1;
    length = found ? length - 1 : 0;
    if (length + DIGEST + 1 > sizeof(list))
        return 0;
    lstrcpyA(list + length, digest);
    length += DIGEST;
    list[length++] = 0;
    return write_value(w, path, "Digests", REG_MULTI_SZ, list, length);
}

/* The subkey of a device, by number; the instance ID is a value in it. */
static int device_key(const struct work *w, const char *id, int make, char out[SETUP_ROOT])
{
    char number[8], found[SETUP_ROOT];
    unsigned i, n, j;
    for (i = 0; i < 1000; ++i) {
        for (n = i, j = 3; j--; n /= 10)
            number[j] = (char)('0' + n % 10);
        number[3] = 0;
        if (!join(out, SETUP_ROOT, RECORD_KEY "\\Devices", number))
            return 0;
        if (!key_exists(w, out))
            return make;
        if (read_value(w, out, "Instance", REG_SZ, found, sizeof(found), NULL) == 1 &&
            same(found, id))
            return 1;
        /* A key without its last value is an unfinished entry. */
        if (make && (!read_value(w, out, "Instance", REG_SZ, found, sizeof(found), NULL) ||
                     same(found, "-")))
            return 1;
    }
    return 0;
}

/* Instance is written last: an entry with it is whole. */
static int record_device(const struct work *w, const struct target *t)
{
    const struct x86_binding *b = &t->now;
    char path[SETUP_ROOT];
    DWORD role = (DWORD)t->role, unbound = (DWORD)(b->unbound || t->ours);
    /* An entry of this device is written anew: until its last value it is
     * no entry. */
    if (device_key(w, t->id.id, 0, path) ? !write_text(w, path, "Instance", "-") :
                                           !device_key(w, t->id.id, 1, path))
        return 0;
    if (!delete_value(w, path, "UpperFilters") || !delete_value(w, path, "LowerFilters") ||
        !write_value(w, path, "Role", REG_DWORD, &role, sizeof(role)) ||
        !write_value(w, path, "Unbound", REG_DWORD, &unbound, sizeof(unbound)))
        return 0;
    if (!unbound &&
        (!write_text(w, path, "Inf", b->inf_path) ||
         !write_text(w, path, "Section", b->section) ||
         !write_text(w, path, "Provider", b->provider) ||
         !write_value(w, path, "VersionHigh", REG_DWORD, &b->version_high, sizeof(DWORD)) ||
         !write_value(w, path, "VersionLow", REG_DWORD, &b->version_low, sizeof(DWORD)) ||
         (b->upper_present &&
          !write_value(w, path, "UpperFilters", REG_MULTI_SZ, b->upper, b->upper_len)) ||
         (b->lower_present &&
          !write_value(w, path, "LowerFilters", REG_MULTI_SZ, b->lower, b->lower_len))))
        return 0;
    return write_text(w, path, "Instance", t->id.id);
}

/* --- files ------------------------------------------------------------- */

static int file_digest(const char *path, char out[DIGEST])
{
    static const char digits[] = "0123456789abcdef";
    struct fact_hash h;
    unsigned char buffer[1024], digest[32];
    HANDLE file;
    DWORD got;
    unsigned i;
    int ok;
    out[0] = 0;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    hash_begin(&h);
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &got, NULL)) != 0 && got)
        hash_add(&h, buffer, (unsigned)got);
    CloseHandle(file);
    if (!ok)
        return 0;
    hash_end(&h, digest);
    for (i = 0; i < 32; ++i) {
        out[2 * i] = digits[digest[i] >> 4];
        out[2 * i + 1] = digits[digest[i] & 15];
    }
    out[64] = 0;
    return 1;
}

static int flush_file(const char *path)
{
    HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    int ok;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    ok = FlushFileBuffers(file);
    CloseHandle(file);
    return ok;
}

/* Put a file in place through a flushed copy and one rename, so that the
 * name always holds the old bytes or the new ones. wait: not before the
 * next start, also when it could be replaced now. */
static int copy_file(struct work *w, const char *from, const char *to, int wait, int *later);

static int place_file(struct work *w, const char *from, const char *to, int wait, int *later)
{
    char line[TRACE_LINE];
    int ok, waits = 0, changed = w->changed;
    DWORD error;
    if (!w->ui->detail)
        return copy_file(w, from, to, wait, later);
    SetLastError(NO_ERROR);
    w->changed = 0;
    ok = copy_file(w, from, to, wait, &waits);
    error = GetLastError();
    line[0] = 0;
    trace_add(line, !ok || w->changed ? "Copy: " : "Kept, the same file: ");
    trace_file(w, line, from);
    trace_add(line, " to ");
    trace_add(line, to);
    if (waits)
        trace_add(line, ", at the next start");
    traced(w, line, ok, error);
    w->changed |= changed;
    *later |= waits;
    SetLastError(error);
    return ok;
}

static int copy_file(struct work *w, const char *from, const char *to, int wait, int *later)
{
    char want[DIGEST], have[DIGEST], temporary[SETUP_ROOT];
    if (!file_digest(from, want))
        return 0;
    if (file_digest(to, have) && same(want, have))
        return 1;
    if ((unsigned)lstrlenA(to) + sizeof(PLACED) > sizeof(temporary))
        return 0;
    lstrcpyA(temporary, to);
    lstrcpyA(temporary + lstrlenA(temporary), PLACED);
    SetFileAttributesA(temporary, FILE_ATTRIBUTE_NORMAL);
    if (!CopyFileA(from, temporary, FALSE))
        return 0;
    SetFileAttributesA(temporary, FILE_ATTRIBUTE_NORMAL);
    if (!flush_file(temporary) || !file_digest(temporary, have) || !same(want, have))
        return 0;
    if (!wait && w->a.move(temporary, to, MOVE_REPLACE | MOVE_THROUGH)) {
        w->changed = 1;
        return 1;
    }
    if (!w->a.move(temporary, to, MOVE_REPLACE | MOVE_DELAY))
        return 0;
    w->changed = 1;
    note(w, "Replaced at the next start", to);
    *later = 1;
    return 1;
}

static int remove_file(struct work *w, const char *path)
{
    char temporary[SETUP_ROOT];
    DWORD error;
    /* A copy that waits for the next start must not come back then. */
    if ((unsigned)lstrlenA(path) + sizeof(PLACED) <= sizeof(temporary)) {
        lstrcpyA(temporary, path);
        lstrcpyA(temporary + lstrlenA(temporary), PLACED);
        SetFileAttributesA(temporary, FILE_ATTRIBUTE_NORMAL);
        DeleteFileA(temporary);
    }
    if (GetFileAttributesA(path) == (DWORD)-1) {
        error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    if (DeleteFileA(path)) {
        trace_result(w, "Delete: ", path, 1, 0);
        return 1;
    }
    if (!w->a.move(path, NULL, MOVE_DELAY)) {
        trace_result(w, "Delete: ", path, 0, GetLastError());
        return 0;
    }
    note(w, "Deleted at the next start", path);
    w->out->restart = 1;
    return 1;
}

/* An earlier removal left this file, or this service, to the next start:
 * what is placed now would go with it then. */
static int file_waits(const struct work *w, const char *path)
{
    static char list[PENDING_SIZE];
    DWORD length, at;
    unsigned n;
    int found = read_value(w, PENDING_KEY, "PendingFileRenameOperations", REG_MULTI_SZ, list,
                           sizeof(list), &length);
    if (found < 0)
        return 1;
    /* Pairs of names, "\\??\\" before each; an empty second one deletes. */
    for (at = 0; found && at < length;) {
        n = (unsigned)lstrlenA(list + at);
        if (n > 4 && same(list + at + 4, path) && at + n + 1 < length && !list[at + n + 1])
            return 1;
        at += n + 1;
        if (at < length)
            at += (DWORD)lstrlenA(list + at) + 1;
    }
    return 0;
}

static int waits_for_restart(struct work *w, enum x86_role role)
{
    char path[SETUP_ROOT];
    SC_HANDLE manager, service;
    int marked = 0;
    if (!driver_path(w, x86_packages[role].sys, path) || file_waits(w, path))
        return 1;
    manager = w->a.manager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return 0;
    /* A service that is marked for deletion refuses to be deleted again. */
    service = w->a.open_service(manager, services[role], SERVICE_CHANGE_CONFIG);
    if (service) {
        marked = !w->a.change_config(service, SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                                     SERVICE_NO_CHANGE, NULL, NULL, NULL, NULL, NULL, NULL, NULL) &&
                 GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE;
        w->a.close_service(service);
    }
    w->a.close_service(manager);
    return marked;
}

/* --- published INFs ---------------------------------------------------- */

static int add_owned(struct work *w, const char *name, enum x86_role role, int current)
{
    if (w->owned_count == OWNED || (unsigned)lstrlenA(name) >= SETUP_OEM_NAME)
        return 0;
    lstrcpyA(w->owned[w->owned_count].name, name);
    w->owned[w->owned_count].role = role;
    w->owned[w->owned_count++].current = current;
    return 1;
}

static const struct owned *find_owned(const struct work *w, const char *name)
{
    unsigned i;
    for (i = 0; i < w->owned_count; ++i)
        if (same(w->owned[i].name, name))
            return &w->owned[i];
    return NULL;
}

/* The role the record published under this name, or X86_ROLE_COUNT. */
static enum x86_role recorded_name(const struct work *w, const char *name)
{
    char key[SETUP_ROOT], have[NAME_LIST];
    unsigned i;
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (inf_key((enum x86_role)i, key) &&
            read_value(w, key, "Published", REG_MULTI_SZ, have, sizeof(have), NULL) == 1 &&
            listed(have, name))
            break;
    return (enum x86_role)i;
}

/* A power cut can leave a file with its size and without its bytes. */
static int blank_file(const char *path)
{
    char head[16];
    DWORD got = 0;
    unsigned i;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    if (!ReadFile(file, head, sizeof(head), &got, NULL))
        got = 0;
    CloseHandle(file);
    for (i = 0; i < got && !head[i]; ++i)
        ;
    return got && i == got;
}

/* Whose blank INF this is: by its name, or, when the cut came before the
 * name was recorded, by the size of the INF beside Setup. */
static enum x86_role blank_role(const struct work *w, const char *name, DWORD size)
{
    WIN32_FIND_DATAA data;
    HANDLE find;
    char path[SETUP_ROOT];
    enum x86_role role = recorded_name(w, name);
    unsigned i;
    for (i = 0; role == X86_ROLE_COUNT && w->state != STATE_NONE && i < X86_ROLE_COUNT; ++i) {
        if (!w->pack[i].digest[0] || !package_path(w, x86_packages[i].inf, path))
            continue;
        find = FindFirstFileA(path, &data);
        if (find == INVALID_HANDLE_VALUE)
            continue;
        if (data.nFileSizeLow == size)
            role = (enum x86_role)i;
        FindClose(find);
    }
    return role;
}

/* The bus driver is not ours: its service is there without a record of
 * ours, or the platform drivers' own Setup keeps one. A record refused once
 * is read again: ours would be left behind as another's. One that stays
 * unreadable is not known as ours, and Setup goes on without the bus. */
static int others_bus(const struct work *w)
{
    char path[SETUP_ROOT], list[DIGEST_LIST];
    int found;
    if (!join(path, sizeof(path), SERVICES_KEY, services[X86_I2C]) || key_exists(w, PLATFORM_KEY))
        return 1;
    if (!key_exists(w, path))
        return 0;
    found = record_digests(w, X86_I2C, list, NULL);
    if (found < 0)
        found = record_digests(w, X86_I2C, list, NULL);
    return found != 1;
}

/* Find our published INFs: the oemN.inf files whose bytes are those of the
 * INF beside Setup or of one the record says this Setup published, and a
 * one of ours whose bytes a power cut took. */
static int scan_published(struct work *w)
{
    WIN32_FIND_DATAA data;
    HANDLE find;
    char path[SETUP_ROOT], digest[DIGEST], list[DIGEST_LIST];
    unsigned i;
    enum x86_role role;
    int current, ok = 1;
    w->owned_count = 0;
    w->unread = 0;
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        w->pack[i].published[0] = 0;
    if (!inf_path(w, "oem*.inf", path))
        return 0;
    find = FindFirstFileA(path, &data);
    if (find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            lstrlenA(data.cFileName) >= SETUP_OEM_NAME)
            continue;
        if (!inf_path(w, data.cFileName, path) || !file_digest(path, digest)) {
            note(w, "Not readable", data.cFileName);
            w->unread = 1;
            role = recorded_name(w, data.cFileName);
            if (role != X86_ROLE_COUNT && !(w->others && role == X86_I2C))
                ok = add_owned(w, data.cFileName, role, 0);
            continue;
        }
        role = blank_file(path) ? blank_role(w, data.cFileName, data.nFileSizeLow) : X86_ROLE_COUNT;
        if (role != X86_ROLE_COUNT && !(w->others && role == X86_I2C)) {
            note(w, "Damaged by an interruption", data.cFileName);
            ok = add_owned(w, data.cFileName, role, 0);
            continue;
        }
        /* The INF beside Setup first: two roles can share one INF. */
        current = 1;
        for (i = 0; i < X86_ROLE_COUNT && !(w->pack[i].digest[0] && same(digest, w->pack[i].digest)); ++i)
            ;
        if (i == X86_ROLE_COUNT) {
            current = 0;
            for (i = 0; i < X86_ROLE_COUNT; ++i)
                if (record_digests(w, (enum x86_role)i, list, NULL) == 1 && listed(list, digest))
                    break;
        }
        /* Another installation can have published the very same INF. */
        if (i == X86_ROLE_COUNT || (w->others && i == X86_I2C))
            continue;
        ok = add_owned(w, data.cFileName, (enum x86_role)i, current);
        if (current && !w->pack[i].published[0])
            lstrcpyA(w->pack[i].published, data.cFileName);
    } while (ok && FindNextFileA(find, &data));
    if (ok)
        ok = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(find);
    return ok;
}

/* Windows does not take the package: asking again would only show its
 * question again. */
static int trust_error(DWORD error)
{
    return error == ERROR_CANCELLED || error >> 16 == 0x800BUL || error == 0xE000022FUL ||
           (error >= 0xE0000241UL && error <= 0xE0000244UL);
}

/* The compiled copy that Windows keeps beside an INF. */
static void pnf_path(const char *inf, char pnf[SETUP_ROOT])
{
    lstrcpyA(pnf, inf);
    lstrcpyA(pnf + lstrlenA(pnf) - 3, "pnf");
}

/* SetupCopyOEMInf can fail while Windows still works on its driver store,
 * so a failure is tried again after a pause. */
static int publish(struct work *w, enum x86_role role)
{
    char source[SETUP_ROOT], dest[MAX_PATH], key[SETUP_ROOT];
    char names[NAME_LIST];
    DWORD required, error = 0, n;
    unsigned i, try;
    int done = 0;
    /* After a cut the INF can be there without the catalog, so only the
     * record, or a device that runs on it, says that Windows had finished. */
    if (w->pack[role].published[0] &&
        (w->settled || recorded_name(w, w->pack[role].published) == role))
        return 1;
    if (!package_path(w, x86_packages[role].inf, source) || !inf_key(role, key))
        return 0;
    for (try = 0; try < COPY_TRIES && !done; ++try) {
        if (try)
            w->a.sleep(1000);
        required = 0;
        dest[0] = 0;
        done = w->a.inf.copy(source, w->r->package_dir, SPOST_PATH, 0, dest, sizeof(dest),
                             &required, NULL);
        error = done ? ERROR_SUCCESS : GetLastError();
        if (trust_error(error)) {
            w->declined = w->pack[role].prompt != INF_QUIET;
            w->stopped = 1;
            break;
        }
    }
    if (!done) {
        /* An INF that is there may lack its catalog. */
        note_error(w, "SetupCopyOEMInf error", error);
        return 0;
    }
    /* The bytes in the INF folder decide, not the returned name. */
    if (!scan_published(w) || !w->pack[role].published[0])
        return 0;
    /* Its bytes reach the disk before anything depends on them. */
    if (!inf_path(w, w->pack[role].published, dest) || !flush_file(dest))
        note(w, "Not written to the disk yet", w->pack[role].published);
    /* Windows can have compiled the INF this one includes again. */
    if (role == X86_PS2 && inf_path(w, "msmouse.inf", dest)) {
        pnf_path(dest, source);
        if (GetFileAttributesA(source) != (DWORD)-1)
            (void)flush_file(source);
    }
    note(w, "Published", w->pack[role].published);
    trace(w, "INF: ", x86_packages[role].inf, " is the published one above: OK");
    /* With the older ones that are still there. */
    lstrcpyA(names, w->pack[role].published);
    n = (DWORD)lstrlenA(names) + 1;
    for (i = 0; i < w->owned_count; ++i)
        if (w->owned[i].role == role && !same(w->owned[i].name, w->pack[role].published)) {
            lstrcpyA(names + n, w->owned[i].name);
            n += (DWORD)lstrlenA(names + n) + 1;
        }
    names[n++] = 0;
    return write_value(w, key, "Published", REG_MULTI_SZ, names, n);
}

/* --- devices ----------------------------------------------------------- */

static HDEVINFO open_device(const struct work *w, const char *id, PSP_DEVINFO_DATA d)
{
    HDEVINFO h = w->a.inf.create(NULL, NULL);
    DWORD error;
    if (h == INVALID_HANDLE_VALUE)
        return h;
    real_zero(d, sizeof(*d));
    d->cbSize = sizeof(*d);
    if (w->a.inf.open(h, id, NULL, 0, d))
        return h;
    /* The caller reads why it was not opened. */
    error = GetLastError();
    w->a.inf.destroy(h);
    SetLastError(error);
    return INVALID_HANDLE_VALUE;
}

/* 1 with the INF the device is installed from, 0 when it has none, -1 when
 * that cannot be read. */
static int device_inf(const struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d, char out[SETUP_ROOT])
{
    HKEY key = w->a.driver_key(h, d, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    DWORD type = 0, bytes = SETUP_ROOT;
    LONG error;
    real_zero(out, SETUP_ROOT);
    if (key == (HKEY)INVALID_HANDLE_VALUE || !key)
        return GetLastError() == ERROR_KEY_DOES_NOT_EXIST ? 0 : -1;
    error = w->a.query(key, "InfPath", NULL, &type, (LPBYTE)out, &bytes);
    w->a.close(key);
    if (error == ERROR_FILE_NOT_FOUND)
        return 0;
    return error == ERROR_SUCCESS && type == REG_SZ && bytes && bytes <= SETUP_ROOT &&
           !out[bytes - 1] ? 1 : -1;
}

/* A device that our bus made and this run removed. Windows keeps a keyboard
 * or pointer in use until the restart (read on XP SP3 and 7 SP1 x86), with
 * its driver key on 5.x, and does not find it again after that. */
static int is_leaving(const struct work *w, const char *id, const char *inf)
{
    unsigned i;
    for (i = 0; i < w->targets; ++i)
        if (w->target[i].leaving && (id ? same(w->target[i].id.id, id) : same(w->target[i].now.inf_path, inf)))
            return 1;
    return 0;
}

static struct target *add_target(struct work *w, const char *id, enum x86_role role)
{
    struct target *t;
    unsigned i;
    for (i = 0; i < w->targets; ++i)
        if (same(w->target[i].id.id, id))
            return &w->target[i];
    if (w->targets == TARGETS || (unsigned)lstrlenA(id) >= SETUP_ROOT)
        return NULL;
    t = &w->target[w->targets++];
    real_zero(t, sizeof(*t));
    lstrcpyA(t->id.id, id);
    t->role = role;
    t->unseen = 1;                      /* until bind_children has listed them */
    return t;
}

/* Read what the device runs on now. A half-made binding is not readable
 * and still counts as ours when its driver key names our INF. */
static int earlier(const struct work *w, const char *id, char inf[SETUP_ROOT], struct x86_binding *was);

/* A later version from the same INF is another driver. */
static int same_driver(const struct x86_binding *now, const char *inf, const struct x86_binding *was)
{
    return same(now->inf_path, inf) && same(now->section, was->section) && same(now->provider, was->provider) &&
           now->version_high == was->version_high && now->version_low == was->version_low;
}

/* Zero only when Windows surely names no INF for the device; also asked
 * where the binding cannot be read as a whole. */
static int has_inf(struct work *w, const struct target *t)
{
    char inf[SETUP_ROOT];
    SP_DEVINFO_DATA d;
    HDEVINFO h = open_device(w, t->id.id, &d);
    int found;
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    found = device_inf(w, h, &d, inf) != 0;
    w->a.inf.destroy(h);
    return found;
}

static void read_target(struct work *w, struct target *t)
{
    static struct x86_binding before;
    char path[SETUP_ROOT], inf[SETUP_ROOT], was[SETUP_ROOT];
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    t->readable = x86_binding_read(&w->st, t->id.id, &t->now) == PORT_OK;
    t->ours = 0;
    h = open_device(w, t->id.id, &d);
    if (h != INVALID_HANDLE_VALUE) {
        if (device_inf(w, h, &d, inf) == 1)
            t->ours = find_owned(w, inf) != NULL;
        w->a.inf.destroy(h);
    }
    t->recorded = device_key(w, t->id.id, 0, path);
    /* A cut inside the bind: our service, still with the INF from before. */
    if (t->recorded && t->readable && same(t->now.service, services[t->role]) &&
        (t->now.unbound || stock_inf(t->now.inf_path) ||
         (read_value(w, path, "Inf", REG_SZ, was, sizeof(was), NULL) == 1 && same(t->now.inf_path, was))))
        t->ours = 1;
    /* A driver installed after a stop, or since: it is neither what the
     * user agreed to replace nor what the record would bring back. The
     * filters are not compared: a stop can leave them taken out. */
    t->changed = t->recorded && t->readable && !t->ours && !t->now.unbound && !stock_inf(t->now.inf_path) &&
                 !same(t->now.service, services[t->role]) &&
                 !(earlier(w, t->id.id, was, &before) && same_driver(&t->now, was, &before));
}

/* The role whose filter the device's UpperFilters names, or the count. */
static enum x86_role filter_role(const struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d, int *readable)
{
    static const DWORD property[] = { SPDRP_UPPERFILTERS, SPDRP_LOWERFILTERS };
    char list[X86_FILTERS + 2];
    DWORD type, length;
    unsigned i;
    *readable = 1;
    for (i = 0; i < 2; ++i) {
        real_zero(list, sizeof(list));
        type = length = 0;
        if (!w->a.property(h, d, property[i], &type, (PBYTE)list, sizeof(list) - 2, &length)) {
            if (GetLastError() == ERROR_INVALID_DATA)
                continue;
            *readable = 0;
            return X86_ROLE_COUNT;
        }
        if (type == REG_MULTI_SZ && listed(list, "RDCPS2"))
            return X86_PS2;
    }
    return X86_ROLE_COUNT;
}

/* A device that another installer's INF gave a service of ours keeps it. */
static void keep_service(struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d)
{
    char service[64];
    DWORD type = 0, length = 0;
    unsigned i;
    real_zero(service, sizeof(service));
    if (!w->a.property(h, d, SPDRP_SERVICE, &type, (PBYTE)service, sizeof(service) - 1, &length) ||
        type != REG_SZ)
        return;
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (same(service, services[i]))
            w->kept |= 1U << i;
}

/* Every device, present or not, that has one of our INFs or our filter; with
 * only, that has that INF. count counts those of the roles in mask. Zero
 * when a device cannot be read, because it might be one of them. */
static int add_bound(struct work *w, const char *only, unsigned mask, unsigned *count)
{
    HDEVINFO h = w->a.inf.get_class(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA d;
    char id[SETUP_ROOT], inf[SETUP_ROOT];
    const struct owned *o;
    enum x86_role role;
    DWORD index;
    int found, readable, ok = 0;
    *count = 0;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    for (index = 0; index < WALK_LIMIT; ++index) {
        real_zero(&d, sizeof(d));
        d.cbSize = sizeof(d);
        if (!w->a.inf.enum_device(h, index, &d)) {
            ok = GetLastError() == ERROR_NO_MORE_ITEMS;
            break;
        }
        real_zero(id, sizeof(id));
        if (!w->a.inf.instance(h, &d, id, sizeof(id), NULL))
            break;
        found = device_inf(w, h, &d, inf);
        if (found < 0) {
            note(w, "Driver key not readable", id);
            break;
        }
        if (only) {
            *count += found && same(inf, only) && !is_leaving(w, id, NULL);
            continue;
        }
        role = filter_role(w, h, &d, &readable);
        if (!readable) {
            note(w, "Filters not readable", id);
            break;
        }
        o = found ? find_owned(w, inf) : NULL;
        if (o)
            role = o->role;
        else if (found)
            keep_service(w, h, &d);
        if (role == X86_ROLE_COUNT)
            continue;
        *count += (mask >> role) & 1U && !is_leaving(w, id, NULL);
        if (!add_target(w, id, role))
            break;
    }
    w->a.inf.destroy(h);
    return ok;
}

/* The recorded devices that still exist. */
static void add_recorded(struct work *w)
{
    char number[4], path[SETUP_ROOT], id[SETUP_ROOT];
    DWORD role;
    unsigned i;
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    for (i = 0; i < 1000; ++i) {
        number[0] = (char)('0' + i / 100);
        number[1] = (char)('0' + i / 10 % 10);
        number[2] = (char)('0' + i % 10);
        number[3] = 0;
        if (!join(path, sizeof(path), RECORD_KEY "\\Devices", number) || !key_exists(w, path))
            return;
        if (read_value(w, path, "Instance", REG_SZ, id, sizeof(id), NULL) != 1 ||
            read_value(w, path, "Role", REG_DWORD, &role, sizeof(role), NULL) != 1 ||
            role >= X86_ROLE_COUNT)
            continue;
        h = open_device(w, id, &d);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        w->a.inf.destroy(h);
        if (!add_target(w, id, (enum x86_role)role))
            report(w, "Too many devices", id);
    }
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (; *path; ++path)
        if (*path == '\\' || *path == '/')
            name = path + 1;
    return name;
}

/* The model of the touch INF for a screen it does not list. */
#define SCREEN_PICK "USB\\RDCTOUCH_PICK"

/* The driver node to install. FROM_OURS and FROM_RECORD read one INF; the
 * recorded section, provider and version are preferred there. FROM_OTHERS
 * takes the best node that is not from our INFs. 2 for the exact one. */
static int choose_node(struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d, DWORD list, int from, const char *inf,
                       const struct x86_binding *was, INF_DRIVER_NODE *chosen)
{
    union {
        SP_DRVINFO_DETAIL_DATA_A data;
        BYTE storage[4096];
    } detail;
    INF_DRIVER_NODE node;
    SP_DRVINSTALL_PARAMS params;
    DWORD index, best = 0;
    int exact, chosen_exact = 0, found = 0;
    const char *ids;
    for (index = 0; index < WALK_LIMIT; ++index) {
        real_zero(&node, sizeof(node));
        node.size = sizeof(node);
        if (!w->a.inf.driver(h, d, list, index, &node))
            break;
        real_zero(&detail, sizeof(detail));
        detail.data.cbSize = sizeof(detail.data);
        /* A long ID list does not fit, but the INF name before it does. */
        if (!w->a.inf.detail(h, d, &node, &detail.data, sizeof(detail), NULL) &&
            GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            continue;
        if (from == FROM_OTHERS ? find_owned(w, base_name(detail.data.InfFileName)) != NULL :
                                  !same(base_name(detail.data.InfFileName), inf))
            continue;
        real_zero(&params, sizeof(params));
        params.cbSize = sizeof(params);
        if (!w->a.driver_params(h, d, &node, &params))
            continue;
        exact = from == FROM_RECORD && was->section[0] && same(detail.data.SectionName, was->section) &&
                same(node.provider, was->provider) && node.version_low == was->version_low &&
                node.version_high == was->version_high;
        /* Of the whole class, the model no device reports. */
        for (ids = detail.data.HardwareID; list == SPDIT_CLASSDRIVER && !exact &&
             from == FROM_OURS && ids < (const char *)&detail + sizeof(detail) - 1 && *ids; ids += lstrlenA(ids) + 1)
            exact = same(ids, SCREEN_PICK);
        if (found && (exact < chosen_exact || (exact == chosen_exact && params.Rank >= best)))
            continue;
        found = 1;
        chosen_exact = exact;
        best = params.Rank;
        *chosen = node;
        lstrcpyA(w->chosen, base_name(detail.data.InfFileName));
    }
    return found + chosen_exact;
}

/* Windows copies driver files through its cache. After a power cut one can
 * be torn, and Windows stops when it loads it, so the system volume is
 * written out before a device names what was copied, and before anything
 * is recorded as done. */
static int flush_disk(struct work *w)
{
    char path[] = "\\\\.\\C:";
    HANDLE volume;
    BOOL done = FALSE;
    path[4] = w->r->system_root[0];
    volume = w->a.open_volume(path, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (volume != INVALID_HANDLE_VALUE) {
        done = w->a.flush_volume(volume);
        CloseHandle(volume);
    }
    if (!done) {
        note_error(w, "Volume flush error", GetLastError());
        w->unwritten = 1;
    }
    return done;
}

/* A driver that shows other HID parts than Windows' own does. */
static int touch_role(enum x86_role role)
{
    return role == X86_TOUCH || role == X86_TOUCH7 || role == X86_TPAD || role == X86_UTOUCH ||
           role == X86_UTOUCH7 || role == X86_UAPPLE;
}

/* HID minidrivers import HIDCLASS.SYS, which imports HIDPARSE.SYS. */
static int hid_role(enum x86_role role)
{
    return touch_role(role) || role == X86_PAD2 || role == X86_PADX;
}

/* Windows 2000 and XP copy their HID drivers only when an INF that needs
 * them is installed: a system that never had a HID device can lack them, and
 * stops at a start that loads ours without them. They are Windows' own files
 * and only its INF sections put them there. */
static int system_file(const struct work *w, const char *name)
{
    char path[SETUP_ROOT];
    DWORD attributes;
    if (!driver_path(w, name, path))
        return 0;
    attributes = GetFileAttributesA(path);
    return attributes != (DWORD)-1 && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static int hid_missing(const struct work *w)
{
    return !system_file(w, "hidclass.sys") || !system_file(w, "hidparse.sys");
}

static void report_hid(struct work *w)
{
    report(w, "Windows' HID drivers (hidclass.sys and hidparse.sys) could not be copied, so this driver "
              "was not installed. Have the Windows CD ready and run Setup again", NULL);
}

/* DIF_INSTALLDEVICE would copy the files a second time, behind the flush. */
static int no_second_copy(struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d)
{
    SP_DEVINSTALL_PARAMS_A params;
    real_zero(&params, sizeof(params));
    params.cbSize = sizeof(params);
    if (w->a.inf.get_params(h, d, &params)) {
        params.Flags |= FLAG_NOFILECOPY;
        if (w->a.inf.set_params(h, d, &params))
            return 1;
    }
    note_error(w, "SetupDiSetDeviceInstallParams error", GetLastError());
    return 0;
}

static int remove_parts(struct work *w, const char *id);

/* The class-installer calls Windows' own wizard makes for one device. The
 * parts of a touch screen (screen, its ID) go right before its driver
 * changes, or Windows can find them again first. */
static int install_node(struct work *w, HDEVINFO h, PSP_DEVINFO_DATA d, INF_DRIVER_NODE *node,
                        int copy, int ours, int hid, const char *screen, int *restart)
{
    static const unsigned calls[] = {
        DIF_ALLOW_INSTALL, DIF_INSTALLDEVICEFILES, DIF_REGISTER_COINSTALLERS,
        DIF_INSTALLINTERFACES, DIF_INSTALLDEVICE
    };
    INF_DRIVER_NODE_W wide;
    BOOL reboot = FALSE;
    SP_DEVINSTALL_PARAMS_A params;
    unsigned i;
    DWORD error;
    if (!w->a.select(h, d, node)) {
        note_error(w, "SetupDiSetSelectedDriver error", GetLastError());
        return 0;
    }
    if (w->a.inf.install) {
        /* Windows Vista and 7: one call for the chosen device. */
        real_zero(&wide, sizeof(wide));
        wide.size = sizeof(wide);
        if (!flush_disk(w) && ours)
            return 0;
        if (screen)
            (void)remove_parts(w, screen);
        if (w->a.inf.selected(h, d, &wide) &&
            w->a.inf.install(NULL, h, d, &wide, w->unattended && w->r->os_minor ?
                             NO_FINISH_UI : 0, &reboot)) {
            *restart = reboot != FALSE;
            return 1;
        }
        error = GetLastError();
        w->declined |= ours && !w->unattended && trust_error(error);
        note_error(w, "DiInstallDevice error", error);
        return 0;
    }
    for (i = 0; i < sizeof(calls) / sizeof(calls[0]); ++i) {
        if (calls[i] == DIF_INSTALLDEVICEFILES && !copy)
            continue;
        /* Without what was written on the disk our driver is not bound.
         * An earlier one still goes back, or the device would be left
         * without any. */
        if (calls[i] == DIF_INSTALLDEVICE && !flush_disk(w) && ours)
            return 0;
        /* Never bound without them: see hid_missing(). */
        if (calls[i] == DIF_INSTALLDEVICE && ours && hid && hid_missing(w)) {
            report_hid(w);
            return 0;
        }
        if (calls[i] == DIF_INSTALLDEVICE && screen)
            (void)remove_parts(w, screen);
        error = w->a.call(calls[i], h, d) ? ERROR_SUCCESS : GetLastError();
        if (error == ERROR_SUCCESS ||
            (error == DI_DO_DEFAULT && calls[i] != DIF_INSTALLDEVICE)) {
            if (calls[i] == DIF_INSTALLDEVICEFILES && !no_second_copy(w, h, d))
                return 0;
            continue;
        }
        if (calls[i] == DIF_INSTALLDEVICEFILES && ours && hid && hid_missing(w))
            report_hid(w);
        w->declined |= ours && !w->unattended && trust_error(error);
        note_error(w, calls[i] == DIF_INSTALLDEVICE ? "DIF_INSTALLDEVICE error" :
                      calls[i] == DIF_INSTALLDEVICEFILES ? "DIF_INSTALLDEVICEFILES error" :
                      "Class installer error", error);
        return 0;
    }
    real_zero(&params, sizeof(params));
    params.cbSize = sizeof(params);
    *restart = !w->a.inf.get_params(h, d, &params) || (params.Flags & FLAG_RESTART) != 0;
    return 1;
}

static int delete_now(const char *path)
{
    if (GetFileAttributesA(path) == (DWORD)-1)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
    return DeleteFileA(path) != FALSE;
}

/* Windows compiles an INF again without that copy. */
static int drop_compiled(struct work *w, const char *name)
{
    char inf[SETUP_ROOT], pnf[SETUP_ROOT];
    if (!name || !inf_path(w, name, inf) || GetFileAttributesA(inf) == (DWORD)-1)
        return 0;
    pnf_path(inf, pnf);
    if (GetFileAttributesA(pnf) == (DWORD)-1 || !delete_now(pnf))
        return 0;
    note(w, "Compiled again", name);
    return 1;
}

/* Install one device from inf (a name in the INF folder), or from the best
 * INF that is not ours. */
static int placed(const struct work *w, enum x86_role role);

/* A touch screen or pad already runs our driver, whichever of our INFs bound it. */
static int screen_runs_ours(const struct work *w)
{
    unsigned i;
    for (i = 0; i < w->targets; ++i)
        if (touch_role(w->target[i].role) && w->target[i].readable && !w->target[i].now.unbound &&
            same(w->target[i].now.service, services[w->target[i].role]))
            return 1;
    return 0;
}

static int install_chosen(struct work *w, const struct target *t, int from, const char *inf,
                const struct x86_binding *was);

static int install_from(struct work *w, const struct target *t, int from, const char *inf,
                const struct x86_binding *was)
{
    static struct x86_binding now;
    char line[TRACE_LINE];
    int ok = install_chosen(w, t, from, inf, was);
    DWORD error = GetLastError();
    if (!w->ui->detail)
        return ok;
    line[0] = 0;
    trace_add(line, "Device: ");
    trace_id(line, t->id.id);
    trace_add(line, ", install from ");
    trace_add(line, from == FROM_OTHERS ? "Windows' own choice" : inf);
    traced(w, line, ok, 0);
    if (x86_binding_read(&w->st, t->id.id, &now) == PORT_OK) {
        line[0] = 0;
        trace_add(line, "Device: ");
        trace_id(line, t->id.id);
        trace_add(line, " now has ");
        if (now.unbound)
            trace_add(line, "no driver");
        else {
            trace_add(line, now.provider);
            trace_add(line, ", ");
            trace_add(line, now.inf_path);
            trace_add(line, ", service ");
            trace_add(line, now.service);
        }
        w->ui->detail(line);
    }
    SetLastError(error);
    return ok;
}

static int install_chosen(struct work *w, const struct target *t, int from, const char *inf,
                const struct x86_binding *was)
{
    SP_DEVINFO_DATA d;
    SP_DEVINSTALL_PARAMS_A params;
    INF_DRIVER_NODE node;
    HDEVINFO h = open_device(w, t->id.id, &d);
    BOOL old = FALSE;
    int copy = 1, quiet;
    int restart = 0, ok = 0, set = 0, try;
    /* The touch pads' INF names no device, so its model comes from the list
     * of the class, as when it is chosen by hand. */
    DWORD list = t->role == X86_TPAD && from == FROM_OURS ? SPDIT_CLASSDRIVER : SPDIT_COMPATDRIVER;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    real_zero(&params, sizeof(params));
    params.cbSize = sizeof(params);
    if (w->a.inf.get_params(h, &d, &params)) {
        if (w->unattended)
            params.Flags |= FLAG_QUIETINSTALL;
        params.FlagsEx |= FLAGEX_ALLOWEXCLUDED;
        ok = 1;
        if (from != FROM_OTHERS) {
            params.Flags |= FLAG_ENUMSINGLEINF;
            ok = inf_path(w, inf, w->text) && lstrlenA(w->text) < (int)sizeof(params.DriverPath);
            if (ok)
                lstrcpyA(params.DriverPath, w->text);
        }
        set = ok && w->a.inf.set_params(h, &d, &params);
        if (ok && !set)
            note_error(w, "SetupDiSetDeviceInstallParams error", GetLastError());
        ok = set && w->a.inf.build(h, &d, list);
        for (try = 0; set; ++try) {
            ok = !ok ? 0 : choose_node(w, h, &d, list, from, inf, was, &node);
            /* A maker's driver that was chosen by hand: its INF does not name
             * the device, or names it for another model. Without the model
             * that was there the one for the device serves. */
            if (from == FROM_RECORD && ok != 2) {
                w->a.inf.drop(h, &d, list);
                if (!w->a.inf.build(h, &d, SPDIT_CLASSDRIVER) ||
                    choose_node(w, h, &d, SPDIT_CLASSDRIVER, from, inf, was, &node) != 2) {
                    w->a.inf.drop(h, &d, SPDIT_CLASSDRIVER);
                    ok = w->a.inf.build(h, &d, list) && choose_node(w, h, &d, list, from, inf, was, &node);
                } else {
                    list = SPDIT_CLASSDRIVER;
                    ok = 1;
                }
            }
            /* A screen known by its HID collection alone: as the touch pads. */
            if (!ok && from == FROM_OURS && (t->role == X86_TOUCH || t->role == X86_TOUCH7)) {
                w->a.inf.drop(h, &d, list);
                list = SPDIT_CLASSDRIVER;
                ok = w->a.inf.build(h, &d, list) && choose_node(w, h, &d, list, from, inf, was, &node);
            }
            /* Windows writes the compiled copy of an INF through its cache,
             * so a power cut can leave it with its size and wrong content.
             * It is made again once. */
            if (ok || try || !drop_compiled(w, from == FROM_OTHERS ? stock_name(t->role) : inf))
                break;
            w->a.inf.drop(h, &d, list);
            ok = w->a.inf.build(h, &d, list);
        }
        if (!ok)
            note(w, "No driver found in", from == FROM_OTHERS ? "the INF folder" : inf);
        else {
            /* The mouse's stock files are in use and ours is in place. */
            if (t->role == X86_PS2 && !w->a.inf.install &&
                (from == FROM_OURS || same(w->chosen, "msmouse.inf"))) {
                copy = 0;
                params.Flags |= FLAG_NOFILECOPY;
            }
            /* Windows 2000 to XP write over a driver in place, and another
             * device may already name ours. Ours is in place, and nothing
             * else is needed: a touch screen's INF also takes Windows' HID
             * drivers, which are written out once a screen runs ours or the
             * installation is done. */
            if (t->role != X86_PS2 && !w->a.inf.install && from == FROM_OURS &&
                placed(w, t->role) && (!hid_role(t->role) || !hid_missing(w)) && (!touch_role(t->role) ||
                                       w->state == STATE_INSTALLED || screen_runs_ours(w))) {
                copy = 0;
                params.Flags |= FLAG_NOFILECOPY;
            }
            /* XP asks whether the mouse's own driver may replace the
             * keyboard's, which is the same i8042prt. A no would keep ours. */
            quiet = from != FROM_OURS && same(w->chosen, "msmouse.inf");
            if (quiet)
                params.Flags |= FLAG_QUIETINSTALL;
            ok = w->a.inf.set_params(h, &d, &params);
            if (!ok)
                note_error(w, "SetupDiSetDeviceInstallParams error", GetLastError());
            /* 5.1 and 5.2: the flag is not enough there. */
            quiet = quiet && w->a.inf.mode && !w->a.inf.install;
            if (quiet)
                old = w->a.inf.mode(TRUE);
            ok = ok && install_node(w, h, &d, &node, copy, from == FROM_OURS, hid_role(t->role),
                                    touch_role(t->role) ? t->id.id : NULL, &restart);
            if (quiet)
                w->a.inf.mode(old);
        }
        w->a.inf.drop(h, &d, list);
    }
    w->a.inf.destroy(h);
    if (restart)
        w->out->restart = 1;
    return ok;
}

/* Known to Windows but not there now, or not known at all. */
static int gone(struct work *w, const char *id)
{
    struct x86_instance found;
    enum setup_status status = x86_identity(&w->st, id, &found);
    return status == PORT_NO_CHANGE || (status == PORT_OK && found.presence == INF_NONPRESENT);
}

static int remove_device(struct work *w, const char *id)
{
    SP_DEVINFO_DATA d;
    SP_REMOVEDEVICE_PARAMS remove;
    SP_DEVINSTALL_PARAMS_A params;
    HDEVINFO h = open_device(w, id, &d);
    int ok;
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_NO_SUCH_DEVINST;
    real_zero(&remove, sizeof(remove));
    remove.ClassInstallHeader.cbSize = sizeof(remove.ClassInstallHeader);
    remove.ClassInstallHeader.InstallFunction = DIF_REMOVE;
    remove.Scope = DI_REMOVEDEVICE_GLOBAL;
    real_zero(&params, sizeof(params));
    params.cbSize = sizeof(params);
    if (w->unattended && w->a.inf.get_params(h, &d, &params)) {
        params.Flags |= FLAG_QUIETINSTALL;
        w->a.inf.set_params(h, &d, &params);
    }
    ok = w->a.class_params(h, &d, &remove.ClassInstallHeader, sizeof(remove)) &&
         w->a.call(DIF_REMOVE, h, &d);
    if (w->ui->detail)
        trace_device(w, "Device: remove ", id, ok, ok ? 0 : GetLastError());
    real_zero(&params, sizeof(params));
    params.cbSize = sizeof(params);
    if (ok && (!w->a.inf.get_params(h, &d, &params) || (params.Flags & FLAG_RESTART)))
        w->out->restart = 1;
    w->a.inf.destroy(h);
    w->detect |= ok;
    return ok;
}

static int starts(const char *text, const char *with)
{
    char head[SETUP_ROOT];
    unsigned i, n = (unsigned)lstrlenA(with);
    if (n >= sizeof(head) || (unsigned)lstrlenA(text) < n)
        return 0;
    for (i = 0; i < n; ++i)
        head[i] = text[i];
    head[n] = 0;
    return same(head, with);
}

/* What a touch screen consists of, a pointer among it, depends on its
 * driver. Windows keeps the entries it made for the parts, with their
 * drivers, when another driver shows other parts under the same names
 * (record 0002, section 22). So they are removed, present or not, before the
 * driver changes, which leaves no wrong one after a power cut, and once more
 * after it, when Windows finds the parts anew. They carry the screen's own
 * prefix, which keeps those of a second screen out. */
static int remove_parts(struct work *w, const char *id)
{
    char key[SETUP_ROOT], name[SETUP_ROOT], own[SETUP_ROOT], part[SETUP_ROOT];
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    DWORD index;
    unsigned i, from = 0, to = 0;
    int found, ok = 1, ended = 0;
    if (!join(key, sizeof(key), "SYSTEM\\CurrentControlSet\\Enum", id))
        return 0;
    found = read_value(w, key, "ParentIdPrefix", REG_SZ, own, sizeof(own) - 1, NULL);
    if (found < 1 || !own[0])
        return !found;                  /* no parts so far */
    lstrcpyA(own + lstrlenA(own), "&");
    /* USB\VID_x&PID_y\z has HID\VID_x&PID_y&Colnn\own&..., and a single
     * part has no Colnn. */
    for (i = 0; id[i]; ++i)
        if (id[i] == '\\') {
            from = from ? from : i;
            to = i;
        }
    if (to <= from || to - from + sizeof("HID") > sizeof(name))
        return 0;
    lstrcpyA(name, "HID");
    for (i = from; i < to; ++i)
        name[3 + i - from] = id[i];
    name[3 + to - from] = 0;
    if (w->a.wait_installs)
        (void)w->a.wait_installs(30000);
    h = w->a.inf.get_class(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    for (index = 0; index < WALK_LIMIT && !ended; ++index) {
        real_zero(&d, sizeof(d));
        d.cbSize = sizeof(d);
        if (!w->a.inf.enum_device(h, index, &d)) {
            ok &= GetLastError() == ERROR_NO_MORE_ITEMS;
            ended = 1;
            continue;
        }
        real_zero(part, sizeof(part));
        if (!w->a.inf.instance(h, &d, part, sizeof(part), NULL)) {
            ok = 0;
            continue;
        }
        if (starts(part, name) && starts(base_name(part), own) &&
            (part[lstrlenA(name)] == '\\' || starts(part + lstrlenA(name), "&Col")) &&
            !remove_device(w, part)) {
            note(w, "Not removed", part);
            ok = 0;
        }
    }
    w->a.inf.destroy(h);
    return ok;
}

static int renew_parts(struct work *w, const char *id)
{
    DWORD node;
    int ok = remove_parts(w, id);
    /* A screen that is not there shows them when it returns. */
    if (!w->a.locate(&node, (char *)id, 0))
        ok &= !w->a.reenumerate(node, 1);
    return ok;
}

/* --- filters ----------------------------------------------------------- */

/* Filter lists of the record: what the mouse had, and what came beside our
 * filter later. Room for two lists that Setup reads, so merging drops none. */
#define FILTERS (2 * X86_FILTERS)

static int append_token(char list[FILTERS], unsigned *used, const char *token)
{
    unsigned n = (unsigned)lstrlenA(token) + 1;
    if (*used + n + 1 > FILTERS)
        return 0;
    lstrcpyA(list + *used, token);
    *used += n;
    list[*used] = 0;
    return 1;
}

static int set_filters(const struct work *w, const char *id, DWORD property, const char *list,
                       unsigned used)
{
    SP_DEVINFO_DATA d;
    HDEVINFO h = open_device(w, id, &d);
    BYTE one[2];
    DWORD need = 0;
    char line[TRACE_LINE];
    int ok;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    if (w->ui->detail) {
        static BYTE old[FILTERS];
        line[0] = 0;
        trace_add(line, "Filters: ");
        trace_id(line, id);
        trace_add(line, property == SPDRP_UPPERFILTERS ? " UpperFilters was " : " LowerFilters was ");
        need = 0;
        if (w->a.property(h, &d, property, NULL, old, sizeof(old), &need) && need <= sizeof(old))
            trace_value(line, REG_MULTI_SZ, old, need);
        else
            trace_add(line, "absent");
        trace_add(line, ", now ");
        if (used)
            trace_value(line, REG_MULTI_SZ, (const BYTE *)list, used + 1);
        else
            trace_add(line, "absent");
        need = 0;
    }
    /* XP refuses to delete a value that is not there. */
    ok = w->a.set_property(h, &d, property, used ? (const BYTE *)list : NULL, used ? used + 1 : 0) ||
         (!used && !w->a.property(h, &d, property, NULL, one, sizeof(one), &need) &&
          GetLastError() == ERROR_INVALID_DATA);
    if (w->ui->detail) {
        DWORD last = GetLastError();
        traced(w, line, ok, last);
        SetLastError(last);
    }
    w->a.inf.destroy(h);
    return ok;
}

/* Before a driver changes the mouse loses every instance filter, on disk,
 * so that a cut leaves a plain PS/2 mouse: no pad filter without its
 * driver and no two of them together. */
static int plain_mouse(struct work *w, struct target *t)
{
    if (t->role != X86_PS2)
        return 1;
    if (t->readable && !t->now.upper_present && !t->now.lower_present)
        return 1;
    if (!set_filters(w, t->id.id, SPDRP_UPPERFILTERS, NULL, 0) ||
        !set_filters(w, t->id.id, SPDRP_LOWERFILTERS, NULL, 0) || !flush_system(w))
        return 0;
    read_target(w, t);
    return 1;
}

/* Without our driver: our token out, and the recorded ones back in their
 * order when their service exists. Tokens Windows added now stay last. */
static int settle_filter(struct work *w, struct target *t, DWORD property, const char *was)
{
    const char *now = (const char *)(property == SPDRP_UPPERFILTERS ? t->now.upper : t->now.lower);
    unsigned length = property == SPDRP_UPPERFILTERS ? t->now.upper_len : t->now.lower_len;
    char list[FILTERS], path[SETUP_ROOT];
    unsigned used = 0, i;
    int ok = 1;
    real_zero(list, sizeof(list));
    for (; *was && ok; was += lstrlenA(was) + 1)
        if (!same(was, services[t->role]) && !listed(list, was) &&
            (listed(now, was) || (join(path, sizeof(path), SERVICES_KEY, was) &&
                                  key_exists(w, path))))
            ok = append_token(list, &used, was);
    for (i = 0; now[i] && ok; i += (unsigned)lstrlenA(now + i) + 1)
        if (!same(now + i, services[t->role]) && !listed(list, now + i))
            ok = append_token(list, &used, now + i);
    if (!ok)
        return 0;
    if (used ? length == used + 1 : !length) {
        for (i = 0; i < length && now[i] == list[i]; ++i)
            ;
        if (i == length)
            return 1;
    }
    return set_filters(w, t->id.id, property, list, used);
}

/* --- one device in and out --------------------------------------------- */

static int bound_to_ours(const struct work *w, const struct target *t)
{
    if (!t->readable || t->now.unbound || !same(t->now.inf_path, w->pack[t->role].published))
        return 0;
    if (t->role == X86_PS2)
        return same(t->now.service, "i8042prt") && !t->now.lower_present &&
               t->now.upper_len == sizeof("RDCPS2") + 1 && same((char *)t->now.upper, "RDCPS2");
    return same(t->now.service, services[t->role]);
}

/* The recorded earlier driver of a device. Zero when it had none. */
static int earlier(const struct work *w, const char *id, char inf[SETUP_ROOT],
                   struct x86_binding *was)
{
    char path[SETUP_ROOT];
    DWORD unbound = 1;
    real_zero(was, sizeof(*was));
    inf[0] = 0;
    if (!device_key(w, id, 0, path) ||
        read_value(w, path, "Unbound", REG_DWORD, &unbound, sizeof(unbound), NULL) != 1 || unbound ||
        read_value(w, path, "Inf", REG_SZ, inf, SETUP_ROOT, NULL) != 1 ||
        !inf[0]) {                      /* a node with a service and no driver */
        inf[0] = 0;
        return 0;
    }
    read_value(w, path, "Section", REG_SZ, was->section, sizeof(was->section), NULL);
    read_value(w, path, "Provider", REG_SZ, was->provider, sizeof(was->provider), NULL);
    read_value(w, path, "VersionHigh", REG_DWORD, &was->version_high, 4, NULL);
    read_value(w, path, "VersionLow", REG_DWORD, &was->version_low, 4, NULL);
    if (read_value(w, path, "UpperFilters", REG_MULTI_SZ, was->upper, sizeof(was->upper), NULL) != 1)
        real_zero(was->upper, sizeof(was->upper));
    if (read_value(w, path, "LowerFilters", REG_MULTI_SZ, was->lower, sizeof(was->lower), NULL) != 1)
        real_zero(was->lower, sizeof(was->lower));
    return 1;
}

static int parent_role(enum x86_role role)
{
    return x86_packages[role].parent == X86_ROLE_COUNT;
}

#define DEPTH 3
static unsigned depth(enum x86_role role)
{
    unsigned n = 0;
    while (x86_packages[role].parent != X86_ROLE_COUNT) {
        role = x86_packages[role].parent;
        ++n;
    }
    return n;
}

/* The first role of a driver that serves several has its service. */
static int first_of_service(unsigned role)
{
    unsigned i;
    for (i = 0; !same(services[i], services[role]); ++i)
        ;
    return i == role;
}

/* Whether role i is the one of its service that this removal takes it with: the first of the
 * mask that the record holds. A service that only a later role installed is removed too. */
static int removes_service(const struct work *w, unsigned mask, unsigned i)
{
    static char list[DIGEST_LIST];
    unsigned j;
    for (j = 0; j < i; ++j)
        if ((mask & (1U << j)) && same(services[j], services[i]) &&
            record_digests(w, (enum x86_role)j, list, NULL) == 1)
            return 0;
    return 1;
}

/* A function that had no driver has none again. Windows does not ask for
 * one as it would for a function it detects again. A failed request leaves
 * its error in *error, when that is given. */
static int null_driver(struct work *w, const struct target *t, DWORD *error)
{
    SP_DEVINFO_DATA d;
    SP_DEVINSTALL_PARAMS_A params;
    BOOL reboot = FALSE;
    HDEVINFO h = open_device(w, t->id.id, &d);
    int ok;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    if (w->a.inf.install)
        ok = w->a.inf.install(NULL, h, &d, NULL, NULL_DRIVER, &reboot);
    else {
        ok = w->a.select(h, &d, NULL) && w->a.call(DIF_INSTALLDEVICE, h, &d);
        real_zero(&params, sizeof(params));
        params.cbSize = sizeof(params);
        reboot = ok && (!w->a.inf.get_params(h, &d, &params) || (params.Flags & FLAG_RESTART));
    }
    if (!ok) {
        DWORD code = GetLastError();
        if (error)
            *error = code;
        note_error(w, "No driver error", code);
    }
    trace_device(w, "Device: no driver for ", t->id.id, ok, 0);
    w->a.inf.destroy(h);
    w->out->restart |= reboot != FALSE;
    return ok;
}

/* The recorded list, empty when there is none. 0 when it cannot be read. */
static int recorded_filters(const struct work *w, const char *id, int lower, char list[FILTERS])
{
    char path[SETUP_ROOT];
    int found = device_key(w, id, 0, path) ?
                read_value(w, path, lower ? "LowerFilters" : "UpperFilters", REG_MULTI_SZ, list, FILTERS, NULL) : 0;
    if (found != 1)
        real_zero(list, FILTERS);
    return found >= 0;
}

/* The mouse has a filter that is not ours; with news, one that the record does
 * not name. */
static int others_filter(const struct work *w, const struct target *t, int news)
{
    char list[FILTERS];
    const char *now;
    unsigned i, at;
    if (t->role != X86_PS2 || !t->readable)
        return 0;
    for (i = 0; i < 2; ++i) {
        now = (const char *)(i ? t->now.lower : t->now.upper);
        if (!(i ? t->now.lower_present : t->now.upper_present))
            continue;
        real_zero(list, sizeof(list));
        if (news)
            (void)recorded_filters(w, t->id.id, i, list);
        for (at = 0; now[at]; at += (unsigned)lstrlenA(now + at) + 1)
            if (!same(now + at, services[X86_PS2]) && !listed(list, now + at))
                return 1;
    }
    return 0;
}

/* A product put its filter beside ours after the record was written: the
 * filter comes back with the earlier driver. */
static int record_filters(const struct work *w, const struct target *t)
{
    char path[SETUP_ROOT], list[FILTERS];
    const char *now;
    unsigned i, at, used;
    if (!device_key(w, t->id.id, 0, path))
        return 0;
    for (i = 0; i < 2; ++i) {
        now = (const char *)(i ? t->now.lower : t->now.upper);
        if (!(i ? t->now.lower_present : t->now.upper_present))
            continue;
        if (!recorded_filters(w, t->id.id, i, list))
            return 0;
        for (used = 0; list[used]; used += (unsigned)lstrlenA(list + used) + 1)
            ;
        for (at = 0; now[at]; at += (unsigned)lstrlenA(now + at) + 1)
            if (!same(now + at, services[X86_PS2]) && !listed(list, now + at) &&
                !append_token(list, &used, now + at))
                break;              /* one too many must not hold the removal */
        if (used && !write_value(w, path, i ? "LowerFilters" : "UpperFilters", REG_MULTI_SZ, list, used + 1))
            return 0;
    }
    return flush_record(w);
}

/* The earlier driver back, or the best one that is not ours, or none. A
 * removal that was cut after Windows' own driver went in tries the earlier
 * one again; any other driver there now is somebody's later choice. */
static int give_back(struct work *w, struct target *t)
{
    static struct x86_binding was;
    static char upper[FILTERS], lower[FILTERS];
    char inf[SETUP_ROOT], file[SETUP_ROOT];
    int kept = !t->ours || !t->recorded || !others_filter(w, t, 1) || record_filters(w, t);
    int had = earlier(w, t->id.id, inf, &was), done = 0, back;
    int maker = had && !stock_inf(inf) && !find_owned(w, inf);
    int renew = touch_role(t->role) && (t->ours || !t->readable || w->state == STATE_REMOVING);
    /* Counted for our filter alone. */
    if (!t->ours && t->role == X86_PS2 && t->readable && listed((char *)t->now.upper, "RDCPS2") &&
        gone(w, t->id.id))
        return remove_device(w, t->id.id);
    if (!kept)
        return 0;
    if (t->ours || !t->readable ||
        (w->state != STATE_INSTALLED && maker && stock_inf(t->now.inf_path))) {
        if (gone(w, t->id.id)) {
            if (renew && !remove_parts(w, t->id.id))
                return 0;
            /* Windows installs it again when it returns. */
            return !t->ours || remove_device(w, t->id.id);
        }
        if (!plain_mouse(w, t))
            return 0;
        if (had && !find_owned(w, inf) && inf_path(w, inf, file) &&
            GetFileAttributesA(file) != (DWORD)-1) {
            note(w, "Earlier driver", inf);
            done = install_from(w, t, FROM_RECORD, inf, &was);
        }
        if (!done) {
            if (maker)
                report(w, "The earlier driver could not be installed again. Install it from its maker", inf);
            note(w, "Driver chosen by Windows", t->id.id);
            done = install_from(w, t, FROM_OTHERS, NULL, NULL);
        }
        /* Another installation's bus driver goes on showing its device. */
        if (!done && !had && (parent_role(t->role) || t->nothing || (w->others && t->role == X86_HIDI)) &&
            null_driver(w, t, NULL)) {
            read_target(w, t);
            done = t->readable && !t->ours && (t->now.unbound || !t->now.service[0]);
        }
        if (!done && !had && w->others && t->role == X86_HIDI)
            return 0;                   /* it would be found anew */
        if (!done) {
            /* Windows asks about a function once more; a pointer stays as it
             * is, a mouse as a plain one. */
            if (!stock_name(t->role)) {
                done = remove_device(w, t->id.id);
                t->leaving = done && !parent_role(t->role);
                return done;
            }
            report(w, "Windows has no driver of its own for", t->id.id);
            return 0;
        }
        read_target(w, t);
    }
    if (!t->readable || t->ours)
        return 0;
    if (renew && !renew_parts(w, t->id.id)) {
        note(w, "Not all parts of the device were found again", t->id.id);
        return 0;
    }
    /* Its own filters belong to the earlier driver only. */
    back = had && same_driver(&t->now, inf, &was);
    (void)recorded_filters(w, t->id.id, 0, upper);
    (void)recorded_filters(w, t->id.id, 1, lower);
    return settle_filter(w, t, SPDRP_UPPERFILTERS, back ? upper : "") &&
           settle_filter(w, t, SPDRP_LOWERFILTERS, back ? lower : "");
}

/* Windows could not load or start the driver: problem 10, 31, 37 or 39. A
 * touch pad or screen would be left without a pointer, and a game pad comes
 * back to what Windows has for it. */
static int start_failed(struct work *w, const struct target *t)
{
    static struct x86_instance now;
    unsigned long p;
    if (!hid_role(t->role) || x86_identity(&w->st, t->id.id, &now) != PORT_OK)
        return 0;
    p = now.cm_problem;
    if (p != 10 && p != 31 && p != 37 && p != 39 && p != 52)
        return 0;
    note(w, "The driver did not start", t->id.id);
    return 1;
}

static int take(struct work *w, struct target *t)
{
    int given = 0;
    if (!bound_to_ours(w, t)) {
        note(w, "Installing the driver for", t->id.id);
        if (!plain_mouse(w, t))
            note(w, "The present filters could not be taken out", t->id.id);
        else if (!install_from(w, t, FROM_OURS, w->pack[t->role].published, NULL))
            note(w, "Windows did not install the driver", t->id.id);
        else
            given = 1;
        read_target(w, t);
        t->had_ours = given || t->ours || !t->readable;
    }
    if (bound_to_ours(w, t) && !start_failed(w, t)) {
        w->bound |= given;
        return 1;
    }
    /* Not as intended: the device goes back at once. */
    if (!give_back(w, t))
        w->unsettled = 1;
    return 0;
}

/* --- services ---------------------------------------------------------- */

/* The installed image is the one beside Setup. */
static int placed(const struct work *w, enum x86_role role)
{
    char path[SETUP_ROOT], want[DIGEST], have[DIGEST];
    return package_sys(w, role, path) && file_digest(path, want) &&
           driver_path(w, x86_packages[role].sys, path) && file_digest(path, have) &&
           same(want, have);
}

/* The image and its demand-start service come before the filter value that
 * names them. The INF completes the service entry at the bind. */
static int place_driver(struct work *w, enum x86_role role, int *later)
{
    const struct x86_package *p = &x86_packages[role];
    char from[SETUP_ROOT], to[SETUP_ROOT], image[SETUP_ROOT], key[SETUP_ROOT], old[SETUP_ROOT];
    SC_HANDLE manager, service;
    DWORD error = 0;
    if (!package_sys(w, role, from) || !driver_path(w, p->sys, to) || !place_file(w, from, to, 0, later))
        return 0;
    if (!join(image, sizeof(image), "System32\\drivers", p->sys))
        return 0;
    manager = w->a.manager(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!manager)
        return 0;
    service = w->a.create_service(manager, services[role], services[role], SERVICE_QUERY_CONFIG,
                                  SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                  image, NULL, NULL, NULL, NULL, NULL);
    if (!service)
        error = GetLastError();
    else
        w->a.close_service(service);
    w->a.close_service(manager);
    if (error == ERROR_SERVICE_EXISTS)
        trace(w, "Service: ", services[role], " is there already");
    else
        trace_result(w, "Service: create ", services[role], !error, error);
    if (error && error != ERROR_SERVICE_EXISTS) {
        note_error(w, "CreateService error", error);
        return 0;
    }
    /* Settings kept by an earlier removal; the INF only adds missing ones. */
    if (!join(old, sizeof(old), RETAINED_KEY, services[role]) ||
        !join(key, sizeof(key), SERVICES_KEY, services[role]) ||
        !join(image, sizeof(image), key, "Parameters"))
        return 0;
    return (key_exists(w, image) || copy_values(w, old, image)) && flush_system(w);
}

static int driver_there(const struct work *w, enum x86_role role)
{
    char path[SETUP_ROOT];
    return driver_path(w, x86_packages[role].sys, path) && GetFileAttributesA(path) != (DWORD)-1;
}

static int remove_driver(struct work *w, enum x86_role role)
{
    char path[SETUP_ROOT], key[SETUP_ROOT], values[SETUP_ROOT], kept[SETUP_ROOT];
    SC_HANDLE manager, service;
    DWORD error = 0;
    if (!join(key, sizeof(key), SERVICES_KEY, services[role]) ||
        !join(values, sizeof(values), key, "Parameters") ||
        !join(kept, sizeof(kept), RETAINED_KEY, services[role]) ||
        !driver_path(w, x86_packages[role].sys, path))
        return 0;
    if (w->args->request.purge ? !delete_tree(w, kept) : !copy_values(w, values, kept))
        return 0;
    manager = w->a.manager(NULL, NULL, SC_MANAGER_CONNECT);
    if (!manager)
        return 0;
    service = w->a.open_service(manager, services[role], DELETE);
    if (!service)
        error = GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST ? 0 : GetLastError();
    else {
        if (!w->a.delete_service(service) && GetLastError() != ERROR_SERVICE_MARKED_FOR_DELETE)
            error = GetLastError();
        w->a.close_service(service);
    }
    w->a.close_service(manager);
    trace_result(w, "Service: delete ", services[role], !error, error);
    if (error) {
        note_error(w, "DeleteService error", error);
        return 0;
    }
    return remove_file(w, path);
}

/* --- withdrawal --------------------------------------------------------- */

/* No device may name the INF any more; Windows refuses that case itself
 * only on Vista and later. */
static int withdraw_inf(struct work *w, const char *name);

static int withdraw(struct work *w, const char *name)
{
    int ok = withdraw_inf(w, name);
    trace_result(w, "INF: withdraw ", name, ok, 0);
    return ok;
}

static int withdraw_inf(struct work *w, const char *name)
{
    char inf[SETUP_ROOT], pnf[SETUP_ROOT];
    BOOL ok;
    int blank;
    if (!inf_path(w, name, inf))
        return 0;
    if (w->a.inf.uninstall) {
        blank = blank_file(inf);
        /* Windows Vista and later refuse while a leaving device is in use. */
        ok = w->a.inf.uninstall(name, is_leaving(w, NULL, name) ? FORCE_DELETE : 0, NULL);
        if (!ok)
            note_error(w, "SetupUninstallOEMInf error", GetLastError());
        /* Windows can refuse a damaged one. Its driver store has a copy
         * from Windows Vista on, so only its own call takes that back. */
        if (!ok && blank && w->r->os_major > 5)
            ok = w->a.inf.uninstall(name, FORCE_DELETE, NULL);
        if (ok || !blank || w->r->os_major > 5)
            return ok && GetFileAttributesA(inf) == (DWORD)-1;
    }
    /* Windows 2000 has no call for it. The compiled copy goes first, and
     * the catalog stays: only its own database may delete it. An INF that
     * is still there keeps its driver, so nothing is left to the next
     * start here. */
    pnf_path(inf, pnf);
    return delete_now(pnf) && delete_now(inf);
}

/* --- gathering ---------------------------------------------------------- */

static int applies(const struct work *w, enum x86_role role)
{
    unsigned os = (unsigned)(w->r->os_major * 256 + w->r->os_minor);
    return (w->qualified & (1U << role)) && os >= x86_packages[role].os_low &&
           os <= x86_packages[role].os_high;
}

/* A role this Windows has a driver for that no guest reading has passed. */
static int held_back(const struct work *w, enum x86_role role)
{
    unsigned os = (unsigned)(w->r->os_major * 256 + w->r->os_minor);
    return !(w->qualified & (1U << role)) && os >= x86_packages[role].os_low &&
           os <= x86_packages[role].os_high;
}

/* A device that was found and gets no driver is never passed over
 * in silence. */
#define PAD_HELD "Not possible now: Driver for USB game pads. This release does not install it"
#define KEY_HELD "Not possible now: Driver for I2C keyboards. This release does not install it"

static void report_held_pads(struct work *w)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    unsigned i, count;
    enum x86_role role = held_back(w, X86_PAD2) ? X86_PAD2 : X86_PADX;
    char path[SETUP_ROOT];
    /* A kit without the driver offers nothing to hold back. */
    if (!held_back(w, role) || !package_path(w, x86_packages[role].inf, path) ||
        GetFileAttributesA(path) == (DWORD)-1)
        return;
    if (x86_select_pads(&w->st, role, w->r->package_dir, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    for (i = 0; i < count; ++i)
        report(w, PAD_HELD, found[i].id);
}

/* Digests of the INFs beside Setup. A removal needs none of them. */
static void read_package(struct work *w)
{
    char path[SETUP_ROOT];
    unsigned i;
    for (i = 0; i < X86_ROLE_COUNT; ++i) {
        real_zero(&w->pack[i], sizeof(w->pack[i]));
        if (applies(w, (enum x86_role)i) && package_path(w, x86_packages[i].inf, path))
            (void)file_digest(path, w->pack[i].digest);
    }
}

/* Role i's device is made by one of role: the ELAN node's keyboard and pointer are
 * the same ids as a HID node's. */
static int child_of(unsigned i, enum x86_role role)
{
    return x86_packages[i].parent == role || (role == X86_UELAN && x86_packages[i].parent == X86_HIDI);
}

/* The ELAN node is taken only when the user asked. */
static int elan_off(const struct work *w, unsigned i)
{
    return i == X86_UELAN && !w->elan;
}

/* The role and those of the devices its driver makes, and theirs. */
static unsigned with_children(const struct work *w, enum x86_role role)
{
    unsigned i, mask = 1U << role;
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (i != (unsigned)role && applies(w, (enum x86_role)i) && !elan_off(w, i) && child_of(i, role))
            mask |= with_children(w, (enum x86_role)i);
    return mask;
}

/* The first INF that this folder lacks of those that the role's device, the
 * one that made it and their devices need, or NULL. */
static const char *missing_inf(const struct work *w, enum x86_role role)
{
    unsigned i, mask;
    while (x86_packages[role].parent != X86_ROLE_COUNT)
        role = x86_packages[role].parent;
    mask = with_children(w, role);
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & (1U << i)) && !w->pack[i].digest[0])
            return x86_packages[i].inf;
    return NULL;
}

/* The mouse's IDs name a pad that RDCSMB drives. It leaves others alone,
 * so its packages would only add questions and a mouse without a pad. */
static int smbus_pad(const struct x86_instance *mouse)
{
    static const char *const pads[] = { PAD_NAMES };
    const char *id = mouse->hardware, *name, *at;
    unsigned i;
    for (; *id; id += lstrlenA(id) + 1) {
        for (name = at = id; *at; ++at)
            if (*at == '\\' || *at == '*')
                name = at + 1;
        for (i = 0; i < sizeof(pads) / sizeof(pads[0]); ++i)
            if (same(name, pads[i]))
                return 1;
    }
    return 0;
}

/* A recorded controller had no driver, so one with another service got it
 * from somebody else since. */
static int in_use(const struct target *t)
{
    if (t->ours)
        return 0;
    if (!t->readable)
        return !t->recorded;
    return !t->now.unbound && t->now.service[0];
}

/* The I2C controllers that no other driver runs. Windows lists the devices
 * that ACPI names on a controller only once the controller has a driver
 * (read on XP SP3), so each is tried, and given back when it shows none. */
static void select_buses(struct work *w)
{
    static struct x86_instance found[FOUND];
    static struct x86_binding now;
    struct target *t;
    unsigned i, count;
    if (!w->pack[X86_I2C].digest[0])
        return;
    if (x86_list_models(&w->st, X86_I2C, w->r->package_dir, found, FOUND, &count) != PORT_OK) {
        report(w, "The I2C controllers could not be read", NULL);
        return;
    }
    for (i = 0; i < count; ++i) {
        /* A bus driver that somebody else installed is never replaced. */
        if (w->others && (x86_binding_read(&w->st, found[i].id, &now) != PORT_OK ||
                          !same(now.service, services[X86_I2C]))) {
            note(w, "Another I2C bus driver is installed. It does not run for", found[i].id);
            continue;
        }
        t = add_target(w, found[i].id, X86_I2C);
        if (t)
            t->id = found[i];
    }
}

/* Every device that the role's INF names. */
static void select_listed(struct work *w, enum x86_role role)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    struct target *t;
    unsigned i, count;
    /* Without its package in this folder the driver is not offered. */
    if (!w->pack[role].digest[0])
        return;
    if (x86_select_pads(&w->st, role, w->r->package_dir, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    for (i = 0; i < count; ++i) {
        t = add_target(w, found[i].id, role);
        if (t)
            t->id = found[i];
    }
}

/* Every USB touch pad, by what it reports: no list of models exists
 * (record 0034, section 4). */
static void select_touchpads(struct work *w)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    struct target *t;
    unsigned i, count;
    if (!w->pack[X86_TPAD].digest[0])
        return;
    if (x86_select_hid(&w->st, X86_TPAD, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    for (i = 0; i < count; ++i) {
        /* A listed touch screen with a touch pad stays with its driver, and an untried
         * id is taken by its own row alone. */
        if (rdc_untried_id(found[i].id) || rdc_apple_id(found[i].id))
            continue;
        t = add_target(w, found[i].id, X86_TPAD);
        if (t)
            t->id = found[i];
    }
}

/* Windows 7 serves touch screens and pens itself, and so do Windows XP and
 * Vista where they have Tablet PC input. */
static int windows_serves(const struct work *w)
{
    int (WINAPI *metric)(int);
    if (w->r->os_major * 256 + w->r->os_minor >= 0x601)
        return 1;
    if (inf_setup_tablet >= 0)
        return inf_setup_tablet;
    metric = (int (WINAPI *)(int))real_resolve("user32.dll", "GetSystemMetrics", OS_OTHER);
    return metric && metric(86 /* SM_TABLETPC */);
}

/* Every other USB touch screen or pen, by what it reports (record 0002,
 * section 25). One that Windows itself serves, or its maker's driver, keeps
 * its driver; only the user's own choice takes the first kind. */
static void select_screens(struct work *w, enum x86_role role)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    static struct x86_binding now;
    struct target *t;
    unsigned i, k, count;
    int maker;
    w->lefts = w->windows = 0;
    if (!w->pack[role].digest[0] || w->args->usb < 0)
        return;
    if (x86_select_hid(&w->st, role, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    for (i = 0; i < count; ++i) {
        for (k = 0; k < w->targets && !same(w->target[k].id.id, found[i].id); ++k)
            ;
        /* An untried id is taken through its own row alone, whatever its parts show. */
        if (k < w->targets || rdc_untried_id(found[i].id) || rdc_apple_id(found[i].id))
            continue;
        maker = x86_binding_read(&w->st, found[i].id, &now) != PORT_OK ||
                (!now.unbound && !stock_inf(now.inf_path));
        if (maker || (windows_serves(w) && !w->screens)) {
            lstrcpyA(w->left[w->lefts].id, found[i].id);
            w->left[w->lefts++].maker = maker;
        }
        w->windows += !maker && windows_serves(w);
        if (maker || (windows_serves(w) && !w->screens))
            continue;
        t = add_target(w, found[i].id, role);
        if (t)
            t->id = found[i];
    }
}

/* A recorded touch screen or pad that runs on another driver again, because the user
 * or a removal gave it back: the selectors decide about it as about a new one,
 * after an installation that was cut too. */
static void drop_returned(struct work *w)
{
    struct target *t;
    unsigned i;
    for (i = 0; i < w->targets;) {
        t = &w->target[i];
        if (touch_role(t->role)) {
            read_target(w, t);
            if (t->readable && !t->ours && !t->now.unbound) {
                w->target[i] = w->target[--w->targets];
                continue;
            }
        }
        ++i;
    }
}

/* The instances left out, kept in the record so that a later run leaves them
 * out too. The value name is the instance. */
#define LEFT_KEY RECORD_KEY "\\Left"

static int picked_at(const struct work *w, const char *id)
{
    unsigned i;
    for (i = 0; i < w->picks; ++i)
        if (same(w->picked[i], id))
            return (int)i;
    return -1;
}

/* A box of the window ticked or cleared. */
static void pick(struct work *w, const char *id, int in)
{
    int at = picked_at(w, id);
    if (!in && at >= 0) {
        if ((unsigned)at != --w->picks)
            lstrcpyA(w->picked[at], w->picked[w->picks]);
    } else if (in && at < 0 && w->picks < SETUP_DEVICE_ROWS &&
             (unsigned)lstrlenA(id) < SETUP_DEVICE_ID)
        lstrcpyA(w->picked[w->picks++], id);
}

static int left_at(const struct work *w, const char *id)
{
    unsigned i;
    for (i = 0; i < w->left_outs; ++i)
        if (same(w->left_out[i], id))
            return (int)i;
    return -1;
}

static void leave(struct work *w, const char *id, int out)
{
    int at = left_at(w, id);
    if (!out && at >= 0) {
        if ((unsigned)at != --w->left_outs)
            lstrcpyA(w->left_out[at], w->left_out[w->left_outs]);
    } else if (out && at < 0 && w->left_outs < LEFT_ROWS &&
             (unsigned)lstrlenA(id) < SETUP_DEVICE_ID)
        lstrcpyA(w->left_out[w->left_outs++], id);
}

static void load_left(struct work *w)
{
    char name[SETUP_DEVICE_ID];
    DWORD index, type, length;
    HKEY key;
    if (w->a.open(HKEY_LOCAL_MACHINE, LEFT_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    for (index = 0; index < LEFT_ROWS; ++index) {
        length = sizeof(name);
        if (w->a.enum_value(key, index, name, &length, NULL, &type, NULL, NULL) != ERROR_SUCCESS)
            break;
        leave(w, name, 1);
    }
    w->a.close(key);
}

/* With the record: what is left out now, and only that. A run that is cut
 * here has lost none of them. */
static int save_left(struct work *w)
{
    char name[SETUP_DEVICE_ID];
    DWORD mark = 1, index = 0, type, length;
    unsigned i;
    HKEY key;
    LONG error;
    for (i = 0; i < w->left_outs; ++i)
        if (!write_value(w, LEFT_KEY, w->left_out[i], REG_DWORD, &mark, sizeof(mark)))
            return 0;
    if (!key_exists(w, LEFT_KEY))
        return 1;
    if (!w->left_outs)
        return delete_tree(w, LEFT_KEY);
    for (;;) {
        if (w->a.open(HKEY_LOCAL_MACHINE, LEFT_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
            return 0;
        length = sizeof(name);
        error = w->a.enum_value(key, index, name, &length, NULL, &type, NULL, NULL);
        w->a.close(key);
        if (error != ERROR_SUCCESS)
            return error == ERROR_NO_MORE_ITEMS;
        if (left_at(w, name) >= 0)
            ++index;
        else if (!delete_value(w, LEFT_KEY, name))
            return 0;
    }
}

static struct setup_device_row *add_row(struct work *w, enum setup_device_kind kind)
{
    struct setup_device_row *row;
    if (w->rows.count == SETUP_DEVICE_ROWS)
        return NULL;
    row = &w->rows.row[w->rows.count++];
    real_zero(row, sizeof(*row));
    row->kind = kind;
    lstrcpyA(row->name, kind_names[kind]);
    return row;
}

/* A text of the registry cut to the room of a row's field. */
static void row_text(char *to, const char *from, unsigned size)
{
    unsigned n;
    for (n = 0; n + 1 < size && from[n]; ++n)
        to[n] = from[n];
    to[n] = 0;
}

/* Windows' own name of the device, where it has one, and its first ID. */
static void row_about(struct work *w, struct setup_device_row *row, const char *id)
{
    static struct x86_instance seen;
    static char name[512];
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    DWORD type, length;
    row_text(row->instance, id, sizeof(row->instance));
    h = open_device(w, id, &d);
    if (h != INVALID_HANDLE_VALUE) {
        real_zero(name, sizeof(name));
        if (w->a.property(h, &d, SPDRP_DEVICEDESC, &type, (PBYTE)name, sizeof(name) - 1, &length) &&
            name[0])
            row_text(row->name, name, sizeof(row->name));
        w->a.inf.destroy(h);
    }
    if (x86_identity(&w->st, id, &seen) == PORT_OK && seen.hardware_len)
        row_text(row->hardware_id, seen.hardware, sizeof(row->hardware_id));
}

/* A found device's row; "why" says why it cannot be changed. */
static void device_row(struct work *w, const struct target *t, int selected, const char *why)
{
    struct setup_device_row *row = add_row(w, role_kind[t->role]);
    if (!row)
        return;
    row->found = 1;
    row->selected = selected;
    row->can_leave = !why;
    if (why)
        row_text(row->reason, why, sizeof(row->reason));
    row_about(w, row, t->id.id);
    if (t->ours)
        lstrcpyA(row->provider, "RDC WinHID");
    if (t->readable && !t->now.unbound) {
        if (!t->ours)
            row_text(row->provider, t->now.provider, sizeof(row->provider));
        row_text(row->driver, t->now.inf_path, sizeof(row->driver));
    }
}

/* The kinds this Setup serves and did not find. */
static void missing_rows(struct work *w)
{
    static const enum x86_role roles[] = { X86_PS2, X86_SMB, X86_I2C, X86_PAD2, X86_TPAD, X86_TOUCH };
    static const enum x86_role other[] = { X86_PS2, X86_SMB, X86_HIDI, X86_PADX, X86_TPAD, X86_TOUCH7 };
    unsigned i, k;
    enum setup_device_kind kind;
    for (i = 0; i < sizeof(roles) / sizeof(roles[0]); ++i) {
        if (!applies(w, roles[i]) && !applies(w, other[i]))
            continue;
        kind = role_kind[roles[i]];
        for (k = 0; k < w->rows.count && w->rows.row[k].kind != kind; ++k)
            ;
        if (k == w->rows.count)
            (void)add_row(w, kind);
    }
}

/* The untried ids (record 0030): looked for always, so that a row can say whether one is there,
 * and taken only when the user asked or the record already holds one. */
static void select_untried(struct work *w)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    enum x86_role role = applies(w, X86_UTOUCH) ? X86_UTOUCH : X86_UTOUCH7;
    unsigned i, count;
    w->untried_found = w->untried_recorded = 0;
    for (i = 0; i < w->targets; ++i)
        w->untried_recorded |= w->target[i].role == X86_UTOUCH || w->target[i].role == X86_UTOUCH7;
    if (!applies(w, role) || !w->pack[role].digest[0])
        return;
    if (x86_select_pads(&w->st, role, w->r->package_dir, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    w->untried_found = count != 0;
    if (w->untried || w->untried_recorded)
        select_listed(w, role);
}

/* The untried Apple trackpads (record 0032), as the untried ids above. */
static void select_apple(struct work *w)
{
    static struct x86_instance found[X86_PAD_LIMIT];
    unsigned i, count;
    w->apple_found = w->apple_recorded = 0;
    for (i = 0; i < w->targets; ++i)
        w->apple_recorded |= w->target[i].role == X86_UAPPLE;
    if (!w->pack[X86_UAPPLE].digest[0])
        return;
    if (x86_select_pads(&w->st, X86_UAPPLE, w->r->package_dir, found, X86_PAD_LIMIT, &count) != PORT_OK) {
        report(w, "The USB devices could not be read", NULL);
        return;
    }
    w->apple_found = count != 0;
    if (w->apple || w->apple_recorded)
        select_listed(w, X86_UAPPLE);
}

static int window_there(const struct work *w);
static const char *child_id(enum x86_role role);

/* A screen /USB names; a touch pad is not one. */
static int named(const struct work *w, const struct target *t)
{
    return (t->role == X86_TOUCH || t->role == X86_TOUCH7) && w->args->usb > 0;
}

/* With the window, a device that is not installed is taken only when the user
 * ticked it, its group of untried devices or a switch that names it. A group
 * of which one is installed has its row locked: another one that appears is
 * ticked by its own row. */
static int ticked(const struct work *w, const struct target *t)
{
    return !window_there(w) || picked_at(w, t->id.id) >= 0 ||
           ((t->role == X86_UTOUCH || t->role == X86_UTOUCH7) && w->untried) ||
           (t->role == X86_UAPPLE && w->apple) ||
           named(w, t);
}

/* The record holds a device of this controller, whose bus another
 * installation runs: it was chosen on an earlier run. */
static int bus_chosen(struct work *w, const struct target *t)
{
    static struct x86_instance found[FOUND];
    char path[SETUP_ROOT];
    unsigned i, k, count;
    for (i = 0; i < X86_ROLE_COUNT; ++i) {
        if (!child_of(i, X86_I2C) || !applies(w, (enum x86_role)i) ||
            x86_list(&w->st, child_id((enum x86_role)i), t->id.id, found, FOUND, &count) != PORT_OK)
            continue;
        for (k = 0; k < count; ++k)
            if (device_key(w, found[k].id, 0, path))
                return 1;
    }
    return 0;
}

/* The devices an install takes: what the selectors find, and those of an
 * interrupted run that the selectors no longer recognise. */
static void select_devices(struct work *w)
{
    struct x86_instance found;
    struct target *t;
    const char *inf;
    unsigned i;
    int chosen;
    real_zero(&found, sizeof(found));
    add_recorded(w);
    /* A recorded device that is not there now waits for its return. */
    for (i = 0; i < w->targets;)
        if (gone(w, w->target[i].id.id))
            w->target[i] = w->target[--w->targets];
        else
            ++i;
    if (applies(w, X86_PS2) && x86_select(&w->st, X86_PS2, NULL, &found) == PORT_OK &&
        (t = add_target(w, found.id, X86_PS2)) != NULL)
        t->id = found;
    if (applies(w, X86_SMB) && smbus_pad(&found) &&
        x86_select(&w->st, X86_SMB, NULL, &found) == PORT_OK &&
        (t = add_target(w, found.id, X86_SMB)) != NULL)
        t->id = found;
    if (applies(w, X86_I2C))
        select_buses(w);
    drop_returned(w);
    /* After it, as the listed ids below: it would drop a device taken from Windows' HID driver. */
    if (applies(w, X86_UTOUCH) || applies(w, X86_UTOUCH7))
        select_untried(w);
    if (applies(w, X86_UAPPLE))
        select_apple(w);
    if (applies(w, X86_PAD2) || applies(w, X86_PADX))
        select_listed(w, applies(w, X86_PAD2) ? X86_PAD2 : X86_PADX);
    if (applies(w, X86_TPAD))
        select_touchpads(w);
    if (applies(w, X86_TOUCH) || applies(w, X86_TOUCH7))
        select_screens(w, applies(w, X86_TOUCH) ? X86_TOUCH : X86_TOUCH7);
    report_held_pads(w);
    w->rows.count = 0;
    for (i = 0; i < w->targets;) {
        t = &w->target[i];
        read_target(w, t);
        /* The bus driver of another installation is used and not claimed. */
        t->shared = t->role == X86_I2C && in_use(t) && same(t->now.service, services[X86_I2C]);
        /* A controller another driver works with stays with it. */
        if (!t->shared && (t->role == X86_SMB || t->role == X86_I2C) && in_use(t)) {
            note(w, "Another driver uses the controller", w->target[i].id.id);
            device_row(w, t, 0, "Another driver uses it.");
            w->target[i] = w->target[--w->targets];
            continue;
        }
        /* Without all its packages in this folder a device stays as it is,
         * and the others are installed. */
        inf = missing_inf(w, t->role);
        if (inf) {
            if (w->missing != inf)
                report(w, "The driver package cannot be used", inf);
            w->missing = inf;
            device_row(w, t, 0, "The driver package cannot be used.");
            w->target[i] = w->target[--w->targets];
            continue;
        }
        /* One that runs ours, or did, is not left out here: the removal
         * gives it back. */
        /* The window opens with a named device ticked, left out before or not. */
        if (window_there(w) && !w->answered && named(w, t))
            leave(w, t->id.id, 0);
        /* Another installation's bus is not recorded: its devices say that it
         * was chosen. */
        chosen = t->shared && bus_chosen(w, t);
        /* A run that did not see them has left it out by itself. */
        if (chosen)
            leave(w, t->id.id, 0);
        if (!t->ours && (t->shared || !t->recorded) && (left_at(w, t->id.id) >= 0 ||
            !(ticked(w, t) || chosen))) {
            /* Kept with the record, so that an unattended run leaves it too. */
            leave(w, t->id.id, 1);
            device_row(w, t, 0, NULL);
            w->target[i] = w->target[--w->targets];
            continue;
        }
        /* The bus another installation runs is ticked like a device: its
         * children get drivers. Once installed it cannot be changed. */
        device_row(w, t, 1, t->shared ? (chosen ? "" : NULL) :
                   t->ours || t->recorded ?
                   "Installed already. Removing RDC WinHID gives it back." : NULL);
        w->wanted |= with_children(w, t->role) & ~(t->shared ? 1U << X86_I2C : 0U);
        ++i;
    }
    for (i = 0; i < w->lefts; ++i) {
        static struct x86_binding now;
        struct setup_device_row *row = add_row(w, DEVICE_USB_SCREEN);
        if (!row)
            break;
        row->found = 1;
        row_about(w, row, w->left[i].id);
        if (x86_binding_read(&w->st, w->left[i].id, &now) == PORT_OK && !now.unbound) {
            row_text(row->provider, now.provider, sizeof(row->provider));
            row_text(row->driver, now.inf_path, sizeof(row->driver));
        }
        /* The screens box does not take a maker's screen. */
        if (w->left[i].maker)
            row_text(row->reason, "Another driver uses it.", sizeof(row->reason));
        else {
            row->can_leave = row->windows_screen = 1;
            /* As the devices above, until the user ticks it. */
            if (window_there(w))
                leave(w, w->left[i].id, 1);
        }
    }
    missing_rows(w);
}

/* Another product's INF or filter drives the mouse or the touch screen now.
 * The user agreed already when this installation was interrupted and the
 * recorded driver, or Windows' own, is back. After a completed one the
 * other product came later. It can also have put its filter beside ours. */
static int foreign(const struct work *w, const struct target *t)
{
    int stock = stock_inf(t->now.inf_path);
    if ((t->role != X86_PS2 && !touch_role(t->role)) || !t->readable || t->now.unbound)
        return 0;
    if (t->ours)
        return others_filter(w, t, w->state == STATE_INSTALLING);
    if (t->recorded && w->state == STATE_INSTALLING && !t->changed)
        return 0;
    return !stock || others_filter(w, t, 0);
}

/* A device runs on a later version of our driver than the package holds. */
static int newer_installed(struct work *w)
{
    const struct target *t;
    unsigned long high, low;
    unsigned i;
    for (i = 0; i < w->targets; ++i) {
        t = &w->target[i];
        if (!t->ours || !t->readable || !find_owned(w, t->now.inf_path))
            continue;
        if (!x86_package_version(&w->st, &x86_packages[t->role], w->r->package_dir, &high, &low))
            continue;               /* the trust check refuses such a package */
        if (t->now.version_high > high ||
            (t->now.version_high == high && t->now.version_low > low))
            return 1;
    }
    return 0;
}

/* Vista and 7 x64 load a driver that Microsoft did not sign only in Test
 * Mode, which Windows names in its start options; Vista writes each with a
 * slash before it. */
static int loads_ours(const struct work *w)
{
    char options[1024], word[12];
    unsigned i, k;
    if (w->r->arch != ARCH_AMD64 || w->r->os_major < 6)
        return 1;
    if (read_value(w, "SYSTEM\\CurrentControlSet\\Control", "SystemStartOptions", REG_SZ, options,
                   sizeof(options), NULL) != 1)
        return 0;
    for (i = 0; options[i]; ++i) {
        for (k = 0; k < sizeof(word) - 1 && options[i + k]; ++k)
            word[k] = options[i + k];
        word[k] = 0;
        if ((!i || options[i - 1] == ' ' ||
             (options[i - 1] == '/' && (i == 1 || options[i - 2] == ' '))) &&
            same(word, "TESTSIGNING") &&
            (!options[i + k] || options[i + k] == ' '))
            return 1;
    }
    return 0;
}

/* The package is whole, but Windows does not trust its signer. */
static int untrusted(const struct work *w, const struct x86_package *p)
{
    struct inf_catalog catalog;
    struct inf_admission admission;
    return x86_evidence(&w->st, p, w->r->package_dir, &catalog, &admission) &&
           catalog.exact_sha1_members && !catalog.signature_accepted;
}

static int old_platform_input(const struct work *w)
{
    static const char *const old[] = { "platnt", "platps2", "platsmb", "plathidi" };
    char path[SETUP_ROOT];
    unsigned i;
    for (i = 0; i < sizeof(old) / sizeof(old[0]); ++i)
        if (join(path, sizeof(path), SERVICES_KEY, old[i]) && key_exists(w, path))
            return 1;
    return 0;
}

/* The roles whose devices are found through their INF. */
#define SEARCHED_BY_INF ((1U << X86_I2C) | (1U << X86_PAD2) | (1U << X86_PADX) | \
    (1U << X86_TOUCH) | (1U << X86_TOUCH7) | (1U << X86_TPAD))

/* --- operations --------------------------------------------------------- */

/* Each device row as found: ids, the driver now, the problem code, and
 * whether it can be offered. */
static void trace_found(struct work *w)
{
    static struct x86_instance seen;
    char line[TRACE_LINE];
    unsigned i;
    DWORD error;
    if (!w->ui->detail)
        return;
    error = GetLastError();
    for (i = 0; i < w->rows.count; ++i) {
        const struct setup_device_row *row = &w->rows.row[i];
        line[0] = 0;
        trace_add(line, "Found: ");
        trace_add(line, row->name);
        if (!row->found) {
            trace_add(line, ": not found");
            w->ui->detail(line);
            continue;
        }
        trace_add(line, "; ");
        trace_id(line, row->instance);
        trace_add(line, "; ");
        trace_add(line, row->hardware_id);
        trace_add(line, "; driver ");
        if (row->provider[0] || row->driver[0]) {
            trace_add(line, row->provider);
            trace_add(line, ", ");
            trace_add(line, row->driver);
        } else
            trace_add(line, "none");
        if (x86_identity(&w->st, row->instance, &seen) == PORT_OK) {
            trace_add(line, "; problem ");
            trace_number(line, seen.cm_problem);
        }
        trace_add(line, row->can_leave ? "; offered" : "; cannot be changed");
        if (row->reason[0]) {
            trace_add(line, ": ");
            trace_add(line, row->reason);
        }
        w->ui->detail(line);
    }
    SetLastError(error);
}

/* What the standing answer takes, and why. */
static void trace_chosen(struct work *w)
{
    unsigned i;
    int any = 0;
    if (!w->ui->detail)
        return;
    for (i = 0; i < w->targets; ++i) {
        const struct target *t = &w->target[i];
        {
            char id[TRACE_LINE];
            id[0] = 0;
            trace_id(id, t->id.id);
            trace(w, "Chosen: ", id, t->ours || t->recorded ? " (installed)" :
                  w->answered ? " (by the user)" : named(w, t) || t->role == X86_UTOUCH ||
                  t->role == X86_UTOUCH7 || t->role == X86_UAPPLE ? " (by a switch)" : " (by Setup)");
        }
        any = 1;
    }
    if (w->serial_write) {
        trace(w, "Chosen: serial touch screen ", w->serial, w->serial_ask > 0 ? " (by the user or a switch)" :
              " (installed)");
        any = 1;
    }
    if (!any)
        trace(w, "Chosen: no device", NULL, NULL);
}

static void finish(struct work *w, enum setup_exit code, enum setup_reason reason)
{
    w->out->code = code;
    w->out->reason = reason;
}

static void plan_target(struct work *w, const struct target *t)
{
    put(w, "  ");
    put(w, names[t->role]);
    put(w, "\r\n    ");
    put(w, t->id.id);
    put(w, "\r\n    Present driver: ");
    if (!t->readable)
        put(w, "not complete");
    else if (t->ours && !others_filter(w, t, 0))
        put(w, "RDC WinHID");
    else if (t->ours) {
        /* What was put beside our driver, by its name. */
        const char *now = (const char *)t->now.upper;
        unsigned i, at, n = 0;
        for (i = 0; i < 2; ++i, now = (const char *)t->now.lower)
            for (at = 0; now[at]; at += (unsigned)lstrlenA(now + at) + 1)
                if (!same(now + at, services[X86_PS2])) {
                    if (n++)
                        put(w, ", ");
                    put(w, now + at);
                }
    }
    else if (t->now.unbound)
        put(w, "none");
    else {
        put(w, t->now.provider);
        put(w, ", ");
        put(w, t->now.inf_path);
    }
    put(w, "\r\n");
}

/* The touch screens that keep their driver, and why. */
static void plan_left(struct work *w)
{
    unsigned i;
    int hint = 0;
    for (i = 0; i < w->lefts; ++i) {
        put(w, "  USB touch screen\r\n    ");
        put(w, w->left[i].id);
        put(w, w->left[i].maker ? "\r\n    Another driver serves this USB touch screen. It keeps its driver.\r\n" :
                                  "\r\n    Windows itself serves this USB touch screen. It keeps its driver.\r\n");
        hint |= !w->left[i].maker;
    }
    if (hint)
        put(w, "    To install the RDC driver for it, run SETUP /USB.\r\n");
    for (i = 0; i < w->rows.count; ++i) {
        const struct setup_device_row *row = &w->rows.row[i];
        if (!row->found || row->selected || !row->can_leave || row->windows_screen)
            continue;
        put(w, "  ");
        put(w, row->name);
        put(w, "\r\n    ");
        put(w, row->instance);
        put(w, "\r\n    Not selected: it keeps its driver.\r\n");
    }
}

static int ask_window(struct work *w, int question);

/* Show the plan and ask. Nonzero to go on; -1 when the user changed the
 * check box, so the plan is made again. */
static int agreed(struct work *w, const char *question, int window)
{
    int answer;
    if (!w->ui->log()) {
        finish(w, EXIT_FAILED, REASON_ACCESS);
        return 0;
    }
    if (w->args->request.mode == SETUP_PREVIEW) {
        finish(w, w->ui->show(0) < 0 ? EXIT_FAILED : EXIT_DONE, REASON_NONE);
        return 0;
    }
    if (w->unattended)
        return w->ui->show(0) >= 0 ? 1 : (finish(w, EXIT_FAILED, REASON_ACCESS), 0);
    put(w, question);
    answer = window && w->ui->choose ? ask_window(w, 1) : w->ui->show(1);
    if (answer == 2)
        return -1;
    if (answer < 1)
        finish(w, answer ? EXIT_FAILED : EXIT_REFUSED, answer ? REASON_ACCESS : REASON_CANCELLED);
    return answer == 1;
}

/* Windows writes down which service a controller or a pointer had and gives
 * it to a device that has none at the next start, and then asks for our
 * driver. */
static int forget_critical(struct work *w, unsigned mask)
{
    char name[SETUP_ROOT], path[SETUP_ROOT * 2], service[64];
    DWORD index = 0, walked, type, bytes;
    HKEY key;
    LONG error;
    unsigned i;
    for (walked = 0; walked < WALK_LIMIT; ++walked) {
        error = w->a.open(HKEY_LOCAL_MACHINE, CRITICAL_KEY, 0, KEY_READ, &key);
        if (error != ERROR_SUCCESS)
            return error == ERROR_FILE_NOT_FOUND;
        error = w->a.enum_key(key, index, name, sizeof(name));
        w->a.close(key);
        if (error == ERROR_NO_MORE_ITEMS)
            return 1;
        if (error != ERROR_SUCCESS || !join(path, sizeof(path), CRITICAL_KEY, name))
            return 0;
        i = X86_ROLE_COUNT;
        error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
        if (error != ERROR_SUCCESS)
            return 0;                   /* it may be one of ours */
        bytes = sizeof(service);
        error = w->a.query(key, "Service", NULL, &type, (LPBYTE)service, &bytes);
        w->a.close(key);
        /* Another kind of value or a longer name is not ours. */
        if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_MORE_DATA)
            return 0;
        if (error == ERROR_SUCCESS && type == REG_SZ && bytes && !service[bytes - 1])
            for (i = 0; i < X86_ROLE_COUNT && !((mask & (1U << i)) && same(service, services[i])); ++i)
                ;
        if (i == X86_ROLE_COUNT)
            ++index;
        else if (!delete_tree(w, path))
            return 0;
    }
    return 0;
}

/* The published INFs, the services and the images of the roles in mask go,
 * when no device names them. Zero when something of them stays or a device
 * cannot be read. */
static int take_out(struct work *w, unsigned mask)
{
    unsigned i, count, named = 0;
    int found, ok = 1;
    char list[DIGEST_LIST];
    w->kept = 0;
    if (w->unread || !add_bound(w, NULL, mask, &count) || count || !flush_system(w))
        return 0;
    for (i = 0; i < w->owned_count; ++i)
        if (!(mask & (1U << w->owned[i].role)))
            continue;
        else if (!withdraw(w, w->owned[i].name)) {
            ok = 0;
            report(w, "A driver package stays", w->owned[i].name);
        } else if (!w->a.inf.uninstall)
            note(w, "Windows 2000 keeps the catalog of", w->owned[i].name);
    /* Windows can have bound a new device to a package until just now. The
     * image and the service it needs stay then. */
    if (!ok || !add_bound(w, NULL, mask, &count) || count)
        return 0;
    /* A driver of the same name that the record does not know is not ours. */
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & ~w->kept & (1U << i)) && !(w->others && i == X86_I2C)) {
            found = record_digests(w, (enum x86_role)i, list, NULL);
            if (found < 0) {
                report(w, "A driver file or service stays", services[i]);
                return 0;
            }
            named |= found ? 1U << i : 0;
        }
    if (!forget_critical(w, named)) {
        report(w, "Windows' list of critical devices could not be cleaned", NULL);
        return 0;
    }
    for (i = 0; i < X86_ROLE_COUNT; ++i) {
        if (!(mask & (1U << i)) || (w->others && i == X86_I2C))
            continue;
        if (w->kept & (1U << i)) {
            note(w, "Another installation uses the driver", services[i]);
            continue;
        }
        found = record_digests(w, (enum x86_role)i, list, NULL);
        /* An entry that cannot be read may name a driver of ours. */
        if (found < 0 || (found && removes_service(w, mask, i) &&
                          !remove_driver(w, (enum x86_role)i))) {
            ok = 0;
            report(w, "A driver file or service stays", services[i]);
        }
    }
    /* The record goes only after the removal of all it names is on disk. */
    return ok && flush_system(w);
}

/* SetupAPI takes a name with an empty file and fills it afterwards. A cut
 * between the two leaves an empty oemN.inf. Nothing says whose it is, and
 * another installer may be about to fill it, so it is named and stays. */
static void name_empty(struct work *w)
{
    WIN32_FIND_DATAA data;
    HANDLE find;
    char path[SETUP_ROOT];
    if ((w->state != STATE_INSTALLING && w->state != STATE_REMOVING) || !inf_path(w, "oem*.inf", path))
        return;
    find = FindFirstFileA(path, &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!data.nFileSizeLow && !data.nFileSizeHigh &&
            !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            note(w, "Empty file, not removed", data.cFileName);
    } while (FindNextFileA(find, &data));
    FindClose(find);
}

/* --- serial touch ------------------------------------------------------ */

/* The request holds the longest choices with the PenMount names short, as
 * setupargs.c writes them; the reader takes the full name. */
static void serial_full(const char *choice, char out[SERIAL_TEXT])
{
    unsigned i = 0, n = 0;
    while (i < SETUP_SERIAL_CHOICE && choice[i] && n < SERIAL_TEXT - 1) {
        if (choice[i] == 'p' && choice[i + 1] == 'm' && n < SERIAL_TEXT - 9) {
            const char *name = "penmount";
            while (*name)
                out[n++] = *name++;
            i += 2;
        } else
            out[n++] = choice[i++];
    }
    out[n] = 0;
}

/* The port name a SerialTouch text starts with. */
static int serial_com(const char *text, char com[8])
{
    unsigned n;
    for (n = 0; n < 7 && text[n] && text[n] != ' '; ++n)
        com[n] = text[n];
    com[n] = 0;
    return n > 3 && (!text[n] || text[n] == ' ');
}

/* Windows lists the port once: 1. 0 when it has no such port, -1 unreadable. */
static int serial_port_there(const struct work *w, const char *com)
{
    char name[SETUP_ROOT], data[64];
    DWORD index, chars, type, bytes, found = 0;
    HKEY key;
    LONG error = w->a.open(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0,
                           KEY_QUERY_VALUE, &key);
    if (error == ERROR_FILE_NOT_FOUND)
        return 0;
    if (error != ERROR_SUCCESS)
        return -1;
    for (index = 0; index < WALK_LIMIT; ++index) {
        chars = sizeof(name);
        bytes = sizeof(data);
        real_zero(data, sizeof(data));
        error = w->a.enum_value(key, index, name, &chars, NULL, &type, (LPBYTE)data, &bytes);
        if (error != ERROR_SUCCESS)
            break;
        data[sizeof(data) - 1] = 0;
        found += type == REG_SZ && !lstrcmpiA(data, com);
    }
    w->a.close(key);
    return error != ERROR_NO_MORE_ITEMS ? -1 : found == 1;
}

/* Windows or its loader runs a debugger on the port: 1, 0 not, -1 cannot be
 * told. SystemStartOptions is the entry Windows booted; before Vista the
 * other entries of boot.ini count as well. */
static int serial_debugger(const struct work *w, const char *com)
{
    static struct setup_system ports;
    static char options[1024];
    char word[64];
    unsigned at = 0, n, i;
    int debug = 0, nodebug = 0, named = 0, hit = 0, found;
    found = read_value(w, "SYSTEM\\CurrentControlSet\\Control", "SystemStartOptions", REG_SZ,
                       options, sizeof(options), NULL);
    if (found < 0)
        return -1;
    while (found && options[at]) {
        for (n = 0; options[at] && options[at] != ' '; ++at)
            if (n < sizeof(word) - 1)
                word[n++] = options[at];
        word[n] = 0;
        while (options[at] == ' ')
            ++at;
        if (same(word, "DEBUG") || same(word, "CRASHDEBUG"))
            debug = 1;
        else if (same(word, "NODEBUG"))
            nodebug = 1;
        else if (n > 10) {
            char head = word[10];
            word[10] = 0;
            if (same(word, "DEBUGPORT=")) {
                word[10] = head;
                named = 1;
                hit |= !lstrcmpiA(word + 10, com);
            }
        }
    }
    /* From Vista on the debugger's settings are not in the options; the
     * port the running debugger holds is not listed under SERIALCOMM. */
    if (!nodebug && (named ? hit : w->r->os_major < 6 && debug &&
                     (!lstrcmpiA(com, "COM1") || !lstrcmpiA(com, "COM2"))))
        return 1;
    if (w->r->os_major >= 6)
        return 0;
    real_zero(&ports, sizeof(ports));
    if (!setup_boot_debug_ports(&ports, w->r->system_root))
        return -1;
    for (i = 0; i < ports.serial_link_count; ++i)
        if ((ports.serial_links[i].flags & SERIAL_DEBUGGER) && !lstrcmpiA(ports.serial_links[i].com, com))
            return 1;
    return 0;
}

/* A serial mouse runs on the port: 1, 0 not, -1 it runs and its port cannot
 * be told. Its device lies below the port's own. */
static int serial_mouse(const struct work *w, const char *com)
{
    char id[SETUP_ROOT], path[SETUP_ROOT * 2], name[16];
    char service[64];
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    DWORD index, type, length, parent;
    int result = 0;
    P_Parent get_parent = (P_Parent)real_resolve("cfgmgr32.dll", "CM_Get_Parent", OS_OTHER);
    P_DeviceId get_id = (P_DeviceId)real_resolve("cfgmgr32.dll", "CM_Get_Device_IDA", OS_OTHER);
    P_Status get_status = (P_Status)real_resolve("cfgmgr32.dll", "CM_Get_DevNode_Status", OS_OTHER);
    ULONG status, problem = 0;
    if (!get_parent || !get_id)
        return -1;
    h = w->a.inf.get_class(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    for (index = 0; !result && index < WALK_LIMIT; ++index) {
        real_zero(&d, sizeof(d));
        d.cbSize = sizeof(d);
        if (!w->a.inf.enum_device(h, index, &d)) {
            result = GetLastError() == ERROR_NO_MORE_ITEMS ? 0 : -1;
            break;
        }
        real_zero(service, sizeof(service));
        type = length = 0;
        if (!w->a.property(h, &d, SPDRP_SERVICE, &type, (PBYTE)service, sizeof(service) - 1, &length)) {
            /* No service, or a name longer than the one looked for. */
            if (GetLastError() != ERROR_INVALID_DATA && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
                result = -1;
            continue;
        }
        if (lstrcmpiA(service, "sermouse"))
            continue;
        /* A disabled mouse takes no port. */
        if (get_status && !get_status(&status, &problem, d.DevInst, 0) && problem == PROBLEM_DISABLED)
            continue;
        real_zero(id, sizeof(id));
        real_zero(name, sizeof(name));
        if (get_parent(&parent, d.DevInst, 0) || get_id(parent, id, sizeof(id) - 1, 0))
            result = -1;
        else {
            lstrcpyA(path, "SYSTEM\\CurrentControlSet\\Enum\\");
            lstrcatA(path, id);
            lstrcatA(path, "\\Device Parameters");
            if (read_value(w, path, "PortName", REG_SZ, name, sizeof(name), NULL) != 1 || !name[0])
                result = -1;
            else
                result = !lstrcmpiA(name, com);
        }
    }
    w->a.inf.destroy(h);
    return result;
}

/* The port may be given to the touch reader. It is never opened here. */
static int serial_usable(struct work *w, const char *com)
{
    return !serial_debugger(w, com) && !serial_mouse(w, com) && serial_port_there(w, com) == 1;
}

static int serial_admit(struct work *w, const char *com)
{
    if (!serial_usable(w, com)) {
        report(w, "No touch screen can be used on this serial port.", com);
        return 0;
    }
    return 1;
}

/* The plan is shown in a window that offers the choice. */
static int window_there(const struct work *w)
{
    return w->ui->choose && !w->unattended && w->args->request.mode != SETUP_PREVIEW;
}

/* A found device the user left out. */
static int any_left(const struct work *w)
{
    unsigned i;
    for (i = 0; i < w->rows.count; ++i)
        if (w->rows.row[i].found && !w->rows.row[i].selected && w->rows.row[i].can_leave &&
            !w->rows.row[i].windows_screen)
            return 1;
    return 0;
}

/* The store's value, "" when there is none. 0 when it cannot be read. */
static int serial_stored(const struct work *w, char *text, DWORD size)
{
    return read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, text, size, NULL) >= 0;
}

/* Pending is one value, "before|after": what stood in the store when a write
 * of after began. 1 read, with after and, in text, before. */
static int serial_pending(const struct work *w, char text[SERIAL_TEXT * 6], char after[SERIAL_TEXT])
{
    char *bar;
    unsigned n;
    if (read_value(w, SERIAL_RECORD, "Pending", REG_SZ, text, SERIAL_TEXT * 6, NULL) != 1)
        return 0;
    for (bar = text + lstrlenA(text); bar > text && bar[-1] != '|'; --bar)
        ;
    if (bar == text)
        return 0;
    for (n = 0; bar[n] && n < SERIAL_TEXT - 1; ++n)
        after[n] = bar[n];
    after[n] = 0;
    bar[-1] = 0;
    return 1;
}

/* The choice of record: what a write under way goes to, else Port. 1 there
 * is one, 0 none, -1 unreadable. */
static int serial_recorded(const struct work *w, char out[SERIAL_TEXT])
{
    char text[SERIAL_TEXT * 6];
    if (serial_pending(w, text, out))
        return 1;
    return read_value(w, SERIAL_RECORD, "Port", REG_SZ, out, SERIAL_TEXT, NULL);
}

/* A write that did not end, where the store still holds the value it was to
 * replace or already the new one. */
static int serial_cut(const struct work *w, char after[SERIAL_TEXT])
{
    char before[SERIAL_TEXT * 6], now[SERIAL_TEXT * 4];
    return serial_pending(w, before, after) && serial_stored(w, now, sizeof(now)) &&
           (same(now, before) || same(now, after));
}

/* At most size - 1 characters; lstrcpynA is not there on NT 3.1. */
static void serial_copy(char *to, const char *from, unsigned size)
{
    unsigned n;
    for (n = 0; n + 1 < size && from[n]; ++n)
        to[n] = from[n];
    to[n] = 0;
}

/* The window, with what its boxes now say. 2 when the user changed
 * something: the plan is made again. */
/* A controller whose bus driver is Setup's to set up: on another
 * installation's bus the ELAN setting is not written. */
static int own_bus(const struct work *w)
{
    unsigned i;
    for (i = 0; i < w->targets; ++i)
        if (w->target[i].role == X86_I2C && !w->target[i].shared)
            return 1;
    return 0;
}

static int ask_window(struct work *w, int question)
{
    struct inf_setup_choice c;
    char recorded[SERIAL_TEXT], offered[SERIAL_TEXT];
    const char *now;
    int had, answer, serial;
    int panels = -1, apple = -1, elan = -1;            /* the rows of the untried groups */
    enum x86_role role = applies(w, X86_UTOUCH) ? X86_UTOUCH : X86_UTOUCH7;
    unsigned i;
    if (applies(w, X86_I2C) && applies(w, X86_UELAN) && w->pack[X86_I2C].digest[0] &&
        w->pack[X86_UELAN].digest[0])
        elan = 0;
    had = serial_recorded(w, recorded) == 1;
    real_zero(&c, sizeof(c));
    c.screens_offered = w->windows != 0;
    c.screens = w->screens;
    /* serial_off: a removal that was cut goes on. */
    c.serial = !w->serial_off && (w->serial_ask > 0 || (!w->serial_ask && had));
    now = w->asked[0] ? w->asked : had ? recorded : "COM1 auto";
    /* The lists write no choice longer than their room. */
    serial_copy(c.serial_choice, now, sizeof(c.serial_choice));
    serial_copy(offered, c.serial_choice, sizeof(offered));
    serial = c.serial;
    c.devices = &w->rows;
    if (applies(w, role) && w->pack[role].digest[0]) {
        panels = c.untried_count++;
        c.untried[panels].label = "Untried USB touch panels and Wacom tablets";
        c.untried[panels].description = "Drivers for some older USB touch panels and Wacom pen tablets. "
                                        "They have never been tried on a real one.";
        c.untried[panels].found = w->untried_found;
        /* One that is installed goes with the removal of the whole. */
        c.untried[panels].usable = w->untried_found && !w->untried_recorded;
        c.untried[panels].on = (w->untried && w->untried_found) || w->untried_recorded;
    }
    if (applies(w, X86_UAPPLE) && w->pack[X86_UAPPLE].digest[0]) {
        apple = c.untried_count++;
        c.untried[apple].label = "Untried Apple USB trackpads";
        c.untried[apple].description = "A driver for Apple USB trackpads. It has never been tried on a real one.";
        c.untried[apple].found = w->apple_found;
        c.untried[apple].usable = w->apple_found && !w->apple_recorded;
        c.untried[apple].on = (w->apple && w->apple_found) || w->apple_recorded;
    }
    if (elan >= 0) {
        struct setup_untried *u = &c.untried[c.untried_count];
        elan = c.untried_count++;
        u->label = "Untried ELAN I2C touch screens";
        u->description = "A driver for ELAN I2C touch screens. It has never been tried on a real one. "
                         "Windows must be restarted.";
        u->found = key_exists(w, ELAN_NODE);
        /* The tick chooses no controller: which one has the screen is not
         * known, so the user ticks the controller first. Windows writes the
         * screen's node once the controller has had a driver, and the node
         * stays when the controller is given back: where it is not there on a
         * first installation, the next run offers the row. */
        u->usable = u->found && !w->elan_recorded && own_bus(w);
        u->on = w->elan && (w->elan_recorded || (u->found && own_bus(w)));
    }
    answer = w->ui->choose(question, &c);
    if (answer != 2)
        return answer;
    w->answered = 1;
    for (i = 0; i < w->rows.count; ++i) {
        const struct setup_device_row *row = &w->rows.row[i];
        if (!row->found || !row->can_leave)
            continue;
        /* Ticking a screen that was left out takes it off the list. */
        pick(w, row->instance, row->selected);
        if (row->windows_screen) {
            c.screens |= row->selected;
            if (row->selected)
                leave(w, row->instance, 0);
        } else
            leave(w, row->instance, !row->selected);
    }
    w->screens = c.screens;
    if (panels >= 0 && c.untried[panels].usable)
        w->untried = c.untried[panels].on;
    if (apple >= 0 && c.untried[apple].usable)
        w->apple = c.untried[apple].on;
    if (elan >= 0 && c.untried[elan].usable)
        w->elan = c.untried[elan].on;
    /* A change of another box or of a device leaves the recorded choice alone. */
    if (c.serial == serial && !lstrcmpA(c.serial_choice, offered))
        return 2;
    if (c.serial) {
        w->serial_ask = 1;
        serial_copy(w->asked, c.serial_choice, sizeof(w->asked));
    } else
        w->serial_ask = had ? -1 : 0;
    return 2;
}

/* What the record holds, and what this run does with the port. 0 refuses
 * the run. */
static int serial_choose(struct work *w)
{
    char recorded[SERIAL_TEXT], com[8];
    char after[SERIAL_TEXT];
    int found = serial_recorded(w, recorded);
    int cut;
    DWORD off = 0;
    w->serial[0] = 0;
    w->serial_off = w->serial_write = w->serial_bad = w->serial_replay = w->serial_waits = 0;
    w->serial_purge = w->args->request.purge;
    if (found < 0) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return 0;
    }
    /* A /noserial that was cut is completed. */
    if (read_value(w, SERIAL_RECORD, "Off", REG_DWORD, &off, sizeof(off), NULL) != 1)
        off = 0;
    if (w->serial_ask < 0 || (!w->serial_ask && found && off)) {
        w->serial_off = found;
        /* A cut /noserial /purge stays a purge. */
        w->serial_purge |= off == 2;
        return 1;
    }
    if (w->serial_ask > 0) {
        lstrcpyA(w->serial, w->asked);
        if (!serial_com(w->serial, com) || !serial_admit(w, com)) {
            /* The window stays, so that another port can be taken. */
            if (window_there(w)) {
                w->serial[0] = 0;
                w->serial_bad = 1;
                return 1;
            }
            finish(w, EXIT_REFUSED, REASON_SERIAL);
            return 0;
        }
        w->serial_write = 1;
    } else {
        /* A write that was cut is completed. Any other value in the store may
         * be the user's own and stays. A port that is no longer usable is
         * named and does not stop the rest. */
        cut = serial_cut(w, after);
        if (cut || found)
            lstrcpyA(w->serial, cut ? after : recorded);
        if (w->serial[0] && serial_com(w->serial, com) && serial_admit(w, com))
            w->serial_write = w->serial_replay = cut;
        else if (cut)
            w->serial_waits = 1;
    }
    return 1;
}

/* A value that no write of Setup's accounts for: somebody set it. */
static int serial_foreign(const struct work *w, const char *now)
{
    char text[SERIAL_TEXT * 6], after[SERIAL_TEXT];
    if (read_value(w, SERIAL_RECORD, "Port", REG_SZ, text, sizeof(text), NULL) == 1 && same(now, text))
        return 0;
    if (read_value(w, SERIAL_RECORD, "Live", REG_SZ, text, sizeof(text), NULL) == 1 && same(now, text))
        return 0;
    return !serial_pending(w, text, after) || (!same(now, text) && !same(now, after));
}

/* The choice as it was before this run, put back when the run is cancelled
 * in Windows' own question: a cancelled choice is not to be applied by a
 * later run. */
static const struct choice_value { const char *name; DWORD type; } choice_values[] = {
    { "Port", REG_SZ }, { "Prior", REG_SZ }, { "Live", REG_SZ }, { "Pending", REG_SZ },
    { "Owned", REG_DWORD }, { "Keep", REG_DWORD }, { "Off", REG_DWORD }
};
#define CHOICE_VALUES (sizeof(choice_values) / sizeof(choice_values[0]))
static struct choice_saved {
    int found;
    DWORD length;
    char data[SERIAL_TEXT * 6];
} choice_saved[CHOICE_VALUES];

static void serial_save(const struct work *w)
{
    unsigned i;
    for (i = 0; i < CHOICE_VALUES; ++i)
        choice_saved[i].found = read_value(w, SERIAL_RECORD, choice_values[i].name,
            choice_values[i].type, choice_saved[i].data, sizeof(choice_saved[i].data),
            &choice_saved[i].length);
}

static void serial_back(const struct work *w)
{
    unsigned i;
    for (i = 0; i < CHOICE_VALUES; ++i)
        if (choice_saved[i].found == 1)
            (void)write_value(w, SERIAL_RECORD, choice_values[i].name, choice_values[i].type,
                              choice_saved[i].data, choice_saved[i].length);
        else if (!choice_saved[i].found)
            (void)delete_value(w, SERIAL_RECORD, choice_values[i].name);
    (void)flush_record(w);
}

/* The record before anything changes. Prior: the value of before Setup.
 * Port: Setup's choice. Live: the value Setup is known to have written.
 * Pending: a write under way. Keep: a serial screen was set up or calibrated
 * here before Setup, so a purge leaves the calibration. */
static int serial_remember(struct work *w)
{
    char now[SERIAL_TEXT * 4], ours[SERIAL_TEXT], pending[SERIAL_TEXT * 6];
    DWORD mark = 1;
    int found, had;
    if (w->serial_off) {
        mark = w->serial_purge ? 2 : 1;
        return write_value(w, SERIAL_RECORD, "Off", REG_DWORD, &mark, sizeof(mark));
    }
    if (!w->serial_write)
        return 1;
    /* The record of a cut write stands: it says what may be replaced. */
    if (w->serial_replay)
        return write_text(w, SERIAL_RECORD, "Port", w->serial);
    had = serial_recorded(w, ours);
    found = read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, now, sizeof(now), NULL);
    if (had < 0 || found < 0 || !delete_value(w, SERIAL_RECORD, "Off"))
        return 0;
    if (!had && (found || key_exists(w, SERIAL_STORE "\\Calibration")) &&
        !write_value(w, SERIAL_RECORD, "Keep", REG_DWORD, &mark, sizeof(mark)))
        return 0;
    if (had) {
        /* The value of the last change did arrive. */
        if (found && read_value(w, SERIAL_RECORD, "Port", REG_SZ, ours, sizeof(ours), NULL) == 1 &&
            same(now, ours) && !write_text(w, SERIAL_RECORD, "Live", ours))
            return 0;
    } else if (!delete_value(w, SERIAL_RECORD, "Live") ||
               (found ? !write_text(w, SERIAL_RECORD, "Prior", now) :
                        !delete_value(w, SERIAL_RECORD, "Prior")))
        return 0;
    if (had && found && serial_foreign(w, now) &&
        (!write_text(w, SERIAL_RECORD, "Prior", now) ||
         !write_value(w, SERIAL_RECORD, "Keep", REG_DWORD, &mark, sizeof(mark))))
        return 0;
    /* A value the user deleted is not to come back either. */
    if (had && !found && !delete_value(w, SERIAL_RECORD, "Prior"))
        return 0;
    lstrcpyA(pending, found ? now : "");
    lstrcatA(pending, "|");
    lstrcatA(pending, w->serial);
    return write_value(w, SERIAL_RECORD, "Owned", REG_DWORD, &mark, sizeof(mark)) &&
           write_text(w, SERIAL_RECORD, "Pending", pending) &&
           write_text(w, SERIAL_RECORD, "Port", w->serial);
}

static const struct touch_seed {
    const char *name, *core;
    DWORD value, min, max;
} touch_seeds[] = {
    RDC_SET_AGENT_TOUCH
    { RDC_SET_TouchEnable, NULL, RDC_SET_TouchEnable_DEFAULT, RDC_SET_TouchEnable_MIN,
      RDC_SET_TouchEnable_MAX }
};

/* The port and the reader's missing settings (record 0002 section 9). */
static int serial_apply(struct work *w)
{
    char text[SERIAL_TEXT], com[8];
    DWORD value, mark = 1;
    unsigned i;
    int found;
    if (!w->serial_write)
        return 1;
    if (w->serial_replay && !serial_cut(w, text)) {
        /* Set by hand since: the cut change is given up, and Setup claims
         * no more than what it wrote. */
        found = read_value(w, SERIAL_RECORD, "Live", REG_SZ, text, sizeof(text), NULL);
        return found >= 0 &&
               (found ? write_text(w, SERIAL_RECORD, "Port", text) :
                        delete_value(w, SERIAL_RECORD, "Port")) &&
               delete_value(w, SERIAL_RECORD, "Pending") && flush_record(w);
    }
    if (serial_com(w->serial, com) && serial_usable(w, com)) {
        /* A port refused already leaves no settings. They come before the port,
         * so that a failed one leaves the old port in force. */
        for (i = 0; i < sizeof(touch_seeds) / sizeof(touch_seeds[0]); ++i) {
            found = read_value(w, TOUCH_KEY, touch_seeds[i].name, REG_DWORD, &value, sizeof(value), NULL);
            if (found)
                continue;                   /* one there stays, whatever it is */
            if (!write_value(w, SERIAL_SEEDS, touch_seeds[i].name, REG_DWORD, &mark, sizeof(mark)) ||
                !flush_record(w) ||
                !write_value(w, TOUCH_KEY, touch_seeds[i].name, REG_DWORD, &touch_seeds[i].value,
                             sizeof(value)))
                return 0;
        }
    }
    /* Windows' own questions came since: the port can be gone. */
    if (!serial_com(w->serial, com) || !serial_admit(w, com)) {
        if (w->serial_ask > 0) {
            /* A choice made and refused in this run is not applied later. */
            serial_back(w);
            return 0;
        }
        w->serial_waits = 1;
        return 1;
    }
    found = read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, text, sizeof(text), NULL);
    if (found != 1 || !same(text, w->serial)) {
        /* The reader takes the change at once, a new one at the next logon. */
        w->out->restart = 1;
        if (!write_text(w, SERIAL_STORE, "SerialTouch", w->serial) || !flush_record(w))
            return 0;
    }
    return write_text(w, SERIAL_RECORD, "Port", w->serial) &&
           write_text(w, SERIAL_RECORD, "Live", w->serial) &&
           delete_value(w, SERIAL_RECORD, "Pending") && flush_record(w);
}

/* After /noserial the record keeps what a later purge needs. */
static int serial_forget(const struct work *w)
{
    /* Off goes last: a cut here goes on as a removal. */
    static const char *const values[] = { "Pending", "Port", "Live", "Prior", "Off" };
    DWORD mark = 1;
    unsigned i;
    /* What is calibrated from now on was not set up by Setup. */
    if (!write_value(w, SERIAL_RECORD, "Keep", REG_DWORD, &mark, sizeof(mark)))
        return 0;
    for (i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (!delete_value(w, SERIAL_RECORD, values[i]))
            return 0;
    return flush_record(w);
}

/* A key with no value and no key below it goes. */
static int delete_empty(const struct work *w, const char *path)
{
    char name[SETUP_ROOT];
    BYTE data[4];
    DWORD chars = sizeof(name), type, bytes = sizeof(data);
    HKEY key;
    LONG values, keys;
    if (w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return !key_exists(w, path);
    values = w->a.enum_value(key, 0, name, &chars, NULL, &type, data, &bytes);
    keys = w->a.enum_key(key, 0, name, sizeof(name));
    w->a.close(key);
    if (values != ERROR_NO_MORE_ITEMS || keys != ERROR_NO_MORE_ITEMS)
        return 1;
    return w->a.delete_key(HKEY_LOCAL_MACHINE, path) == ERROR_SUCCESS;
}

/* Before a removal gives the port back: an installation that follows a cut
 * one then finds a write to complete, under the same rules. */
static int serial_leaving(const struct work *w)
{
    char ours[SERIAL_TEXT], now[SERIAL_TEXT * 4], prior[SERIAL_TEXT * 4], pending[SERIAL_TEXT * 6];
    int found, had = serial_recorded(w, ours);
    if (had < 1)
        return !had;
    /* Only where Setup's value is in force: one the user changed or emptied
     * is not to be put back. */
    if (read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, now, sizeof(now), NULL) != 1 || !same(now, ours))
        return 1;
    found = read_value(w, SERIAL_RECORD, "Prior", REG_SZ, prior, sizeof(prior), NULL);
    if (found < 0)
        return 0;
    lstrcpyA(pending, found ? prior : "");
    lstrcatA(pending, "|");
    lstrcatA(pending, ours);
    return write_text(w, SERIAL_RECORD, "Pending", pending) && flush_record(w);
}

/* The value of before Setup comes back where Setup's own is still there.
 * Settings and calibration stay unless they are purged, and a purge takes
 * them only where Setup set up serial touch. */
static int serial_restore(struct work *w)
{
    char now[SERIAL_TEXT * 4], ours[SERIAL_TEXT], live[SERIAL_TEXT], prior[SERIAL_TEXT * 4];
    char before[SERIAL_TEXT * 6], after[SERIAL_TEXT];
    DWORD value;
    unsigned i;
    int found, had, others;
    had = serial_recorded(w, ours);
    if (had < 0)
        return 0;
    /* A value that is in force and not Setup's: somebody set a screen up. */
    others = read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, now, sizeof(now), NULL) != 0;
    if (had && read_value(w, SERIAL_RECORD, "Port", REG_SZ, ours, sizeof(ours), NULL) != 1)
        ours[0] = 0;
    if (had) {
        found = read_value(w, SERIAL_STORE, "SerialTouch", REG_SZ, now, sizeof(now), NULL);
        if (found < 0)
            return 0;
        if (read_value(w, SERIAL_RECORD, "Live", REG_SZ, live, sizeof(live), NULL) != 1)
            live[0] = 0;
        if (!serial_pending(w, before, after))
            after[0] = 0;
        if (found && ((ours[0] && same(now, ours)) || (live[0] && same(now, live)) ||
                      (after[0] && same(now, after)))) {
            others = 0;
            found = read_value(w, SERIAL_RECORD, "Prior", REG_SZ, prior, sizeof(prior), NULL);
            if (found < 0 || (found ? !write_text(w, SERIAL_STORE, "SerialTouch", prior) :
                                      !delete_value(w, SERIAL_STORE, "SerialTouch")))
                return 0;
        }
    }
    if (w->serial_purge &&
        read_value(w, SERIAL_RECORD, "Owned", REG_DWORD, &value, sizeof(value), NULL) == 1) {
        for (i = 0; i < sizeof(touch_seeds) / sizeof(touch_seeds[0]); ++i) {
            if (read_value(w, SERIAL_SEEDS, touch_seeds[i].name, REG_DWORD, &value, sizeof(value), NULL) != 1)
                continue;
            if (read_value(w, TOUCH_KEY, touch_seeds[i].name, REG_DWORD, &value, sizeof(value), NULL) == 1 &&
                value == touch_seeds[i].value && !delete_value(w, TOUCH_KEY, touch_seeds[i].name))
                return 0;
        }
        /* Calibration of before Setup is not Setup's to take. */
        if (!others && read_value(w, SERIAL_RECORD, "Keep", REG_DWORD, &value, sizeof(value), NULL) == 0 &&
            (!delete_tree(w, SERIAL_STORE "\\Calibration") ||
             !delete_tree(w, SERIAL_KEY "\\CalibrationInventory") ||
             !delete_tree(w, RETAINED_KEY "\\Serial")))
            return 0;
    }
    return delete_empty(w, SERIAL_STORE) && delete_empty(w, SERIAL_KEY);
}

/* --- programs --------------------------------------------------------- */

#define RUN_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define REMOVE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RDC WinHID"

#define NEXT_INVENTORY "RDCHID\\SHA256.NEW"

/* The files beside the drivers. above: the source lies in the folder over
 * this package. x64: only there, for the 64-bit part of Setup. */
static const struct program {
    const char *from, *to;
    int above, x64;                  /* x64: 1 only there, -1 never there */
} programs[] = {
    { "SETUP.EXE", "RDCHID\\SETUP.EXE", 0, 0 },
    /* The launcher takes this inventory between the next two copies. */
    { "SHA256.TXT", NEXT_INVENTORY, 1, 1 },
    { "RDCH64.EXE", "RDCHID\\RDCH64.EXE", 0, 1 },
    { "SHA256.TXT", "RDCHID\\SHA256.TXT", 1, 1 },
    { "RDCHMON.EXE", "RDCHID\\RDCHMON.EXE", 0, 0 },
    { "tools\\RDCHCF32.EXE", "RDCHID\\RDCHCF32.EXE", 1, 0 },
    { "RDCHID.CPL", "System32\\RDCHID.CPL", 0, -1 },
    { "readme.txt", "RDCHID\\README.TXT", 1, 0 },
    { "SETTINGS.TXT", "RDCHID\\SETTINGS.TXT", 1, 0 }
};

/* role: only with a device of it; SERIAL_ITEM: also with serial touch. */
#define SERIAL_ITEM (1U << X86_ROLE_COUNT)
static const struct menu {
    const char *name, *program, *args;
    unsigned roles;
} menus[] = {
    { "RDC WinHID Settings", "RDCHCF32.EXE", "", 0 },
    { "Touchpad settings", "RDCHCF32.EXE", "/touchpad", 1U << X86_SMB },
    /* Also for a serial screen. An I2C HID device may be a screen: which it
     * is, its driver reads after the restart. */
    { "Calibrate touch screen", "RDCHCF32.EXE", "/calibrate",
      (1U << X86_TOUCH) | (1U << X86_TOUCH7) | (1U << X86_HIDI) | SERIAL_ITEM },
    { "Read Me", "README.TXT", "", 0 },
    { "Uninstall RDC WinHID", "SETUP.EXE", "/uninstall", 0 }
};

static int programs_wait(const struct work *w)
{
    char path[SETUP_ROOT];
    unsigned i;
    for (i = 0; i < sizeof(programs) / sizeof(programs[0]); ++i)
        if (join(path, sizeof(path), w->r->system_root, programs[i].to) && file_waits(w, path))
            return 1;
    return 0;
}

static int program_source(const struct work *w, const struct program *p, char out[SETUP_ROOT])
{
    char dir[SETUP_ROOT];
    unsigned n;
    lstrcpyA(dir, w->r->package_dir);
    if (p->above) {
        for (n = (unsigned)lstrlenA(dir); n && dir[n - 1] != '\\'; --n)
            ;
        if (!n)
            return 0;
        dir[n - 1] = 0;
    }
    return join(out, SETUP_ROOT, dir, p->from);
}

static int program_there(const struct work *w, const char *name, char path[SETUP_ROOT])
{
    return join(path, SETUP_ROOT, w->r->install_dir, name) &&
           GetFileAttributesA(path) != (DWORD)-1;
}

/* An upgrade replaces the inventory beside the installed 64-bit Setup. One
 * that another program keeps closed counts as another: it can be replaced
 * only at the next start. */
static int inventory_changes(const struct work *w, const char *from)
{
    char to[SETUP_ROOT], want[DIGEST], have[DIGEST];
    return join(to, sizeof(to), w->r->install_dir, "SHA256.TXT") && file_digest(from, want) &&
           (file_digest(to, have) ? !same(want, have) : GetFileAttributesA(to) != (DWORD)-1);
}

/* The programs, their Start menu items, the status program at logon and the
 * entry in Add or Remove Programs. Each looks first, so a rerun completes
 * them. A program the package does not have is named and left out. */
static int install_programs(struct work *w)
{
    char from[SETUP_ROOT], to[SETUP_ROOT], command[SETUP_ROOT + 16], port[SERIAL_TEXT * 4];
    unsigned i, k, roles;
    int ok = 1, later = 0, wait, waits;
    enum setup_status status;
    if (GetFileAttributesA(w->r->install_dir) == (DWORD)-1 &&
        !CreateDirectoryA(w->r->install_dir, NULL))
        return 0;
    for (i = 0; i < sizeof(programs) / sizeof(programs[0]); ++i) {
        if (programs[i].x64 && (programs[i].x64 > 0) != (w->r->arch == ARCH_AMD64))
            continue;
        if (!program_source(w, &programs[i], from) ||
            !join(to, sizeof(to), w->r->system_root, programs[i].to))
            return 0;
        if (same(programs[i].to, NEXT_INVENTORY) && !inventory_changes(w, from))
            continue;
        if (GetFileAttributesA(from) == (DWORD)-1) {
            note(w, "Not in this package", programs[i].from);
            continue;
        }
        /* The 64-bit part and its inventory change together: while the old
         * part is in use, the old inventory stays with it. */
        wait = w->pair_waits && same(programs[i].from, "SHA256.TXT");
        waits = 0;
        if (!place_file(w, from, to, wait, &waits)) {
            ok = 0;
            report(w, "The program was not installed", programs[i].from);
        }
        later |= waits;
        w->pair_waits |= waits && programs[i].x64 && !same(programs[i].to, NEXT_INVENTORY);
    }
    w->out->restart |= later;
    for (i = 0; i < sizeof(menus) / sizeof(menus[0]); ++i) {
        /* The port about to be written, or the value in force, whoever set it. */
        roles = w->serial_write ||
                (serial_stored(w, port, sizeof(port)) && port[0] && lstrcmpiA(port, "off")) ?
                SERIAL_ITEM : 0;
        for (k = 0; k < w->targets; ++k)
            roles |= 1U << w->target[k].role;
        if (menus[i].roles && !(menus[i].roles & roles)) {
            /* The screen that had the item is taken out. */
            if (w->serial_off && (menus[i].roles & SERIAL_ITEM) && program_there(w, menus[i].program, to)) {
                status = real_menu_item(w->r, menus[i].name, to, menus[i].args, 1);
                /* One somebody changed stays, as in a removal. */
                if (status == PORT_FAILURE) {
                    ok = 0;
                    report(w, "The Start menu item was not removed", menus[i].name);
                }
            }
            continue;
        }
        if (!program_there(w, menus[i].program, to))
            continue;
        status = real_menu_item(w->r, menus[i].name, to, menus[i].args, 0);
        trace(w, "Shortcut: ", menus[i].name, status == PORT_OK ? ": OK" :
              status == PORT_NO_CHANGE ? ": there already" : ": failed");
        if (status != PORT_OK && status != PORT_NO_CHANGE)
            /* The programs work without it. */
            report(w, "The Start menu item was not made", menus[i].name);
    }
    if (w->serial[0] && !program_there(w, "RDCHMON.EXE", to)) {
        /* The serial screen has no other reader. */
        ok = 0;
        report(w, "The program was not installed", "RDCHMON.EXE");
    }
    if (program_there(w, "RDCHMON.EXE", to)) {
        command[0] = '"';
        lstrcpyA(command + 1, to);
        lstrcpyA(command + lstrlenA(command), "\"");
        ok &= write_text(w, RUN_KEY, "RdcHidMon", command);
    }
    if (program_there(w, "SETUP.EXE", to)) {
        command[0] = '"';
        lstrcpyA(command + 1, to);
        lstrcpyA(command + lstrlenA(command), "\" /uninstall");
        ok &= write_text(w, REMOVE_KEY, "DisplayName", "RDC WinHID") &&
              write_text(w, REMOVE_KEY, "DisplayVersion", RDCH_PRODUCT_VERSION) &&
              write_text(w, REMOVE_KEY, "Publisher", "Retro Driver Consortium") &&
              write_text(w, REMOVE_KEY, "UninstallString", command);
    }
    return ok;
}

/* All of them go. A file in use, this Setup among them, goes at the next
 * start, and the folder after it. */
static int remove_programs(struct work *w)
{
    char path[SETUP_ROOT];
    unsigned i;
    int ok = 1;
    enum setup_status status;
    for (i = 0; i < sizeof(menus) / sizeof(menus[0]); ++i)
        if (join(path, sizeof(path), w->r->install_dir, menus[i].program)) {
            status = real_menu_item(w->r, menus[i].name, path, menus[i].args, 1);
            if (status != PORT_NO_CHANGE)
                trace(w, "Shortcut: remove ", menus[i].name, status == PORT_OK ? ": OK" :
                      status == PORT_CONFLICT ? ": kept, somebody changed it" : ": failed");
            /* An item somebody changed stays, and one that is gone is well. */
            if (status != PORT_OK && status != PORT_NO_CHANGE && status != PORT_CONFLICT) {
                ok = 0;
                report(w, "The Start menu item was not removed", menus[i].name);
            }
        }
    ok &= delete_value(w, RUN_KEY, "RdcHidMon");
    for (i = 0; i < sizeof(programs) / sizeof(programs[0]); ++i)
        if (!join(path, sizeof(path), w->r->system_root, programs[i].to) || !remove_file(w, path)) {
            ok = 0;
            report(w, "The program was not removed", programs[i].from);
        }
    if (GetFileAttributesA(w->r->install_dir) != (DWORD)-1 && !RemoveDirectoryA(w->r->install_dir))
        (void)w->a.move(w->r->install_dir, NULL, MOVE_DELAY);
    return ok && delete_tree(w, REMOVE_KEY);
}

static void not_installed(struct work *w, struct target *t)
{
    t->failed = 1;
    report(w, w->declined ? "Windows did not get your permission to install the driver for" :
              "The driver was not installed for", t->id.id);
}

/* A device added in this run that did not get the driver, mostly because the
 * user refused Windows' question, is as one never ticked: the record would
 * show it as installed. After a refusal an unattended run leaves it too,
 * except after a first run that installed nothing and so keeps no record.
 * Where a device could not go back to its driver every record stays, and so
 * does that of one on another driver than before: the removal needs them. A
 * controller our driver was on keeps it too: Windows remembers the
 * service and gives it back at the next start, and without the record it
 * would look like another driver's. */
static void forget_failed(struct work *w)
{
    static struct x86_binding was;
    struct target *t;
    char path[SETUP_ROOT], inf[SETUP_ROOT];
    unsigned i;
    if (w->unsettled)
        return;
    for (i = 0; i < w->targets; ++i) {
        t = &w->target[i];
        if (!t->failed || !t->added ||
            (t->had_ours && (t->role == X86_SMB || t->role == X86_I2C)))
            continue;
        read_target(w, t);
        if (!t->readable || t->ours ||
            (earlier(w, t->id.id, inf, &was) && !same_driver(&t->now, inf, &was)))
            continue;
        leave(w, t->id.id, w->declined);
        if (save_left(w) && device_key(w, t->id.id, 0, path))
            write_text(w, path, "Instance", "-");
    }
}

static const char *child_id(enum x86_role role)
{
    /* As a list of one. */
    return role == X86_SMOU ? "RDCSMB\\Mouse\0" : role == X86_HIDI ? "PLATI2C\\HID\0" :
           role == X86_HIDK ? "RDCHIDI\\Keyboard\0" : role == X86_HIDM ? "RDCHIDI\\Mouse\0" :
           role == X86_UELAN ? "PLATI2C\\ELAN0001\0" : "\0";
}

/* The package leaves again and the record forgets its devices. */
static void drop_role(struct work *w, unsigned parent)
{
    enum x86_role role = w->target[parent].role;
    unsigned i, mask = with_children(w, role);
    char path[SETUP_ROOT];
    w->target[parent].dropped = 1;
    for (i = 0; i < w->targets; ++i)
        if ((w->target[i].role == role && !w->target[i].dropped) ||
            (w->target[i].role == x86_packages[role].parent && w->target[i].unseen)) {
            /* Another device of the role needs the packages, or can be
             * found to need them. */
            if (device_key(w, w->target[parent].id.id, 0, path))
                write_text(w, path, "Instance", "-");
            return;
        }
    if (!scan_published(w) || !take_out(w, mask)) {
        w->incomplete = 1;
        return;
    }
    for (i = 0; i < w->targets; ++i)
        if ((mask & (1U << w->target[i].role)) && device_key(w, w->target[i].id.id, 0, path))
            write_text(w, path, "Instance", "-");
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & (1U << i)) && inf_key((enum x86_role)i, path))
            delete_tree(w, path);
}

/* A node that a removal left behind is marked to be set up again, and the
 * null driver does not take the mark away. */
static void forget_reinstall(struct work *w, const struct target *t)
{
    SP_DEVINFO_DATA d;
    DWORD type = 0, flags = 0, length = 0, error;
    HDEVINFO h = open_device(w, t->id.id, &d);
    if (h == INVALID_HANDLE_VALUE)
        return;
    if (!w->a.property(h, &d, SPDRP_CONFIGFLAGS, &type, (PBYTE)&flags, sizeof(flags), &length)) {
        error = GetLastError();
        /* A node without the value has no mark. */
        if (error != ERROR_INVALID_DATA)
            note_error(w, "Device flags error", error);
    } else if (type == REG_DWORD && (flags & CONFIG_REINSTALL)) {
        flags &= ~CONFIG_REINSTALL;
        if (!w->a.set_property(h, &d, SPDRP_CONFIGFLAGS, (const BYTE *)&flags, sizeof(flags)))
            note_error(w, "Device flags error", GetLastError());
    }
    w->a.inf.destroy(h);
}

/* Windows lists the firmware's own entry of a HID device beside ours once the
 * controller has a driver, and XP asks for a driver for it at every start.
 * It needs none. One that has a driver is left alone. */
static void settle_firmware(struct work *w, unsigned parent, struct x86_instance *found)
{
    static const char ids[] = "ACPI\\PNP0C50\0*PNP0C50\0ACPI\\ACPI0C50\0*ACPI0C50\0";
    static struct x86_binding now;
    static struct target t;
    unsigned i, count;
    DWORD code;
    if (x86_list(&w->st, ids, w->target[parent].id.id, found, FOUND, &count) != PORT_OK)
        return;
    for (i = 0; i < count; ++i)
        if (x86_binding_read(&w->st, found[i].id, &now) == PORT_OK && now.unbound && !now.service[0]) {
            t.id = found[i];
            /* The entry needs no driver. Windows XP will not give one that a
             * removal left the null driver again, and the mark goes all the
             * same. After any other failure the mark stays. */
            code = 0;
            if (null_driver(w, &t, &code) || code == NULL_DRIVER_REFUSED)
                forget_reinstall(w, &t);
        }
}

/* A node that Windows has not yet given a driver or the null driver. */
static int never_installed(struct work *w, const char *id)
{
    SP_DEVINFO_DATA d;
    DWORD type = 0, flags = 0, length = 0;
    int fresh;
    HDEVINFO h = open_device(w, id, &d);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    if (!w->a.property(h, &d, SPDRP_CONFIGFLAGS, &type, (PBYTE)&flags, sizeof(flags), &length))
        fresh = GetLastError() == ERROR_INVALID_DATA;
    else
        fresh = type == REG_DWORD && (flags & CONFIG_REINSTALL);
    w->a.inf.destroy(h);
    return fresh;
}

/* The firmware's own entry of an ELAN panel that is not HID over I2C. Windows
 * lists it beside the node the bus driver makes and asks for a driver for it,
 * which nobody has. It is there once the controller has a driver, also in the
 * run that must restart. One that has a driver, or that Windows has settled,
 * is left alone. The record lists each one by its instance before it changes,
 * and removal forgets it, so that Windows finds it as before. */
#define ELAN_NODES "ElanNodes"
#define ELAN_LIST 1024

/* The recorded instances; *length counts the bytes up to the closing NUL. */
static int elan_list(const struct work *w, char list[ELAN_LIST], DWORD *length)
{
    DWORD at = 0;
    int had = read_value(w, RECORD_KEY, ELAN_NODES, REG_MULTI_SZ, list, ELAN_LIST - 1, NULL);
    if (had < 0)
        return 0;
    if (!had)
        list[0] = 0;
    while (list[at])
        at += (DWORD)lstrlenA(list + at) + 1;
    *length = at;
    return 1;
}

static int elan_listed(const struct work *w, const char *list, const char *id)
{
    for (; *list; list += lstrlenA(list) + 1)
        if (same(list, id))
            return 1;
    return 0;
}

static int elan_nodes(struct work *w, unsigned parent)
{
    static const char ids[] = "ACPI\\ELAN0001\0*ELAN0001\0";
    static struct x86_binding now;
    static struct target t;
    static char list[ELAN_LIST];
    struct x86_instance *found;
    unsigned i, try, count = 0;
    DWORD code, length, size;
    int ok = 1, added;
    found = HeapAlloc(GetProcessHeap(), 0, FOUND * sizeof(*found));
    if (!found)
        return 0;
    for (try = 0; try < 4 && !count; ++try) {
        if (try)
            w->a.sleep(500);
        if (x86_list(&w->st, ids, w->target[parent].id.id, found, FOUND, &count) != PORT_OK)
            count = 0;
    }
    for (i = 0; ok && i < count; ++i) {
        if (x86_binding_read(&w->st, found[i].id, &now) != PORT_OK || !now.unbound || now.service[0] ||
            !never_installed(w, found[i].id))
            continue;
        size = (DWORD)lstrlenA(found[i].id) + 1;
        added = 0;
        if (!elan_list(w, list, &length) || length + size >= ELAN_LIST - 1) {
            ok = 0;
            break;
        }
        if (!elan_listed(w, list, found[i].id)) {
            lstrcpyA(list + length, found[i].id);
            list[length + size] = 0;
            added = 1;
            if (!write_value(w, RECORD_KEY, ELAN_NODES, REG_MULTI_SZ, list, length + size + 1) ||
                !flush_record(w)) {
                ok = 0;
                break;
            }
        }
        t.id = found[i];
        code = 0;
        if (null_driver(w, &t, &code))
            forget_reinstall(w, &t);
        else if (added) {
            /* Nothing changed, also where Windows refused: removal has
             * nothing to forget. */
            list[length] = 0;
            ok = write_value(w, RECORD_KEY, ELAN_NODES, REG_MULTI_SZ, list, length + 1) && flush_record(w);
        }
    }
    HeapFree(GetProcessHeap(), 0, found);
    return ok;
}

/* The nodes Setup gave the null driver, where they still have none. 0 keeps
 * the record for another run. */
static int elan_nodes_back(struct work *w)
{
    static struct x86_binding now;
    static char list[ELAN_LIST];
    const char *id;
    SP_DEVINFO_DATA d;
    DWORD length;
    HDEVINFO h;
    if (!elan_list(w, list, &length))
        return 0;
    for (id = list; *id; id += lstrlenA(id) + 1) {
        h = open_device(w, id, &d);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_NO_SUCH_DEVINST)
                continue;
            return 0;
        }
        w->a.inf.destroy(h);
        if (x86_binding_read(&w->st, id, &now) != PORT_OK) {
            /* A service there is somebody's. */
            if (now.service[0])
                continue;
            return 0;
        }
        if (now.unbound && !now.service[0] && !remove_device(w, id))
            return 0;
    }
    return 1;
}

/* The started driver of a parent makes a child for each thing it found.
 * Each is bound at once, before Windows asks about it, and then its own
 * children. No child means that nothing is there, and the parent goes
 * back. A parent that waits for the restart makes them then. 1 done,
 * 0 failed. */
/* The I2C bus driver serves the controllers it has when it starts. One that
 * gets it after that shows its devices only after a restart, so that nothing
 * can be said about them now. */
static int will_be_late(struct work *w, unsigned parent)
{
    const struct target *t = &w->target[parent];
    unsigned i;
    if (!t->fresh)
        return 0;
    for (i = 0; i < w->targets; ++i)
        if (i != parent && w->target[i].role == X86_I2C && !w->target[i].shared &&
            (w->target[i].fresh ? i < parent && w->target[i].started : w->target[i].ours))
            return 1;
    return 0;
}

/* One that was found empty before is not asked about again: a repair would
 * ask for a restart every time. It keeps its driver when it is late, so a
 * device that came to it since still shows after the next start. */
static int found_empty(const struct work *w, const struct target *t)
{
    DWORD seen;
    return read_value(w, EMPTY_KEY, t->id.id, REG_DWORD, &seen, sizeof(seen), NULL) == 1;
}

static int late_controller(struct work *w, unsigned parent)
{
    if (w->target[parent].role != X86_I2C || w->target[parent].shared)
        return 0;
    /* A restart owed by this run or an earlier one, which Windows has not
     * made since. */
    return key_exists(w, BOOT_MARK) || will_be_late(w, parent);
}

/* The bus driver lists the ELAN node only with this setting. The value from before is in the
 * record, flushed, before the setting changes; removal puts it back. 1 done, 0 failed, and
 * *changed says that the running bus driver has not read it yet. */
#define ELAN_VALUE "I2cProtocolNodes"
#define ELAN_WAS "I2cProtocolNodesWas"   /* the value there was */
#define ELAN_NONE "I2cProtocolNodesNone" /* there was none */

static int elan_setting(struct work *w, int *changed)
{
    char path[SETUP_ROOT];
    DWORD now = 0, one = 1, stored;
    int had;
    *changed = 0;
    if (!join(path, sizeof(path), SERVICES_KEY, "plati2c\\Parameters"))
        return 0;
    had = read_value(w, path, ELAN_VALUE, REG_DWORD, &now, sizeof(now), NULL);
    if (had < 0)
        return 0;
    if (had && now == 1)
        return 1;
    if (read_value(w, RECORD_KEY, ELAN_WAS, REG_DWORD, &stored, sizeof(stored), NULL) != 1 &&
        read_value(w, RECORD_KEY, ELAN_NONE, REG_DWORD, &stored, sizeof(stored), NULL) != 1 &&
        (!(had ? write_value(w, RECORD_KEY, ELAN_WAS, REG_DWORD, &now, sizeof(now)) :
                 write_value(w, RECORD_KEY, ELAN_NONE, REG_DWORD, &one, sizeof(one))) || !flush_record(w)))
        return 0;
    /* A rerun before the restart finds the value set and no node yet. */
    if (!mark_unbooted(w) ||
        !write_value(w, path, ELAN_VALUE, REG_DWORD, &one, sizeof(one)) || !flush_system(w))
        return 0;
    *changed = 1;
    return 1;
}

static int elan_restore(struct work *w)
{
    char path[SETUP_ROOT], key[SETUP_ROOT];
    DWORD was = 0, none;
    int had = read_value(w, RECORD_KEY, ELAN_WAS, REG_DWORD, &was, sizeof(was), NULL);
    int added = read_value(w, RECORD_KEY, ELAN_NONE, REG_DWORD, &none, sizeof(none), NULL);
    if (had < 0 || added < 0 || !elan_nodes_back(w))
        return 0;
    if (!had && !added)
        return 1;
    if (!join(key, sizeof(key), SERVICES_KEY, "plati2c") ||
        !join(path, sizeof(path), SERVICES_KEY, "plati2c\\Parameters"))
        return 0;
    /* A bus driver that went took its settings along. */
    if (!key_exists(w, key))
        return 1;
    if (had)
        return write_value(w, path, ELAN_VALUE, REG_DWORD, &was, sizeof(was));
    return delete_value(w, path, ELAN_VALUE);
}

static int bind_children(struct work *w, unsigned parent, int waits)
{
    struct x86_instance *found;
    struct target *t;
    enum x86_role role = w->target[parent].role;
    unsigned mask = with_children(w, role), i, k, try, count, children = 0, before = 0;
    int ok = 1, restart, read = 0, held = 0, blind = 0;
    if (mask == (1U << role))
        return 1;
    if (w->elan && role == X86_I2C && !w->target[parent].shared) {
        int changed;
        if (!elan_setting(w, &changed)) {
            report(w, "The I2C bus setting could not be written for", w->target[parent].id.id);
            return 0;
        }
        /* The node is there after the next start, also where a rerun comes first. */
        if (changed || key_exists(w, BOOT_MARK))
            w->again = 1;
        if (!elan_nodes(w, parent)) {
            report(w, "The I2C bus setting could not be written for", w->target[parent].id.id);
            return 0;
        }
    }
    if (waits) {
        /* Windows asks for the restart itself; a late controller still has to
         * be looked at by the run after it. */
        if (late_controller(w, parent) && !found_empty(w, &w->target[parent]))
            w->again = 1;
        return 1;
    }
    found = HeapAlloc(GetProcessHeap(), 0, FOUND * sizeof(*found));
    if (!found)
        return 0;
    /* Until they are there and no more come. */
    for (try = 0; try < CHILD_TRIES && (!children || children != before); ++try) {
        /* The controllers were started together and share one wait. */
        if (try > 2 && !children && role == X86_I2C && !w->bus_tries)
            break;
        if (try)
            w->a.sleep(500);
        if (role == X86_I2C && w->bus_tries)
            --w->bus_tries;
        before = children;
        children = 0;
        read = 1;
        for (i = 0; i < X86_ROLE_COUNT; ++i)
            if (child_of(i, role) && applies(w, (enum x86_role)i) && !elan_off(w, i)) {
                if (x86_list(&w->st, child_id((enum x86_role)i), w->target[parent].id.id, found, FOUND,
                             &count) == PORT_OK)
                    children += count;
                else
                    read = 0;
            }
    }
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (child_of(i, role) && held_back(w, (enum x86_role)i)) {
            if (x86_list(&w->st, child_id((enum x86_role)i), w->target[parent].id.id, found, FOUND,
                         &count) != PORT_OK) {
                report(w, "The devices of this controller could not be read", w->target[parent].id.id);
                blind = 1;
            } else
                for (k = 0; k < count; ++k, held = 1)
                    report(w, KEY_HELD, found[k].id);
        }
    for (i = 0; children && i < X86_ROLE_COUNT; ++i) {
        if (!child_of(i, role) || !applies(w, (enum x86_role)i) || elan_off(w, i))
            continue;
        if (x86_list(&w->st, child_id((enum x86_role)i), w->target[parent].id.id, found, FOUND,
                     &count) != PORT_OK) {
            read = -1;
            ok = 0;
            continue;
        }
        for (k = 0; k < count; ++k) {
            t = add_target(w, found[k].id, (enum x86_role)i);
            if (!t) {
                read = -1;
                ok = 0;
                continue;
            }
            t->id = found[k];
            read_target(w, t);
            /* One that showed nothing before is left as it is, also with its
             * maker's driver: to try it again would end in another restart
             * every time. A node that a removal left with our service and no
             * driver gets the null driver; when that fails, it is bound and
             * looked at as a new one. */
            if (!t->ours && found_empty(w, t)) {
                int stale = same(t->now.service, services[t->role]) || (!t->readable && !has_inf(w, t));
                if (!stale || null_driver(w, t, NULL)) {
                    if (stale)
                        forget_reinstall(w, t);
                    note(w, "No input device on", t->id.id);
                    t->empty = 1;
                    continue;
                }
            }
            /* The row of a controller stands for every device on it, also one
             * that comes later. No other driver's owner is asked for here:
             * only the platform's former input drivers bind these IDs too, and
             * Setup does not run beside those (old_platform_input). */
            restart = w->out->restart;
            w->out->restart = 0;
            if ((!t->recorded && !record_device(w, t)) || !flush_record(w) || !take(w, t) ||
                !bind_children(w, (unsigned)(t - w->target), w->out->restart)) {
                ok = 0;
                report(w, "The driver was not installed for", t->id.id);
            }
            w->out->restart |= restart;
        }
    }
    w->target[parent].unseen = read != 1;
    if (children && role == X86_I2C && !w->target[parent].shared)
        settle_firmware(w, parent, found);
    HeapFree(GetProcessHeap(), 0, found);
    if (!children && !read) {
        /* That says nothing about what is there. */
        report(w, "The devices of this controller could not be read", w->target[parent].id.id);
        ok = 0;
    } else if (!children && role == X86_I2C && !w->target[parent].shared) {
        w->target[parent].bare = 1;
        w->target[parent].late = late_controller(w, parent);
        if (w->target[parent].late && !found_empty(w, &w->target[parent]))
            w->again = 1;
    } else if (!children && !w->target[parent].shared) {
        if (!held)
            report(w, role == X86_SMB ? "No touch pad was found on the controller" :
                      "The device is not a keyboard or pointing device", w->target[parent].id.id);
        /* A HID device keeps its node, without a driver: a removed one is
         * found anew at the next start. */
        w->target[parent].nothing = role == X86_HIDI;
        ok = give_back(w, &w->target[parent]);
        w->target[parent].empty = ok;
        /* One whose function this build holds back is looked at again. */
        if (ok && role == X86_HIDI && !held && !blind) {
            DWORD seen = 1;
            ok = write_value(w, EMPTY_KEY, w->target[parent].id.id, REG_DWORD, &seen, sizeof(seen));
        }
    }
    return ok;
}

/* Every image and service of the target's driver and of its children's;
 * later says that one waits for the start. */
static int place_all(struct work *w, unsigned target, int *later)
{
    enum x86_role role = w->target[target].role;
    unsigned i, mask = with_children(w, role);
    if (w->target[target].shared)
        mask &= ~(1U << role);
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & (1U << i)) && (i == (unsigned)role || first_of_service(i)) &&
            !place_driver(w, (enum x86_role)i, later))
            return 0;
    return 1;
}

/* One of these images is in place already. */
static int image_there(const struct work *w, unsigned target)
{
    unsigned i, mask = with_children(w, w->target[target].role);
    if (w->target[target].shared)
        mask &= ~(1U << w->target[target].role);
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & (1U << i)) && driver_there(w, (enum x86_role)i))
            return 1;
    return 0;
}

/* Every package of them. */
static int publish_all(struct work *w, unsigned target)
{
    enum x86_role role = w->target[target].role;
    unsigned i, mask = with_children(w, role);
    if (w->target[target].shared)
        mask &= ~(1U << role);
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((mask & (1U << i)) && !publish(w, (enum x86_role)i))
            return 0;
    return 1;
}

static void install(struct work *w)
{
    char com[8], now[SERIAL_TEXT * 4];
    unsigned i, first, failed = 0;
    int warn, other, pads, screens, agree, later = 0, mouse = 0, restart, settled, same_mouse, wait, renew, done;
    char inventory[SETUP_ROOT];
    unsigned count, reported = (unsigned)lstrlenA(w->out->report);
    struct target *t;
    w->screens = w->args->usb > 0;
    w->untried = w->args->untried_touch > 0;
    w->elan_recorded = read_value(w, RECORD_KEY, ELAN_TICK, REG_DWORD, &count, sizeof(count), NULL) == 1;
    w->elan = w->args->untried_elan > 0 || w->elan_recorded;
    w->apple = w->args->untried_apple > 0;
    w->serial_ask = w->args->serial;
    load_left(w);
    if (w->serial_ask > 0)
        serial_full(w->args->request.serial, w->asked);
plan:
    w->targets = w->wanted = 0;
    w->missing = NULL;
    w->out->report[reported] = 0;
    warn = other = pads = screens = 0;
    if (old_platform_input(w)) {
        finish(w, EXIT_REFUSED, REASON_OLD_PLATFORM_INPUT);
        return;
    }
    select_devices(w);
    trace_found(w);
    if (!serial_choose(w))
        return;
    if (!w->targets && !w->serial[0] && !w->serial_off) {
        w->ui->clear();
        plan_left(w);
        /* Only the boxes of the window can add something here. With none to
         * tick, the rows say why: not found, or another driver uses it. */
        if (window_there(w)) {
            if (w->serial_bad)
                put(w, "No touch screen can be used on this serial port.\r\n");
            else if (any_left(w))
                put(w, "No device is selected.\r\n");
            else if (!w->lefts)
                put(w, "No supported touch pad, touch screen or mouse was found\r\n");
            /* A port that cannot be used is shown with the way back to it;
             * without the question the wizard would end the run. */
            i = w->ui->log() ? (unsigned)ask_window(w, w->serial_bad) : 1U;
            if (i == 2) {
                trace(w, "Again: the choice changed, the plan is made again", NULL, NULL);
                goto plan;
            }
            if (!i) {
                finish(w, EXIT_REFUSED, REASON_CANCELLED);
                return;
            }
        } else if (w->lefts)
            w->ui->show(0);
        if (w->serial_bad) {
            finish(w, EXIT_REFUSED, REASON_SERIAL);
            return;
        }
        /* Without its INF a USB or I2C driver cannot look for its device:
         * the folder is at fault then, not the computer. */
        for (i = 0; i < X86_ROLE_COUNT && !w->missing; ++i)
            if ((SEARCHED_BY_INF & (1U << i)) && applies(w, (enum x86_role)i) && !w->pack[i].digest[0]) {
                w->missing = x86_packages[i].inf;
                report(w, "The driver package cannot be used", w->missing);
            }
        if (!w->missing) {
            report(w, any_left(w) ? "No device is selected" :
                      "No supported touch pad, touch screen or mouse was found", NULL);
            /* The line above says it; no file or setting was left alone. */
            w->out->explained = 1;
        }
        finish(w, EXIT_REFUSED, w->missing ? REASON_SOURCE : REASON_EVIDENCE);
        return;
    }
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (((w->wanted & (1U << i)) && waits_for_restart(w, (enum x86_role)i)) ||
            (!i && programs_wait(w))) {
            report(w, "An earlier removal finishes at the next start. Restart Windows, then run Setup again", NULL);
            finish(w, EXIT_REFUSED, REASON_PENDING);
            return;
        }
    if (newer_installed(w)) {
        report(w, "A newer version of RDC WinHID is installed. Remove it first", NULL);
        finish(w, EXIT_REFUSED, REASON_SOURCE);
        return;
    }
    /* Nothing is published or bound when every device runs on ours. */
    settled = 1;
    for (i = 0; i < w->targets; ++i)
        settled &= w->target[i].shared ||
                   (!parent_role(w->target[i].role) && !w->target[i].ours && found_empty(w, &w->target[i])) ||
                   (bound_to_ours(w, &w->target[i]) && placed(w, w->target[i].role));
    /* A repair after a HID device that showed nothing took the HID packages
     * away again brings them back, which is no change to the mouse. */
    same_mouse = settled;
    /* The devices on another installation's controller are not listed yet. */
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if (w->wanted & (1U << i)) {
            done = w->pack[i].published[0] && placed(w, (enum x86_role)i);
            settled &= done;
            same_mouse &= done || ((i == X86_HIDI || i == X86_HIDK || i == X86_HIDM) &&
                                   !w->pack[i].published[0] && key_exists(w, EMPTY_KEY));
        }
    for (i = 0; i < X86_ROLE_COUNT; ++i) {
        if (!(w->wanted & (1U << i)))
            continue;
        w->pack[i].prompt = !w->pack[i].digest[0] ? INF_REFUSE : settled ? INF_QUIET :
            x86_plan_prompt(&w->st, &x86_packages[i], w->unattended);
        if (w->pack[i].prompt == INF_REFUSE) {
            int question = w->unattended && w->pack[i].digest[0] &&
                x86_plan_prompt(&w->st, &x86_packages[i], 0) != INF_REFUSE;
            if (question)
                report(w, "Windows does not accept this driver without a question. Run Setup attended", x86_packages[i].inf);
            else
                report(w, "The driver package cannot be used", x86_packages[i].inf);
            if (w->pack[i].digest[0] && untrusted(w, &x86_packages[i])) {
                note_error(w, "Signature error", x86_trust_error());
                report(w, "Windows does not trust its signer. Add the certificate of this package as readme.txt describes, then run Setup again", NULL);
                w->out->explained = 1;
            }
            finish(w, EXIT_REFUSED, question ? REASON_CONSENT : REASON_SOURCE);
            return;
        }
        warn |= w->pack[i].prompt != INF_QUIET;
    }
    if (warn && !loads_ours(w)) {
        report(w, "Windows loads these drivers only in Test Mode. Turn it on as readme.txt describes, restart Windows, then run Setup again", NULL);
        w->out->explained = 1;
        finish(w, EXIT_REFUSED, REASON_SOURCE);
        return;
    }
    w->settled = settled;
    w->ui->clear();
    put(w, w->state == STATE_INSTALLING ? "An earlier installation was interrupted. Setup continues it.\r\n" :
           w->state == STATE_REMOVING ? "An earlier removal was interrupted. Setup installs again.\r\n" :
           "Setup installs the drivers for these devices.\r\n");
    for (i = 0; i < w->targets; ++i) {
        plan_target(w, &w->target[i]);
        pads |= w->target[i].role == X86_TPAD;
        screens |= w->target[i].role == X86_TOUCH || w->target[i].role == X86_TOUCH7;
        if (!foreign(w, &w->target[i]))
            continue;
        other = 1;
        put(w, "    This driver stops working while RDC WinHID is installed. Its own program can report an error when you log on. Removing RDC WinHID brings it back.\r\n");
    }
    if (pads)
        put(w, "If you connect another USB touch pad later, run Setup again.\r\n");
    if (screens)
        put(w, "If you connect another USB touch screen later, run Setup again.\r\n");
    if (w->serial_write) {
        put(w, "  Driver for serial touch screens\r\n    ");
        put(w, w->serial);
        put(w, "\r\n");
    }
    if (w->serial_bad)
        put(w, "No touch screen can be used on this serial port.\r\n");
    plan_left(w);
    if (warn)
        /* XP and Server 2003 show the Logo testing box; its button is named. */
        put(w, w->r->os_major == 5 && w->r->os_minor ?
            "Windows can warn that the driver has not passed Logo testing. Click Continue Anyway.\r\n" :
            "Windows can ask whether to install the driver. Continue the installation there.\r\n");
    if (other && w->unattended) {
        report(w, "Another product drives a device. Run Setup interactively to allow the change", NULL);
        finish(w, EXIT_REFUSED, REASON_CONSENT);
        return;
    }
    agree = agreed(w, "Install?\r\n", 1);
    if (agree < 0) {
        trace(w, "Again: the choice changed, the plan is made again", NULL, NULL);
        goto plan;
    }
    trace_chosen(w);
    if (!agree)
        return;
    if (w->serial_bad) {
        finish(w, EXIT_REFUSED, REASON_SERIAL);
        return;
    }

    /* The port can have changed hands while the question was open. */
    if (w->serial_write && (!serial_com(w->serial, com) || !serial_admit(w, com))) {
        /* A choice of an earlier run waits; one made now refuses. */
        if (w->serial_ask <= 0) {
            w->serial_write = 0;
            w->serial_waits = 1;
        } else {
            finish(w, EXIT_REFUSED, REASON_SERIAL);
            return;
        }
    }

    /* The record first. A record that cannot be written stops the run
     * before anything has changed. */
    for (i = 0; i < w->targets; ++i) {
        t = &w->target[i];
        if (t->shared)
            continue;
        /* The driver that comes back is the one replaced now. */
        if ((!t->recorded || foreign(w, t)) &&
            (!t->readable || !(t->recorded && t->ours ? record_filters(w, t) : record_device(w, t)))) {
            report(w, t->readable ? "The installation record could not be written" :
                      "The present driver could not be read", t->id.id);
            finish(w, EXIT_FAILED, t->readable ? REASON_RECORD : REASON_EVIDENCE);
            return;
        }
        t->added = !t->recorded;
        t->recorded = 1;
    }
    for (i = 0; i < X86_ROLE_COUNT; ++i)
        if ((w->wanted & (1U << i)) && !record_add_digest(w, (enum x86_role)i, w->pack[i].digest)) {
            finish(w, EXIT_FAILED, REASON_RECORD);
            return;
        }
    /* A tick that nothing can carry out is not kept. */
    if (w->elan && !w->elan_recorded && !own_bus(w)) {
        w->elan = 0;
        w->wanted &= ~(1U << X86_UELAN);
    }
    /* The /purge of a removal that is not gone on with is forgotten. */
    serial_save(w);
    if (!delete_value(w, SERIAL_RECORD, "Purge") || !save_left(w) || !serial_remember(w) || !record_state(w, "installing")) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return;
    }
    name_empty(w);
    if (!scan_published(w)) {
        report(w, "The INF folder could not be read", NULL);
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    first = w->targets;
    for (i = 0; i < first; ++i) {
        t = &w->target[i];
        wait = 0;
        /* A new image goes in before Windows knows its package. One that
         * replaces ours goes in after it: x64 loads it at any start from
         * then on and wants its catalog. */
        if (image_there(w, i) && !publish_all(w, i)) {
            ++failed;
            not_installed(w, t);
            continue;
        }
        if (!place_all(w, i, &wait)) {
            later |= wait;
            ++failed;
            report(w, "The driver file or service could not be placed", services[t->role]);
            continue;
        }
        if (wait) {
            later = 1;
            continue;
        }
        /* A child is bound with its parent, and an earlier run's again here. */
        if (!parent_role(t->role) && !t->ours)
            continue;
        restart = w->out->restart;
        w->out->restart = 0;
        /* Also after a cut, which can have come before the last removal. */
        renew = touch_role(t->role) && (w->state != STATE_INSTALLED || !bound_to_ours(w, t));
        done = publish_all(w, i);
        renew &= done;
        if (t->role == X86_I2C)
            t->fresh = !bound_to_ours(w, t);
        /* The restart that a late controller owes is marked before it is
         * bound: without the mark another run could judge it too early. */
        if (done && !t->shared && t->role == X86_I2C && will_be_late(w, i) && !found_empty(w, t))
            done = mark_unbooted(w);
        done = done && (t->shared || take(w, t));
        if (renew && !renew_parts(w, t->id.id)) {
            if (done)
                ++failed;
            report(w, "Windows did not find all parts of the device again. Run Setup again", t->id.id);
        }
        if (done) {
            /* The mouse's driver starts with Windows. */
            if (!same_mouse && t->role == X86_PS2)
                mouse = 1;
            t->waits = w->out->restart;
            if (parent_role(t->role) && t->role != X86_I2C && !bind_children(w, i, t->waits))
                ++failed;
            t->taken = t->role == X86_I2C;
            t->started = !t->waits;
        } else {
            ++failed;
            not_installed(w, t);
            t->failed = !w->out->restart;
        }
        w->out->restart |= restart;
    }
    w->bus_tries = CHILD_TRIES;
    for (i = 0; i < first; ++i)
        if (w->target[i].taken) {
            restart = w->out->restart;
            w->out->restart = 0;
            if (!bind_children(w, i, w->target[i].waits))
                ++failed;
            w->out->restart |= restart;
        }
    /* Many computers have I2C controllers for other things. One that shows
     * nothing gives its driver back, unless a restart is owed: then all of
     * them keep it, and the run after the restart judges them together. */
    for (i = 0; i < w->targets; ++i) {
        DWORD seen = 1;
        t = &w->target[i];
        if (!t->bare)
            continue;
        if (w->again || t->late) {
            t->unseen = 1;
            continue;
        }
        note(w, "No input device on", t->id.id);
        t->empty = give_back(w, t);
        if (!t->empty || !write_value(w, EMPTY_KEY, t->id.id, REG_DWORD, &seen, sizeof(seen)))
            ++failed;
    }
    if (w->again)
        later = 1;
    /* A package goes only when every device has been looked at: a later one,
     * also on another controller, may need it. */
    for (i = 0; i < w->targets; ++i)
        if (w->target[i].empty)
            drop_role(w, i);
    w->out->restart |= mouse;
    /* Older published copies go once no device needs them. */
    if (!failed && !later && scan_published(w))
        for (i = 0; i < w->owned_count; ++i)
            if (!w->owned[i].current && !missing_inf(w, w->owned[i].role) &&
                add_bound(w, w->owned[i].name, ALL_ROLES, &count) && !count &&
                !withdraw(w, w->owned[i].name)) {
                w->incomplete = 1;
                report(w, "An older driver package stays", w->owned[i].name);
            }
    /* What waits for the next start waits also beside a failure. */
    if (later) {
        report(w, "Restart Windows, then run Setup again to finish the installation", NULL);
        w->out->restart = 1;
    }
    if (failed) {
        if (w->declined)
            serial_back(w);
        forget_failed(w);
        /* A first installation that changed no device leaves nothing. */
        if (w->state == STATE_NONE && !w->unsettled && scan_published(w) && take_out(w, ALL_ROLES) &&
            elan_restore(w) && delete_tree(w, RECORD_KEY) && !w->bound)
            w->changed = 0;
        if (w->declined && (w->bound || w->changed)) {
            report(w, "Setup was cancelled. Some changes were already made. Run Setup again to finish, or remove RDC WinHID.", NULL);
            w->out->explained = 1;
            /* Part of the work is left; a restart asked for stays said. */
            finish(w, EXIT_PENDING, REASON_EVIDENCE);
            return;
        }
        finish(w, w->declined ? EXIT_REFUSED : EXIT_FAILED,
               w->declined ? REASON_CANCELLED : REASON_EVIDENCE);
        return;
    }
    if (later) {
        finish(w, EXIT_RESTART, REASON_PENDING);
        return;
    }
    /* The reader lets an old port go by itself; the restart makes sure. */
    if (w->serial_off)
        w->out->restart = 1;
    /* The port is written after the programs: a reader that could not be
     * installed leaves the old port in force. */
    if ((w->serial_off && !serial_restore(w)) || !install_programs(w) || !serial_apply(w)) {
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    /* A rerun finds its devices bound and copies nothing. */
    if (!flush_disk(w) || w->unwritten) {
        report(w, "The system disk could not be written. Run Setup again", NULL);
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    /* The worker and its inventory are in place and on the disk. When one
     * waits for the next start, a later run or the removal deletes this. */
    if (w->r->arch == ARCH_AMD64 && !w->pair_waits && join(inventory, sizeof(inventory), w->r->system_root, NEXT_INVENTORY))
        (void)remove_file(w, inventory);
    /* The record of a serial choice taken out goes last: until then a cut
     * run is run again. */
    if (!record_state(w, "installed") || (w->serial_off && !serial_forget(w))) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return;
    }
    /* A run that wrote nothing now: the port of an interrupted one, or of
     * Setup's own choice in force, must still be there. */
    if (w->serial_ask <= 0 && !w->serial_off && w->serial[0] &&
        (w->state != STATE_INSTALLED || (serial_stored(w, now, sizeof(now)) && same(now, w->serial))) &&
        (!serial_com(w->serial, com) || serial_port_there(w, com) != 1))
        w->serial_waits = 1;
    /* Also beside a restart: that alone does not give the screen its port. */
    if (w->serial_waits)
        finish(w, EXIT_PENDING, REASON_SERIAL);
    else if (w->incomplete && !w->out->restart)
        finish(w, EXIT_PENDING, REASON_EVIDENCE);
    else
        finish(w, w->out->restart ? EXIT_RESTART : EXIT_DONE, REASON_NONE);
}

/* Something that is not ours uses the installed bus driver: another driver
 * on a device the bus made, or one this removal would give back to it, the
 * platform's HID driver put in by hand, or a service that asks for the bus. Another installer's controller is seen where
 * the drivers are taken out. 1 used, 0 not, -1 cannot be told. Once the
 * controllers are given back, an entry that closed only now cannot be told:
 * the bus would stay with nothing left to remove it by. A second run that
 * finds the entry still closed leaves the bus on purpose, as the way out. */
static int bus_used(struct work *w, int given)
{
    char id[SETUP_ROOT], inf[SETUP_ROOT], path[SETUP_ROOT], name[SETUP_ROOT];
    char service[64];
    static char list[8192];             /* another product's can be long */
    static struct x86_binding was;
    char entry[SETUP_ROOT + 64];        /* a service name can be that long */
    SP_DEVINFO_DATA d;
    HDEVINFO h;
    HKEY key;
    DWORD index, type, length;
    LONG error;
    unsigned i;
    int found, used = 0;
    if (!join(path, sizeof(path), SERVICES_KEY, services[X86_I2C]))
        return -1;
    error = w->a.open(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_SUCCESS)
        w->a.close(key);
    else if (error == ERROR_FILE_NOT_FOUND)
        return 0;                       /* no bus driver, closed is not absent */
    if (join(path, sizeof(path), SERVICES_KEY, "plathidi") && key_exists(w, path))
        return 1;
    h = w->a.inf.get_class(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    for (index = 0; !used && index < WALK_LIMIT; ++index) {
        real_zero(&d, sizeof(d));
        d.cbSize = sizeof(d);
        if (!w->a.inf.enum_device(h, index, &d)) {
            used = GetLastError() == ERROR_NO_MORE_ITEMS ? 0 : -1;
            break;
        }
        real_zero(id, sizeof(id));
        if (!w->a.inf.instance(h, &d, id, sizeof(id), NULL)) {
            used = -1;
            break;
        }
        id[8] = 0;                      /* the bus driver's own enumerator */
        if (!same(id, "PLATI2C\\"))
            continue;
        if (!w->a.inf.instance(h, &d, id, sizeof(id), NULL)) {
            used = -1;
            break;
        }
        /* The driver it had before ours comes back to it. */
        if (earlier(w, id, inf, &was) && inf[0] && !stock_inf(inf) && !find_owned(w, inf) &&
            inf_path(w, inf, path) && GetFileAttributesA(path) != (DWORD)-1) {
            used = 1;
            break;
        }
        real_zero(service, sizeof(service));
        type = length = 0;
        if (!w->a.property(h, &d, SPDRP_SERVICE, &type, (PBYTE)service, sizeof(service) - 1, &length)) {
            /* A name longer than any of ours is another's; no name is none. */
            error = (LONG)GetLastError();
            used = error == ERROR_INSUFFICIENT_BUFFER ? 1 : error == ERROR_INVALID_DATA ? 0 : -1;
            continue;
        }
        if (type != REG_SZ || !service[0])
            continue;
        for (i = 0; i < X86_ROLE_COUNT && !same(service, services[i]); ++i)
            ;
        found = i < X86_ROLE_COUNT ? device_inf(w, h, &d, inf) : 0;
        /* A child of ours whose driver key cannot be read may be another's. */
        used = found < 0 ? -1 :
               i == X86_ROLE_COUNT || (found == 1 && !stock_inf(inf) && !find_owned(w, inf));
    }
    /* A walk that never came to the end says nothing about the rest. */
    if (!used && index == WALK_LIMIT)
        used = -1;
    w->a.inf.destroy(h);
    for (index = 0; !used; ++index) {
        if (w->a.open(HKEY_LOCAL_MACHINE, SERVICES_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
            return -1;
        error = w->a.enum_key(key, index, name, sizeof(name));
        w->a.close(key);
        if (error == ERROR_NO_MORE_ITEMS)
            break;
        if (error != ERROR_SUCCESS || index >= WALK_LIMIT)
            return -1;
        /* None of ours asks for it, so a name of ours says nothing. */
        if (!join(entry, sizeof(entry), SERVICES_KEY, name))
            return -1;
        error = w->a.open(HKEY_LOCAL_MACHINE, entry, 0, KEY_QUERY_VALUE, &key);
        if (error == ERROR_SUCCESS) {
            real_zero(list, sizeof(list));
            length = sizeof(list) - 2;
            error = w->a.query(key, "DependOnService", NULL, &type, (LPBYTE)list, &length);
            w->a.close(key);
        }
        else if (error == ERROR_ACCESS_DENIED && !given)
            error = ERROR_MORE_DATA;    /* closed to us, as a key can be */
        /* One that is closed to us or too long to hold can name the bus. */
        if (error == ERROR_SUCCESS)
            used = listed(list, services[X86_I2C]);
        else if (error == ERROR_MORE_DATA)
            used = 1;
        else if (error != ERROR_FILE_NOT_FOUND)
            used = -1;
    }
    return used;
}

/* The bus stays for whoever uses it, with its package and its controllers,
 * which are then not ours any more. Zero when that cannot be told. */
static int leave_bus(struct work *w, int given)
{
    unsigned i;
    int used = w->others ? 0 : bus_used(w, given);
    if (used < 1)
        return !used;
    note(w, "Another installation uses the driver", services[X86_I2C]);
    w->others = 1;
    for (i = 0; i < w->targets;)
        if (w->target[i].role == X86_I2C)
            w->target[i] = w->target[--w->targets];
        else
            ++i;
    return scan_published(w);
}

/* A driver that did not start: the codes of start_failed, on a present
 * device that runs on ours. */
static int not_started(struct work *w, struct target *t)
{
    read_target(w, t);
    return t->readable && t->ours && !gone(w, t->id.id) && start_failed(w, t);
}

/* SETUP /restore, from the status program's message: those devices go back to
 * the driver Windows had, after a question. A device that is away, or that
 * works, is not touched. */
static void restore(struct work *w)
{
    static unsigned char failing[TARGETS];
    DWORD root;
    unsigned i, count, found = 0;
    int failed = 0;
    if (w->state != STATE_INSTALLED) {
        finish(w, EXIT_REFUSED, REASON_REQUEST);
        return;
    }
    if (!add_bound(w, NULL, ALL_ROLES, &count)) {
        report(w, "The installed drivers could not be read", NULL);
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    add_recorded(w);
    w->ui->clear();
    put(w, "Setup gives these devices back to Windows, as their driver did not start.\r\n");
    for (i = 0; i < w->targets; ++i) {
        failing[i] = (unsigned char)not_started(w, &w->target[i]);
        if (failing[i]) {
            ++found;
            put(w, "    ");
            put(w, w->target[i].id.id);
            put(w, "\r\n");
        }
    }
    if (!found) {
        w->ui->clear();
        finish(w, EXIT_DONE, REASON_NONE);
        return;
    }
    if (!agreed(w, "Give back?\r\n", 0))
        return;
    /* The question can have been open for long: each is looked at again. */
    for (i = 0; i < w->targets; ++i)
        if (failing[i] && not_started(w, &w->target[i]) && !give_back(w, &w->target[i])) {
            failed = 1;
            report(w, "The driver could not be given back for", w->target[i].id.id);
        }
    /* A device taken out of the tree is looked for again, as in a removal. */
    if (w->detect && !w->a.locate(&root, NULL, 0))
        w->a.reenumerate(root, 0);
    if (!flush_system(w) || !flush_disk(w) || w->unwritten)
        failed = 1;
    if (failed)
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
    else
        finish(w, w->out->restart ? EXIT_RESTART : EXIT_DONE, REASON_NONE);
}

static void uninstall(struct work *w)
{
    static struct x86_binding was;
    char inf[SETUP_ROOT];
    unsigned i, j, count;
    DWORD root, purge;
    int failed = 0, given = 0;
    if (w->state == STATE_NONE) {
        report(w, "RDC WinHID is not installed", NULL);
        finish(w, EXIT_REFUSED, REASON_REQUEST);
        return;
    }
    if (!scan_published(w) || !add_bound(w, NULL, ALL_ROLES, &count)) {
        report(w, "The installed drivers could not be read", NULL);
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    add_recorded(w);
    if (!leave_bus(w, 0)) {
        report(w, "The installed drivers could not be read", NULL);
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    w->ui->clear();
    put(w, "Setup removes the RDC WinHID drivers from these devices.\r\n");
    for (i = 0; i < w->targets; ++i) {
        read_target(w, &w->target[i]);
        plan_target(w, &w->target[i]);
    }
    if (serial_recorded(w, inf) == 1) {
        put(w, "  Driver for serial touch screens\r\n    ");
        put(w, inf);
        put(w, "\r\n");
    }
    for (i = 0; w->unattended && i < w->targets; ++i)
        if (earlier(w, w->target[i].id.id, inf, &was) && !stock_inf(inf) &&
            !find_owned(w, inf)) {
            report(w, "Another product's driver comes back, and its installer can ask. Run Setup attended", inf);
            finish(w, EXIT_REFUSED, REASON_CONSENT);
            return;
        }
    if (!agreed(w, "Remove?\r\n", 0))
        return;
    /* A /purge that is cut stays one for the run that goes on. */
    purge = 1;
    w->serial_purge = w->args->request.purge ||
        read_value(w, SERIAL_RECORD, "Purge", REG_DWORD, &root, sizeof(root), NULL) == 1;
    if (w->serial_purge && key_exists(w, SERIAL_RECORD) &&
        !write_value(w, SERIAL_RECORD, "Purge", REG_DWORD, &purge, sizeof(purge))) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return;
    }
    if (!record_state(w, "removing")) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return;
    }
    name_empty(w);
    /* Children before the device that made them, and the bus's controllers
     * last: a driver given back can run on the bus, or bring a service that
     * asks for it. */
    for (j = DEPTH + 1; j--;)
        for (i = 0; i < w->targets; ++i) {
            if ((w->target[i].role == X86_I2C ? 0 : depth(w->target[i].role) + 1) != j)
                continue;
            if (!j) {
                count = w->targets;
                if (!leave_bus(w, given)) {
                    failed = 1;
                    report(w, "The installed drivers could not be read", NULL);
                    break;
                }
                if (w->targets != count)
                    break;              /* the controllers stay */
            }
            if (!give_back(w, &w->target[i])) {
                failed = 1;
                report(w, "The driver could not be given back for", w->target[i].id.id);
            }
            /* One that failed can have changed the binding too. */
            if (!j)
                given = 1;
        }
    /* A driver given back can have brought a service that asks for the bus. */
    if (!failed && !leave_bus(w, 1)) {
        failed = 1;
        report(w, "The installed drivers could not be read", NULL);
    }
    if (!failed)
        failed = !take_out(w, ALL_ROLES);
    if (!failed)
        failed = !elan_restore(w);
    if (!failed)
        failed = !serial_leaving(w) || !serial_restore(w) || !remove_programs(w) || !flush_system(w);
    if (!failed && (!flush_disk(w) || w->unwritten)) {
        report(w, "The system disk could not be written. Run Setup again", NULL);
        failed = 1;
    }
    if (failed) {
        finish(w, EXIT_FAILED, REASON_EVIDENCE);
        return;
    }
    w->out->restart = 1;
    if (w->detect && !w->a.locate(&root, NULL, 0))
        w->a.reenumerate(root, 0);
    if (!delete_tree(w, RECORD_KEY)) {
        finish(w, EXIT_FAILED, REASON_RECORD);
        return;
    }
    finish(w, EXIT_RESTART, REASON_NONE);
}

void inf_setup_run(struct real_system *r, const struct setup_args *args,
                   const struct inf_setup_ui *ui, struct inf_setup_result *out)
{
    static struct work work;
    struct setup_system access;
    struct work *w = &work;
    BOOL old = FALSE;
    enum setup_status locked;
    real_zero(w, sizeof(*w));
    real_zero(out, sizeof(*out));
    w->r = r;
    w->args = args;
    w->ui = ui;
    w->out = out;
    w->st.r = r;
    w->unattended = args->request.mode == SETUP_UNATTENDED;
    w->qualified = inf_setup_roles ? inf_setup_roles :
                   r->family == SETUP_NT_X64 ? QUALIFIED_X64 : QUALIFIED_X86;
    finish(w, EXIT_REFUSED, REASON_UNQUALIFIED);
    if (!w->qualified || !load(w))
        return;
    real_zero(&access, sizeof(access));
    if (!real_setup_access(r, &access)) {
        finish(w, EXIT_REFUSED, REASON_ACCESS);
        return;
    }
    locked = real_lock(r);
    if (locked != PORT_OK && locked != PORT_PENDING) {
        finish(w, locked == PORT_CONFLICT ? EXIT_REFUSED : EXIT_FAILED,
               locked == PORT_CONFLICT ? REASON_CONCURRENT : REASON_ACCESS);
        return;
    }
    if (w->unattended && w->a.inf.mode)
        old = w->a.inf.mode(TRUE);
    if (!record_load(w))
        finish(w, EXIT_FAILED, REASON_RECORD);
    else {
        if (w->ui->detail) {
            char version[32];
            if (w->state == STATE_NONE)
                trace(w, "Start: no earlier installation", NULL, NULL);
            else
                trace(w, "Start: over installed version ",
                      read_value(w, RECORD_KEY, "Version", REG_SZ, version, sizeof(version), NULL) == 1 ?
                      version : "unknown", w->state == STATE_INSTALLED ? NULL : ", an earlier run was cut off");
        }
        w->others = others_bus(w);
        read_package(w);
        if (!scan_published(w)) {
            report(w, "The INF folder could not be read", NULL);
            finish(w, EXIT_FAILED, REASON_EVIDENCE);
        } else if (args->restore)
            restore(w);
        else if (args->request.operation == SETUP_UNINSTALL ||
                   ((args->recover || args->resume || args->verify) && w->state == STATE_REMOVING))
            uninstall(w);
        else if ((args->request.operation == SETUP_UPGRADE || args->recover || args->resume ||
                  args->verify) && w->state == STATE_NONE)
            finish(w, EXIT_REFUSED, REASON_REQUEST);
        else
            install(w);
    }
    if (w->unattended && w->a.inf.mode)
        w->a.inf.mode(old);
}
