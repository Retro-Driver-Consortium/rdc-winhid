/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host tests of the 95, 98 and Me Setup engine (record 0033 section 11)
   against the fake system of t_s9xfak.c. Built once per folder:
   t_s9x.exe <repository root> <platform checkout> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "t_s9xfak.h"
#include "../s9xview.h"

static unsigned passed, failed;
static const char *repo, *platdir;

#define CHECK(expr, label) do { \
    if (expr) passed++; \
    else { failed++; fprintf(stderr, "FAIL: %s (line %d)\n", label, __LINE__); } \
} while (0)

#define WIN "C:\\WINDOWS"
#define SYS WIN "\\SYSTEM"
/* CHOSEN: every installation goes into a folder the user chose, by its 8.3
   name (record 0050). */
#ifdef CHOSEN
#define INST_NAME "E:\\My Tools\\RDC WinHID"
#define INST "E:\\MYTOOL~1\\RDCWIN~1"
#else
#define INST_NAME "C:\\RDCHID"
#define INST "C:\\RDCHID"
#endif
#define KITROOT "D:\\KIT"
#ifdef S9X_FAMILY_95
#define KIT KITROOT "\\95"
#define KITREL "95/"
#define OTHER_SETUP "98-me\\SETUP.EXE"
#define VERSION "4.00.1111"
#else
#define KIT KITROOT "\\98-ME"
#define KITREL "98-me/"
#define OTHER_SETUP " 95\\SETUP.EXE"
#define VERSION "4.10.2222"
#endif

#define ENUM_PS2 "Enum\\BIOS\\*PNP0F13\\00"
#define PS2 "BIOS\\*PNP0F13\\00"
#define CLASS "System\\CurrentControlSet\\Services\\Class\\"
#define SMB "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31\\3&61AAA01&0&FB"
#define TOUCH "USB\\VID_0430&PID_056A\\5&1234&0&1"
#define PAD "USB\\VID_045E&PID_028E\\6&22&0&2"
#define LPSS "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21\\3&61AAA01&0&A8"

static struct fake fk;
static struct s9x_sys sys;
static struct s9x_env env;
static struct s9x_options opt;
static char out[65536];
static unsigned outlen;

static void ui_out(void *ctx, const char *text)
{
    size_t n = strlen(text);
    (void)ctx;
    if (outlen + n + 1 < sizeof(out)) {
        memcpy(out + outlen, text, n);
        outlen += (unsigned)n;
        out[outlen] = 0;
    }
}

/* Runs while consent is pending, as another program could. */
static void (*confirm_hook)(void);

static int back_times; /* "< Back" on the plan so many times */

/* The plan the window's Summary showed last. */
static char confirm_plan[8192];

/* After "the system changed": the user cancels, unless a test agrees. */
static int confirms, told, agree_again, back_at;

static void ui_tell(void *ctx, const char *text)
{
    if (!strcmp(text, "The system changed; review the plan again.")) told++;
    ui_out(ctx, text);
}

static int ui_confirm(void *ctx, const char *plan)
{
    (void)ctx;
    strncpy(confirm_plan, plan, sizeof(confirm_plan) - 1);
    ++confirms;
    if (told && !agree_again) return 0;
    if (confirms == back_at) return S9X_BACK;
    if (confirm_hook) confirm_hook();
    if (back_times) {
        --back_times;
        return S9X_BACK;
    }
    return 1;
}

static int restarts_asked;

static int ui_restart(void *ctx, const char *why)
{
    (void)ctx;
    (void)why;
    ++restarts_asked;
    return 0;
}

/* The user's clicks in the dialog: the rows changed, then Next, or Cancel.
   Used with opt.yes off only, as the engine asks then. */
static unsigned clicks;
static const int *click_order; /* or these rows in turn, up to -1 */
static int click_cancel, click_shown;
/* The serial row's clicks: -1 none, 0 the box cleared, 1 ticked. */
static int serial_click = -1, serial_seen_on, serial_seen_usable;
static int serial_twice; /* and then the other way */
/* The I2C row: -1 none, 0 cleared, 1 ticked. */
static int i2c_click = -1, i2c_seen_on, i2c_seen_offered;
static const char *serial_click_port, *serial_click_ctl;
/* The untried row: -1 none, 0 cleared, 1 ticked. */
static int untried_click = -1, untried_rows;
static int untried_at;                   /* which of the untried rows is clicked and read */
static int untried_dance;                /* tick, the touch row off and on, clear */
static char dance_mark;
static struct s9x_untried untried_seen;
static char serial_seen_port[8], serial_seen_ctl[16];

/* The row of the Devices page to tick or untick, by its name. */
static const char *conn_name;
static int conn_tick;

/* The page as it is shown: the ticked rows by name, then "serial". */
static char seen_on[512];
static char conn_detail[2048];    /* the found lines of every row */

/* The connection rows and the serial reason the Devices page showed. */
static struct { char label[80], detail[600]; int found, usable; } page[16];
static int page_rows;
static const char *page_serial_why;

static void see_rows(struct s9x_eng *e)
{
    static struct s9x_conn row;
    static char port[8], controller[16];
    int k, on, usable;

    seen_on[0] = 0;
    page_rows = 0;
    page_serial_why = s9x_serial_why(e);
    for (k = 0; k < s9x_conn_count(e); k++) {
        s9x_conn_row(e, k, &row);
        if (page_rows < 16) {
            strncpy(page[page_rows].label, row.label, sizeof(page[0].label) - 1);
            strncpy(page[page_rows].detail, row.detail, sizeof(page[0].detail) - 1);
            page[page_rows].found = row.found;
            page[page_rows++].usable = row.usable;
        }
        if (strlen(conn_detail) + strlen(row.detail) < sizeof(conn_detail)) strcat(conn_detail, row.detail);
        if (row.on) {
            strcat(seen_on, row.label);
            strcat(seen_on, ";");
        }
    }
    s9x_serial_row(e, &on, &usable, port, controller);
    if (on) strcat(seen_on, "serial;");
}

/* The page starts clear: the user first ticks the rows of what the computer
   has or may have, not an I2C bus that cannot be listed. 0: no such clicks. */
static int tick_found = 1, found_ticked; /* once in a run */

static int ui_choose(void *ctx, struct s9x_eng *e)
{
    int k;
    (void)ctx;
    click_shown++;
    see_rows(e);
    for (k = 0; tick_found && !found_ticked && k < s9x_conn_count(e); k++) {
        static struct s9x_conn row;
        s9x_conn_row(e, k, &row);
        if (row.usable && !row.on && (row.found > 0 || (row.found < 0 && !strstr(row.label, "I2C"))))
            s9x_conn_toggle(e, k, 1);
    }
    found_ticked = 1;
    if (conn_name) {
        static struct s9x_conn row;
        s9x_conn_mode(e);
        for (k = 0; k < s9x_conn_count(e); k++) {
            s9x_conn_row(e, k, &row);
            if (!strcmp(row.label, conn_name)) s9x_conn_toggle(e, k, conn_tick);
        }
    }
    for (k = 0; k < RK_KIND_COUNT; k++)
        if (clicks & RK_BIT(k)) s9x_row_toggle(e, k);
    for (k = 0; click_order && click_order[k] >= 0; k++) s9x_row_toggle(e, click_order[k]);
    untried_rows = s9x_untried_count(e);
    if (untried_rows) s9x_untried_row(e, untried_at, &untried_seen);
    if (untried_rows && untried_click >= 0) s9x_untried_choose(e, untried_at, untried_click);
    if (untried_rows && untried_dance) {
        s9x_untried_choose(e, 0, 1);
        s9x_row_toggle(e, RK_K_TOUCH);
        s9x_row_toggle(e, RK_K_TOUCH);
        s9x_untried_choose(e, 0, 0);
        dance_mark = s9x_row_mark(e, RK_K_TOUCH);
    }
    s9x_i2c_row(e, &i2c_seen_on, &i2c_seen_offered);
    /* As the window: the box of the I2C row. */
    for (k = 0; i2c_click >= 0 && k < s9x_conn_count(e); k++) {
        static struct s9x_conn row;
        s9x_conn_row(e, k, &row);
        if (strstr(row.label, "I2C")) s9x_conn_toggle(e, k, i2c_click);
    }
    s9x_serial_row(e, &serial_seen_on, &serial_seen_usable, serial_seen_port, serial_seen_ctl);
    if (serial_click >= 0) s9x_serial_choose(e, serial_click, serial_click_port, serial_click_ctl);
    if (serial_click >= 0 && serial_twice)
        s9x_serial_choose(e, !serial_click, serial_click_port, serial_click_ctl);
    return !click_cancel;
}

static int asked_installs; /* what the engine said the last plan asked about does */
static void ui_asks(void *ctx, int installs)
{
    (void)ctx;
    asked_installs = installs;
}

static const struct s9x_ui ui = { 0, ui_out, ui_confirm, ui_restart, ui_choose, 0, 0, ui_tell,
                                  ui_asks };

/* /ADD: and /DROP: as the entry's parser fills them. */
static void add_kinds(unsigned kinds)
{
    opt.sw.seen_add = 1;
    opt.sw.add = kinds;
}

static void drop_kinds(unsigned kinds)
{
    opt.sw.seen_drop = 1;
    opt.sw.drop = kinds;
}

/* The kind the folder's USB row serves. */
#ifdef S9X_FAMILY_95
#define UROW RK_K_TOUCH
#else
#define UROW RK_K_GAMEPAD
#endif
#define UKIND RK_BIT(UROW)
/* On 95 the USB screen brings RDCHID.VXD and RDCMOU.DRV itself (record 0040). */
#define USB_DRIVER (UROW == RK_K_TOUCH)

static char *load(const char *dir, const char *name)
{
    char path[600];
    FILE *f;
    long n;
    char *t;
    sprintf(path, "%s/%s", dir, name);
    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "missing fixture %s\n", path);
        exit(3);
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    t = malloc((size_t)n + 1);
    fread(t, 1, (size_t)n, f);
    t[n] = 0;
    fclose(f);
    return t;
}

/* An NE image whose module description carries the version
   (record 0019 section 9.2). */
static void ne_file(const char *path, const char *desc, const char *salt)
{
    unsigned char b[0x140];
    size_t n = strlen(desc);
    memset(b, 0, sizeof(b));
    b[0] = 'M';
    b[1] = 'Z';
    b[0x3c] = 0x40;
    b[0x40] = 'N';
    b[0x41] = 'E';
    b[0x40 + 0x2c] = 0x80;
    b[0x80] = (unsigned char)n;
    memcpy(b + 0x81, desc, n);
    memcpy(b + 0x100, salt, strlen(salt));
    fake_file(&fk, path, b, sizeof(b));
}

static char *rdcmou, *rdcsmbd, *rdctoucw, *rdctch9x, *rdctch9u, *rdcupad9, *rdcupadw, *rdcutp9x, *rdcutap9, *rdcutpw, *platdev_pin, *platdev_win4g, *platdev_free, *hiddev, *smbvend;

/* The bus INF as platform builds before the client-free one had it: it also
   copies WIN4G.VXD, which this kit does not carry. */
static char *with_win4g(const char *inf)
{
    static const char source[] = "\nPLAT.VXD=1", copy[] = "\n[PLATDEV.Copy]";
    const char *s = strstr(inf, source), *c = strstr(inf, copy);
    char *t = malloc(strlen(inf) + 40);
    if (strstr(inf, "\nWIN4G.VXD") || !s || !c || c < s) {
        fprintf(stderr, "PLATDEV.INF is not the client-free one: the platform checkout is not at src/platform.commit\n");
        exit(3);
    }
    sprintf(t, "%.*s\nWIN4G.VXD=1\r%.*s%s\r\nWIN4G.VXD%s", (int)(s - inf), inf, (int)(c - s), s, copy,
            c + sizeof(copy) - 1);
    return t;
}

/* rdctch9u.inf as mktestinf.py writes it: the untried ids alone in the models. */
static char *untried_inf(const char *inf)
{
    static const char first[] = "%DeviceName% = RDC_Install, USB\\VID_04F3&PID_2D4A",
                      last[] = "%ScreenName% = RDC_Install, USB\\RDCTOUCH_PICK";
    static const char mine[] = "%DeviceName% = RDC_Install, USB\\VID_0EEF&PID_0001";
    const char *a = strstr(inf, first), *b = strstr(inf, last);
    char *t = malloc(strlen(inf) + sizeof(mine));
    if (!a || !b) exit(3);
    sprintf(t, "%.*s%s%s", (int)(a - inf), inf, mine, b + sizeof(last) - 1);
    return t;
}

static void kit_file(const char *name, const char *content)
{
    char p[300];
    sprintf(p, KIT "\\%s", name);
    fake_text(&fk, p, content);
}

/* SHA256.TXT for every file of the kit folder (record 0019 9.1). */
static void kit_sums(void)
{
    char *t = calloc(1, 65536);
    unsigned i;
    for (i = 0; i < FMAX_FILES; i++) {
        struct ffile *x = &fk.files[i];
        char hex[65];
        if (!x->used || _strnicmp(x->path, KIT "\\", strlen(KIT) + 1)) continue;
        s9x_hash_mem(x->data, x->len, hex);
        sprintf(t + strlen(t), "%s  %s%s\r\n", hex, KITREL, x->path + strlen(KIT) + 1);
    }
    for (i = 0; i < FMAX_FILES; i++) {
        struct ffile *x = &fk.files[i];
        char hex[65];
        if (!x->used || _strnicmp(x->path, KITROOT "\\TOOLS\\", strlen(KITROOT) + 7)) continue;
        s9x_hash_mem(x->data, x->len, hex);
        sprintf(t + strlen(t), "%s  tools/%s\r\n", hex, x->path + strlen(KITROOT) + 7);
    }
    for (i = 0; i < 2; i++) {
        static const char *const texts[2] = { "README.TXT", "SETTINGS.TXT" };
        struct ffile *x;
        char hex[65], path[MAX_PATH];
        sprintf(path, KITROOT "\\%s", texts[i]);
        if ((x = fake_find(&fk, path)) == 0) continue;
        s9x_hash_mem(x->data, x->len, hex);
        sprintf(t + strlen(t), "%s  %s\r\n", hex, texts[i]);
    }
    fake_text(&fk, KITROOT "\\SHA256.TXT", t);
    free(t);
}

#ifdef S9X_FAMILY_95
#define WDMDIR WIN "\\WINWDM"
/* rdc-winwdm as its Setup leaves it: its own folder, no version in the
   file, and the version in its Add/Remove entry. */
static void wdmkit_is(const char *version)
{
    fake_reg_str(&fk, "System\\CurrentControlSet\\Services\\VxD\\WDMKIT", "StaticVxD", WDMDIR "\\WINWDM.386");
    fake_text(&fk, WDMDIR "\\WINWDM.386", "winwdm");
    fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\WdmKit", "DisplayVersion", version);
}

static void wdmkit(void)
{
    wdmkit_is("1.5");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
}
#endif

/* Devices that are there: Windows finds each again at a start. */
static int usb_plugged, bus_there;

static int rec_present(void);
static void base(int client_free_i2c)
{
    usb_plugged = bus_there = 0;
    fake_free(&fk);
    fake_init(&fk, &sys);
    memset(&env, 0, sizeof(env));
    strcpy(env.windir, WIN);
    strcpy(env.sysdir, SYS);
    strcpy(env.sysdrive, "C:");
    strcpy(env.kitdir, KIT);
    strcpy(env.kitroot, KITROOT);
    strcpy(env.version_number, VERSION);
    env.usb_screens_95 = env.usb_screens_me = 1;
    memset(&opt, 0xff, sizeof(opt));
    memset(&opt.sw, 0, sizeof(opt.sw));
    opt.folder[0] = 0;
    opt.log_path = 0;
    opt.yes = 1;
    outlen = 0;
    out[0] = 0;

    fake_text(&fk, WIN "\\SYSTEM.INI",
              "[boot]\r\nshell=Explorer.exe\r\nmouse.drv=mouse.drv\r\n"
              "[boot.description]\r\nmouse.drv=Standard mouse\r\n"
              "[386Enh]\r\nmouse=*vmouse, msmouse.vxd\r\ndevice=*vpd\r\n");
    fake_text(&fk, WIN "\\WIN.INI", "[windows]\r\nload=\r\nrun=\r\n[Desktop]\r\nWallpaper=(None)\r\n");
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    fake_text(&fk, SYS "\\MSMOUSE.VXD", "Windows mouse");

    fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", VERSION);
    fake_reg_str(&fk, S9X_RUNONCE_KEY, "Other", "other.exe");
    fake_reg_str(&fk, S9X_RUN_KEY, "Other", "other.exe");
    fake_reg_str(&fk, "System\\CurrentControlSet\\Services\\VxD\\VMOUSE", "StaticVxD", "*vmouse");
    fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Other",
                 "DisplayName", "Other");
    fake_device(&fk, PS2, "*PNP0F13", 1);
    fake_reg_str(&fk, ENUM_PS2, "Driver", "Mouse\\0000");
    fake_reg_str(&fk, ENUM_PS2, "DeviceDesc", "Standard PS/2 Port Mouse");
    fake_reg_str(&fk, ENUM_PS2, "Mfg", "(Standard mouse types)");
    fake_reg_str(&fk, ENUM_PS2, "Class", "Mouse");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DriverDesc", "Standard PS/2 Port Mouse");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfPath", "MSMOUSE.INF");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfSection", "PS2_Inst");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "ProviderName", "Microsoft");
    fake_device(&fk, "Root\\*PNP0C01\\0000", "*PNP0C01", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0C01\\0000", "Driver", "System\\0000");
    fake_reg_str(&fk, CLASS "System\\0000", "DriverDesc", "System board");
    fake_reg_str(&fk, CLASS "System\\0000", "InfPath", "MACHINE.INF");
    fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
    fake_text(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDCLASS.SYS", "Windows' own");
    fake_text(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDPARSE.SYS", "Windows' own");

    kit_file("RDCHID.VXD", "RDCHID VxD 1.0");
    {
        char p[300];
        sprintf(p, KIT "\\RDCMOU.DRV");
        ne_file(p, "RDC WinHID mouse driver 1.0.0.0", "a");
        sprintf(p, KIT "\\RDCWHL.EXE");
        ne_file(p, "RDC WinHID wheel helper 1.0.0.0", "b");
    }
    kit_file("RDCMOU.INF", rdcmou);
    kit_file("RDCSMBD.INF", rdcsmbd);
    kit_file("RDCHDI.EXE", "helper");
    kit_file("SETUP.EXE", "setup");
#ifdef S9X_FAMILY_95
    kit_file("RDCTOUCH.SYS", "touch minidriver");
    kit_file("RDCTOUCW.INF", rdctoucw);
    kit_file("RDCUPAD.SYS", "pad minidriver");
    kit_file("RDCUPADW.INF", rdcupadw);
    kit_file("RDCUPAD.VXD", "pad joysticks");
    kit_file("RDCUTPAD.SYS", "touch pad minidriver");
    kit_file("RDCUTPW.INF", rdcutpw);
#else
    kit_file("RDCTOUCH.SYS", "touch minidriver");
    kit_file("RDCTCH9X.INF", rdctch9x);
    kit_file("RDCTCH9U.INF", rdctch9u);
    kit_file("RDCUPAD.SYS", "pad minidriver");
    kit_file("RDCUPAD9.INF", rdcupad9);
    kit_file("RDCUTPAD.SYS", "touch pad minidriver");
    kit_file("RDCUTP9X.INF", rdcutp9x);
    kit_file("RDCUTAP9.INF", rdcutap9);
#endif
    kit_file("PLAT.VXD", "PLAT client-free");
    fake_version(&fk, KIT "\\PLAT.VXD", 0x00000003UL, 0);
    kit_file("PLATDEV.INF", client_free_i2c ? platdev_free : platdev_win4g);
    fake_text(&fk, KITROOT "\\TOOLS\\RDCHCF32.EXE", "settings program");
    kit_sums();
}

static int run(void)
{
    int rc;
    outlen = 0;
    out[0] = 0;
    fake_reg_written(&fk);
    found_ticked = 0;
    confirms = told = 0;
#ifdef CHOSEN
    /* Not with the switches it does not go with. */
    if (opt.uninstall != 1 && opt.verify != 1) {
        if (!opt.folder[0]) strcpy(opt.folder, INST_NAME);
    } else if (!strcmp(opt.folder, INST_NAME)) opt.folder[0] = 0;
#endif
    rc = s9x_run(&sys, &env, &opt, &ui);
    CHECK(fk.live_allocs == 0, "every allocation released");
    if (fk.live_allocs) fprintf(stderr, "  leaked %ld blocks\n", fk.live_allocs);
    fk.live_allocs = 0;
    return rc;
}

/* The End line of the last run says this. */
static int last_end(const char *line)
{
    const char *p, *last = 0;
    for (p = fk.logtext; (p = strstr(p, "End: result ")) != 0; p++) last = p;
    return last && !strncmp(last, line, strlen(line));
}

static void reset_opt(void)
{
    memset(&opt, 0xff, sizeof(opt));
    memset(&opt.sw, 0, sizeof(opt.sw));
    opt.folder[0] = 0;
    opt.log_path = 0;
    opt.yes = 1;
}

static void remove_all(void);
static const char *removal_left(void);
static int there(const char *path);
static int ended(int rc);
static void restart_windows(void);

static int file_is(const char *path, const char *text)
{
    struct ffile *x = fake_find(&fk, path);
    return x && x->len == strlen(text) && !memcmp(x->data, text, x->len);
}

static int file_has(const char *path, const char *text)
{
    struct ffile *x = fake_find(&fk, path);
    char *t;
    int r;
    if (!x) return 0;
    t = malloc(x->len + 1);
    memcpy(t, x->data, x->len);
    t[x->len] = 0;
    r = strstr(t, text) != 0;
    free(t);
    return r;
}

/* A file Setup published (s9x_write_safe): its text and a trailer that
   covers exactly that text. */
static int published_is(const char *path, const char *text)
{
    struct ffile *x = fake_find(&fk, path);
    unsigned long body;
    return x && s9x_safe_body((const char *)x->data, x->len, &body) && body == strlen(text) &&
           !memcmp(x->data, text, body);
}

static int reg_absent(const char *key, const char *name)
{
    unsigned char v[1024];
    unsigned long type, size = sizeof(v);
    return sys.reg_get(sys.ctx, S9X_HKLM, key, name, &type, v, &size) == S9X_ABSENT;
}

static int reg_is(const char *key, const char *name, const char *value)
{
    char v[400];
    return fake_reg_get_str(&fk, key, name, v, sizeof(v)) && !strcmp(v, value);
}

/* The lines of one snapshot missing from the other, a few each way. */
static void diff_side(const char *a, const char *b, const char *label)
{
    const char *p = a;
    int shown = 0;
    while (*p && shown < 6) {
        size_t n = strcspn(p, "\n");
        const char *q = b;
        int found = 0;
        while (*q && !found) {
            size_t m = strcspn(q, "\n");
            if (m == n && !memcmp(p, q, n)) found = 1;
            q += m;
            if (*q) q++;
        }
        if (!found) {
            fprintf(stderr, "  %s %.*s\n", label, (int)n, p);
            shown++;
        }
        p += n;
        if (*p) p++;
    }
}

static void show_diff(const char *a, const char *b)
{
    diff_side(a, b, "only before:");
    diff_side(b, a, "only after: ");
}

static void restart_windows(void)
{
    /* WININIT.INI [rename] as Windows runs it at the next start. */
    struct ffile *w = fake_find(&fk, WIN "\\WININIT.INI");
    char *t, *line;
    fake_settled(&fk);
    fk.mark = 0;
    if (!w) return;
    t = malloc(w->len + 1);
    memcpy(t, w->data, w->len);
    t[w->len] = 0;
    for (line = strtok(t, "\r\n"); line; line = strtok(0, "\r\n")) {
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '[') continue;
        *eq = 0;
        if (!_stricmp(line, "NUL")) {
            fake_delete(&fk, eq + 1);
        } else {
            struct ffile *s = fake_find(&fk, eq + 1);
            if (s) {
                struct ffile *d = fake_find(&fk, line);
                if (d) d->inuse = 0;
                fake_delete(&fk, line);
                strcpy(s->path, line);
            }
        }
    }
    free(t);
    fake_delete(&fk, WIN "\\WININIT.INI");
}

/* ---- tests ---- */

static void t_full_round_trip(void)
{
    char *before, *after;
    int rc;

    base(0);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3, "full install: restart result");
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"), "full install: RDCMOU.DRV selected");
    CHECK(file_has(WIN "\\SYSTEM.INI", "[RDCHID]\r\nOldMouse=mouse.drv"), "full install: OldMouse saved");
    CHECK(file_has(WIN "\\WIN.INI", "load=" SYS "\\RDCWHL.EXE"), "full install: wheel helper started");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "full install: PS/2 bound");
    CHECK(fake_key_exists(&fk, 0, ENUM_PS2 "\\LogConfig"), "full install: RDCMOU.INF LogConfig");
    CHECK(reg_is("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD", "RDCHID.VXD"),
          "full install: static registration");
    CHECK(reg_is(S9X_UNINSTALL_KEY, "DisplayName", "RDC WinHID " RDCH_PRODUCT_VERSION),
          "full install: Add/Remove entry");
    CHECK(reg_is(S9X_UNINSTALL_KEY, "UninstallString", INST "\\SETUP.EXE /uninstall"),
          "full install: remover");
    CHECK(reg_is(S9X_RUN_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause"), "full install: the check at the next start");
    CHECK(fake_find(&fk, INST "\\RDCH9X.REC") != 0, "full install: install record");
    CHECK(file_has(INST "\\RDCH9X.REC", "Phase=restart"), "full install: record phase");
    CHECK(!fake_find(&fk, INST "\\RDCH9X.NEW") && !fake_find(&fk, INST "\\RDCH9X.OLD") &&
          !fake_find(&fk, INST "\\RDCH9X.$$$"), "full install: record published, no generation left beside it");
    CHECK(file_has(INST "\\RDCHPS.SET", "PAIR " PS2), "full install: PS/2 pair saved");
    CHECK(file_has(INST "\\RDCHPS.SET", "*vmouse"), "full install: pair holds the original class");
    CHECK(file_has(INST "\\RDCHSMB.INI", "State=unbound"), "full install: SMBus original saved");
    CHECK(fake_find(&fk, SYS "\\RDCHID.VXD") && fake_find(&fk, SYS "\\RDCMOU.DRV") &&
          fake_find(&fk, SYS "\\RDCWHL.EXE"), "full install: pointing files placed");
    CHECK(fake_find(&fk, INST "\\PKG\\RDCMOU.INF") && fake_find(&fk, INST "\\RDCHDI.EXE"),
          "full install: PKG copy and helper");
    CHECK(file_has(INST "\\RDCH9X.REC", "Path=" WIN "\\INF\\OTHER\\RDCMOU.INF"),
          "full install: Windows' INF copy recorded");
    CHECK(!fake_find(&fk, INST "\\RDCHSET.LCK"), "full install: lock released");
    CHECK(strstr(fk.last_job, "RDCHDI-JOB 1") != 0, "full install: helper job header");

    fk.mark = 0;
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0, "verify after restart: 0");
    CHECK(reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "verify: no further check");

    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3, "full removal: restart result");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "full removal restores the exact original registry, INIs and files");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

static void t_vxd_only_foreign_mouse(void)
{
    char *before, *after;
    int rc;
    base(0);
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3, "VxD-only: restart result");
    CHECK(file_is(WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n"),
          "VxD-only: SYSTEM.INI unchanged");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "VxD-only: PS/2 binding kept");
    CHECK(fake_find(&fk, SYS "\\RDCHID.VXD") && !fake_find(&fk, SYS "\\RDCMOU.DRV"),
          "VxD-only: only RDCHID.VXD placed");
    CHECK(reg_is("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD", "RDCHID.VXD"),
          "VxD-only: static registration");
    CHECK(strstr(out, "logimous.drv") != 0, "VxD-only: the mouse driver notice");
    CHECK(file_has(INST "\\RDCH9X.REC", "Plan=vxdonly"), "VxD-only: recorded plan");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3, "VxD-only removal");
    CHECK(strstr(out, "  Remove RDC WinHID and restore the saved originals") && !strstr(out, "from these devices"),
          "VxD-only removal: no device heading without a device");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "VxD-only removal restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

#define OTHER_MOUSE "SYSTEM.INI names another mouse driver."

/* The greyed rows of a foreign mouse driver say why. */
static void t_foreign_mouse_rows(void)
{
    int foreign, i, i2c, usb_told;
    for (foreign = 1; foreign >= 0; foreign--) {
        base(0);
        if (foreign)
            fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
        fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
        fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
        opt.yes = 0;
        click_cancel = 1;
        page_rows = 0;
        run();
        click_cancel = 0;
        for (i = i2c = usb_told = 0; i < page_rows; i++) {
            int told = strstr(page[i].detail, OTHER_MOUSE) != 0;
            if (strstr(page[i].label, "I2C")) {
                i2c++;
                if (foreign)
                    CHECK(told && !page[i].usable && page[i].found < 0, "foreign mouse: the I2C row says why, not Not found");
                else
                    CHECK(!told, "own mouse: no reason on the I2C row");
            } else if (!strncmp(page[i].label, "USB ", 4)) {
                CHECK(told == (foreign && !page[i].usable && page[i].found > 0),
                      "foreign mouse: a found, greyed USB row says why");
                usb_told += told;
            }
        }
        CHECK(i2c == 1, "foreign mouse: the I2C row is on the page");
        CHECK(!foreign || usb_told >= 1, "foreign mouse: a found USB device");
        CHECK(foreign ? page_serial_why && !strcmp(page_serial_why, OTHER_MOUSE) : !page_serial_why,
              "foreign mouse: the serial row says why");
    }
}

static void t_retry_after_part_failure(void)
{
    char *before, *after;
    int rc;
    base(0);
    before = fake_snapshot(&fk);
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    rc = run();
    CHECK(rc == 2, "failed device install: result 2");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "failed device install undone");
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=mouse.drv"), "failed install: mouse slot undone");
    CHECK(file_has(WIN "\\SYSTEM.INI", "OldMouse=mouse.drv"), "failed install: backups kept");
    CHECK(fake_find(&fk, INST "\\RDCHPS.SET") != 0, "failed install: pair kept");
    CHECK(!fake_find(&fk, SYS "\\RDCHID.VXD") && !fake_find(&fk, SYS "\\RDCMOU.DRV"),
          "failed install: placed files undone");
    CHECK(!fake_find(&fk, INST "\\RDCH9X.REC"), "failed install: record back to before");
    CHECK(!fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY), "failed install: no Add/Remove entry");
    CHECK(strstr(out, "Step failed") != 0, "failed install names the step");
    fk.helper = H_NORMAL;
    reset_opt();
    rc = run();
    CHECK(rc == 3, "retry after a part failure installs");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "retry binds PS/2");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !strcmp(before, after), "retry then removal restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

static void t_upgrade_keeps_first_originals(void)
{
    char *before, *after;
    int rc;
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3, "install over an older foreign RDCMOU.DRV");
    CHECK(file_has(INST "\\RDCH9X.REC", "Original=" INST "\\SAVE\\0_RDCMOU.DRV"),
          "first original saved");
    /* A newer kit: Setup runs again over its own install. */
    {
        char p[300];
        sprintf(p, KIT "\\RDCMOU.DRV");
        ne_file(p, "RDC WinHID mouse driver 1.1.0.0", "new");
        kit_sums();
    }
    reset_opt();
    rc = run();
    CHECK(rc == 3, "upgrade over an existing install");
    CHECK(file_has(INST "\\RDCH9X.REC", "Original=" INST "\\SAVE\\0_RDCMOU.DRV"),
          "upgrade keeps the first original");
    CHECK(!fake_find(&fk, INST "\\SAVE\\1_RDCMOU.DRV"), "upgrade saves no second original");
    {
        struct ffile *x = fake_find(&fk, SYS "\\RDCMOU.DRV");
        CHECK(x && x->len == 0x140 && !memcmp(x->data + 0x100, "new", 3), "upgrade replaces Setup's file");
    }
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "upgrade keeps the binding");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    {
        char p[300];
        sprintf(p, KIT "\\RDCMOU.DRV");
        ne_file(p, "RDC WinHID mouse driver 1.0.0.0", "a");
        kit_sums();
    }
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !strcmp(before, after), "removal after upgrade brings the first originals back");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

/* A driver INF with a maker's long name, which Windows 98 records in its
   short form, is shown under Setup's own name. */
static void t_inf_name_shown(void)
{
    base(0);
    fk.maker_names = 1;
    CHECK(run() == 3, "INF name: installed");
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    conn_detail[0] = 0;
    run();
    click_cancel = 0;
    CHECK(strstr(conn_detail, "  -  RDCMOU.INF") && !strstr(conn_detail, "RETROD~1"),
          "INF name: the Devices page shows RDCMOU.INF, not the short form");
    /* Another INF behind the same name keeps the name Windows gives. */
    fake_text(&fk, WIN "\\INF\\OTHER\\RETROD~1.INF", "another INF");
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    conn_detail[0] = 0;
    run();
    click_cancel = 0;
    CHECK(strstr(conn_detail, "  -  RETROD~1.INF") != 0, "INF name: another INF is not called ours");
}

/* A removal names every part it takes out, by the names the install and the
   Devices page use, and no instance id. */
static void t_removal_names(void)
{
    base(1);
    kit_file("PLATDEV.INF", platdev_pin);
    kit_sums();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    CHECK(run() == 3, "removal names: installed with the I2C bus driver");
    reset_opt();
    opt.yes = 0;
    opt.uninstall = 1;
    confirm_plan[0] = 0;
    fk.logtext[0] = 0;
    fk.loglen = 0;
    asked_installs = -1;
    CHECK(run() == 3, "removal names: removed");
    CHECK(asked_installs == 0, "the wizard is told that a removal installs nothing");
    CHECK(strstr(confirm_plan, "\r\nSetup removes the RDC WinHID drivers from these devices.\r\n"
                                 "  PS/2 touch pad or mouse\r\n  I2C bus driver\r\n") != 0 &&
              !strstr(confirm_plan, "Restore: ") && !strstr(confirm_plan, "Remove: ") &&
              !strstr(confirm_plan, "restore the saved originals") &&
              strstr(confirm_plan, "  Restore the mouse driver in SYSTEM.INI\r\n") != 0 &&
              strstr(confirm_plan, "  Remove RDCHID.VXD") != 0 && !strstr(confirm_plan, "PNP0F13"),
          "removal names: every part and no instance id");
    CHECK(strstr(fk.logtext, "HKLM\\Enum\\BIOS\\*PNP0F13 [") != 0, "removal names: the log still names the device");
    /* The same line where a changed selection gives the device back. */
    base(1);
    kit_file("PLATDEV.INF", platdev_pin);
    kit_sums();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    CHECK(run() == 3, "removal names: installed once more");
    reset_opt();
    opt.yes = 0;
    conn_name = "PS/2 touch pad or mouse";
    conn_tick = 0;
    confirm_plan[0] = 0;
    asked_installs = -1;
    run();
    conn_name = 0;
    CHECK(asked_installs == 0, "the wizard is told that an unticked device is given back");
    CHECK(strstr(confirm_plan, "  Restore: PS/2 touch pad or mouse\r\n") != 0 && !strstr(confirm_plan, "PNP0F13"),
          "removal names: an unticked device is named as on the Devices page");
    /* Nor is an INI line promised there once the line is gone. */
    base(0);
    CHECK(run() == 3, "removal names: installed for the wheel");
    fake_text(&fk, WIN "\\WIN.INI", "[windows]\r\nload=\r\n");
    reset_opt();
    opt.yes = 0;
    conn_name = "PS/2 touch pad or mouse";
    conn_tick = 0;
    confirm_plan[0] = 0;
    run();
    conn_name = 0;
    CHECK(confirm_plan[0] && !strstr(confirm_plan, "Take the wheel helper out"),
          "removal names: no WIN.INI line for what is gone");
    /* Another mouse driver chosen since, and the wheel helper's line gone:
       the removal changes neither and does not say so. */
    base(0);
    CHECK(run() == 3, "removal names: installed again");
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=other.drv\r\n[386Enh]\r\nmouse=other.vxd\r\n");
    fake_text(&fk, WIN "\\WIN.INI", "[windows]\r\nload=\r\n");
    reset_opt();
    opt.yes = 0;
    opt.uninstall = 1;
    confirm_plan[0] = 0;
    run();
    CHECK(strstr(confirm_plan, "  PS/2 touch pad or mouse\r\n") != 0 && !strstr(confirm_plan, "Restore: ") &&
              !strstr(confirm_plan, "mouse driver in SYSTEM.INI") && !strstr(confirm_plan, "WIN.INI"),
          "removal names: no INI line for what is left as it is");
}

/* The pinned platform's own INF, with a kit that carries what it copies. */
static void t_pinned_bus(void)
{
    base(1);
    kit_file("PLATDEV.INF", platdev_pin);
    kit_sums();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    CHECK(run() == 3 && !strstr(out, "client-free build"), "the pinned PLATDEV.INF makes the I2C bus driver available");
    CHECK(file_is(WIN "\\INF\\OTHER\\PLATDEV.INF", platdev_pin) && reg_is(CLASS "System\\0001", "DevLoader", "PLAT.VXD"),
          "the pinned PLATDEV.INF staged and the controller bound");
}

static void t_whose_file_bus(void)
{
    char *before, *after;
    int rc;
    char rec[100];

    /* Absent: installed and recorded as absent; removal removes it. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    before = fake_snapshot(&fk);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 3, "I2C install");
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT client-free"), "absent bus file installed");
    CHECK(file_has(INST "\\RDCH9X.REC", "Path=" SYS "\\PLAT.VXD\r\nSha256="), "bus file recorded");
    CHECK(file_has(INST "\\RDCH9X.REC", "OriginalAbsent=1"), "absence recorded");
    CHECK(reg_is(CLASS "System\\0001", "DevLoader", "PLAT.VXD"), "controller bound to PLAT.VXD");
    CHECK(file_is(WIN "\\INF\\OTHER\\PLATDEV.INF", platdev_free), "PLATDEV.INF staged");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !fake_find(&fk, SYS "\\PLAT.VXD"), "recorded bus file removed");
    if (rc != 3) fprintf(stderr, "%s\n", out);
    CHECK(!fake_find(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF"), "staged INF removed");
    free(before);
    free(after);

    /* Recorded hash, package differs and is not older: replaced; removal
       restores the recorded state. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    kit_file("PLAT.VXD", "PLAT client-free 2");
    fake_version(&fk, KIT "\\PLAT.VXD", 0x00000003UL, 1);
    kit_sums();
    reset_opt();
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\PLAT.VXD", "PLAT client-free 2"), "recorded bus file replaced");
    reset_opt();
    opt.uninstall = 1;
    run();
    CHECK(!fake_find(&fk, SYS "\\PLAT.VXD"), "replaced bus file restored to absent");

    /* Same bytes as the package, not recorded: used, not claimed. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    fake_text(&fk, SYS "\\PLAT.VXD", "PLAT client-free");
    fake_version(&fk, SYS "\\PLAT.VXD", 3, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    sprintf(rec, "Path=%s", SYS "\\PLAT.VXD");
    CHECK(rc == 3 && !file_has(INST "\\RDCH9X.REC", rec), "same-bytes bus file not claimed");
    reset_opt();
    opt.uninstall = 1;
    run();
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT client-free"), "unclaimed bus file left on removal");

    /* Anything else, newer: left and used. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    fake_text(&fk, SYS "\\PLAT.VXD", "PLAT newer");
    fake_version(&fk, SYS "\\PLAT.VXD", 4, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\PLAT.VXD", "PLAT newer"), "newer bus file never replaced");
    CHECK(!file_has(INST "\\RDCH9X.REC", rec), "newer bus file not claimed");
    reset_opt();
    opt.uninstall = 1;
    run();
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT newer"), "newer bus file left on removal");

    /* Anything else, too old: left, and the I2C row alone is refused. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    fake_text(&fk, SYS "\\PLAT.VXD", "PLAT older");
    fake_version(&fk, SYS "\\PLAT.VXD", 2, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 4, "older foreign bus file: other work done, result 4");
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT older"), "older foreign bus file left");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "pointing installed beside it");
    CHECK(!fake_find(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF"), "no PLATDEV.INF with a refused bus");
}

/* An install that leaves one part out says and offers the restart the other
   parts need; a run that changed nothing for good does not. */
static void t_install_restart_asked(void)
{
    int rc;
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    fake_text(&fk, SYS "\\PLAT.VXD", "PLAT older");
    fake_version(&fk, SYS "\\PLAT.VXD", 2, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    opt.yes = 0;
    restarts_asked = 0;
    rc = run();
    CHECK(rc == 4 && strstr(out, S9X_TEXT_RESTART) != 0, "install with a part left, 4: the restart is said");
    CHECK(restarts_asked == 1, "install with a part left, 4: the restart is offered");
    /* 2 with a change that could not be undone: the static registration. */
    base(0);
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    fake_reg_str(&fk, "System\\CurrentControlSet\\Services\\VxD\\RDCHID", "Theirs", "1");
    strcpy(fk.fail_del, "StaticVxD");
    opt.yes = 0;
    restarts_asked = 0;
    rc = run();
    CHECK(rc == 2 && strstr(out, S9X_TEXT_RESTART) != 0 && restarts_asked == 1,
          "install that failed and left changes, 2: the restart is offered");
    /* A step that failed and was undone completely. */
    base(0);
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    opt.yes = 0;
    restarts_asked = 0;
    rc = run();
    CHECK(rc == 2 && !strstr(out, S9X_TEXT_RESTART) && !restarts_asked, "install undone: no restart is offered");
    CHECK(last_end("End: result 2, no restart needed"), "install undone: the log says no restart");
}

static void t_newer_pointing_file(void)
{
    int rc;
    base(0);
    fake_text(&fk, SYS "\\RDCHID.VXD", "RDCHID VxD 9.0");
    fake_version(&fk, SYS "\\RDCHID.VXD", 0x00090000UL, 0);
    fake_version(&fk, KIT "\\RDCHID.VXD", 0x00010000UL, 0);
    kit_sums();
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 9.0"), "newer live RDCHID.VXD kept");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 9.0"), "newer live file left on removal");
}

static void t_platform_setup_record(void)
{
    int rc;
    char hex[65];
    base(1);
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    opt.list = 1;
    rc = run();
    CHECK(rc == 0 && strstr(out, "managed by the platform's Setup"), "platform Setup record: reason listed");
    reset_opt();
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 4, "platform Setup record: requested I2C stays pending");
    CHECK(!fake_find(&fk, SYS "\\PLAT.VXD"), "platform Setup record: bus file untouched");

    /* Installed by winhid, then the platform's Setup took over. */
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    CHECK(fake_find(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF") != 0, "platform Setup record: the bus INF copied first");
    /* An edition that names its copy of the INF after the maker. */
    fake_text(&fk, WIN "\\INF\\OTHER\\RDCPLATDEV.INF", "the copy");
    {
        struct s9x_rec r;
        struct s9x_obj *o;
        memset(&r, 0, sizeof(r));
        s9x_rec_read(&sys, INST "\\RDCH9X.REC", &r);
        o = s9x_rec_add(&sys, &r, S9X_OBJ_INF, WIN "\\INF\\OTHER\\RDCPLATDEV.INF");
        s9x_hash_file(&sys, WIN "\\INF\\OTHER\\RDCPLATDEV.INF", hex);
        s9x_set(&sys, &o->sha, hex);
        s9x_set(&sys, &o->component, "i2c");
        s9x_rec_write(&sys, INST "\\RDCH9X.REC", &r);
        s9x_rec_free(&sys, &r);
    }
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\PLAT.VXD", "PLAT client-free"), "platform Setup record: removal leaves bus file");
    CHECK(strstr(out, "Left to the platform's Setup") != 0, "platform Setup record: named");
    CHECK(fake_find(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF") && fake_find(&fk, WIN "\\INF\\OTHER\\RDCPLATDEV.INF"),
          "platform Setup record: removal leaves the bus INF");
}

static void t_kit_checks(void)
{
    char *before, *after;
    int rc;
    base(0);
    fake_text(&fk, KIT "\\RDCHID.VXD", "tampered");
    before = fake_snapshot(&fk);
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && strstr(out, "RDCHID.VXD"), "damaged kit file refused and named");
    CHECK(strstr(fake_log(&fk), "Missing or changed file: " KITREL "RDCHID.VXD"), "the log names the damaged file");
    CHECK(!strcmp(before, after), "damaged kit: nothing written");
    strcpy(env.kitdir, INST_NAME);
    rc = run();
    strcpy(env.kitdir, KIT);
    CHECK(rc == 1 && strstr(out, "This copy of Setup only removes RDC WinHID (/uninstall) and checks it (/verify).") &&
          !strstr(out, "extract the whole package"), "the installed copy says what it is for");
    free(before);
    free(after);

    base(0);
#ifdef S9X_FAMILY_95
    fake_delete(&fk, KIT "\\RDCTOUCH.SYS");
#else
    fake_delete(&fk, KIT "\\RDCUPAD.SYS");
#endif
    opt.list = 1;
    rc = run();
    CHECK(rc == 0 && strstr(out, "missing or damaged"), "missing component file: unavailable with the reason");
}

static void t_wrong_folder_and_lock(void)
{
    char *before, *after;
    int rc;
    base(0);
#ifdef S9X_FAMILY_95
    strcpy(env.version_number, "4.10.2222");
#else
    strcpy(env.version_number, "4.00.950");
#endif
    rc = run();
    CHECK(rc == 1 && strstr(out, OTHER_SETUP) && strstr(out, "nt3-4\\SETUP.EXE."),
          "wrong folder refused, right folders named");
    base(0);
    env.version_number[0] = '\0';           /* as on NT */
    before = fake_snapshot(&fk);
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && strstr(out, "Windows NT 3.1 to 4.0 nt3-4\\SETUP.EXE."),
          "no VersionNumber refused, the NT folder named");
    CHECK(!strcmp(before, after), "no VersionNumber: nothing changed");
    free(before);
    free(after);
    base(0);
    strcpy(env.version_number, "4.00.951");
    CHECK(run() == 1, "unknown 4.x refused");

    base(0);
    fake_text(&fk, INST "\\RDCHSET.LCK", "");
    fk.lock_running = 1;
    before = fake_snapshot(&fk);
    rc = run();
    after = fake_snapshot(&fk);
    fk.lock_running = 0;
    CHECK(rc == 1 && strstr(out, "Another"), "lock held: refused");
    CHECK(!strcmp(before, after), "lock held: nothing changed");
    free(before);
    free(after);

    base(0);
    opt.verify = 1;
    add_kinds(UKIND);
    CHECK(run() == 1, "conflicting switches refused");
    base(0);
    opt.uninstall = 1;
    CHECK(run() == 1 && strstr(out, "No RDC WinHID"), "removal without a record refused");
}

static void t_in_use_deferred(void)
{
    int rc;
    base(0);
    run();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    restart_windows();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    reset_opt();
    rc = run();
    CHECK(rc == 3, "in-use file: restart result");
    CHECK(file_has(WIN "\\WININIT.INI", "NUL=C:\\OLD.TMP\r\n"), "WININIT.INI keeps unrelated entries");
    CHECK(file_has(WIN "\\WININIT.INI", SYS "\\RDCHID.VXD=" SYS "\\RDCHID.~VX"),
          "in-use file deferred through WININIT.INI [rename]");
    CHECK(file_is(SYS "\\RDCHID.~VX", "RDCHID VxD 1.1"), "deferred copy staged");
    CHECK(file_has(INST "\\RDCH9X.REC", "Pending=" SYS "\\RDCHID.~VX"), "record names the pending rename");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.1"), "verify after the rename");
    CHECK(!file_has(INST "\\RDCH9X.REC", "Pending="), "verify clears the pending rename");
}

static void t_verify_mismatches(void)
{
    int rc;
    base(0);
    run();
    reset_opt();
    opt.verify = 1;
    fake_text(&fk, SYS "\\RDCMOU.DRV", "someone else's");
    rc = run();
    CHECK(rc == 2 && strstr(out, "RDCMOU.DRV") && strstr(out, "/uninstall"),
          "verify: changed file, both ways on");

    base(0);
    run();
    reset_opt();
    opt.verify = 1;
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    rc = run();
    CHECK(rc == 2 && strstr(out, PS2), "verify: changed binding named");

#ifdef S9X_FAMILY_95
    base(0);
    wdmkit();
    wdmkit_is("1.6");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A&REV_0100,USB\\VID_0430&PID_056A", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "USB touch bound");
    CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS", "touch minidriver"), "RDCTOUCH.SYS placed");
    CHECK(file_is(WIN "\\INF\\OTHER\\RDCTOUCW.INF", rdctoucw), "RDCTOUCW.INF staged");
    reset_opt();
    opt.verify = 1;
    fake_text(&fk, WIN "\\INF\\OTHER\\RDCTOUCW.INF", "changed");
    rc = run();
    CHECK(rc == 2 && strstr(out, "RDCTOUCW.INF"), "verify: changed staged INF named");
#endif
}

static void t_have_disk(void)
{
    int rc;
    char job[1024];
    base(0);
    fk.helper = H_ABSENT;
    rc = run();
    CHECK(rc == 4, "Have Disk fallback: result 4");
    CHECK(strstr(out, "Have Disk") && strstr(out, INST "\\PKG"), "Have Disk steps name the PKG folder");
    CHECK(strstr(out, PS2) != 0, "Have Disk steps name the device");
    CHECK(reg_is("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD", "RDCHID.VXD"),
          "static registration without the helper");
    CHECK(fake_find(&fk, INST "\\PKG\\RDCMOU.INF") != 0, "INF left in PKG for Have Disk");
    CHECK(file_has(INST "\\RDCH9X.REC", "Pending=manual"), "record keeps the manual step");
    fk.helper = H_NORMAL;
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 2, "verify before the manual install: 2");
    sprintf(job, "RDCHDI-JOB 1\r\nJOB install\r\nRESULT x\r\nHWND 0\r\nDEVICE %s\r\nINF %s\r\nEND\r\n",
            PS2, INST "\\PKG\\RDCMOU.INF");
    sys.helper(sys.ctx, INST, job, out, sizeof(out));
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0, "verify after the manual Have Disk install: 0");
    CHECK(!file_has(INST "\\RDCH9X.REC", "Pending=manual"), "manual step settled");

    base(0);
    fk.helper = H_REFUSE;
    rc = run();
    CHECK(rc == 4 && strstr(out, "Have Disk"), "helper refusal: Have Disk fallback");
}

static void t_old_platform_refused(void)
{
    char *before, *after;
    int rc;
    base(0);
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "PLAT.VXD");
    before = fake_snapshot(&fk);
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 5 && strstr(out, "older platform input"), "PS/2 bound to PLAT.VXD: result 5");
    CHECK(!strcmp(before, after), "older platform input: nothing changed");
    free(before);
    free(after);
}

/* A console opens only when none is: the first one writes SYSTEM.INI, as
   Windows does with its font list. Opened by the engine before its first
   read, or else by the first text shown. */
static int console_open;

static void console(void)
{
    static const char fonts[] = "[TTFontDimenCache]\r\n0 4=2 4\r\n";
    struct ffile *x;
    char *text;

    if (console_open) return;
    console_open = 1;
    x = fake_find(&fk, WIN "\\SYSTEM.INI");
    text = calloc(1, x->len + sizeof(fonts));
    memcpy(text, x->data, x->len);
    memcpy(text + x->len, fonts, sizeof(fonts) - 1);
    fake_text(&fk, WIN "\\SYSTEM.INI", text);
    free(text);
}

static void console_open_ui(void *ctx)
{
    (void)ctx;
    console();
}

static void console_out(void *ctx, const char *text)
{
    console();
    ui_out(ctx, text);
}

static const struct s9x_ui console_ui = { 0, console_out, ui_confirm, ui_restart,
                                          ui_choose, console_open_ui };

/* The image's entry cannot be linked here: its source is read instead. */
static void t_console_wired(void)
{
    char dir[600], *src, *body, *end, *opened, *flushed;

    sprintf(dir, "%s/src/vxd/installer", repo);
    src = load(dir, "s9xmain.c");
    /* A call inside a comment is no call: blank the comments. */
    for (body = strstr(src, "/*"); body; body = strstr(body, "/*")) {
        end = strstr(body + 2, "*/");
        for (opened = end ? end + 2 : body + strlen(body); body < opened; body++) *body = ' ';
    }
    /* Whole lines: a call commented out does not count. */
    opened = strstr(src, "\n    ui.open = m_open;");
    flushed = strstr(src, "\n        result = s9x_run(&sys, &env, &opt, &ui);");
    CHECK(opened && flushed && opened < flushed, "the entry gives the engine its console opener before the run");
    body = strstr(src, "static HANDLE m_stdout(void)");
    end = body ? strstr(body, "\n}") : 0;
    opened = end ? strstr(body, "\n        if (AllocConsole()) {") : 0;
    CHECK(opened && opened < end, "standard output without one gets a console");
    body = strstr(src, "static void m_open(void *ctx)");
    end = body ? strstr(body, "\n}") : 0;
    if (end) *end = 0;
    opened = end ? strstr(body, "\n    m_stdout();") : 0;
    flushed = end ? strstr(body, "\n        WritePrivateProfileStringA(NULL, NULL, NULL, \"SYSTEM.INI\");") : 0;
    CHECK(flushed && strstr(body, "\n    if (m.allocated) {") && strstr(body, "\n    if (m.allocated) {") < flushed,
          "the flush is for a console of its own");
    CHECK(opened && flushed && opened < flushed,
          "which opens the console and then has SYSTEM.INI written out");
    CHECK(end && !strstr(body, "m_write("), "and writes nothing on it");
    if (end) *end = '\n';
    CHECK(strstr(src, "\n            m.allocated = 1;") != 0, "a console of its own is noted, for the flush");
    CHECK(!strstr(src, "\n#if 0"), "nothing of the entry is compiled out");
    free(src);
}

static void t_first_console(void)
{
    int rc;

    base(0);
    console_open = 0;
    outlen = 0;
    out[0] = 0;
    fake_reg_written(&fk);
    rc = s9x_run(&sys, &env, &opt, &console_ui);
    CHECK(rc == 3, "/yes with no console yet: installs");
    CHECK(file_has(WIN "\\SYSTEM.INI", "[TTFontDimenCache]") &&
          file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"),
          "/yes with no console yet: both changes of SYSTEM.INI kept");
}

static int lead_81(void *ctx, unsigned char c)
{
    (void)ctx;
    return c == 0x81;
}

/* What the pages call a device: capped, never blank, and fixed with the plan. */
static void t_page_labels(void)
{
    static struct s9x_eng e;
    char name[101], wide[101], out[S9X_LABEL], cut[61];
    unsigned i;
    base(0);
    memset(&e, 0, sizeof(e));
    e.sys = &sys;
    for (i = 0; i < 100; i++) name[i] = (char)('a' + i % 26);
    name[100] = 0;
    fake_reg_str(&fk, "Enum\\T\\LONG", "DeviceDesc", name);
    memcpy(cut, name, 57);
    strcpy(cut + 57, "...");
    CHECK(!strcmp(s9x_page_label(&e, "T\\LONG", "row", out, sizeof(out)), cut),
          "labels: a long name is cut to 60 characters");
    fake_reg_str(&fk, "Enum\\T\\BLANK", "DeviceDesc", " \t ");
    CHECK(!strcmp(s9x_page_label(&e, "T\\BLANK", "row name", out, sizeof(out)), "row name") &&
              !s9x_page_label(&e, "T\\BLANK2", 0, out, sizeof(out)),
          "labels: blanks alone are no name");
    /* 56 bytes, then two-byte characters: the cut keeps them whole. */
    sys.lead_byte = lead_81;
    for (i = 0; i < 100; i++) wide[i] = i < 56 ? 'x' : (char)0x81;
    wide[100] = 0;
    fake_reg_str(&fk, "Enum\\T\\WIDE", "DeviceDesc", wide);
    memcpy(cut, wide, 56);
    strcpy(cut + 56, "...");
    CHECK(!strcmp(s9x_page_label(&e, "T\\WIDE", "row", out, sizeof(out)), cut),
          "labels: a two byte character is not cut in half");
    sys.lead_byte = 0;
    /* A device that shows up after the plan takes the next number. */
    fake_reg_str(&fk, "Enum\\T\\A", "DeviceDesc", "Pad");
    fake_reg_str(&fk, "Enum\\T\\B", "DeviceDesc", "Pad");
    CHECK(!strcmp(s9x_page_label(&e, "T\\A", "row", out, sizeof(out)), "Pad"), "labels: one pad");
    s9x_set_labels(&e);
    CHECK(!strcmp(s9x_page_label(&e, "T\\B", "row", out, sizeof(out)), "Pad (2)"),
          "labels: a later one of the same name is numbered");
    CHECK(!strcmp(s9x_page_label(&e, "T\\A", "row", out, sizeof(out)), "Pad"),
          "labels: and the plan's one keeps its label");
}

static void t_list_writes_nothing(void)
{
    char *before, *after;
    int rc;
    base(0);
    before = fake_snapshot(&fk);
    opt.list = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 0 && strstr(out, "Drivers and programs to install:") && strstr(out, "Plan:"), "/list prints the rows and the plan");
    CHECK(strstr(out, "Bind the PS/2 device with RDCMOU.INF: " PS2) != 0, "/list shows the binding");
    CHECK(!strcmp(before, after), "/list writes nothing");
    CHECK(fk.jobs == 0, "/list runs no helper job");
    free(before);
    free(after);
    base(0);
    opt.yes = 0;
    confirm_plan[0] = 0;
    run();
    CHECK(strstr(confirm_plan, "\r\n  Install for: Standard PS/2 Port Mouse\r\n") != 0 && !strstr(confirm_plan, "BIOS\\*PNP0F13"),
          "the Summary page names the device as Windows does, not by its ID");
}

#ifdef S9X_FAMILY_95

static void t_components_95(void)
{
    base(0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "Not available: USB touch screens (rdc-winwdm is not installed"), "95: no rdc-winwdm named");
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n"),
          "95: no touch screen, no rdc-winwdm, no port: unticked, selectable, the port named");
    CHECK(strstr(out, "Not available: I2C bus driver (the package's I2C bus driver is not the client-free build)") != 0 &&
              strstr(out, "[-] Keyboards - Not available: ") != 0,
          "95: a PLATDEV.INF that copies WIN4G.VXD leaves I2C unavailable");
    CHECK(strstr(out, "[ ] Game pads - Needs rdc-winwdm for USB game pads\r\n") != 0 &&
              strstr(out, "Not available: USB game pads (rdc-winwdm is not installed)") != 0,
          "95: no pad, no rdc-winwdm: unticked, the reason named");

    base(0);
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A&REV_0100,USB\\VID_0430&PID_056A", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch screens and pens - Found: USB touch screen") != 0 &&
              strstr(out, "[*] Settings and calibration program - Needed to calibrate touch screens") != 0,
          "95: USB touch found and preselected, the settings program locked");

    base(0);
    wdmkit();
    fake_text(&fk, SYS "\\VMM32\\NTKERN.VXD", "ntkern");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "(the Windows 95 USB supplement") != 0 && strstr(out, "[ ] Touch screens and pens - The Windows 95 USB supplement (NTKERN.VXD) is installed.\r\n") != 0, "95: NTKERN.VXD makes hosted USB unavailable");

    base(0);
    wdmkit_is("1.4");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "(" S9X_TEXT_WDMKIT_OLD) != 0 && strstr(out, "[x] Touch screens and pens - " S9X_TEXT_WDMKIT_OLD) != 0,
          "95: rdc-winwdm 1.4 is too old; the screen found waits for it");

    base(0);
    wdmkit_is("1.5");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    run();
    CHECK(strstr(out, "[x] Touch screens and pens - Needs rdc-usb-windows for USB touch screens") != 0 &&
              strstr(out, "(rdc-usb-windows is not installed)") != 0,
          "95: without the HID class of rdc-usb-windows the screen found waits for it");
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS"),
          "95: a driver whose import is missing is not placed");

    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - I2C controller found. Cannot be detected.") != 0,
          "95: I2C unticked with I2C controller found");

    base(1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0, "95: I2C with no controller");
}

static void t_usb_changed_binding_and_retry(void)
{
    int rc;
    base(0);
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    /* Bound to the generic HID driver before: the prior binding. */
    fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0007");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "HID_Inst");
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "RDCTOUCH.SYS"), "USB touch rebound");
    CHECK(file_has(INST "\\RDCH9X.REC", "PriorInfPath=HIDDEV.INF"), "prior binding recorded");

    /* Removal fails part-way at the USB row, then a retry finishes. */
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, TOUCH);
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 2, "part-failed removal: result 2");
    if (rc != 2) fprintf(stderr, "rc %d\n%s\n", rc, out);
    CHECK(fake_find(&fk, INST "\\RDCH9X.REC") && fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY),
          "part-failed removal keeps the record and Add/Remove entry");
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"), "part-failed removal: pointing kept for retry");
    fk.helper = H_NORMAL;
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3, "retry of the removal");
    CHECK(reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys"), "prior USB binding handed back");
    if (!reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys")) fprintf(stderr, "%s\n%s\n", out, fk.last_job);
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS"), "RDCTOUCH.SYS removed");
    CHECK(!fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY), "retry removes the Add/Remove entry");

    /* A binding someone changed stays and is named. */
    base(0);
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    run();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*other");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "DevLoader", "*other"), "changed binding left");
    CHECK(strstr(out, "binding changed") && strstr(out, TOUCH), "changed binding named");
}
#else
#define TOUCH2 "USB\\VID_04F3&PID_2D4A\\6"
#define TOUCH3 "USB\\VID_04F3&PID_2D4A\\7"
static void t_usb_98me(void)
{
    static const char *const ids[] = { "USB\\VID_0430&PID_056A", "USB\\VID_04F3&PID_2D4A" };
    static const char *const versions[] = { "4.10.1998", "4.10.2222", "4.90.3000" };
    int rc, i;

    base(0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0,
          "98 SE: touch offered, not found");

    for (i = 0; i < 2; i++) {
        base(0);
        fake_device(&fk, TOUCH, ids[i], 1);
        opt.list = 1;
        run();
        CHECK(strstr(out, "[x] Touch screens and pens - Found: USB touch screen") != 0, "98 SE: each id found");
    }

    for (i = 0; i < 3; i++) {
        base(0);
        strcpy(env.version_number, versions[i]);
        fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", versions[i]);
        fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
        /* Bound to Windows' own HID driver before: the prior binding. */
        fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0007");
        fake_reg_str(&fk, CLASS "HIDClass\\0007", "DevLoader", "*ntkern");
        fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys");
        fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "HIDDEV.INF");
        fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "HID_Inst");
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "RDCTOUCH.SYS"), "98, 98 SE and Me: touch bound");
        if (rc != 3) fprintf(stderr, "rc %d\n%s\n", rc, out);
        CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS", "touch minidriver"), "98, 98 SE and Me: image placed");
        CHECK(file_is(WIN "\\INF\\OTHER\\RDCTCH9X.INF", rdctch9x), "98, 98 SE and Me: INF staged");

        /* A second screen, plugged in later: Windows binds it from the
           staged INF by itself. */
        fake_device(&fk, TOUCH2, "USB\\VID_04F3&PID_2D4A", 1);
        fake_reg_str(&fk, "Enum\\" TOUCH2, "Driver", "HIDClass\\0008");
        fake_reg_str(&fk, CLASS "HIDClass\\0008", "DevLoader", "*ntkern");
        fake_reg_str(&fk, CLASS "HIDClass\\0008", "NTMPDriver", "RDCTOUCH.SYS");
        fake_reg_str(&fk, CLASS "HIDClass\\0008", "InfPath", "RDCTCH9X.INF");
        fake_reg_str(&fk, CLASS "HIDClass\\0008", "InfSection", "RDC_Install");
        /* Another product's device with the same loader names stays. */
        fake_device(&fk, TOUCH3, "USB\\VID_04F3&PID_2D4A", 1);
        fake_reg_str(&fk, "Enum\\" TOUCH3, "Driver", "HIDClass\\0009");
        fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
        fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "RDCTOUCH.SYS");
        fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "OTHER.INF");
        fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfSection", "RDC_Install");
        fake_text(&fk, WIN "\\INF\\OTHER.INF", "[Version]\r\n");

        reset_opt();
        opt.uninstall = 1;
        rc = run();
        CHECK(rc == 4 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys"), "98, 98 SE and Me: prior binding back");
        CHECK(!fake_key_exists(&fk, 0, "Enum\\" TOUCH2),
              "98, 98 SE and Me: a screen plugged in later is taken out for Windows to find again");
        /* It names the driver file, so that stays, and the run says why. */
        CHECK(fake_key_exists(&fk, 0, "Enum\\" TOUCH3) && strstr(out, "Still used by a device") != 0 &&
                  fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") != 0,
              "98, 98 SE and Me: another INF's device keeps the driver");
        fake_reg_delete_tree(&fk, 0, "Enum\\" TOUCH3);
        fake_reg_delete_tree(&fk, 0, CLASS "HIDClass\\0009");
        run();
        CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
                  !fake_find(&fk, WIN "\\INF\\OTHER\\RDCTCH9X.INF"), "98, 98 SE and Me: image and INF removed");
    }
}

#define UNTRIED "USB\\VID_0EEF&PID_0001\\5&77&0&1"
#define UNTRIED2 "USB\\VID_0EEF&PID_0001\\5&77&0&2"
#define UNTRIED_OTHER "USB\\VID_0EEF&PID_0001\\5&77&0&3"
/* An untried panel Windows' own HID driver serves. */
static void untried_panel(const char *id, const char *number)
{
    char key[300];
    fake_device(&fk, id, "USB\\VID_0EEF&PID_0001", 1);
    sprintf(key, "Enum\\%s", id);
    fake_reg_str(&fk, key, "Driver", number);
    sprintf(key, CLASS "%s", number);
    fake_reg_str(&fk, key, "DevLoader", "*ntkern");
    fake_reg_str(&fk, key, "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, key, "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, key, "InfSection", "HID_Inst");
}

#define UNTAKEN (reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys") && \
                 !fake_find(&fk, WIN "\\INF\\OTHER\\RDCTCH9U.INF"))
#define TAKEN (reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "RDCTOUCH.SYS") && \
               file_is(WIN "\\INF\\OTHER\\RDCTCH9U.INF", rdctch9u))

#define APPLE "USB\\VID_05AC&PID_0262&MI_01\\5&77&0&1"
/* The trackpad interface of an Apple notebook, a mouse under Windows' own driver. */
static void apple_pad(void)
{
    fake_device(&fk, APPLE, "USB\\VID_05AC&PID_0262&MI_01", 1);
    fake_reg_str(&fk, "Enum\\" APPLE, "Driver", "HIDClass\\0009");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfSection", "HID_Inst");
}

#define APPLE_UNTAKEN (reg_is(CLASS "HIDClass\\0009", "NTMPDriver", "hidusb.sys") && \
                       !fake_find(&fk, WIN "\\INF\\OTHER\\RDCUTAP9.INF"))
#define APPLE_TAKEN (reg_is(CLASS "HIDClass\\0009", "NTMPDriver", "rdcutpad.sys") && \
                     file_is(WIN "\\INF\\OTHER\\RDCUTAP9.INF", rdcutap9))

/* The untried Apple trackpads: their own row and switch, their own INF. */
static void t_apple_98me(void)
{
    int rc;

    base(0);
    apple_pad();
    rc = run();
    CHECK(rc != 2 && APPLE_UNTAKEN, "apple: an unasked run leaves the trackpad to Windows");

    base(0);
    apple_pad();
    opt.yes = 0;
    untried_at = 1;
    run();
    CHECK(untried_seen.found == 1 && untried_seen.usable == 1 && !untried_seen.on && APPLE_UNTAKEN &&
              !strcmp(untried_seen.label, "Apple USB trackpads") &&
              !strcmp(untried_seen.description, "A driver for Apple USB trackpads."),
          "apple: the row is offered unticked");

    base(0);
    apple_pad();
    opt.yes = 0;
    untried_click = 1;
    rc = run();
    CHECK(rc == 3 && APPLE_TAKEN, "apple: the tick binds the trackpad from its own INF");
    CHECK(!fake_find(&fk, WIN "\\INF\\OTHER\\RDCUTP9X.INF") ||
              file_is(WIN "\\INF\\OTHER\\RDCUTP9X.INF", rdcutp9x),
          "apple: the ordinary touch pad INF does not name it");
    if (rc != 3) fprintf(stderr, "rc %d\n%s\n", rc, out);

    /* A later run keeps it, and the ordinary INF still does not name it. */
    untried_click = -1;
    run();
    CHECK(untried_seen.on && !untried_seen.usable && APPLE_TAKEN &&
              (!fake_find(&fk, WIN "\\INF\\OTHER\\RDCUTP9X.INF") ||
               file_is(WIN "\\INF\\OTHER\\RDCUTP9X.INF", rdcutp9x)),
          "apple: a recorded choice stays");

    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0009", "NTMPDriver", "hidusb.sys"), "apple: prior binding back");
    run();
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") &&
              !fake_find(&fk, WIN "\\INF\\OTHER\\RDCUTAP9.INF"), "apple: image and INF removed");

    /* One that shows a touch pad is still its row's alone. */
    base(0);
    apple_pad();
    fake_reg_str(&fk, "Enum\\HID\\Vid_05ac&Pid_0262&Mi_01\\6&77&0&0000", "HardwareID", "HID_DEVICE_UP:000D_U:0005,HID_DEVICE");
    rc = run();
    CHECK(APPLE_UNTAKEN, "apple: a touch pad collection does not take it unasked");

    base(0);
    apple_pad();
    opt.untried_apple = 1;
    rc = run();
    CHECK(rc == 3 && APPLE_TAKEN, "apple: /untried-apple binds it");

    /* Unticking the connection beats the switch. */
    base(0);
    apple_pad();
    opt.yes = 0;
    opt.untried_apple = 1;
    conn_name = "USB touch pad";
    conn_tick = 0;
    run();
    conn_name = 0;
    CHECK(APPLE_UNTAKEN, "apple: the unticked connection takes its untried row with it");
    untried_at = 0;
}

/* A switch asks like the tick: it takes back a connection left clear. */
static void t_untried_left_clear(void)
{
    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    conn_name = "USB touch screen";
    conn_tick = 0;
    run();
    conn_name = 0;
    CHECK(UNTAKEN, "untried: the connection left clear");
    reset_opt();
    opt.yes = 0;
    opt.untried_touch = 1;
    click_cancel = 1;
    run();
    click_cancel = 0;
    CHECK(untried_seen.on && strstr(seen_on, "USB touch screen;"),
          "untried: /untried-touch ticks the connection the user had left clear");
    reset_opt();
    opt.upgrade = 1;
    opt.untried_touch = 1;
    run();
    CHECK(TAKEN, "untried: /upgrade /untried-touch asks for the kind and installs");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    reset_opt();
    opt.untried_touch = 1;
    opt.sw.seen_drop = 1;
    opt.sw.drop = RK_BIT(RK_K_TOUCH);
    run();
    CHECK(UNTAKEN, "untried: a kind named with /DROP stays dropped");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    reset_opt();
    opt.untried_touch = 1;
    opt.sw.seen_drop = opt.sw.drop_all = 1;
    run();
    CHECK(UNTAKEN, "untried: /DROP:ALL drops it too");
}

/* The untried ids are taken only when the user asks (record 0030). */
static void t_untried_98me(void)
{
    int rc;

    /* No tick and no switch: the panel stays Windows'. */
    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    rc = run();
    CHECK(rc != 2 && UNTAKEN, "untried: an unasked run leaves the panel to Windows");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    rc = run();
    CHECK(untried_rows == 2 && untried_seen.found == 1 && untried_seen.usable == 1 && !untried_seen.on &&
              UNTAKEN, "untried: the row is offered unticked and nothing is taken");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    opt.untried_touch = 1;
    click_cancel = 1;
    run();
    CHECK(untried_seen.on && !strstr(seen_on, "PS/2") && strstr(seen_on, "USB touch screen;"),
          "untried: /untried-touch ticks its group and its row, and no other found row");
    click_cancel = 0;

    /* Ticked and cleared again: as if never touched. */
    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    untried_click = 0;
    rc = run();
    CHECK(UNTAKEN, "untried: a cleared row takes nothing");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    untried_click = 1;
    rc = run();
    CHECK(rc == 3 && TAKEN, "untried: the tick binds the panel from its own INF");
    CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS", "touch minidriver"), "untried: image placed");
    if (rc != 3) fprintf(stderr, "rc %d\n%s\n", rc, out);

    /* The user's own word about the touch row stays when the box is cleared again. */
    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    untried_click = -1;
    untried_dance = 1;
    run();
    untried_dance = 0;
    CHECK(dance_mark == 'x' && UNTAKEN, "untried: the touch row the user ticked stays ticked");

    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.yes = 0;
    untried_click = 1;
    rc = run();

    /* A later run keeps it without being asked; the box cannot be cleared. */
    untried_click = -1;
    memset(&untried_seen, 0, sizeof(untried_seen));
    run();
    CHECK(untried_seen.on && !untried_seen.usable && TAKEN, "untried: a recorded choice stays");

    /* A second panel Windows bound from the staged INF goes back too. */
    fake_device(&fk, UNTRIED2, "USB\\VID_0EEF&PID_0001", 1);
    fake_reg_str(&fk, "Enum\\" UNTRIED2, "Driver", "HIDClass\\0008");
    fake_reg_str(&fk, CLASS "HIDClass\\0008", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0008", "NTMPDriver", "RDCTOUCH.SYS");
    fake_reg_str(&fk, CLASS "HIDClass\\0008", "InfPath", "RDCTCH9U.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0008", "InfSection", "RDC_Install");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys"), "untried: prior binding back");
    CHECK(!fake_key_exists(&fk, 0, "Enum\\" UNTRIED2), "untried: a later panel is taken out");
    run();
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
              !fake_find(&fk, WIN "\\INF\\OTHER\\RDCTCH9U.INF"), "untried: image and INF removed");

    /* The switch is the other way to ask. */
    base(0);
    untried_panel(UNTRIED, "HIDClass\\0007");
    opt.untried_touch = 1;
    rc = run();
    CHECK(rc == 3 && TAKEN, "untried: /untried-touch binds the panel");

    /* Nothing there: the row cannot be ticked. */
    base(0);
    opt.yes = 0;
    rc = run();
    CHECK(untried_rows == 2 && !untried_seen.found && !untried_seen.usable && !untried_seen.on,
          "untried: no panel, the row cannot be ticked");

    /* A listed screen beside it is taken, the untried one is not. */
    base(0);
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    untried_panel(UNTRIED, "HIDClass\\0007");
    run();
    CHECK(fake_find(&fk, WIN "\\INF\\OTHER\\RDCTCH9X.INF") != 0 && UNTAKEN,
          "untried: a listed screen does not bring the untried one");
}

static void t_components_98(void)
{
    base(0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Game pads - Not found\r\n") != 0, "98 SE: pads offered, not found");
    CHECK(strstr(out, "not the client-free build") != 0, "98: a PLATDEV.INF that copies WIN4G.VXD leaves I2C unavailable");

    base(0);
    fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - Found: USB game pad") != 0 &&
              strstr(out, "[*] Settings and calibration program - Needed for USB devices") != 0,
          "98 SE: pad found and preselected, the settings program locked");

    base(1);
    fake_device(&fk, "ACPI\\PNP0C50\\1", "ACPI\\PNP0C50", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Keyboards - Possibly present: I2C input device (type known after installation)") != 0 &&
              strstr(out, "[x] Touch screens and pens - Possibly present: I2C input device (type known after installation)") != 0,
          "98: ACPI PNP0C50 preselects what it could be");

    base(1);
    fake_device(&fk, "ACPI\\ACPI0C50\\1", "ACPI\\ACPI0C50", 0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0, "98: a node not present does not count");
}

/* Windows' own HID drivers are not there: the job would bind without
   copying them, so the pad is left to the manual install. */
static void t_pads_hid_missing(void)
{
    int rc;
    base(0);
    fake_delete(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDPARSE.SYS");
    fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
    rc = run();
    CHECK(!reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcupad.sys"), "pad not bound without HIDPARSE.SYS");
    CHECK(file_has(INST "\\RDCH9X.REC", "Pending=manual"), "pad left to the manual install");
    if (!file_has(INST "\\RDCH9X.REC", "Pending=manual")) fprintf(stderr, "rc %d %s\n", rc, out);
}

/* A touch pad on Windows' own HID driver, as Windows lists it: its three
   collections name the USB node in their instance. */
#define TPAD "USB\\VID_1209&PID_000C\\INST_0"
#define TPAD_TAIL "USB&VID_1209&PID_000C&INST_0"
#define PART0 "Enum\\HID\\VID_1209&PID_000C&COL01\\0000" TPAD_TAIL
#define PART2 "Enum\\HID\\VID_1209&PID_000C&COL03\\0002" TPAD_TAIL
static void touch_pad(int touch)
{
    fake_device(&fk, TPAD, "USB\\VID_1209&PID_000C,USB\\CLASS_03", 1);
    fake_reg_str(&fk, "Enum\\" TPAD, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, "Enum\\" TPAD, "Class", "HIDClass");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "HID_Inst");
    fake_device(&fk, "HID\\VID_1209&PID_000C&COL01\\0000" TPAD_TAIL,
                touch ? "HID\\Vid_1209&Pid_000c&Col01,HID_DEVICE_UP:000D_U:0005,HID_DEVICE" :
                        "HID\\Vid_1209&Pid_000c&Col01,HID_DEVICE_UP:0001_U:0006,HID_DEVICE", 1);
    fake_device(&fk, "HID\\VID_1209&PID_000C&COL03\\0002" TPAD_TAIL,
                "HID\\Vid_1209&Pid_000c&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002", 1);
    fake_reg_str(&fk, PART0, "Driver", "HID\\0001");
    fake_reg_str(&fk, PART0, "Class", "HID");
    fake_reg_str(&fk, PART0, "DeviceDesc", "HID-compliant device");
    fake_reg_str(&fk, PART2, "Driver", "Mouse\\0001");
    fake_reg_str(&fk, PART2, "Class", "Mouse");
}

#define GOOD_LINE "mouse=*vmouse, msmouse.vxd"
#define PUT_BACK "Put Windows' own mouse line back in SYSTEM.INI"

static char mouse_text[300];
static void mouse_ini(const char *drv, const char *line)
{
    char *t = mouse_text;
    sprintf(t, "[boot]\r\nshell=Explorer.exe\r\nmouse.drv=%s\r\n[boot.description]\r\nmouse.drv=Standard mouse\r\n"
               "[386Enh]\r\nmouse=%s\r\ndevice=*vpd\r\n", drv, line);
    fake_text(&fk, WIN "\\SYSTEM.INI", t);
}

/* mouse=*vmd, left by another product: a USB screen or touch pad alone needs
   Windows' own line, and keeps it when it goes. */
static void t_mouse_line(void)
{
    static const char *const versions[] = { "4.10.1998", "4.10.2222", "4.90.3000" };
    static const struct { const char *drv, *line; int hid, put; } cases[] = {
        { "mouse.drv", "*vmd", 1, 1 },
        { "MOUSE.DRV", " *VMD ", 1, 1 },
        { "mouse.drv", "*vmd, vendor.vxd", 1, 0 },
        { "mouse.drv", "*vmouse", 1, 0 },
        { "winmouse.drv", "*vmd", 1, 0 },
        { "mouse.drv", "*vmd", 0, 0 }
    };
    unsigned i, v;
    int rc, pad;
    for (v = 0; v < 3; v++)
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
            for (pad = 0; pad < 2; pad++) {
                int foreign = !_stricmp(cases[i].drv, "winmouse.drv");
                base(0);
                strcpy(env.version_number, versions[v]);
                fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", versions[v]);
                if (!cases[i].hid) fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
                else if (pad) touch_pad(1);
                else fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
                mouse_ini(cases[i].drv, cases[i].line);
                drop_kinds(RK_BIT(RK_K_MOUSE) | (pad ? 0 : RK_BIT(RK_K_TOUCHPAD)));
                /* The PS/2 pad's row goes, the USB one stays. */
                if (pad) fake_reg_delete_tree(&fk, 0, ENUM_PS2);
                rc = run();
                CHECK(foreign || rc == 3, "mouse line: installed");
                CHECK(file_has(WIN "\\SYSTEM.INI", GOOD_LINE "\r\ndevice=*vpd") == cases[i].put,
                      "mouse line: *vmd alone is put right, for a HID pointer beside Windows' own mouse driver");
                CHECK(file_has(WIN "\\SYSTEM.INI", "[RDCHID]\r\nOld386Mouse=") == cases[i].put &&
                          !file_has(WIN "\\SYSTEM.INI", "OldMouse="), "mouse line: it is saved, and nothing else");
                CHECK((strstr(out, PUT_BACK) != 0) == cases[i].put && !strstr(out, "Select the RDC mouse driver"),
                      "mouse line: the plan says so");
                CHECK(!there(SYS "\\RDCMOU.DRV"), "mouse line: no mouse driver of ours");
                if (foreign)
                    CHECK(strstr(out, OTHER_MOUSE) != 0 && !there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
                              !there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS"),
                          "mouse line: beside another mouse driver no USB part is installed");
                restart_windows();
                reset_opt();
                opt.uninstall = 1;
                opt.purge = 1;
                rc = run();
                CHECK(foreign || rc == 0 || rc == 3, "mouse line: removed");
                rc = file_has(WIN "\\SYSTEM.INI", GOOD_LINE);
                CHECK(rc == cases[i].put, "mouse line: Windows' own line stays after the removal");
                if (!rc) CHECK(file_is(WIN "\\SYSTEM.INI", mouse_text), "mouse line: any other file is as it was");
                CHECK(!file_has(WIN "\\SYSTEM.INI", "[RDCHID]"), "mouse line: nothing of Setup's stays in it");
            }
    /* The PS/2 part comes first and goes first: no *vmd comes back under the
       screen, nor when that goes. */
    base(0);
    mouse_ini("mouse.drv", "*vmd");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    run();
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv") && file_has(WIN "\\SYSTEM.INI", "Old386Mouse=*vmd"),
          "mouse line: both parts");
    restart_windows();
    reset_opt();
    drop_kinds(RK_BIT(RK_K_MOUSE) | RK_BIT(RK_K_TOUCHPAD));
    run();
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=mouse.drv") && file_has(WIN "\\SYSTEM.INI", GOOD_LINE "\r\ndevice") &&
              there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS"), "mouse line: the screen alone stays");
    restart_windows();
    /* A line written since, with the screen installed. */
    reset_opt();
    rc = run();
    CHECK(rc == 0, "mouse line: a run over the screen alone changes nothing");
    mouse_ini("mouse.drv", "*vmd");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && file_has(WIN "\\SYSTEM.INI", GOOD_LINE), "mouse line: a later run puts it right and asks for a restart");
    restart_windows();
    /* Another mouse driver chosen since: Windows would write *vmd again. */
    mouse_ini("winmouse.drv", "*vmd");
    reset_opt();
    run();
    CHECK(file_is(WIN "\\SYSTEM.INI", mouse_text), "mouse line: left alone under the installed screen, beside another mouse driver");
    mouse_ini("mouse.drv", "*vmouse, msmouse.vxd");
    reset_opt();
    opt.uninstall = 1;
    run();
    CHECK(file_has(WIN "\\SYSTEM.INI", GOOD_LINE) && !file_has(WIN "\\SYSTEM.INI", "[RDCHID]"), "mouse line: right after all");
}

static void t_touchpads(void)
{
    int rc;
    base(0);
    touch_pad(1);
    /* Another device of the same kind of name does not become one. */
    fake_device(&fk, "USB\\VID_1209&PID_000C\\INST_1", "USB\\VID_1209&PID_000C,USB\\CLASS_03", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - Found: USB touch pad") != 0 ||
              strstr(out, "[x] Touch pads and pointing sticks - Found: PS/2") != 0, "98 SE: USB touch pad found");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcutpad.sys"), "touch pad bound");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS", "touch pad minidriver"), "RDCUTPAD.SYS placed");
    CHECK(reg_absent("Enum\\USB\\VID_1209&PID_000C\\INST_1", "Driver"), "the other device is left alone");
    CHECK(reg_is(PART0, "Driver", "Mouse\\0001") && reg_is(PART0, "Class", "Mouse") && reg_absent(PART0, "DeviceDesc") &&
              reg_is(PART2, "Driver", "Mouse\\0001"), "the first collection's name has the mouse's driver");
    /* It shows a mouse alone now, and stays ours on a second run. */
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_000C&COL01\\0000" TPAD_TAIL, "HardwareID", "HID_DEVICE_UP:0001_U:0002");
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcutpad.sys"), "kept on a second run");
    restart_windows();
    remove_all();
    run();
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") &&
              reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "touch pad handed back");
    CHECK(reg_is(PART0, "Driver", "HID\\0001") && reg_is(PART0, "Class", "HID") &&
              reg_is(PART0, "DeviceDesc", "HID-compliant device") && !fake_key_exists(&fk, 0, PART0 "\\RdcBefore"),
          "and so is its first collection's name");
    /* Windows Me: our one collection has a name of its own, with the same
       number. Both are looked at, whichever comes last. */
    base(0);
    touch_pad(1);
    rc = run();
    CHECK(rc == 3 && reg_is(PART0, "Driver", "Mouse\\0001"), "Me: bound");
    fake_device(&fk, "HID\\VID_1209&PID_000C\\0000" TPAD_TAIL,
                "HID\\VID_1209&PID_000C,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002", 1);
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "Mouse\\0002");
    restart_windows();
    remove_all();
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys") && reg_is(PART0, "Driver", "HID\\0001") &&
              !fake_key_exists(&fk, 0, PART0 "\\RdcBefore"), "Me: the old name gets its binding back");
    CHECK(reg_is("Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "Mouse\\0002"),
          "Me: what Windows bound itself stays");
    /* Me takes the old name with the same number at the restart: it gets the
       mouse's driver too, and its own back at the removal. */
    base(0);
    touch_pad(1);
    fake_device(&fk, "HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "HID\\VID_1209&PID_000C,HID_DEVICE_UP:FF00_U:0001", 0);
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "HIDClass\\0042");
    rc = run();
    CHECK(rc == 3 && reg_is(PART0, "Driver", "Mouse\\0001") &&
              reg_is("Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "Mouse\\0001"),
          "an old name with the same number is prepared too");
    restart_windows();
    remove_all();
    run();
    CHECK(reg_is(PART0, "Driver", "HID\\0001") &&
              reg_is("Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "HIDClass\\0042"),
          "both names get their own binding back");
    /* A later driver uses one of the names: it keeps that, and the other one
       gets back what it had. */
    base(0);
    touch_pad(1);
    fake_device(&fk, "HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "HID\\VID_1209&PID_000C,HID_DEVICE_UP:FF00_U:0001", 0);
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "HIDClass\\0042");
    run();
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "MAKER.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "Maker_Inst");
    fake_reg_str(&fk, PART0, "Driver", "Mouse\\0009");
    remove_all();
    run();
    CHECK(reg_is(PART0, "Driver", "Mouse\\0009") && !fake_key_exists(&fk, 0, PART0 "\\RdcBefore") &&
              reg_is("Enum\\HID\\VID_1209&PID_000C\\0000" TPAD_TAIL, "Driver", "HIDClass\\0042"),
          "a later driver keeps the name it uses, the other goes back");
    /* No mouse collection has a driver yet: Windows is left to ask. */
    base(0);
    touch_pad(1);
    reset_opt();
    sys.reg_delete_value(sys.ctx, PART2, "Driver");
    rc = run();
    CHECK(rc == 3 && reg_absent(PART0, "Driver") && reg_absent(PART0, "Class"), "no mouse driver to take over");

    base(0);
    touch_pad(0);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a USB keyboard and mouse is no touch pad");

    /* A keyboard on the pad's own interface would be lost with our driver. */
    base(0);
    touch_pad(1);
    fake_device(&fk, "HID\\VID_1209&PID_000C&COL04\\0003" TPAD_TAIL,
                "HID\\Vid_1209&Pid_000c&Col04,HID_DEVICE_SYSTEM_KEYBOARD,HID_DEVICE_UP:0001_U:0006", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a pad with a keyboard is left alone");
    base(0);
    touch_pad(1);
    fake_device(&fk, "HID\\VID_1209&PID_000C&COL04\\0003" TPAD_TAIL,
                "HID\\Vid_1209&Pid_000c&Col04, HID_DEVICE_UP:FF00_U:0001,HID_DEVICE", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcutpad.sys"), "a vendor collection does not matter");

    /* Another maker's driver keeps its pad. */
    base(0);
    touch_pad(1);
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "MAKER.INF");
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys"), "another maker's pad driver stays");
}

/* A screen or pen no INF names, on Windows' own HID driver. */
#define SCREEN "USB\\VID_1209&PID_0005\\INST_0"
#define SCREEN_TAIL "USB&VID_1209&PID_0005&INST_0"
#define SPART0 "Enum\\HID\\VID_1209&PID_0005&COL01\\0000" SCREEN_TAIL
#define SPART1 "Enum\\HID\\VID_1209&PID_0005&COL02\\0001" SCREEN_TAIL
static void touch_screen(const char *usage)
{
    char ids[100];
    fake_device(&fk, SCREEN, "USB\\VID_1209&PID_0005,USB\\CLASS_03", 1);
    fake_reg_str(&fk, "Enum\\" SCREEN, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, "Enum\\" SCREEN, "Class", "HIDClass");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "HID_Inst");
    sprintf(ids, "HID\\Vid_1209&Pid_0005&Col01,HID_DEVICE_UP:%s,HID_DEVICE", usage);
    fake_device(&fk, "HID\\VID_1209&PID_0005&COL01\\0000" SCREEN_TAIL, ids, 1);
    fake_device(&fk, "HID\\VID_1209&PID_0005&COL02\\0001" SCREEN_TAIL,
                "HID\\Vid_1209&Pid_0005&Col02,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002", 1);
    fake_device(&fk, "HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL,
                "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_UP:01FF_U:0001,HID_DEVICE", 1);
    fake_reg_str(&fk, SPART0, "Class", "HID");
    fake_reg_str(&fk, SPART0, "Mfg", "(Standard device)");
    fake_reg_str(&fk, SPART1, "Driver", "Mouse\\0001");
    fake_reg_str(&fk, SPART1, "Class", "Mouse");
}

static void kit_app(void);

/* An untried id that also shows a pen: not taken as a screen, only by its row. */
static void t_untried_pen_98me(void)
{
#ifndef S9X_FAMILY_95
    int ask;
    for (ask = 0; ask < 2; ask++) {
        base(0);
        kit_app();
        touch_screen("000D_U:0002");
        fake_reg_str(&fk, "Enum\\" SCREEN, "HardwareID", "USB\\VID_0EEF&PID_0001");
        opt.untried_touch = ask;
        run();
        CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", ask ? "RDCTOUCH.SYS" : "hidusb.sys"),
              "untried pen: taken only when asked for");
    }
#endif
}

static void t_screens(void)
{
    static const char *const usages[] = { "000D_U:0004", "000D_U:0002" };
    static const unsigned char problems[] = { 2, 8, 10, 31 };
    unsigned i;
    int rc;

    for (i = 0; i < 2; i++) {
        base(0);
        touch_screen(usages[i]);
        opt.list = 1;
        run();
        CHECK(strstr(out, "[x] Touch screens and pens - Found: USB touch screen") != 0, "a screen or pen is found by its collection");
        CHECK(strstr(out, "If you connect another USB touch screen later, run Setup again.") != 0, "a later one is named");
        reset_opt();
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "a screen no INF names is bound");
        CHECK(strstr(fk.last_job, "FLAGS nocopy quiet nocm\r\n") != 0, "its new collections come with the restart");
        /* It shows a mouse, a keyboard and a mouse. */
        CHECK(reg_is(SPART0, "Driver", "Mouse\\0001") && reg_absent(SPART0, "Mfg") && reg_absent(SPART1, "Driver") &&
                  reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "Mouse"),
              "its collections' names have drivers that fit, or none");
        /* Windows adds a node's new ids behind the old ones and would take
           the driver of the old. */
        CHECK(reg_absent(SPART1, "HardwareID") && !reg_absent(SPART0, "HardwareID"),
              "a name Windows has to find a driver for has no old ids");
        /* Setup again before the restart: the names keep what they got. */
        reset_opt();
        run();
        CHECK(reg_is(SPART0, "Driver", "Mouse\\0001") && reg_absent(SPART1, "Driver") &&
                  reg_is(SPART0 "\\RdcBefore", "Class", "HID") && reg_is(SPART1 "\\RdcBefore", "Driver", "Mouse\\0001"),
              "a second run before the restart changes no name again");
        /* It shows our mouse now, and stays ours on a second run. */
        fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL01\\0000" SCREEN_TAIL, "HardwareID", "HID_DEVICE_UP:0001_U:0002");
        reset_opt();
        rc = run();
        CHECK((rc == 0 || rc == 3) && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "kept on a second run");
        restart_windows();
        remove_all();
        run();
        CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
                  reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "and handed back");
        CHECK(reg_is(SPART0, "Class", "HID") && reg_is(SPART0, "Mfg", "(Standard device)") && reg_absent(SPART0, "Driver") &&
                  reg_is(SPART1, "Driver", "Mouse\\0001") && !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore"),
              "and so are its collections' names");
        CHECK(reg_is(SPART1, "HardwareID", "HID\\Vid_1209&Pid_0005&Col02,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002"),
              "with their ids");
    }

    /* The user gave it another driver since: its collections keep what they
       have by now. */
    base(0);
    touch_screen(usages[0]);
    run();
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "MAKER.INF");
    fake_reg_str(&fk, SPART1, "Driver", "Mouse\\0009");
    remove_all();
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys") && reg_is(SPART1, "Driver", "Mouse\\0009") &&
              !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore"), "a later driver keeps the collections it has");
    /* Also when that driver is another section of the INF it had. */
    base(0);
    touch_screen(usages[0]);
    run();
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "Other_Inst");
    fake_reg_str(&fk, SPART1, "Driver", "Mouse\\0009");
    remove_all();
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "InfSection", "Other_Inst") && reg_is(SPART1, "Driver", "Mouse\\0009") &&
              !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore"), "another section of the same INF is a later driver too");

    /* Another INF with the same loaders has the device now: the old row does
       not let Setup write the collections' names. */
    base(0);
    touch_screen(usages[0]);
    run();
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "OTHERTCH.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "Other_Inst");
    fake_reg_str(&fk, SPART0, "Driver", "HIDClass\\0009");
    fake_reg_str(&fk, SPART1, "Driver", "Mouse\\0009");
    reset_opt();
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "InfSection", "Other_Inst") && reg_is(SPART0, "Driver", "HIDClass\\0009") &&
              reg_is(SPART1, "Driver", "Mouse\\0009"), "a stale row writes no collection of another INF's driver");

    /* A mark that is neither of Setup's two cannot be told. */
    for (i = 0; i < 4; i++) {
        static const struct { unsigned long type, size; unsigned char v[4]; } bad[] = {
            { S9X_REG_BINARY, 4, { 3, 0, 0, 0 } }, { S9X_REG_BINARY, 4, { 1, 1, 0, 0 } },
            { S9X_REG_BINARY, 1, { 2, 0, 0, 0 } }, { S9X_REG_DWORD, 4, { 2, 0, 0, 0 } }
        };
        base(0);
        touch_screen(usages[0]);
        run();
        restart_windows();
        fake_reg_set(&fk, 0, SPART1 "\\RdcBefore", "Whole", bad[i].type, bad[i].v, bad[i].size);
        remove_all();
        rc = run();
        CHECK(rc == 2 && reg_is(SPART1 "\\RdcBefore", "Driver", "Mouse\\0001"),
              "a mark of another form leaves the old binding kept");
    }

    /* What was kept cannot be read: it is left, and the removal says so. */
    base(0);
    touch_screen(usages[0]);
    run();
    restart_windows();
    strcpy(fk.fail_get, "Whole");
    remove_all();
    rc = run();
    fk.fail_get[0] = 0;
    CHECK(rc == 2 && reg_is(SPART1 "\\RdcBefore", "Driver", "Mouse\\0001") &&
              reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "an old binding that cannot be read stays kept");
    remove_all();
    run();
    CHECK(reg_is(SPART1, "Driver", "Mouse\\0001") && !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore") &&
              reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "and goes back once it can");

    /* A mouse that is not there now is no pattern: its driver can be gone. */
    base(0);
    touch_screen(usages[0]);
    fake_reg_delete_tree(&fk, 1, "Config Manager\\Enum");
    fake_device(&fk, SCREEN, 0, 1);
    fake_device(&fk, SPART0 + 5, 0, 1);
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") && reg_absent(SPART0, "Driver") &&
              reg_absent(SPART0, "HardwareID"), "a mouse collection that is absent gives nothing");

    /* It cannot be handed back: the names stay with our driver. */
    base(0);
    touch_screen(usages[0]);
    run();
    restart_windows();
    fake_delete(&fk, WIN "\\INF\\HIDDEV.INF");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, SCREEN);
    remove_all();
    rc = run();
    CHECK(rc != 0 && rc != 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") &&
              reg_absent(SPART1, "Driver") && reg_is(SPART1 "\\RdcBefore", "Driver", "Mouse\\0001") &&
              reg_is(SPART0, "Driver", "Mouse\\0001"), "a failed hand-back leaves the collections as our driver needs them");
    /* Nor when one registry write or one write of the record fails on the
       way: the names are right as the removal returns, and after the check. */
    {
        int k, way, check, bad = 0;
        for (way = 0; way < 2; way++)
            for (k = 1; k < (way ? 12 : 60); k++) {
                base(0);
                touch_screen(usages[0]);
                run();
                restart_windows();
                fake_delete(&fk, WIN "\\INF\\HIDDEV.INF");
                fk.helper = H_FAIL_DEVICE;
                strcpy(fk.fail_device, SCREEN);
                remove_all();
                if (way) {
                    strcpy(fk.fail_write, INST "\\RDCH9X.NEW");
                    fk.fail_write_skip = k;
                } else {
                    fk.fail_set = k;
                }
                run();
                fk.fail_set = fk.fail_write_skip = 0;
                fk.fail_write[0] = 0;
                fk.helper = H_NORMAL;
                for (check = 0; check < 2; check++) {
                    if ((!reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") || !reg_absent(SPART1, "Driver") ||
                         !reg_is(SPART1 "\\RdcBefore", "Driver", "Mouse\\0001") || !reg_is(SPART0, "Driver", "Mouse\\0001")) &&
                        bad++ < 3)
                        fprintf(stderr, "  way %d, write %d fails: the names are not our driver's (check %d)\n%s\n", way, k,
                                check, out);
                    reset_opt();
                    opt.verify = 1;
                    run();
                }
            }
        CHECK(!bad, "one failed write leaves the collections as our driver needs them");
    }
    fk.helper = H_NORMAL;
    fk.fail_device[0] = 0;

    /* Have Disk: the names are put right by the check after the restart,
       when the collections show themselves already. */
    base(0);
    touch_screen(usages[0]);
    fk.helper = H_ABSENT;
    rc = run();
    CHECK(rc == 4 && !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore"), "Have Disk: the collections wait for the install");
    fk.helper = H_NORMAL;
    {
        static const char job[] = "RDCHDI-JOB 1\r\nJOB install\r\nRESULT x\r\nHWND 0\r\nDEVICE " SCREEN
                                  "\r\nINF " INST "\\PKG\\RDCTCH9X.INF\r\nCLASSID " S9X_SCREEN_ID "\r\nEND\r\n";
        static const char mouse[] = "RDCHDI-JOB 1\r\nJOB install\r\nRESULT x\r\nHWND 0\r\nDEVICE " PS2
                                    "\r\nINF " INST "\\PKG\\RDCMOU.INF\r\nEND\r\n";
        sys.helper(sys.ctx, INST, mouse, out, sizeof(out));
        sys.helper(sys.ctx, INST, job, out, sizeof(out));
    }
    fake_reg_str(&fk, SPART1, "HardwareID", "HID_DEVICE_SYSTEM_KEYBOARD,HID_DEVICE_UP:0001_U:0006");
    fake_reg_str(&fk, SPART0, "HardwareID", "HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002");
    fake_reg_str(&fk, SPART0, "Driver", "HIDClass\\0007");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "HIDClass\\0008");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK((rc == 0 || rc == 3) && reg_absent(SPART1, "Driver") && fake_key_exists(&fk, 0, SPART1 "\\RdcBefore"),
          "Have Disk: the check after the restart takes the old driver off a collection's name");
    CHECK(reg_absent(SPART0, "Driver") && reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver"),
          "Have Disk: neither mouse gets the wrong driver of the other");

    /* The power goes at any change of the installation; the removal then
       leaves the screen as it was. */
    {
        unsigned long k;
        int crashed = 1, tried = 0, bad = 0;
        for (k = 1; crashed && k < 4000; k++) {
            base(0);
            touch_screen(usages[0]);
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (!crashed) break;
            tried++;
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            if (rec_present()) {
                remove_all();
                run();
                restart_windows();
            }
            if ((!reg_is(SPART1, "Driver", "Mouse\\0001") || !reg_is(SPART0, "Class", "HID") ||
                 fake_key_exists(&fk, 0, SPART1 "\\RdcBefore")) && bad++ < 5)
                fprintf(stderr, "  stop at change %lu: the collections are not as they were\n%s\n", k, out);
        }
        CHECK(tried > 20 && !bad, "a stopped installation and its removal leave the collections as they were");
    }

    /* Twice: stopped where a collection is changed already, tried again and
       stopped again. */
    {
        unsigned long k, j;
        int crashed = 1, tried = 0, bad = 0;
        for (k = 1; crashed && k < 4000; k++) {
            for (j = 1 + k % 23; j < 4000; j += 23) {
                base(0);
                touch_screen(usages[0]);
                fk.crash_after = k;
                fk.changes = 0;
                run();
                crashed = fk.crashed;
                fake_power_on(&fk);
                restart_windows();
                if (!crashed || !fake_key_exists(&fk, 0, SPART1 "\\RdcBefore")) break;
                fake_delete(&fk, INST "\\RDCHSET.LCK");
                reset_opt();
                fk.crash_after = j;
                fk.changes = 0;
                run();
                if (!fk.crashed) {
                    fake_power_on(&fk);
                    break;
                }
                tried++;
                fake_power_on(&fk);
                restart_windows();
                fake_delete(&fk, INST "\\RDCHSET.LCK");
                if (rec_present()) {
                    remove_all();
                    run();
                    restart_windows();
                }
                if ((!reg_is(SPART1, "Driver", "Mouse\\0001") || !reg_is(SPART0, "Class", "HID") ||
                     fake_key_exists(&fk, 0, SPART1 "\\RdcBefore")) && bad++ < 5)
                    fprintf(stderr, "  stops at changes %lu and %lu: the collections are not as they were\n%s\n", k, j, out);
            }
        }
        CHECK(tried > 100 && !bad, "an installation stopped twice and its removal leave the collections as they were");
    }

    /* A tablet that is no screen (Digitizer), and a screen with a keyboard or
       a touch pad on its interface, stay. */
    base(0);
    touch_screen("000D_U:0001");
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a digitizer tablet stays with Windows");
    for (i = 0; i < 2; i++) {
        base(0);
        touch_screen(usages[0]);
        fake_device(&fk, "HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL,
                    i ? "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_UP:000D_U:0005,HID_DEVICE" :
                        "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_KEYBOARD,HID_DEVICE_UP:0001_U:0006", 1);
        run();
        CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a screen with a keyboard or touch pad stays");
    }

    /* Another maker's driver on the device, or on one of its collections. */
    base(0);
    touch_screen(usages[0]);
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "MAKER.INF");
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys"), "another maker's screen driver stays");
    base(0);
    touch_screen(usages[0]);
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL01\\0000" SCREEN_TAIL, "Driver", "HIDClass\\0003");
    fake_reg_str(&fk, CLASS "HIDClass\\0003", "InfPath", "MAKER.INF");
    fake_text(&fk, WIN "\\INF\\OTHER\\MAKER.INF", "[Version]\r\n");
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a maker's driver on a collection keeps the device");

    /* Two whose driver does not start, and the first cannot be handed back
       yet: the second is, and the check comes again. */
    base(0);
    touch_screen(usages[0]);
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0007");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "HID_Inst");
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") &&
              reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "RDCTOUCH.SYS"), "two screens bound");
    for (i = 0; i < 2; i++) {
        const char *held = i ? TOUCH : SCREEN, *other = i ? CLASS "HIDClass\\0000" : CLASS "HIDClass\\0007";
        fake_problem(&fk, SCREEN, 10);
        fake_problem(&fk, TOUCH, 10);
        fk.helper = H_FAIL_DEVICE;
        strcpy(fk.fail_device, held);
        reset_opt();
        opt.verify = 1;
        run();
        if (!i)
            CHECK(reg_is(other, "NTMPDriver", "hidusb.sys") && !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE),
                  "one is given back, the other tried again at the next start");
    }

    /* The driver does not start: at once, and seen at the next start. */
    for (i = 0; i < sizeof(problems); i++) {
        base(0);
        touch_screen(usages[0]);
        strcpy(fk.no_start, "RDCTOUCH.SYS");
        fk.start_problem = problems[i];
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys") &&
                  strstr(out, "The driver did not start: " SCREEN) != 0, "a screen whose driver does not start is given back");
    }
    base(0);
    touch_screen(usages[0]);
    strcpy(fk.no_start, "RDCTOUCH.SYS");
    fk.start_problem = 14;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "a restart is needed first");
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") &&
              !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "the check comes again after the restart");
    fake_problem(&fk, SCREEN, 10);
    run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "then the screen is given back");
}

static void t_pads_round_trip(void)
{
    static const char *const versions[] = { "4.10.2222", "4.90.3000", "4.10.1998" };
    int rc, i;
    for (i = 0; i < 3; i++) {
        base(0);
        strcpy(env.version_number, versions[i]);
        fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", versions[i]);
        fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcupad.sys"), "98, 98 SE and Me: pad bound");
        CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS", "pad minidriver"),
              "98, 98 SE and Me: RDCUPAD.SYS placed");
        CHECK(!strstr(fake_log(&fk), "Result: Result:"), "the result line says its word once");
    }
    /* One whose driver does not start is given back. */
    base(0);
    fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
    fake_problem(&fk, PAD, 10);
    run();
    CHECK(strstr(out, "The driver did not start: " PAD) != 0 && !reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcupad.sys"),
          "a pad whose driver does not start is given back");
    /* A serial number stays out of what Setup says and logs. */
    base(0);
    fake_device(&fk, "USB\\VID_045E&PID_028E\\SN00420042", "USB\\VID_045E&PID_028E", 1);
    fake_problem(&fk, "USB\\VID_045E&PID_028E\\SN00420042", 10);
    run();
    CHECK(strstr(out, "The driver did not start: USB\\VID_045E&PID_028E\r\n") != 0, "a device with a serial number is named");
    CHECK(!strstr(out, "SN00420042") && !strstr(fake_log(&fk), "SN00420042"),
          "and its serial number is neither shown nor logged");
    {
        char shown[S9X_PATH];
        CHECK(!strcmp(s9x_shown("Enum\\USB\\VID_045E&PID_028E\\SN00420042", shown, sizeof(shown)),
                      "Enum\\USB\\VID_045E&PID_028E"), "nor in its registry key's name");
        CHECK(!strcmp(s9x_shown("Enum\\HID\\VID_045E&PID_028E\\0000USB&VID_045E&PID_028E&SN00420042", shown,
                                sizeof(shown)), "Enum\\HID\\VID_045E&PID_028E"), "nor in a collection's");
        CHECK(!strcmp(s9x_shown("USB\\VID_045E&PID_028E\\INST_FACTORY42", shown, sizeof(shown)),
                      "USB\\VID_045E&PID_028E"), "a serial that begins as INST_ is one");
        CHECK(!strcmp(s9x_shown("USB\\VID_045E&PID_028E\\INST_0", shown, sizeof(shown)),
                      "USB\\VID_045E&PID_028E\\INST_0"), "Windows' own id stays");
    }
    {
        char shown[S9X_PATH];
        CHECK(!strcmp(s9x_shown("USB\\VID_045E&PID_028E\\6&22&0&2", shown, sizeof(shown)),
                      "USB\\VID_045E&PID_028E\\6&22&0&2"), "so does an id of the port");
    }
    base(0);
    fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
    run();
    /* Deselected on an upgrade: the row comes out. */
    reset_opt();
    drop_kinds(UKIND);
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS"), "/nousb upgrade removes the pad row");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(!fake_key_exists(&fk, 0, "Enum\\" PAD "\\") || !reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcupad.sys"),
          "pad handed back");
}
#endif

static void t_shared_class_and_descendants(void)
{
    char *before;
    int rc;
    static const unsigned char irq[4] = { 'o', 'r', 'i', 'g' };
    base(0);
    fake_reg_set(&fk, 0, ENUM_PS2 "\\LogConfig", "0000", S9X_REG_BINARY, irq, 4);
    fake_reg_str(&fk, CLASS "Mouse\\0000\\Settings", "Speed", "5");
    fake_device(&fk, "Root\\*PNP0F99\\0000", "*PNP0F99", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F99\\0000", "Driver", "Mouse\\0000");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3 && reg_is(ENUM_PS2, "Driver", "Mouse\\0001"), "shared class key: install binds a fresh key");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "shared class key: the other device's values kept");
    CHECK(file_has(INST "\\RDCHPS.SET", "Mouse\\0000\\Settings]"), "pair export holds the class descendants");
    CHECK(file_has(INST "\\RDCHPS.SET", "\\LogConfig]"), "pair export holds the Enum descendants");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3, "shared class key: removal");
    CHECK(reg_is(ENUM_PS2, "Driver", "Mouse\\0001") && reg_is(CLASS "Mouse\\0001", "DevLoader", "*vmouse"),
          "shared class key: the pair restored to a free class key");
    CHECK(reg_is(CLASS "Mouse\\0001\\Settings", "Speed", "5"), "class descendants restored there");
    {
        unsigned char d[8];
        unsigned long t, n = sizeof(d);
        CHECK(sys.reg_get(sys.ctx, S9X_HKLM, ENUM_PS2 "\\LogConfig", "0000", &t, d, &n) == S9X_OK &&
              n == 4 && !memcmp(d, irq, 4), "the original LogConfig back");
    }
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse") && reg_is(CLASS "Mouse\\0000\\Settings", "Speed", "5"),
          "the shared key untouched");
    free(before);
}

static void t_changed_file_kept(void)
{
    int rc;
    base(0);
    run();
    fake_text(&fk, SYS "\\RDCMOU.DRV", "someone else's");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\RDCMOU.DRV", "someone else's"), "removal keeps a file changed since");
    CHECK(strstr(out, "Kept (changed since Setup placed it): " SYS "\\RDCMOU.DRV") != 0, "the changed file is named");
    CHECK(!fake_find(&fk, SYS "\\RDCWHL.EXE"), "unchanged files still removed");

    /* An in-use file is deleted at the next start. */
    base(0);
    run();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_has(WIN "\\WININIT.INI", "NUL=" SYS "\\RDCHID.VXD"), "in-use file removal deferred with NUL");
    CHECK(file_has(WIN "\\WININIT.INI", "NUL=C:\\OLD.TMP"), "deferred removal keeps unrelated entries");
}

static void t_ini_edits(void)
{
    struct s9x_buf b;
    struct s9x_span v;
    base(0);
    s9x_buf_init(&b, &sys);
    s9x_buf_str(&b, "; head\r\n[boot]\r\na=1\r\n\r\n[Other]\r\nb=2\r\n[boot]\r\nc=3\r\n");
    CHECK(s9x_ini_set(&b, "BOOT", "A", "9", 1) && strstr(b.data, "[boot]\r\na=9\r\n"), "INI set keeps the key's spelling");
    CHECK(s9x_ini_set(&b, "boot", "new", "x", 1) && strstr(b.data, "a=9\r\nnew=x\r\n\r\n[Other]"),
          "INI set adds to the first section, before its blank lines");
    CHECK(s9x_ini_replace_line(&b, "Other", "b", " b = \"quoted\"", 13) && strstr(b.data, "\r\n b = \"quoted\"\r\n"),
          "RESTORE_LINE replaces the whole key line");
    CHECK(s9x_ini_delete(&b, "boot", "new") && !strstr(b.data, "new="), "INI delete");
    CHECK(s9x_ini_set(&b, "Fresh", "k", "v", 1) && strstr(b.data, "c=3\r\n[Fresh]\r\nk=v\r\n"), "INI set adds a section");
    CHECK(s9x_ini_get(b.data, "boot", "c", &v) == 0, "only the first section of a name is read");
    CHECK(s9x_ini_delete(&b, "Fresh", "k") && s9x_ini_empty(b.data, "Fresh") &&
          s9x_ini_drop_section(&b, "Fresh") && !strstr(b.data, "[Fresh]"), "an emptied section dropped");
    s9x_buf_free(&b);
    CHECK(s9x_wininit_add(&sys, WIN, "NUL", "C:\\X.TMP") == S9X_OK &&
          file_is(WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\nNUL=C:\\X.TMP\r\n"), "WININIT.INI appends, repeats allowed");
    CHECK(s9x_wininit_add(&sys, WIN, "NUL", "C:\\X.TMP") == S9X_OK &&
          file_is(WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\nNUL=C:\\X.TMP\r\n"), "the same line is not repeated");
    CHECK(s9x_wininit_drop(&sys, WIN, "NUL", "C:\\X.TMP") == S9X_OK &&
          file_has(WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n") &&
          !file_has(WIN "\\WININIT.INI", "X.TMP"), "a withdrawn rename leaves the rest");
    fake_delete(&fk, WIN "\\WININIT.INI");
    CHECK(s9x_wininit_add(&sys, WIN, "C:\\A", "C:\\B") == S9X_OK &&
          file_is(WIN "\\WININIT.INI", "[rename]\r\nC:\\A=C:\\B\r\n"), "WININIT.INI created with [rename]");
    CHECK(fk.live_allocs == 0, "INI helpers release their memory");
}

static void t_job_contract(void)
{
    struct s9x_buf b;
    struct s9x_jobres r;
    base(0);
    s9x_buf_init(&b, &sys);
    CHECK(s9x_job_text(&b, "section", 0, 0, "C:\\RDCHID\\PKG\\RDCSMBD.INF", "RDC.StaticInstall", 0) &&
          !strcmp(b.data, "RDCHDI-JOB 1\r\nJOB section\r\nRESULT RDCHDI.OUT\r\nHWND 0\r\n"
                          "INF C:\\RDCHID\\PKG\\RDCSMBD.INF\r\nSECTION RDC.StaticInstall\r\nEND\r\n"),
          "section job text");
    s9x_buf_free(&b);
    s9x_buf_init(&b, &sys);
    CHECK(s9x_job_text(&b, "section", 0, 0, "C:\\RDCHID\\PKG\\RDCSMBD.INF", "RDC.StaticInstall",
                       S9X_JOB_NOCOPY | S9X_JOB_QUIET) &&
          strstr(b.data, "SECTION RDC.StaticInstall\r\nFLAGS nocopy\r\nEND\r\n"),
          "section job: nocopy alone");
    s9x_buf_free(&b);
    s9x_buf_init(&b, &sys);
    CHECK(s9x_job_text(&b, "install", 0, PS2, "C:\\RDCHID\\PKG\\RDCMOU.INF", 0, S9X_JOB_NOCOPY | S9X_JOB_QUIET) &&
          strstr(b.data, "DEVICE " PS2 "\r\nINF C:\\RDCHID\\PKG\\RDCMOU.INF\r\nFLAGS nocopy quiet\r\nEND\r\n"),
          "install job text");
    s9x_buf_free(&b);
    s9x_buf_init(&b, &sys);
    CHECK(s9x_job_text(&b, "install", 0, "USB\\VID_1209&PID_000C\\INST_0", "C:\\RDCUTP9X.INF", 0,
                       S9X_JOB_NOCOPY | S9X_JOB_QUIET | S9X_JOB_PICK) &&
          strstr(b.data, "INF C:\\RDCUTP9X.INF\r\nCLASSID USB\\RDCUTPAD_PICK\r\nFLAGS nocopy quiet\r\nEND\r\n"),
          "touch pad install job names the model");
    s9x_buf_free(&b);
    s9x_buf_init(&b, &sys);
    CHECK(!s9x_job_text(&b, "install", 0, "A B", "C:\\X.INF", 0, 0), "an operand with a blank is refused");
    s9x_buf_free(&b);
    CHECK(s9x_job_parse("RDCHDI 1\r\nJOB install\r\nRESULT installed-restart\r\nEND 3\r\n", &r) == S9X_OK &&
          !strcmp(r.verdict, "installed-restart"), "result parsed");
    CHECK(s9x_job_parse("RDCHDI 1\r\nRESULT installed\r\nEND 3\r\n", &r) != S9X_OK, "END count checked");
    CHECK(s9x_job_parse("RDCHDI 1\r\nRESULT installed\r\n", &r) != S9X_OK, "no END: no result");
    CHECK(s9x_job_parse("RDCHDI 1\r\nRESULT failed ERR_DI_BAD_INF 510\r\nEND 2\r\n", &r) == S9X_OK &&
          !strcmp(r.detail, "ERR_DI_BAD_INF 510"), "failure detail kept");
    CHECK(fk.live_allocs == 0, "job helpers release their memory");
}

static void t_settings_kept(void)
{
    int rc;
    base(0);
    run();
    fake_reg_str(&fk, "Software\\RDC\\WinHid\\Diagnostics", "Last", "x");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && fake_key_exists(&fk, 0, "Software\\RDC\\WinHid"), "settings kept without /purge");
    CHECK(!fake_key_exists(&fk, 0, "Software\\RDC\\WinHid\\Diagnostics"), "Diagnostics always removed");
}

static void t_removal_rollback(void)
{
    char *before, *after;
    int rc;
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    before = fake_snapshot(&fk);
    run();
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 2, "failed pointing removal: 2");
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"), "failed removal: INI edits rolled back");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "failed removal: binding rolled back");
    CHECK(fake_find(&fk, INST "\\RDCHPS.SET") && fake_find(&fk, INST "\\RDCH9X.REC") &&
          fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY), "failed removal keeps backups, record and entry");
    fk.fail_copy[0] = 0;
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !strcmp(before, after), "retry of the removal restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

/* ---- the RDCHPS.* snapshots (rdchup.h: screened before the planner) ---- */

static void ps2_snapshot(const char *path, const char *desc, const char *extra, int complete)
{
    char t[1200];
    sprintf(t, "REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000]\r\n"
               "%s\"DevLoader\"=\"*vmouse\"\r\n\"DriverDesc\"=\"%s\"\r\n\"InfPath\"=\"MSMOUSE.INF\"\r\n"
               "\"InfSection\"=\"PS2_Inst\"\r\n\r\n[HKEY_LOCAL_MACHINE\\Enum\\BIOS\\*PNP0F13\\00]\r\n"
               "\"Driver\"=\"Mouse\\\\0000\"\r\n\"DeviceDesc\"=\"Standard PS/2 Port Mouse\"\r\n"
               "\"Mfg\"=\"(Standard mouse types)\"%s", extra, desc, complete ? "\r\n" : "");
    fake_text(&fk, path, t);
}

static void owned_ps2(void)
{
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DriverDesc", "RDC PS/2 mouse");
}

static void t_rdchps_screening(void)
{
    char *before, *after;
    int rc;

    /* A valid PRE the earlier installer left in the system directory, for
       a device RDCHID.VXD still owns: the original it restores. */
    base(0);
    owned_ps2();
    ps2_snapshot(SYS "\\RDCHPS.PRE", "Legacy PS/2 Mouse", "", 1);
    rc = run();
    CHECK(rc == 3, "legacy PRE in the system directory: install");
    if (rc != 3) fprintf(stderr, "%s\n", out);
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "legacy PRE: owned binding kept");
    CHECK(!file_has(INST "\\RDCHPS.SET", "PAIR " PS2), "legacy PRE: no second original saved");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse") &&
          reg_is(CLASS "Mouse\\0000", "DriverDesc", "Legacy PS/2 Mouse"), "legacy PRE: its original restored");
    CHECK(!fake_find(&fk, SYS "\\RDCHPS.PRE"), "legacy PRE removed with the removal");

    /* Stand-in values are not Windows' originals: an owned device without
       another original is a backup error, nothing changes. */
    base(0);
    owned_ps2();
    ps2_snapshot(SYS "\\RDCHPS.REG", "Stand-in mouse", "\"PlatBackup\"=\"stand-in\"\r\n", 1);
    before = fake_snapshot(&fk);
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && !strcmp(before, after), "stand-in snapshot not used: refused, nothing changed");
    free(before);
    free(after);
    base(0);
    owned_ps2();
    ps2_snapshot(SYS "\\RDCHPS.REG", "Stand-in mouse",
                 ";PLAT: stand-in values, the previous driver was not seen\r\n", 1);
    CHECK(run() == 1, "legacy stand-in line: refused");

#ifndef CHOSEN
    /* A PRE with no device on RDCHID.VXD is stale: the live original is
       saved instead and comes back at removal. A chosen folder that has it
       and no record is somebody's. */
    base(0);
    ps2_snapshot(INST "\\RDCHPS.PRE", "Stale PS/2 Mouse", "", 1);
    rc = run();
    CHECK(rc == 3 && file_has(INST "\\RDCHPS.SET", "PAIR " PS2), "stale PRE set aside: live pair saved");
    CHECK(!fake_find(&fk, INST "\\RDCHPS.PRE"), "stale PRE deleted by the install");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DriverDesc", "Standard PS/2 Port Mouse"),
          "stale PRE: the live original restored, not the stale one");
#endif

    /* An incomplete REG gives way to the BAK beside it. */
    base(0);
    owned_ps2();
    ps2_snapshot(SYS "\\RDCHPS.REG", "Damaged mouse", "", 0);
    ps2_snapshot(SYS "\\RDCHPS.BAK", "Backup PS/2 Mouse", "", 1);
    rc = run();
    CHECK(rc == 3, "incomplete REG: install from the BAK");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DriverDesc", "Backup PS/2 Mouse"), "incomplete REG: BAK restored");
    CHECK(!fake_find(&fk, SYS "\\RDCHPS.REG") && !fake_find(&fk, SYS "\\RDCHPS.BAK"),
          "legacy snapshots removed with the removal");
}

/* ---- an SMBus controller bound before: its saved INF and section ---- */

/* An earlier Setup saved the controller bound to a vendor INF and loader;
   this one upgrades over that record and its removal binds the saved INF
   and section again through the helper. */
static void t_smbus_bound_original(void)
{
    char saved[600];
    int rc;
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"), "SMBus controller bound to RDCHID");
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    /* As an earlier Setup published it (s9x_write_safe). */
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    reset_opt();
    rc = run();
    CHECK(rc == 3 && (file_is(INST "\\RDCHSMB.INI", saved) || published_is(INST "\\RDCHSMB.INI", saved)),
          "upgrade keeps the saved bound original");
    CHECK(reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"), "upgrade keeps the owned binding");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3, "removal restores the bound SMBus original");
    if (rc != 3) fprintf(stderr, "%s\n", out);
    {
        char drv[64], cls[200];
        int ok = fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv));
        sprintf(cls, CLASS "%s", ok ? drv : "-");
        CHECK(ok && reg_is(cls, "DevLoader", "SMBVEND.VXD") && reg_is(cls, "InfPath", "SMBVEND.INF") &&
              reg_is(cls, "InfSection", "SMBUS_DRV"), "the saved INF, loader and section bound again");
        CHECK(strstr(fk.last_job, "INF " WIN "\\INF\\SMBVEND.INF\r\nSECTION SMBUS_DRV\r\n") != 0,
              "through the helper's install job with the saved section");
        CHECK(!fake_key_exists(&fk, 0, CLASS "System\\0001") || !reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"),
              "no RDCHID binding left behind");
    }
    CHECK(!fake_find(&fk, INST "\\RDCHSMB.INI"), "saved SMBus set retired");
}

/* Windows 98 binds a System-class SMBus controller with MACHINE.INF or a
   chipset INF and no DevLoader (docs/using/rdchid-install.md: bindable,
   its INF saved and applied again). The restore's helper job writes the
   controller a class key of its own; a later failed step deletes it. */
static void t_smbus_inf_only_original(void)
{
    static const char saved[] = "[SMBus1]\r\nInstance=" SMB "\r\nState=bound\r\n"
                                "Inf=SMBCHIP.INF\r\nSection=SMBUS_DRV\r\n\r\n";
    static const char loader[] = "HKR,,DevLoader,,SMBVEND.VXD\r\n";
    char *chip = malloc(strlen(smbvend) + 1), *line;
    char drv[64], cls[200];
    int rc, ok;

    strcpy(chip, smbvend);
    line = strstr(chip, loader);
    if (line) memmove(line, line + sizeof(loader) - 1, strlen(line + sizeof(loader) - 1) + 1);
    CHECK(line != 0, "chipset INF fixture without a loader");
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    fake_text(&fk, WIN "\\INF\\SMBCHIP.INF", chip);
    free(chip);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    fake_reg_str(&fk, "Enum\\" SMB, "Driver", "System\\0002");
    fake_reg_str(&fk, CLASS "System\\0002", "DriverDesc", "Chipset SMBus controller");
    fake_reg_str(&fk, CLASS "System\\0002", "InfPath", "SMBCHIP.INF");
    fake_reg_str(&fk, CLASS "System\\0002", "InfSection", "SMBUS_DRV");
    rc = run();
    CHECK(rc == 3, "an INF-bound SMBus controller with no loader: installed");
    if (rc != 3) fprintf(stderr, "%s\n", out);
    CHECK(reg_is(CLASS "System\\0002", "DevLoader", "RDCHID.VXD"), "INF-only original: bound to RDCHID");
    CHECK(published_is(INST "\\RDCHSMB.INI", saved), "INF-only original saved: bound, its INF and section, no loader");

    /* A step after the SMBus restore fails: the class key the helper wrote
       goes with the rest of the run. */
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 2, "INF-only original: failed removal: 2");
    CHECK(strstr(fk.last_job, "INF " WIN "\\INF\\SMBCHIP.INF\r\nSECTION SMBUS_DRV\r\n") != 0,
          "INF-only original: the helper applied the saved INF before the failure");
    CHECK(reg_is("Enum\\" SMB, "Driver", "System\\0002") &&
          reg_is(CLASS "System\\0002", "DevLoader", "RDCHID.VXD"),
          "failed removal: the SMBus binding rolled back");
    CHECK(!fake_key_exists(&fk, 0, CLASS "System\\0001"),
          "failed removal: the class key the restore's helper job wrote is gone");

    fk.fail_copy[0] = 0;
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3, "INF-only original: the retried removal restores it");
    ok = fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv));
    sprintf(cls, CLASS "%s", ok ? drv : "-");
    CHECK(ok && reg_is(cls, "InfPath", "SMBCHIP.INF") && reg_is(cls, "InfSection", "SMBUS_DRV") &&
          !fake_reg_get_str(&fk, cls, "DevLoader", drv, sizeof(drv)),
          "INF-only original: its INF and section bound again, no loader");
    CHECK(!fake_find(&fk, INST "\\RDCHSMB.INI"), "INF-only original: saved SMBus set retired");
}

/* ---- RDCHCF32.EXE and its Start menu items ---- */

#define PROGRAMS WIN "\\Start Menu\\Programs"
#define GROUP PROGRAMS "\\RDC WinHID"
#define LINK_SETTINGS GROUP "\\RDC WinHID Settings.LNK"
#define LINK_PAD GROUP "\\Touchpad settings.LNK"
#define LINK_STICK GROUP "\\TrackPoint settings.LNK"
#define LINK_TOUCH GROUP "\\Calibrate touch screen.LNK"

static void kit_app(void)
{
    fake_text(&fk, KITROOT "\\TOOLS\\RDCHCF32.EXE", "settings program");
    fake_text(&fk, KITROOT "\\README.TXT", "how to use it");
    fake_text(&fk, KITROOT "\\SETTINGS.TXT", "every setting");
    /* With the status program and the applet, so that the app tests stop
       through them too. */
    kit_file("RDCHMON.EXE", "status program");
    kit_file("RDCHID.CPL", "applet 1");
    kit_sums();
}

static void synaptics_id(void)
{
    fake_reg_str(&fk, ENUM_PS2, "HardwareID", "*SYN0002");
    fake_reg_str(&fk, ENUM_PS2, "CompatibleIDs", "*PNP0F13");
}

static void evidence(unsigned i, unsigned long protocol, unsigned long state, unsigned long caps)
{
    unsigned char *r = fk.evidence + i * 256U;
    unsigned long v[6];
    unsigned k, j;
    v[0] = 256;
    v[1] = 1;
    v[2] = i;
    v[3] = 1;
    v[4] = protocol;
    v[5] = state;
    memset(r, 0, 256);
    for (k = 0; k < 6; k++)
        for (j = 0; j < 4; j++) r[k * 4 + j] = (unsigned char)(v[k] >> (8 * j));
    for (j = 0; j < 4; j++) r[32 + j] = (unsigned char)(caps >> (8 * j));
    if ((i + 1) * 256UL > fk.evidence_len) fk.evidence_len = (i + 1) * 256UL;
}

/* ---- the check at the first start when the PS/2 device does not answer ---- */

#define NO_POINTER "RDC WinHID could not get the touch pad or mouse on the PS/2 port to work."
#define NO_POINTER_BACK "Restart Windows. If it still does not work after that, Windows takes the device back by " \
    "itself. You can also remove RDC WinHID. Without a mouse:"
#define NO_POINTER_KEPT "Restart Windows. If it still does not work, remove RDC WinHID: the device then goes back " \
    "to Windows. Without a mouse:"
#define NO_POINTER_RUN "choose Run, type " INST "\\SETUP.EXE /uninstall and restart Windows when Setup is done.\r\n"

static int check_run(void)
{
    reset_opt();
    opt.verify = 1;
    opt.nopause = 1;
    return run();
}

/* The user logs on. Windows 95 to Me work through RunOnce until no value is
   left, taking each away before they run it, and only then show the desktop;
   then once through Run (read on 95 OSR2, 98 SE and Me). */
static int logon(void)
{
    int n, rc = 0;
    out[outlen = 0] = 0;
    for (n = 0; !reg_absent(S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE); n++) {
        CHECK(n < 3, "logon: a RunOnce value that is there again each time: no desktop");
        fake_reg_delete_value(&fk, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE);
        if (n < 3) rc = check_run();
    }
    return reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE) ? rc : check_run();
}

static int first_start(void)
{
    fk.mark = 0;
    return logon();
}

/* Another present mouse of Windows, with a Problem or none. */
static void other_mouse(const char *path, int problem)
{
    char key[300];
    fake_device(&fk, path, "HID\\VID_046D&PID_C016", !problem);
    sprintf(key, "Enum\\%s", path);
    fake_reg_str(&fk, key, "Driver", "Mouse\\0007");
    fake_reg_str(&fk, key, "Class", "Mouse");
    fake_reg_str(&fk, CLASS "Mouse\\0007", "DevLoader", "*ntkern");
    if (problem) fake_reg_set(&fk, 1, "Config Manager\\Enum\\C29AFFFF", "HardWareKey", S9X_REG_SZ, path,
                              (unsigned long)strlen(path) + 1);
    if (problem) fake_reg_set(&fk, 1, "Config Manager\\Enum\\C29AFFFF", "Problem", S9X_REG_DWORD, "\034\0\0\0", 4);
}

static void t_no_pointer(void)
{
    int rc;

    base(0);
    kit_app();
    CHECK(run() == 3, "no pointer: installed");
    fk.evidence_empty = 1;
    rc = first_start();
    CHECK(rc == 4 && strstr(out, NO_POINTER) && strstr(out, NO_POINTER_RUN), "no pointer: said, with the way out");
    CHECK(strstr(out, NO_POINTER_BACK) != 0, "no pointer, the PS/2 device alone: it goes back by itself");
    CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE) && file_has(INST "\\RDCH9X.REC", "Phase=done"),
          "no pointer: the install is done and the check comes once more");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "no pointer: removal gives the device back");

    base(0);
    kit_app();
    run();
    CHECK(first_start() == 0 && fk.waited_ms == S9X_CHECK_WAIT_MS, "a driver that serves the mouse: no wait");

    base(0);
    kit_app();
    run();
    fk.driver_dead = 1;
    CHECK(first_start() == 4 && strstr(out, NO_POINTER), "a driver that does not run serves no pointer");

    base(0);
    kit_app();
    run();
    evidence(0, 7 /* TrackPoint */, 1 /* served */, 0);
    fk.driver_late = 9;
    CHECK(first_start() == 0 && !strstr(out, NO_POINTER) && fk.waited_ms == 9000 + S9X_CHECK_WAIT_MS, "a driver that starts late is waited for");
    CHECK(fake_find(&fk, LINK_STICK) != 0, "... and its device gets the Start menu item");

    base(0);
    kit_app();
    run();
    evidence(0, 1 /* PS/2 mouse */, 1 /* served */, 0);
    CHECK(first_start() == 0 && !strstr(out, NO_POINTER), "a plain PS/2 mouse is a pointer");

    base(0);
    kit_app();
    run();
    evidence(0, 10 /* I2C touch pad */, 1 /* served */, 0);
    CHECK(first_start() == 0 && !strstr(out, NO_POINTER), "a pad on I2C is a pointer");

    base(0);
    kit_app();
    run();
    evidence(0, 12 /* I2C keyboard */, 1 /* served */, 0);
    evidence(1, 4 /* Synaptics */, 3 /* declined */, 0);
    CHECK(first_start() == 4 && strstr(out, NO_POINTER), "a keyboard and a declined pad are no pointer");

    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    other_mouse("HID\\VID_046D&PID_C016\\0", 0);
    CHECK(first_start() == 0 && !strstr(out, NO_POINTER), "a USB mouse is a pointer");

    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    other_mouse("HID\\VID_046D&PID_C016\\0", 1);
    CHECK(first_start() == 4 && strstr(out, NO_POINTER), "a mouse with a problem is no pointer");

    /* The user left the PS/2 row out: Windows' own driver has the device. */
    base(0);
    kit_app();
    drop_kinds(RK_BIT(RK_K_TOUCHPAD) | RK_BIT(RK_K_MOUSE));
    run();
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "the PS/2 row left out keeps Windows' driver");
    fk.evidence_empty = 1;
    first_start();
    CHECK(!strstr(out, NO_POINTER), "no word on a PS/2 device Setup left to Windows");
}

/* ---- RDCHMON.EXE and its Startup link ---- */

#define STARTUP PROGRAMS "\\StartUp"
#define LINK_MON STARTUP "\\RDCHMON.LNK"

/* Setup's Startup item as it was on Windows 95 after an update: the link Setup made, read in
   a guest, with the new program's times, which gives the checksum that guest listed. And
   the one of Windows 98 SE after a first install, read there. */
static const unsigned char link_95[] = {
    76,0,0,0,1,20,2,0,0,0,0,0,192,0,0,0,0,0,0,70,
    31,0,0,0,32,0,0,0,160,180,102,89,155,147,221,1,0,192,249,183,
    57,147,221,1,0,238,92,20,211,147,221,1,0,44,1,0,0,0,0,0,
    1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,96,0,20,0,
    31,0,224,79,208,32,234,58,105,16,162,216,8,0,43,48,48,157,25,0,
    35,67,58,92,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,241,138,22,0,49,0,0,0,0,0,152,93,239,91,16,128,82,100,99,
    104,105,100,0,0,27,0,50,0,0,44,1,0,152,93,3,92,32,128,82,
    100,99,104,109,111,110,46,101,120,101,0,0,0,0,73,0,0,0,28,0,
    0,0,1,0,0,0,28,0,0,0,50,0,0,0,128,82,100,99,72,0,
    0,0,22,0,0,0,3,0,0,0,88,144,117,93,16,0,0,0,87,73,
    78,57,53,0,67,58,92,82,68,67,72,73,68,92,82,68,67,72,77,79,
    78,46,69,88,69,0,0,7,0,82,68,67,72,77,79,78,30,0,46,46,
    92,46,46,92,46,46,92,46,46,92,82,68,67,72,73,68,92,82,68,67,
    72,77,79,78,46,69,88,69,9,0,67,58,92,82,68,67,72,73,68
};
static const unsigned char link_98[] = {
    76,0,0,0,1,20,2,0,0,0,0,0,192,0,0,0,0,0,0,70,
    31,0,0,0,32,0,0,0,0,88,79,83,146,147,221,1,0,192,249,183,
    57,147,221,1,0,24,210,41,211,147,221,1,0,44,1,0,0,0,0,0,
    1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,96,0,20,0,
    31,15,224,79,208,32,234,58,105,16,162,216,8,0,43,48,48,157,25,0,
    35,67,58,92,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,81,141,22,0,49,0,0,0,0,0,152,93,68,84,16,128,82,100,99,
    104,105,100,0,0,27,0,50,0,0,44,1,0,152,93,76,146,32,128,82,
    100,99,104,109,111,110,46,101,120,101,0,0,0,0,73,0,0,0,28,0,
    0,0,1,0,0,0,28,0,0,0,50,0,0,0,104,250,69,0,72,0,
    0,0,22,0,0,0,3,0,0,0,57,67,68,82,16,0,0,0,87,73,
    78,57,56,0,67,58,92,82,68,67,72,73,68,92,82,68,67,72,77,79,
    78,46,69,88,69,0,0,7,0,82,68,67,72,77,79,78,30,0,46,46,
    92,46,46,92,46,46,92,46,46,92,82,68,67,72,73,68,92,82,68,67,
    72,77,79,78,46,69,88,69,9,0,67,58,92,82,68,67,72,73,68,0,
    0,0,0
};

static void put_bytes(const char *path, const unsigned char *b, unsigned long n)
{
    char fill[401];
    memset(fill, 'x', n);
    fill[n] = 0;
    fake_text(&fk, path, fill);
    memcpy(fake_find(&fk, path)->data, b, n);
}

static void kit_mon(const char *content)
{
    kit_file("RDCHMON.EXE", content);
    kit_sums();
}

static void t_status_program(void)
{
    char *before, *after;
    int rc;

    /* A kit that carries it: placed, started by the Startup group, recorded,
       and taken out again with the rest. */
    base(0);
    kit_mon("status program 1");
    fake_text(&fk, STARTUP "\\Other.lnk", "another program's");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3 && file_is(INST "\\RDCHMON.EXE", "status program 1"), "status program installed");
    CHECK(file_is(LINK_MON, "LNK " INST "\\RDCHMON.EXE||" INST "|RDCHMON"), "status program started at logon");
    CHECK(file_has(INST "\\RDCH9X.REC", "Kind=link\r\nPath=" LINK_MON), "startup item recorded");
    CHECK(strstr(out, "Install the RDC WinHID status program (RDCHMON.EXE)") != 0, "plan names the status program");
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 0, "verify with the status program: 0");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !there(INST "\\RDCHMON.EXE") && !there(LINK_MON) && there(STARTUP "\\Other.lnk"),
          "removal takes the status program and its link only");
    CHECK(fk.stops == 1 && strstr(fk.logtext, "Program: stop RDCHMON.EXE"),
          "removal ends the running status program");
    CHECK(!strcmp(before, after), "removal with the status program restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);

    /* An upgrade replaces the program and keeps the one link. */
    base(0);
    kit_mon("status program 1");
    run();
    restart_windows();
    reset_opt();
    opt.upgrade = 1;
    kit_mon("status program 2");
    rc = run();
    restart_windows();
    CHECK(ended(rc) && file_is(INST "\\RDCHMON.EXE", "status program 2") && there(LINK_MON),
          "upgrade: the status program replaced");

    /* Windows wrote the link anew when it started the new program: it goes with it. One in
       which anything of the user's was changed stays, and one cut short. */
    {
        /* offsets in link_95: times and size; and the item list, flags, icon, key,
           LinkInfo, path, name, relative path, folder */
        static const unsigned theirs[] = { 0x1C, 0x24, 0x2C, 0x34, 0x60, 0x15, 0x38, 0x40, 0xB0, 0xE2, 0xFC, 0x10A, 299 - 3 };
        unsigned char made[sizeof(link_95)];
        int k, stays;
        for (k = -2; k < (int)(sizeof(theirs) / sizeof(theirs[0])); k++) {
            unsigned long n = sizeof(link_95);
            base(0);
            kit_mon("status program 1");
            fk.link_bytes = link_95;            /* as Windows 95 makes it */
            fk.link_len = sizeof(link_95);
            run();
            restart_windows();
            memcpy(made, link_95, sizeof(made));
            if (k == -1) n -= 9;
            if (k >= 0) made[theirs[k]] ^= 0x10;
            stays = k == -1 || k > 3;
            put_bytes(LINK_MON, made, n);
            reset_opt();
            remove_all();
            rc = run();
            CHECK(ended(rc) && !there(INST "\\RDCHMON.EXE") && there(LINK_MON) == stays,
                  "a link Windows wrote anew goes with its program, one that somebody changed stays");
        }
        base(0);
        kit_mon("status program 1");
        fk.link_bytes = link_98;
        fk.link_len = sizeof(link_98);
        run();
        restart_windows();
        CHECK(there(LINK_MON), "the link of Windows 98 SE");
        /* the status program dropped and chosen again */
        fake_find(&fk, LINK_MON)->data[0x2C] ^= 0x10;
        reset_opt();
        drop_kinds(RK_BIT(RK_K_STATUS) | RK_BIT(RK_K_TOUCHPAD));
        rc = run();
        CHECK(ended(rc) && !there(LINK_MON) && !there(INST "\\RDCHMON.EXE"), "dropped with its program");
        restart_windows();
        reset_opt();
        add_kinds(RK_BIT(RK_K_STATUS));
        rc = run();
        CHECK(ended(rc) && there(LINK_MON) && there(INST "\\RDCHMON.EXE"), "and back when it is chosen again");
        fk.link_bytes = 0;
    }

    /* An emptied link that is back after a power cut goes with the rest. */
    base(0);
    kit_mon("status program 1");
    run();
    restart_windows();
    fake_text(&fk, LINK_MON, "");
    reset_opt();
    remove_all();
    rc = run();
    CHECK(ended(rc) && !there(LINK_MON), "removal takes an emptied startup item");

    /* A link the user deleted is not put back. */
    base(0);
    kit_mon("status program 1");
    run();
    restart_windows();
    fake_delete(&fk, LINK_MON);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && !there(LINK_MON) && there(INST "\\RDCHMON.EXE"), "a deleted startup item stays deleted");

    /* A touch pad needs the program, so /DROP:status alone keeps it; with
       the pad left out too it goes, and the drivers stay. */
    reset_opt();
    drop_kinds(RK_BIT(RK_K_STATUS));
    rc = run();
    restart_windows();
    CHECK(ended(rc) && there(INST "\\RDCHMON.EXE"), "status left out with a touch pad: the program stays");
    reset_opt();
    drop_kinds(RK_BIT(RK_K_STATUS) | RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    restart_windows();
    CHECK(ended(rc) && !there(INST "\\RDCHMON.EXE") && !there(LINK_MON) && there(SYS "\\RDCHID.VXD"),
          "status and pad left out: the program goes, the drivers stay");

    /* A kit without it: nothing of it. */
    base(0);
    rc = run();
    CHECK(rc == 3 && !there(INST "\\RDCHMON.EXE") && !there(LINK_MON), "no status program in the kit: none");

    /* VxD only places no program. */
    base(0);
    kit_mon("status program 1");
    opt.vxdonly = 1;
    rc = run();
    CHECK(ended(rc) && !there(INST "\\RDCHMON.EXE") && !there(LINK_MON), "VxD-only: no status program");
}

static void t_app_start_menu(void)
{
    char *before, *after;
    int rc;

    /* A touch pad's PnP id: the program, its settings item and the touch
       pad item only. */
    base(0);
    kit_app();
    synaptics_id();
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3 && file_is(INST "\\RDCHCF32.EXE", "settings program"), "settings program installed");
    CHECK(file_is(INST "\\README.TXT", "how to use it") && file_is(INST "\\SETTINGS.TXT", "every setting"),
          "the texts it opens are beside it");
    CHECK(strstr(out, "Add to the Start menu (RDC WinHID): Touchpad settings") != 0, "plan names the item");
    CHECK(strstr(out, "Add to the Start menu (RDC WinHID): RDC WinHID Settings") != 0,
          "plan names the settings item");
    CHECK(file_is(LINK_SETTINGS, "LNK " INST "\\RDCHCF32.EXE||" INST "|RDC WinHID Settings"),
          "settings item opens RDCHCF32 with no switch");
    CHECK(file_has(INST "\\RDCH9X.REC", "Kind=link\r\nPath=" LINK_SETTINGS), "settings item recorded");
    CHECK(file_is(LINK_PAD, "LNK " INST "\\RDCHCF32.EXE|/touchpad|" INST "|Touchpad settings"),
          "touch pad item opens RDCHCF32 /touchpad");
    CHECK(!fake_find(&fk, LINK_STICK) && !fake_find(&fk, LINK_TOUCH), "no items for types not seen");
    CHECK(file_has(INST "\\RDCH9X.REC", "Kind=link\r\nPath=" LINK_PAD), "item recorded");
    CHECK(fk.driver_asks == 0, "the driver is not asked before the restart");
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 0, "verify with the item: 0");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !fake_find(&fk, LINK_PAD) && !fake_find(&fk, LINK_SETTINGS) &&
          !fake_find(&fk, INST "\\RDCHCF32.EXE"), "removal takes the items and the program");
    CHECK(!fake_find(&fk, INST "\\README.TXT") && !fake_find(&fk, INST "\\SETTINGS.TXT"), "removal takes the texts");
    CHECK(!fake_dir_listed(&fk, GROUP), "the emptied group folder removed");
    CHECK(!strcmp(before, after), "removal with the program restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);

    /* A text alone, put back: Windows reads none at its start. */
    base(0);
    kit_app();
    synaptics_id();
    (void)run();
    restart_windows();
    reset_opt();
    (void)run();
    restart_windows();
    fake_delete(&fk, INST "\\README.TXT");
    reset_opt();
    CHECK(run() == 0 && file_is(INST "\\README.TXT", "how to use it"), "a missing text comes back without a restart");

    /* A package unpacked into the folder keeps its texts. */
    base(0);
    kit_app();
#ifdef CHOSEN
    /* A chosen folder with files in it is refused, so the package comes to an
       installation that is there. */
    (void)run();
    restart_windows();
    reset_opt();
#endif
    fake_text(&fk, KITROOT "\\README.TXT", "how to use the next one");
    fake_text(&fk, KITROOT "\\SETTINGS.TXT", "every setting of the next one");
    kit_sums();
    {
        /* The fake disk keeps the two names of a folder apart. */
        static const char *const name[4] = { "README.TXT", "SETTINGS.TXT", "SHA256.TXT", "TOOLS\\RDCHCF32.EXE" };
        static const char *const folder[2] = { INST, INST_NAME };
        unsigned i, k;
        for (i = 0; i < 4; i++)
            for (k = 0; k < 2; k++) {
                char from[MAX_PATH], to[MAX_PATH];
                const struct ffile *x;
                sprintf(from, KITROOT "\\%s", name[i]);
                sprintf(to, "%s\\%s", folder[k], name[i]);
                x = fake_find(&fk, from);
                fake_file(&fk, to, x->data, x->len);
            }
    }
    strcpy(env.kitroot, INST_NAME);
    rc = run();
    CHECK(ended(rc) && there(INST "\\RDCHCF32.EXE") && file_is(INST "\\README.TXT", "how to use the next one"),
          "the package's own text stays");
#ifndef CHOSEN
    CHECK(!file_has(INST "\\RDCH9X.REC", "\\README.TXT"), "the package's own text is not recorded");
#endif
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_is(INST "\\README.TXT", "how to use the next one") &&
          file_is(INST "\\SETTINGS.TXT", "every setting of the next one"), "a removal leaves the package's own texts");
    strcpy(env.kitroot, KITROOT);

    /* No device type: the program and its settings item alone. */
    base(0);
    kit_app();
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, INST "\\RDCHCF32.EXE") && fake_find(&fk, LINK_SETTINGS) &&
          !fake_find(&fk, LINK_PAD) && !fake_find(&fk, LINK_STICK) && !fake_find(&fk, LINK_TOUCH),
          "no device type: only the settings item");

    /* No program in the kit: no items even with a pad. */
    base(0);
    synaptics_id();
    fake_delete(&fk, KITROOT "\\TOOLS\\RDCHCF32.EXE");
    kit_sums();
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, INST "\\RDCHCF32.EXE") && !fake_dir_listed(&fk, GROUP),
          "no program in the kit: no items");

    /* The driver's records after the restart add the items the first run
       could not know; /verify keeps what the install recorded. */
    base(0);
    kit_app();
    evidence(0, 7 /* TrackPoint */, 1 /* served */, 0);
    evidence(1, 13 /* I2C touch screen */, 2 /* fallback */, 0);
    evidence(2, 4 /* Synaptics */, 3 /* declined */, 0);
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, LINK_SETTINGS) && !fake_find(&fk, LINK_STICK) &&
          !fake_find(&fk, LINK_TOUCH) && fk.driver_asks == 0, "first run: no driver records yet");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && fk.driver_asks == 1, "verify asks the driver");
    CHECK(fake_find(&fk, LINK_STICK) && fake_find(&fk, LINK_TOUCH), "verify adds the TrackPoint and calibration items");
    CHECK(!fake_find(&fk, LINK_PAD), "a declined pad gets no item");
    CHECK(file_has(INST "\\RDCH9X.REC", "Plan=full") && file_has(INST "\\RDCH9X.REC", "Phase=done"),
          "verify keeps the recorded plan");
    /* A later run over the verified install asks again, before consent
       and once more under the lock; nothing doubles. */
    reset_opt();
    rc = run();
    CHECK(rc == 3 && fk.driver_asks == 3 && fake_find(&fk, LINK_STICK), "upgrade keeps the items");
    /* A VxD-only retry adds and removes no Start menu item (record 0011
       section 6.1 step 11). */
    reset_opt();
    opt.vxdonly = 1;
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, LINK_STICK) && fake_find(&fk, LINK_SETTINGS) &&
          fake_find(&fk, INST "\\RDCHCF32.EXE"), "VxD-only retry keeps the items and the program");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, LINK_STICK) && !fake_find(&fk, LINK_TOUCH) &&
          !fake_find(&fk, LINK_SETTINGS) && !fake_dir_listed(&fk, GROUP),
          "removal takes the items the verify added");

    /* A file already at an item's place is someone else's. */
    base(0);
    kit_app();
    synaptics_id();
    fake_text(&fk, LINK_PAD, "user's own link");
    rc = run();
    CHECK(rc == 3 && file_is(LINK_PAD, "user's own link") && !file_has(INST "\\RDCH9X.REC", "Path=" LINK_PAD),
          "a foreign file at the item is kept and not recorded");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && file_is(LINK_PAD, "user's own link"), "removal leaves the foreign file");

    /* An item that cannot be made: the drivers stay, result 4. */
    base(0);
    kit_app();
    synaptics_id();
    fk.fail_link = 1;
    rc = run();
    CHECK(rc == 4 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") && strstr(out, "Start menu item not added"),
          "failed item: named, the rest installed");
}

#ifdef S9X_FAMILY_95
/* rdc-usb-windows' own HID driver has the screen when Setup comes. */
static void t_usb_touch_rdcuhdu_95(void)
{
    int rc;
    base(0);
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0007");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "DevLoader", "*WDMKIT");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "rdcuhdu.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "RDCUHDU.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "HidMini");
    fake_text(&fk, WIN "\\INF\\RDCUHDU.INF",
              "[Version]\r\nSignature=\"$CHICAGO$\"\r\nClass=HIDClass\r\n[Manufacturer]\r\nx=Models\r\n"
              "[Models]\r\nHid=HidMini,USB\\Class_03\r\n[HidMini]\r\nAddReg=HidMini.Reg\r\n[HidMini.Reg]\r\n"
              "HKR,,DevLoader,,*WDMKIT\r\nHKR,,NTMPDriver,,rdcuhdu.sys\r\n");
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "RDCTOUCH.SYS"),
          "95: a screen on rdc-usb-windows' HID driver is taken over");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "rdcuhdu.sys"), "95: and given back to it");
}

static void t_app_usb_touch_95(void)
{
    int rc;
    base(0);
    kit_app();
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    rc = run();
    CHECK(rc == 3 && file_is(LINK_TOUCH, "LNK " INST "\\RDCHCF32.EXE|/calibrate|" INST "|Calibrate touch screen"),
          "95: a USB touch screen of the package gets the calibration item");

    /* Unplugged is not removed. */
    restart_windows();
    fake_unplug(&fk, TOUCH);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && fake_find(&fk, LINK_TOUCH), "95: the item stays while the screen is unplugged");
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCH));
    rc = run();
    CHECK(ended(rc) && !fake_find(&fk, LINK_TOUCH) && fake_find(&fk, LINK_SETTINGS),
          "95: the item goes with the touch screen part");

    /* A screen that is there and left out gets no item, at the check too. */
    base(0);
    kit_app();
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    drop_kinds(RK_BIT(RK_K_TOUCH));
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, LINK_TOUCH), "95: a screen left out gets no item");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(!fake_find(&fk, LINK_TOUCH), "95: nor at the check");
}
#endif

/* ---- interruptions (the bar: after any stop Windows starts with the
   old or the new driver set and a rerun completes or cleans up) ---- */

#define REC INST "\\RDCH9X.REC"

static void rec_with(struct s9x_rec *r, const char *phase)
{
    memset(r, 0, sizeof(*r));
    s9x_set(&sys, &r->version, "9.8.7.6");
    s9x_set(&sys, &r->phase, phase);
    s9x_rec_add(&sys, r, S9X_OBJ_FILE, SYS "\\RDCHID.VXD");
    s9x_set(&sys, &r->objs->sha, "00aa");
}

/* The phase rec_read gives, "" for none, "?" for a failed read. */
static const char *read_phase(char *buf)
{
    struct s9x_rec r;
    int rc = s9x_rec_read(&sys, REC, &r);
    strcpy(buf, rc == S9X_ABSENT ? "" : rc != S9X_OK ? "?" : r.phase ? r.phase : "(none)");
    if (rc == S9X_OK && (!r.objs || !r.objs->sha || strcmp(r.objs->sha, "00aa"))) strcpy(buf, "?");
    s9x_rec_free(&sys, &r);
    return buf;
}

static int leftovers(void)
{
    return fake_find(&fk, INST "\\RDCH9X.NEW") || fake_find(&fk, INST "\\RDCH9X.OLD");
}

/* Any generation of the record: what the engine reads after a stop. */

/* A driver file that stayed; not an empty one that is back after a cut
   with no record left to name it, which nothing loads. */
static int stayed(const char *path)
{
    struct ffile *x = fake_find(&fk, path);
    return x && (x->len || rec_present());
}

static int rec_present(void)
{
    static const char *const names[] = { REC, INST "\\RDCH9X.NEW", INST "\\RDCH9X.OLD" };
    unsigned i;
    for (i = 0; i < 3; i++) {
        struct ffile *x = fake_find(&fk, names[i]);
        if (x && x->len) return 1;
    }
    return 0;
}

static void t_record_publication(void)
{
    struct s9x_rec r1, r2, r3;
    char ph[64];
    unsigned long k;
    int first, olds, news, bad = 0;

    base(0);
    rec_with(&r1, "one");
    rec_with(&r2, "two");
    rec_with(&r3, "three");
    for (first = 0; first < 2; first++) {
        olds = news = 0;
        for (k = 1; k < 40; k++) {
            int rc, crashed;
            fake_delete(&fk, REC);
            fake_delete(&fk, INST "\\RDCH9X.NEW");
            fake_delete(&fk, INST "\\RDCH9X.OLD");
            if (!first) CHECK(s9x_rec_write(&sys, REC, &r1) == S9X_OK, "record: first generation");
            fk.crash_after = k;
            fk.changes = 0;
            rc = s9x_rec_write(&sys, REC, &r2);
            crashed = fk.crashed;
            fake_power_on(&fk);
            read_phase(ph);
            if (!strcmp(ph, "two")) news++;
            else if (!strcmp(ph, first ? "" : "one")) olds++;
            else {
                bad++;
                fprintf(stderr, "  stop at change %lu: read \"%s\"\n", k, ph);
            }
            if (rc == S9X_OK && strcmp(ph, "two")) bad++;
            /* The next save after the stop completes and leaves one file. */
            CHECK(s9x_rec_write(&sys, REC, &r3) == S9X_OK && !strcmp(read_phase(ph), "three") &&
                  !leftovers(), "record: the save after a stop completes");
            if (!crashed) break;
        }
        CHECK(k > 2 && olds > 0 && news > 0, "record: stops on both sides of the switch were tried");
    }
    CHECK(!bad, "record: a stop at any point of a save reads the old or the new record");

    /* Interrupted states, each read and then settled by the next save. */
    {
        struct ffile *x;
        char *gen;
        unsigned long len;
        fake_delete(&fk, REC);
        s9x_rec_write(&sys, REC, &r2);
        x = fake_find(&fk, REC);
        len = x->len;
        gen = malloc(len);
        memcpy(gen, x->data, len);
        /* The old generation moved aside, the new one complete: */
        fake_delete(&fk, REC);
        fake_file(&fk, INST "\\RDCH9X.NEW", gen, len);
        fake_text(&fk, INST "\\RDCH9X.OLD", "[Setup]\r\nPhase=one\r\n");
        CHECK(!strcmp(read_phase(ph), "two"), "record: .REC missing, .NEW whole: the new one");
        CHECK(s9x_rec_write(&sys, REC, &r3) == S9X_OK && !leftovers(), "record: settled by the next save");
        /* Only the old generation left: */
        fake_delete(&fk, REC);
        fake_file(&fk, INST "\\RDCH9X.OLD", gen, len);
        CHECK(!strcmp(read_phase(ph), "two"), "record: only .OLD whole: read");
        /* A torn record beside a whole .OLD: */
        fake_text(&fk, REC, "[Setup]\r\nPhase=tw");
        CHECK(!strcmp(read_phase(ph), "two"), "record: torn .REC, whole .OLD: the whole one");
        fake_delete(&fk, INST "\\RDCH9X.OLD");
        CHECK(!strcmp(read_phase(ph), "?"), "record: torn and alone: unreadable, not absent");
        /* A .NEW cut short while the old record still stands: */
        fake_file(&fk, REC, gen, len);
        fake_text(&fk, INST "\\RDCH9X.NEW", "[Setup]\r\nPha");
        CHECK(!strcmp(read_phase(ph), "two"), "record: partial .NEW is ignored");
        /* The file cannot take its name: a whole generation stays (no
           power cut, so the save's own cleanup runs). */
        strcpy(fk.fail_rename, REC);
        CHECK(s9x_rec_write(&sys, REC, &r3) != S9X_OK && (!strcmp(read_phase(ph), "two") ||
                                                          !strcmp(ph, "three")),
              "record: a rename that fails leaves a whole generation");
        fk.fail_rename[0] = 0;
        CHECK(s9x_rec_write(&sys, REC, &r3) == S9X_OK && !strcmp(read_phase(ph), "three") &&
              !leftovers(), "record: the save after a failed rename completes");
        free(gen);
    }
    s9x_rec_free(&sys, &r1);
    s9x_rec_free(&sys, &r2);
    s9x_rec_free(&sys, &r3);
    CHECK(fk.live_allocs == 0, "record fixtures release their memory");
    fk.live_allocs = 0;
}

/* A stop at every change of a full install; after the restart, a rerun
   of the remover (the lock it left taken over) leaves none of Setup's
   files behind. Needs the record to name each file before it is placed. */
/* ---- RDCHID.CPL in the Windows SYSTEM folder ---- */

#define CPL SYS "\\RDCHID.CPL"

static void kit_cpl(const char *content)
{
    kit_app();
    kit_file("RDCHID.CPL", content);
    kit_sums();
}

static void installed_cpl(void)
{
    base(0);
    kit_cpl("applet 1");
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    reset_opt();
}

static void t_applet(void)
{
    char *before, *after;
    int rc;

    /* Placed beside the settings program, recorded, and taken out again. */
    base(0);
    kit_cpl("applet 1");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3 && file_is(CPL, "applet 1"), "applet placed in the SYSTEM folder");
    CHECK(file_has(REC, "Path=" CPL), "applet recorded");
    remove_all();
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !there(CPL), "removal takes the applet");
    CHECK(!strcmp(before, after), "removal with the applet restores the original");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);

    /* A newer kit replaces it; a deleted one is put back. */
    installed_cpl();
    kit_cpl("applet 2");
    rc = run();
    CHECK(ended(rc) && file_is(CPL, "applet 2"), "update replaces the applet");
    fake_delete(&fk, CPL);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && file_is(CPL, "applet 2"), "a run again puts a deleted applet back");

    /* Held by an open Control Panel: replaced at the next start. */
    installed_cpl();
    fake_find(&fk, CPL)->inuse = 1;
    kit_cpl("applet 2");
    rc = run();
    CHECK(rc == 3 && file_is(CPL, "applet 1") && file_has(WIN "\\WININIT.INI", CPL "=" SYS "\\"),
          "an applet in use waits for the restart");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 0 && file_is(CPL, "applet 2"), "and is the new one after it");

    /* In use at the removal: deleted at the next start. */
    installed_cpl();
    fake_find(&fk, CPL)->inuse = 1;
    remove_all();
    rc = run();
    CHECK(rc == 3 && file_has(WIN "\\WININIT.INI", "NUL=" CPL), "an applet in use goes at the restart");
    restart_windows();
    CHECK(!there(CPL), "and is gone after it");

    /* Another program's file of that name is neither replaced nor removed. */
    base(0);
    kit_cpl("applet 1");
    fake_text(&fk, CPL, "another program's applet");
    before = fake_snapshot(&fk);
    rc = run();
    CHECK(rc == 3 && file_is(CPL, "another program's applet") && there(INST "\\RDCHCF32.EXE") &&
          strstr(out, "Kept (not Setup's): " CPL) != 0,
          "a foreign file of that name is kept and named");
    CHECK(!file_has(REC, "Path=" CPL), "and not recorded");
    remove_all();
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !strcmp(before, after), "removal leaves the foreign file");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);

    /* One changed since Setup placed it is theirs now. */
    installed_cpl();
    fake_text(&fk, CPL, "changed since");
    kit_cpl("applet 2");
    rc = run();
    CHECK(ended(rc) && file_is(CPL, "changed since") &&
          strstr(out, "Kept (changed since Setup placed it): " CPL) != 0, "a changed applet is kept at an update");
    remove_all();
    run();
    restart_windows();
    CHECK(file_is(CPL, "changed since"), "and at the removal");

    /* A newer version of somebody else's, and a newer one put over Setup's,
       are kept and named too. */
    base(0);
    kit_cpl("applet 1");
    fake_version(&fk, KIT "\\RDCHID.CPL", 0x00010000UL, 0);
    fake_text(&fk, CPL, "a newer applet of theirs");
    fake_version(&fk, CPL, 0x00090000UL, 0);
    rc = run();
    CHECK(rc == 3 && file_is(CPL, "a newer applet of theirs") && strstr(out, "Kept (not Setup's): " CPL) != 0,
          "a newer foreign applet is kept and named");
    installed_cpl();
    fake_text(&fk, CPL, "a newer one since");
    fake_version(&fk, CPL, 0x00090000UL, 0);
    fake_version(&fk, KIT "\\RDCHID.CPL", 0x00010000UL, 0);
    rc = run();
    CHECK(ended(rc) && file_is(CPL, "a newer one since") &&
          strstr(out, "Kept (changed since Setup placed it): " CPL) != 0, "and one put over Setup's");

    /* A damaged one in the package is named and not placed. */
    base(0);
    kit_cpl("applet 1");
    fake_text(&fk, KIT "\\RDCHID.CPL", "damaged");
    rc = run();
    CHECK(rc == 3 && !there(CPL) && there(INST "\\RDCHCF32.EXE"), "a damaged applet is not placed");
}

/* A power cut at each change of an install (upgrade 0) or of an update:
   Setup run again ends with the kit's applet, the removal with none. */
static void applet_cuts(int upgrade)
{
    unsigned long k;
    int bad = 0, tried = 0, how;
    const char *want = upgrade ? "applet 2" : "applet 1";

    /* upgrade 2: with the applet held by an open Control Panel. */
    for (how = 0; how < 2; how++) {
        for (k = 1; k < 4000; k++) {
            int crashed;
            if (upgrade) {
                installed_cpl();
                kit_cpl("applet 2");
                if (upgrade == 2) fake_find(&fk, CPL)->inuse = 1;
            } else {
                base(0);
                kit_cpl("applet 1");
            }
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (!crashed) break;
            tried++;
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            reset_opt();
            if (how == 0) {
                run();
                restart_windows();
                if (!file_is(CPL, want) && bad++ < 5)
                    fprintf(stderr, "  cut at change %lu: Setup again left no applet\n", k);
                remove_all();
            } else {
                if (!rec_present()) continue;
                opt.uninstall = 1;
                opt.purge = 1;
            }
            run();
            restart_windows();
            /* As for every file placed by a staged copy: the last file
               deleted before a cut can be back whole, and the record may
               have dropped its name since. That is the engine's own copy. */
            if ((stayed(CPL) || (stayed(SYS "\\RDCHID.~CP") &&
                                 !(fake_undead == 1 && file_is(SYS "\\RDCHID.~CP", want)))) &&
                bad++ < 5)
                fprintf(stderr, "  cut at change %lu (%d): the applet or its stage stayed\n", k, how);
        }
    }
    CHECK(tried > 20, "applet: cut at every change");
    CHECK(!bad, upgrade ? "a cut update of the applet, held or not, is finished or removed"
                        : "a cut install of the applet is finished or removed");
}

static void t_applet_interrupted(void)
{
    applet_cuts(0);
    applet_cuts(1);
    applet_cuts(2);
}

static void t_install_interrupted(void)
{
    unsigned long k;
    int left = 0, tried = 0;

    for (k = 1; k < 2000; k++) {
        int crashed;
        base(0);
        fk.crash_after = k;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        if (!rec_present()) continue; /* stopped before Setup had changed anything */
        reset_opt();
        opt.uninstall = 1;
        opt.purge = 1;
        run();
        restart_windows();
        if (fake_find(&fk, SYS "\\RDCHID.VXD") || fake_find(&fk, SYS "\\RDCMOU.DRV") ||
            fake_find(&fk, SYS "\\RDCWHL.EXE")) {
            if (left++ < 5) fprintf(stderr, "  stop at change %lu: a pointing file stayed\n", k);
        }
    }
    CHECK(tried > 20, "install stopped at every change");
    CHECK(!left, "a stopped install leaves no pointing file the remover does not take back");
    if (left) fprintf(stderr, "  %d stops left a pointing file\n", left);
}

/* Deferred upgrade, then removal before the restart: the queued rename
   is taken back and the old Setup-owned file is still recognised. */
static void deferred_upgrade(void)
{
    base(0);
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    reset_opt();
    run();
}

static void t_deferred_upgrade_removed(void)
{
    char *before, *after;
    unsigned long k;
    int rc, bad = 0;

    deferred_upgrade();
    CHECK(file_is(SYS "\\RDCHID.~VX", "RDCHID VxD 1.1") && file_has(REC, "LiveSha256="),
          "deferred upgrade: staged, the live hash recorded apart");
    /* Half of the set is in place: neither the remover nor Setup takes
       the queued half back, the restart finishes it. */
    before = fake_snapshot(&fk);
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    reset_opt();
    CHECK(rc == 1 && run() == 1 && strstr(out, "Restart Windows"), "deferred upgrade: nothing runs before the restart");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "deferred upgrade: nothing changed before the restart");
    free(before);
    free(after);

    /* After it, stopped at each change of the removal: a rerun finishes. */
    for (k = 1; k < 2000; k++) {
        int crashed;
        deferred_upgrade();
        fake_power_on(&fk);
        restart_windows();
        reset_opt();
        opt.uninstall = 1;
        opt.purge = 1;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        if (rec_present()) {
            reset_opt();
            opt.uninstall = 1;
            opt.purge = 1;
            run();
            restart_windows();
        }
        if (stayed(SYS "\\RDCHID.VXD") || stayed(SYS "\\RDCHID.~VX")) {
            if (bad++ < 5) fprintf(stderr, "  removal stopped at change %lu: RDCHID left\n", k);
        }
    }
    CHECK(k > 5 && !bad, "a stopped removal of a deferred upgrade is finished by a rerun");
}

/* An upgrade stopped with the driver partly written, and the copy that
   would finish it lost: neither the old file nor the new one. */
static int broken_driver(void)
{
    unsigned long k;
    for (k = 1; k < 4000; k++) {
        base(0);
        run();
        restart_windows();
        kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
        kit_sums();
        reset_opt();
        fk.crash_after = k;
        fk.changes = 0;
        run();
        if (!fk.crashed) return 0;
        fake_power_on(&fk);
        if (!file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.1")) continue;
        fake_text(&fk, SYS "\\RDCHID.VXD", "RDCHID VxD ???");
        fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
        fake_delete(&fk, SYS "\\RDCHID.~VX");
        return file_has(REC, "Phase=applying") && file_has(REC, "LiveSha256=");
    }
    return 0;
}

static void t_broken_file(void)
{
    CHECK(broken_driver(), "broken driver: the record says the run did not end");
    reset_opt();
    run();
    restart_windows();
    CHECK(file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.1") && !strstr(out, "Kept (not Setup's)") &&
          strstr(out, "Not finished by a stopped Setup, or changed since: " SYS "\\RDCHID.VXD") &&
          file_is(INST "\\SAVE\\0_RDCHID.VXD", "RDCHID VxD ???"),
          "broken driver: Setup run again puts it right");
    CHECK(broken_driver(), "broken driver: once more");
    remove_all();
    run();
    restart_windows();
    CHECK(!fake_find(&fk, SYS "\\RDCHID.VXD") && strstr(out, "Not finished by a stopped Setup, or changed since: " SYS "\\RDCHID.VXD") &&
          file_is(INST "\\SAVE\\0_RDCHID.VXD", "RDCHID VxD ???"),
          "broken driver: the removal takes it away");
}

/* The record as a stop while path was replaced leaves it, and someone's
   file at path since. */
static int file_since(const char *path, const char *text)
{
    struct s9x_rec r;
    struct s9x_obj *o;
    int ok;
    ok = s9x_rec_read(&sys, REC, &r) == S9X_OK && (o = s9x_rec_find(&r, S9X_OBJ_FILE, path)) != 0 &&
         s9x_set(&sys, &r.phase, "applying") && s9x_set(&sys, &o->live_sha, "00aa") &&
         s9x_rec_write(&sys, REC, &r) == S9X_OK;
    s9x_rec_free(&sys, &r);
    fake_text(&fk, path, text);
    return ok;
}

static void i2c_done(void)
{
    base(1);
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    bus_there = 1;
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    restart_windows();
    reset_opt();
}

/* Someone's file on a row a stopped run left unfinished looks like a
   broken one: no run of Setup destroys it without a copy. */
static void t_file_since_a_stop(void)
{
    int rc;

    base(0);
    run();
    restart_windows();
    CHECK(file_since(SYS "\\RDCMOU.DRV", "their driver"), "a file since a stop: the state is made");
    reset_opt();
    run();
    CHECK(file_is(INST "\\SAVE\\0_RDCMOU.DRV", "their driver") && !file_is(SYS "\\RDCMOU.DRV", "their driver") &&
          strstr(out, "A copy of it is kept as: " INST "\\SAVE\\0_RDCMOU.DRV"), "a file since a stop: replaced with a copy kept");
    restart_windows();
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && !removal_left() && file_is(INST "\\SAVE\\0_RDCMOU.DRV", "their driver") &&
          strstr(out, "stay in: " INST "\\SAVE"), "a file since a stop: a later removal leaves the copy and says where");

    base(0);
    run();
    restart_windows();
    file_since(SYS "\\RDCMOU.DRV", "their driver");
    remove_all();
    rc = run();
    CHECK(rc == 3 && !there(SYS "\\RDCMOU.DRV") && file_is(INST "\\SAVE\\0_RDCMOU.DRV", "their driver"),
          "a file since a stop: removed with a copy kept");

    base(0);
    run();
    restart_windows();
    file_since(SYS "\\RDCMOU.DRV", "their driver");
    strcpy(fk.fail_copy, INST "\\SAVE\\0_RDCMOU.DRV");
    reset_opt();
    rc = run();
    CHECK(rc == 4 && file_is(SYS "\\RDCMOU.DRV", "their driver"), "a file since a stop: no copy, not replaced, 4");
    file_since(SYS "\\RDCMOU.DRV", "their driver");
    remove_all();
    rc = run();
    CHECK(rc == 4 && file_is(SYS "\\RDCMOU.DRV", "their driver"), "a file since a stop: no copy, not removed, 4");
    fk.fail_copy[0] = 0;

    i2c_done();
    file_since(SYS "\\PLAT.VXD", "PLAT theirs");
    fake_version(&fk, SYS "\\PLAT.VXD", 0x00000004UL, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT theirs"), "a newer bus file since a stop: kept");
    i2c_done();
    file_since(SYS "\\PLAT.VXD", "PLAT theirs");
    remove_all();
    run();
    CHECK(file_is(INST "\\SAVE\\0_PLAT.VXD", "PLAT theirs"), "a bus file since a stop: a copy kept at the removal");

    /* A later step fails and the run is rolled back: the copy it named is
       still there. Part of a copy is not. */
    base(0);
    run();
    restart_windows();
    file_since(SYS "\\RDCMOU.DRV", "their driver");
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    reset_opt();
    rc = run();
    CHECK(rc == 2 && strstr(out, "A copy of it is kept as: " INST "\\SAVE\\0_RDCMOU.DRV") &&
          file_is(INST "\\SAVE\\0_RDCMOU.DRV", "their driver"), "a file since a stop: a rollback leaves the copy");
    fk.fail_copy[0] = 0;
    base(0);
    run();
    restart_windows();
    file_since(SYS "\\RDCMOU.DRV", "their driver");
    strcpy(fk.fail_copy, INST "\\SAVE\\0_RDCMOU.DRV");
    fk.fail_copy_torn = 1;
    reset_opt();
    rc = run();
    fk.fail_copy[0] = 0;
    fk.fail_copy_torn = 0;
    CHECK(rc == 4 && !there(INST "\\SAVE\\0_RDCMOU.DRV"), "a file since a stop: part of a copy goes");

    /* The saved original lost too: the removal ends, and leaves the file. */
    base(0);
    fake_text(&fk, SYS "\\RDCMOU.DRV", "first");
    run();
    restart_windows();
    file_since(SYS "\\RDCMOU.DRV", "half");
    fake_delete(&fk, INST "\\SAVE\\0_RDCMOU.DRV");
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && !there(REC) && file_is(SYS "\\RDCMOU.DRV", "half") &&
          strstr(out, "Kept (changed since Setup placed it): " SYS "\\RDCMOU.DRV"),
          "a broken file and no original: the removal ends");
}

/* The staging name is never a file someone has there, and removal takes
   back only a staged copy that is still Setup's. */
static void t_staging_unique(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    fake_text(&fk, SYS "\\RDCHID.~VX", "someone's file");
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    reset_opt();
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\RDCHID.~VX", "someone's file"), "staging: an existing file is left alone");
    CHECK(file_is(SYS "\\RDCHID.~00", "RDCHID VxD 1.1") &&
          file_has(WIN "\\WININIT.INI", SYS "\\RDCHID.VXD=" SYS "\\RDCHID.~00"), "staging: a free name used");
    /* Someone replaced the staged copy: what the restart put in place is
       theirs, and the removal leaves it. */
    fake_text(&fk, SYS "\\RDCHID.~00", "changed");
    restart_windows();
    remove_all();
    run();
    CHECK(file_is(SYS "\\RDCHID.VXD", "changed") && strstr(out, "Kept (changed since Setup placed it)") &&
          file_is(SYS "\\RDCHID.~VX", "someone's file"), "staging: a changed staged copy is someone else's");
    /* The line gone (a stop after it was dropped), the staged copy still
       Setup's bytes: it renames nothing and goes. */
    base(0);
    run();
    restart_windows();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    reset_opt();
    run();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    run();
    CHECK(!fake_find(&fk, SYS "\\RDCHID.~VX"), "staging: Setup's staged copy with no queued rename removed");
    /* The same with other bytes in it: left and named, never deleted. */
    base(0);
    run();
    restart_windows();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    reset_opt();
    run();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    fake_text(&fk, SYS "\\RDCHID.~VX", "not the staged bytes");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    run();
    CHECK(file_is(SYS "\\RDCHID.~VX", "not the staged bytes") && strstr(out, "RDCHID.~VX"),
          "staging: a copy that is not the staged bytes is left and named");
}

static void t_undo_entry_alloc(void)
{
    struct s9x_eng e;
    unsigned long n;
    int fails = 0;

    for (n = 1; n <= 4; n++) {
        base(0);
        memset(&e, 0, sizeof(e));
        e.sys = &sys;
        e.env = &env;
        strcpy(e.recpath, REC);
        fk.allocs = 0;
        fk.fail_alloc_at = n;
        if (!s9x_undo_file(&e, WIN "\\SYSTEM.INI")) {
            fails++;
            CHECK(!e.undo, "undo: no entry linked when its allocation fails");
        } else {
            CHECK(e.undo && e.undo->path && !strcmp(e.undo->path, WIN "\\SYSTEM.INI"),
                  "undo: a linked entry is whole");
        }
        fk.fail_alloc_at = 0;
        s9x_undo_forget(&e);
        CHECK(fk.live_allocs == 0, "undo: a failed entry releases what it took");
        fk.live_allocs = 0;
    }
    CHECK(fails == 3, "undo: each of the three allocations failed once");
}

static void t_job_short_paths(void)
{
    struct s9x_jobres r;
    int jobs;
    base(0);
    fake_text(&fk, "C:\\Program Files\\RDC Long Kit\\RDCSMBD.INF", rdcsmbd);
    CHECK(s9x_job_run(&sys, KIT, "section", 0, "C:\\Program Files\\RDC Long Kit\\RDCSMBD.INF",
                      "RDC.StaticInstall", S9X_JOB_NOCOPY, &r) == S9X_OK &&
          strstr(fk.last_job, "INF C:\\PROGRA~1\\RDCLON~1\\RDCSMBD.INF\r\n") &&
          !strcmp(r.verdict, "installed"), "job: a long INF path goes as its 8.3 form");
    jobs = fk.jobs;
    fk.no_short = 1;
    CHECK(s9x_job_run(&sys, KIT, "section", 0, "C:\\Program Files\\RDC Long Kit\\RDCSMBD.INF",
                      "RDC.StaticInstall", S9X_JOB_NOCOPY, &r) == S9X_FAIL && fk.jobs == jobs,
          "job: no short form, no job");
    fk.no_short = 0;
    fk.bad_short = 1;
    CHECK(s9x_job_run(&sys, KIT, "section", 0, "C:\\Program Files\\RDC Long Kit\\RDCSMBD.INF",
                      "RDC.StaticInstall", S9X_JOB_NOCOPY, &r) == S9X_FAIL && fk.jobs == jobs,
          "job: a short form that is not 8.3 is refused before the job");
    CHECK(fk.live_allocs == 0, "job: memory released");
    fk.live_allocs = 0;
}

/* The helper does not end within the bound: the run stops, changes
   nothing more (no rollback, no second job), keeps the lock and record,
   and a later run waits until the helper is known to have ended. */
static void t_helper_outstanding(void)
{
    struct s9x_jobres r;
    int rc, jobs;

    base(0);
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    fk.helper = H_PENDING;
    CHECK(s9x_job_run(&sys, KIT, "probe", 0, 0, 0, 0, &r) == S9X_PENDING,
          "helper: an unended job is reported unresolved, not failed");
    fake_power_on(&fk);
    jobs = fk.jobs;
    reset_opt();
    rc = run();
    CHECK(rc == 2 && fk.jobs == jobs + 1, "helper outstanding: result 2, no second job");
    CHECK(fake_find(&fk, INST "\\RDCHSET.LCK") != 0, "helper outstanding: the lock stays");
    CHECK(file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.0") && file_has(REC, "Phase=done"),
          "helper outstanding: nothing after the job changed, the record kept");
    CHECK(sys.lock(sys.ctx, INST "\\RDCHSET.LCK", 1) == S9X_PENDING,
          "helper outstanding: a later lock waits for it");
    fake_power_on(&fk);
    fk.helper = H_NORMAL;
    CHECK(sys.lock(sys.ctx, INST "\\RDCHSET.LCK", 1) == S9X_OK &&
          sys.lock(sys.ctx, INST "\\RDCHSET.LCK", 0) == S9X_OK && !fake_find(&fk, INST "\\RDCHSET.LCK"),
          "helper ended (restart): the lock left behind is taken over");
}

/* ---- ownership, recovery and kit rules (record 0033 sections 4 to 8) ---- */

#ifdef S9X_FAMILY_95
#define UDEV TOUCH
#define UIDS "USB\\VID_0430&PID_056A"
#define USYS "RDCTOUCH.SYS"
#define UINF WIN "\\INF\\OTHER\\RDCTOUCW.INF"
#define UCOMPS "Components=pointing,usb"
#else
#define UDEV PAD
#define UIDS "USB\\VID_045E&PID_028E"
#define USYS "RDCUPAD.SYS"
#define UDEV_B "USB\\VID_045E&PID_028E\\6&33&0&3"
#define UINF WIN "\\INF\\OTHER\\RDCUPAD9.INF"
#define UCOMPS "Components=pointing,pads"
#endif
#define LPSS_IDS "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60"

static void usb_base(void)
{
    base(0);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
}

/* Another vendor's driver keeps its USB device; the generic HID binding
   is the one Setup replaces (t_usb_changed_binding_and_retry). */
static void t_own_usb_foreign(void)
{
    int rc;
    usb_base();
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0009");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "vendorhid.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "OEM3.INF");
    add_kinds(UKIND);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0009", "NTMPDriver", "vendorhid.sys"),
          "USB: another vendor's driver keeps its device");
    CHECK(strstr(out, "Left alone (another driver serves it): " UDEV) != 0, "USB: the device left alone is named");
    CHECK(!file_has(REC, "Path=" UDEV), "USB: no device row for it");
#ifndef S9X_FAMILY_95
    /* With the window, the Finish page's line names it as Windows does. */
    usb_base();
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0009");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "vendorhid.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "OEM3.INF");
    fake_reg_str(&fk, "Enum\\" UDEV, "DeviceDesc", "Vendor touch screen");
    add_kinds(UKIND);
    opt.yes = 0;
    confirm_plan[0] = 0;
    run();
    CHECK(strstr(confirm_plan, "\r\n  Left alone (another driver serves it): Vendor touch screen\r\n") != 0,
          "USB: the Summary page names the device left alone as Windows does");
    CHECK(strstr(out, "Left alone (another driver serves it): Vendor touch screen\r\n") != 0 &&
              !strstr(out, "(another driver serves it): " UDEV),
          "USB: a device with a name of Windows is named by it");
    /* Two units of one model: numbered, and alike on both pages. */
    usb_base();
    fake_device(&fk, UDEV_B, UIDS, 1);
    {
        static const char *const unit[] = { "Enum\\" UDEV, "Enum\\" UDEV_B };
        unsigned u;
        for (u = 0; u < 2; u++) {
            fake_reg_str(&fk, unit[u], "Driver", "HIDClass\\0009");
            fake_reg_str(&fk, unit[u], "DeviceDesc", "Vendor touch screen");
        }
    }
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "vendorhid.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "OEM3.INF");
    add_kinds(UKIND);
    opt.yes = 0;
    confirm_plan[0] = 0;
    run();
    CHECK(strstr(confirm_plan, "serves it): Vendor touch screen (1)\r\n") != 0 &&
              strstr(confirm_plan, "serves it): Vendor touch screen (2)\r\n") != 0,
          "USB: two units of one model are told apart on the Summary page");
    CHECK(strstr(out, "serves it): Vendor touch screen (1)\r\n") != 0 &&
              strstr(out, "serves it): Vendor touch screen (2)\r\n") != 0,
          "USB: and the Finish page calls them the same");
#endif
}

/* A failed device install that wrote a class key and an INF copy first:
   both are undone with the run. */
static void t_own_failed_job_side_effects(void)
{
    int rc;
    base(0);
    fake_device(&fk, "Root\\*PNP0F99\\0000", "*PNP0F99", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F99\\0000", "Driver", "Mouse\\0000");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    fk.fail_after_write = 1;
    rc = run();
    fk.fail_after_write = 0;
    fk.helper = H_NORMAL;
    CHECK(rc == 2 && !fake_key_exists(&fk, 0, CLASS "Mouse\\0001"),
          "failed device install: the class key it wrote is undone");
    CHECK(!fake_find(&fk, WIN "\\INF\\OTHER\\RDCMOU.INF") && !fake_find(&fk, WIN "\\INF\\OTHER\\RDCMOU.PNF"),
          "failed device install: its INF and PNF copies are undone");
    CHECK(reg_is(ENUM_PS2, "Driver", "Mouse\\0000"), "failed device install: the node's Driver back");
}

static void tamper_saved_original(void)
{
    fake_text(&fk, INST "\\SAVE\\0_RDCMOU.DRV", "someone else's");
}

static void platform_setup_arrives(void)
{
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
}

static void other_setup_removes(void)
{
    struct s9x_options o;
    memset(&o, 0xff, sizeof(o));
    memset(&o.sw, 0, sizeof(o.sw));
    o.log_path = 0;
    o.serial_choice[0] = o.folder[0] = 0;
    o.yes = 1;
    o.uninstall = 1;
    o.purge = 1;
    CHECK(s9x_run(&sys, &env, &o, &ui) == 3, "consent: the other Setup removes it");
    /* The other Setup is its own process in life; here it took the log's
       table, which the run under test still writes through. */
    {
        static struct s9x_sys wrapped;
        s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
    }
}

/* While consent is pending: a saved original changes, or another Setup
   removes the install. The plan text is the same; the facts are not. */
static void t_own_post_consent(void)
{
    int rc;
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    run();
    reset_opt();
    opt.yes = -1;
    confirm_hook = tamper_saved_original;
    rc = run();
    confirm_hook = 0;
    CHECK(rc == 1 && strstr(out, "The system changed"), "consent: a saved original changed meanwhile is refused");

    base(0);
    run();
    reset_opt();
    opt.yes = -1;
    confirm_hook = other_setup_removes;
    rc = run();
    confirm_hook = 0;
    CHECK(rc == 1 && strstr(out, "The system changed"), "consent: another Setup's removal meanwhile is refused");

    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    opt.yes = -1;
    confirm_hook = platform_setup_arrives;
    rc = run();
    confirm_hook = 0;
    CHECK(rc == 1 && strstr(out, "The system changed") && !fake_find(&fk, SYS "\\PLAT.VXD"),
          "consent: the platform's Setup record written meanwhile is refused");
}

/* A class key another node names by the time of the cleanup stays. */
static void t_own_class_in_use_live(void)
{
    int rc;
    base(0);
    fake_device(&fk, "Root\\*PNP0F99\\0000", "*PNP0F99", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F99\\0000", "Driver", "Mouse\\0000");
    rc = run();
    CHECK(rc == 3 && reg_is(ENUM_PS2, "Driver", "Mouse\\0001"), "shared key: bound to a fresh key");
    fake_device(&fk, "Root\\*PNP0F98\\0000", "*PNP0F98", 1);
    strcpy(fk.on_job_key, "Enum\\Root\\*PNP0F98\\0000");
    strcpy(fk.on_job_name, "Driver");
    strcpy(fk.on_job_value, "Mouse\\0001");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(fake_key_exists(&fk, 0, CLASS "Mouse\\0001") && reg_is(CLASS "Mouse\\0001", "DevLoader", "RDCHID.VXD"),
          "removal: a class key another device names now is left whole");
    CHECK(rc == 4 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "removal: the shared original kept");
    CHECK(fake_find(&fk, SYS "\\RDCHID.VXD") && strstr(out, "Still used by a device"),
          "removal: the driver stays for the device that uses it now");
}

/* A PS/2 or SMBus device that runs is not stopped and started under Setup:
   Windows' mouse driver would stop, and the pad is dead until the restart
   (issue 0016). The job asks for the new driver, and at the removal for the
   saved one, to take over at the restart. */
static void t_input_takes_over_at_restart(void)
{
    char saved[600];
    int rc;

    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") &&
              reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"),
          "take over at the restart: both bound");
    CHECK(!strstr(fk.live_installs, PS2 "\n"), "install: the PS/2 mouse is not restarted under Setup");
    CHECK(!strstr(fk.live_installs, SMB "\n"), "install: the SMBus controller is not restarted under Setup");
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    fk.live_installs[0] = 0;
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 3 && strstr(fk.last_job, "SECTION SMBUS_DRV\r\n") != 0,
          "removal: the saved SMBus driver is bound again");
    CHECK(!strstr(fk.live_installs, SMB "\n"), "removal: the SMBus controller is not restarted under Setup");
}

/* Another device's RDCHID.VXD binding, which keeps the driver at a removal. */
static void other_user(void)
{
    fake_device(&fk, "PCI\\OTHERSMB\\00", "PCI\\OTHERSMB", 1);
    fake_reg_str(&fk, "Enum\\PCI\\OTHERSMB\\00", "Driver", "System\\0009");
    fake_reg_str(&fk, CLASS "System\\0009", "DevLoader", "RDCHID.VXD");
}

/* The saved SMBus driver, bound again while another device keeps
   RDCHID.VXD: the removal is not finished, and what it did do still takes
   the restart, whatever the helper answered. */
static void partial_removal(int says_restart)
{
    int rc;

    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    run();
    {
        char saved[600];
        sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                       "Section=SMBUS_DRV\r\n\r\n", SMB);
        s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    }
    restart_windows();
    other_user();
    fk.nocm_restarts = says_restart;
    remove_all();
    rc = run();
    CHECK(rc == 4 && strstr(out, "Still used by a device") != 0, "partial removal: the driver stays, result 4");
    CHECK(strstr(out, S9X_TEXT_RESTART) != 0, "partial removal: the bound original asks for the restart");
    CHECK(last_end("End: result 4, restart needed"), "partial removal: the log says so too");
}

static void t_partial_removal_asks_restart(void)
{
    partial_removal(1);
    partial_removal(0);
}

/* The PS/2 mouse gets Windows' values back without a helper job, and they
   are read at the next start. */
static void t_partial_ps2_removal_asks_restart(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    other_user();
    remove_all();
    rc = run();
    CHECK(rc == 4 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "PS/2 put back, the driver stays");
    CHECK(strstr(out, S9X_TEXT_RESTART) != 0, "partial removal: the PS/2 restore asks for the restart");
}

/* A refused bind whose own undo cannot write a value back: the run's undo of
   the rest does not take the debt with it. */
static void t_stuck_undo_keeps_the_restart(void)
{
    int rc;
    base(0);
    /* A second mouse on the class key: the bind takes Driver off first. */
    fake_device(&fk, "Root\\*PNP0F0C\\0000", "*PNP0F0C", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "Driver", "Mouse\\0000");
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "Class", "Mouse");
    fk.helper = H_REFUSE;
    strcpy(fk.fail_after_job, "Driver");
    rc = run();
    CHECK(rc == 2 && !fk.fail_once[0] && !fk.fail_after_job[0], "stuck undo: the value did not go back");
    CHECK(strstr(out, S9X_TEXT_RESTART) != 0, "stuck undo: the restart is asked for");
    CHECK(last_end("End: result 2, restart needed"), "stuck undo: the log says so");
}

/* A refused bind after which the guard cannot tell what the job wrote: the
   run's undo does not take the debt with it. */
static void t_guard_rollback_keeps_the_restart(void)
{
    int rc;
    base(0);
    fk.helper = H_REFUSE;
    fk.dir_after_job = 1;
    rc = run();
    CHECK(rc == 2 && !fk.dir_after_job && !fk.dir_fails, "guard rollback: the folder was not listed");
    CHECK(strstr(out, S9X_TEXT_RESTART) != 0, "guard rollback: the restart is asked for");
    CHECK(last_end("End: result 2, restart needed"), "guard rollback: the log says so");
}

/* A helper job that does not end: Setup says to restart, and the log agrees. */
static void t_pending_job_log(void)
{
    int rc;
    base(0);
    fk.pend_job = 3;            /* probe, static install, the PS/2 bind */
    rc = run();
    CHECK(rc == 2 && strstr(fk.last_job, "nocm") != 0, "pending: the PS/2 bind did not end");
    CHECK(last_end("End: result 2, restart needed"), "pending: the log says restart");
}

#ifndef S9X_FAMILY_95
/* A USB device's bind asked for the new driver at the restart: a restart is
   owed also when the helper does not say so. At a hand-back that did not come
   through, that job is the only reason for it. */
static void t_nocm_owes_a_restart(void)
{
    int rc;
    base(0);
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    usb_plugged = 1;
    rc = run();
    CHECK(rc == 3 && strstr(fk.last_job, "nocm") != 0, "install: bound for the restart, result 3");
    CHECK(last_end("End: result 3, restart needed"), "install: the log says so");

    base(0);
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    usb_plugged = 1;
    /* Windows' own HID driver had it: a removal binds that again. */
    fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, TOUCH);
    remove_all();
    rc = run();
    CHECK(rc == 2 && strstr(out, S9X_TEXT_RESTART) != 0, "removal: a hand-back asked with nocm asks for the restart");
    CHECK(last_end("End: result 2, restart needed"), "removal: the log says so");
}
#endif

/* A later step of the removal fails and the run is undone, the SMBus bind
   with it: nothing is left for a restart to do. */
static void start_again(void);

static void failed_removal(int unlisted, int owed, int live)
{
    char saved[600];
    int rc;

    base(0);
    /* One Setup replaces, so the removal has an original to put back. */
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    if (live) {
#ifdef S9X_FAMILY_95
        wdmkit();
#endif
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
    }
    run();
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    if (live) {
        start_again();
        first_start();
        CHECK(file_has(REC, "Restart=none"), "failed removal: nothing owed before it");
    }
    restart_windows();
    fk.mark = owed;                 /* the install's restart has not come */
    fk.nocm_restarts = 1;
    if (unlisted) fk.dir_after_job = 1;
    else strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    remove_all();
    rc = run();
    if (unlisted) {
        CHECK(rc == 2 && !fk.dir_after_job && strstr(out, S9X_TEXT_RESTART) != 0,
              "failed removal: what the job wrote is not known, so the restart is asked for");
        return;
    }
    CHECK(rc == 2 && strstr(fk.last_job, "SECTION SMBUS_DRV\r\n") != 0 &&
              reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"),
          "failed removal: bound again, then undone");
    if (owed || live) {
        CHECK(strstr(out, S9X_TEXT_RESTART) && file_has(REC, "Restart=owed"),
              owed ? "failed removal: the restart owed before it is asked for" :
                     "failed removal: a device's driver was changed and back, the restart is asked for");
        return;
    }
    CHECK(!strstr(out, S9X_TEXT_RESTART), "failed removal: no restart asked for");
    CHECK(last_end("End: result 2, no restart needed"), "failed removal: nor in the log");
}

static void t_failed_removal_asks_no_restart(void)
{
    failed_removal(0, 0, 0);
    failed_removal(1, 0, 0);
    failed_removal(0, 1, 0);
    failed_removal(0, 0, 1);
}

/* A bound SMBus original with no helper: the live binding, the originals,
   the record and the remover stay until a later run binds it back. */
static void t_own_smbus_helper_absent(void)
{
    char saved[600], drv[64], cls[200];
    int rc, ok;
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    run();
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    /* As an earlier Setup published it (s9x_write_safe). */
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    fk.helper = H_ABSENT;
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    CHECK(rc == 4 && reg_is(CLASS "System\\0001", "DevLoader", "RDCHID.VXD"),
          "SMBus, no helper: the live binding kept, result 4");
    CHECK(fake_find(&fk, INST "\\RDCHSMB.INI") && fake_find(&fk, REC) && fake_find(&fk, SYS "\\RDCHID.VXD") &&
          fake_find(&fk, INST "\\RDCHDI.EXE") && fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY),
          "SMBus, no helper: originals, record, driver and remover kept");
    CHECK(strstr(out, "Have Disk") && strstr(out, "/uninstall again"), "SMBus, no helper: the ways on named");
    fk.helper = H_NORMAL;
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    ok = fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv));
    sprintf(cls, CLASS "%s", ok ? drv : "-");
    CHECK(rc == 3 && ok && reg_is(cls, "DevLoader", "SMBVEND.VXD") && !fake_find(&fk, REC),
          "SMBus: the rerun with the helper binds the original and completes");
    if (rc != 3) fprintf(stderr, "%s\n", out);
}

/* INF\OTHER: only what the job wrote is Setup's. */
static void t_own_inf_other_preexisting(void)
{
    base(0);
    fake_text(&fk, WIN "\\INF\\OTHER\\RDCMOU.INF", rdcmou);
    fake_text(&fk, WIN "\\INF\\OTHER\\RDCMOU.PNF", "PNF of before");
    run();
    CHECK(!file_has(REC, "Path=" WIN "\\INF\\OTHER\\RDCMOU"), "INF copy there before: not claimed");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    run();
    CHECK(file_is(WIN "\\INF\\OTHER\\RDCMOU.INF", rdcmou) && file_is(WIN "\\INF\\OTHER\\RDCMOU.PNF", "PNF of before"),
          "INF copy and PNF there before Setup stay at removal");
}

/* The I2C bus row out on deselection: the platform's Setup record is
   checked as on removal; unreadable ownership removes nothing. */
static void t_own_i2c_deselect(void)
{
    int rc;
    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT client-free") && strstr(out, "Left to the platform's Setup"),
          "/noi2c: bus files left to the platform's Setup");

    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    strcpy(fk.fail_subkey, S9X_PLATFORM_SETUP_KEY);
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 4 && file_is(SYS "\\PLAT.VXD", "PLAT client-free"), "/noi2c, ownership unreadable: nothing removed, 4");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    fk.fail_subkey[0] = 0;
    CHECK(rc == 4 && file_is(SYS "\\PLAT.VXD", "PLAT client-free") && fake_find(&fk, REC),
          "removal, ownership unreadable: bus files and record kept, 4");
}

/* Kit manifest entries Setup would copy from must be flat 8.3 names. */
static void t_own_manifest_paths(void)
{
    static const char *const bad[] = {
        KITREL "../EVIL.VXD", KITREL "SUB/EVIL.VXD", KITREL "LONGNAME1.VXD", KITREL "RDCHID.VXD",
        "C:/EVIL.VXD", "/EVIL.VXD", "tools/../EVIL.EXE", "x/./y", 0
    };
    unsigned i;
    for (i = 0; bad[i]; i++) {
        struct ffile *x;
        char *t, *before, *after;
        int rc;
        base(0);
        x = fake_find(&fk, KITROOT "\\SHA256.TXT");
        t = malloc(x->len + 200);
        memcpy(t, x->data, x->len);
        sprintf(t + x->len, "%064d  %s\r\n", 0, bad[i]);
        fake_text(&fk, KITROOT "\\SHA256.TXT", t);
        free(t);
        before = fake_snapshot(&fk);
        rc = run();
        after = fake_snapshot(&fk);
        CHECK(rc == 1 && !strcmp(before, after), "kit: a path that is not a flat 8.3 name makes it invalid");
        if (rc != 1) fprintf(stderr, "  accepted: %s\n", bad[i]);
        free(before);
        free(after);
    }
}

/* A VxD-only retry over a full install keeps the USB row and records. */
static void t_own_vxdonly_retry(void)
{
    int rc;
    usb_base();
    run();
    CHECK(file_has(REC, "Path=" UDEV), "full install with the USB row");
    reset_opt();
    opt.vxdonly = 1;
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\" USYS) && file_has(REC, "Path=" UDEV),
          "VxD-only retry: the USB row stays");
    CHECK(file_has(REC, UCOMPS) && file_has(REC, "Plan=full"), "VxD-only retry: selection and plan recorded before stay");
    CHECK(file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"), "VxD-only retry: the full install's mouse kept");
}

/* Handback proves the binding is the one Setup applied, not only its
   loader names, and keeps a row it cannot prove. */
static void t_own_handback_identity(void)
{
    int rc;
    usb_base();
    run();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "OTHER.INF");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(reg_is(CLASS "HIDClass\\0000", "InfPath", "OTHER.INF") && strstr(out, "binding changed"),
          "handback: the same loaders from another INF are not Setup's");
    CHECK(rc == 4 && strstr(out, "Still used by a device") && fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\" USYS),
          "handback: the driver file such a device loads stays and the device is named");

    usb_base();
    run();
    fake_delete(&fk, UINF);
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Path=" UDEV) && fake_key_exists(&fk, 0, S9X_UNINSTALL_KEY),
          "handback: the installed INF gone, the device row stays pending");
}

/* Placement: a kept file of someone else's, and an I2C row with no bound
   controller, are reported unresolved. */
static void t_own_placement(void)
{
    int rc;
    base(0);
    run();
    fake_text(&fk, SYS "\\RDCWHL.EXE", "someone else's wheel helper");
    reset_opt();
    rc = run();
    CHECK(rc == 4 && strstr(out, "Kept (not Setup's): " SYS "\\RDCWHL.EXE"), "a Setup file changed since: unresolved, 4");

    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    fake_reg_str(&fk, "Enum\\" LPSS, "Driver", "System\\0009");
    fake_reg_str(&fk, CLASS "System\\0009", "DevLoader", "OTHER.VXD");
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 4 && strstr(out, "No I2C controller is bound"), "I2C files with no bound controller: unresolved, 4");
    CHECK(file_has(REC, "Phase=pending"), "I2C unresolved: the record says pending");


    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    fake_text(&fk, SYS "\\PLAT.VXD", "PLAT older");
    fake_version(&fk, SYS "\\PLAT.VXD", 2, 0);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Phase=pending"), "older foreign bus driver: requested work unresolved");
}

/* A restore that failed keeps the object's row for the retry. */
static void t_own_failed_restore_row(void)
{
    int rc;
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    run();
    fake_delete(&fk, SYS "\\RDCMOU.DRV");
    fake_text(&fk, INST "\\SAVE\\0_RDCMOU.DRV", "changed");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 2 && file_has(REC, "Path=" SYS "\\RDCMOU.DRV"), "removal: a failed restore keeps its row");
}

/* /verify before the queued rename ran: still pending, checked again. */
static void t_own_verify_pending(void)
{
    int rc;
    base(0);
    run();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    restart_windows();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    reset_opt();
    run();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Pending=") && !file_has(REC, "Phase=done"),
          "verify before the rename ran: still pending");
    CHECK(reg_is(S9X_RUN_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause"), "verify: checked again at the next start");
}

/* ---- write-ahead, the helper freeze and published sets (record 0033
   sections 6.1 and 6.2) ---- */

#define VXD_REG "System\\CurrentControlSet\\Services\\VxD\\RDCHID"
#ifdef S9X_FAMILY_95
#define UDEV2 "USB\\VID_0430&PID_056A\\5&1234&0&2"
#else
#define UDEV2 "USB\\VID_045E&PID_028E\\6&22&0&3"
#endif
#define UDRV WIN "\\SYSTEM32\\DRIVERS\\" USYS

static int there(const char *path)
{
    return fake_find(&fk, path) != 0;
}

/* The USB node's class key loads Setup's minidriver. */
static int usb_ours(void)
{
    char key[300], drv[200], cls[300], v[200];
    sprintf(key, "Enum\\%s", UDEV);
    if (!fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv))) return 0;
    sprintf(cls, CLASS "%s", drv);
    return fake_reg_get_str(&fk, cls, "NTMPDriver", v, sizeof(v)) && !_stricmp(v, USYS);
}

/* Windows starts with a whole driver set (the bar): NULL, or what is
   broken. The PS/2 node names a class key whose loader is there, the
   mouse driver SYSTEM.INI names is there, every startup entry Setup
   writes names a file that is there, and a USB node is unbound (Windows
   detects it) or bound to a class key whose minidriver is there. */
static const char *start_broken(void)
{
    char drv[200], cls[300], v[200], key[300];
    if (!file_has(WIN "\\SYSTEM.INI", "device=*vpd\r\n")) return "SYSTEM.INI is not whole";
    if (!file_has(WIN "\\WIN.INI", "Wallpaper=(None)\r\n")) return "WIN.INI is not whole";
    if (!fake_reg_get_str(&fk, ENUM_PS2, "Driver", drv, sizeof(drv))) return "the PS/2 node has no Driver";
    sprintf(cls, CLASS "%s", drv);
    if (!fake_reg_get_str(&fk, cls, "DevLoader", v, sizeof(v))) return "the PS/2 class key has no DevLoader";
    if (_stricmp(v, "*vmouse") && _stricmp(v, "RDCHID.VXD")) return "the PS/2 node on another loader";
    if (!_stricmp(v, "RDCHID.VXD") && !there(SYS "\\RDCHID.VXD")) return "the PS/2 node on RDCHID.VXD without it";
    if (reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") && !there(SYS "\\RDCHID.VXD"))
        return "RDCHID.VXD registered without it";
    if (file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv")) {
        if (!there(SYS "\\RDCMOU.DRV")) return "RDCMOU.DRV named without it";
    } else if (!file_has(WIN "\\SYSTEM.INI", "mouse.drv=mouse.drv")) {
        return "SYSTEM.INI names neither mouse driver";
    }
    if (file_has(WIN "\\WIN.INI", "RDCWHL.EXE") && !there(SYS "\\RDCWHL.EXE")) return "RDCWHL.EXE started without it";
    sprintf(key, "Enum\\%s", UDEV);
    if (fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv))) {
        sprintf(cls, CLASS "%s", drv);
        if (!fake_key_exists(&fk, 0, cls)) return "the USB node names a missing class key";
        if (usb_ours() && !there(UDRV)) return "the USB node on Setup's minidriver without it";
    }
    return 0;
}

/* After a removal none of Setup's drivers stays and the originals are
   back: NULL, or what is left. */
static const char *removal_left(void)
{
    char drv[200], cls[300];
    if (!fake_reg_get_str(&fk, ENUM_PS2, "Driver", drv, sizeof(drv))) return "the PS/2 node has no Driver";
    sprintf(cls, CLASS "%s", drv);
    if (stayed(SYS "\\RDCHID.VXD") || stayed(SYS "\\RDCMOU.DRV") || stayed(SYS "\\RDCWHL.EXE"))
        return "a pointing file stayed";
    if (stayed(UDRV)) return "the USB minidriver stayed";
    if (usb_ours()) return "the USB node still on Setup's minidriver";
    if (!reg_is(cls, "DevLoader", "*vmouse")) return "the PS/2 original is not back";
    if (!file_has(WIN "\\SYSTEM.INI", "mouse.drv=mouse.drv")) return "SYSTEM.INI's mouse driver is not back";
    if (reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD")) return "the static registration stayed";
    return start_broken();
}

static int redetected; /* PS/2 nodes Windows bound again at a start */

static int ended(int rc)
{
    return rc == 0 || rc == 3;
}

/* A record the engine reads (a first save that never finished is none). */
static int rec_readable(void)
{
    struct s9x_rec r;
    int rc = s9x_rec_read(&sys, REC, &r);
    s9x_rec_free(&sys, &r);
    return rc == S9X_OK;
}

/* What Windows does at the start: it enumerates the USB device again
   after a remove job deleted its node (record 0033 section 8), unbound
   until a driver is chosen; and a PS/2 node left with no Driver (a stop
   between the allocate_class delete and its job, record 0033 section
   6.1 step 5) gets the standard mouse driver in a fresh class key. */
static void start_again(void)
{
    char key[300], drv[64], cls[300];
    int n;
    restart_windows();
    sprintf(key, "Enum\\%s", UDEV);
    if (usb_plugged && !fake_key_exists(&fk, 0, key)) fake_device(&fk, UDEV, UIDS, 1);
    if (bus_there && !fake_key_exists(&fk, 0, "Enum\\" LPSS)) fake_device(&fk, LPSS, LPSS_IDS, 1);
    if (!fake_reg_get_str(&fk, ENUM_PS2, "Driver", drv, sizeof(drv))) {
        for (n = 0; n < 100; n++) {
            sprintf(drv, "Mouse\\%04d", n);
            sprintf(cls, CLASS "%s", drv);
            if (!fake_key_exists(&fk, 0, cls)) break;
        }
        fake_reg_str(&fk, cls, "DevLoader", "*vmouse");
        fake_reg_str(&fk, cls, "DriverDesc", "Standard PS/2 Port Mouse");
        fake_reg_str(&fk, cls, "InfPath", "MSMOUSE.INF");
        fake_reg_str(&fk, cls, "InfSection", "PS2_Inst");
        fake_reg_str(&fk, ENUM_PS2, "Driver", drv);
        redetected++;
    }
}

static void remove_all(void)
{
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
}

static void usb_installed(void)
{
    usb_base();
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
}

/* The driver's cleared refusal value in the screen's class key goes with
   the hand-back (record 0006 section "Uninstall"). */
static void t_usb_refusal_value(void)
{
    char drv[64], cls[200], got[64];
    int rc, i;

    for (i = 0; i < 2; i++) {
        base(0);
#ifdef S9X_FAMILY_95
        wdmkit();
#endif
        fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
        if (i) {
            fake_reg_str(&fk, "Enum\\" TOUCH, "Driver", "HIDClass\\0009");
            fake_reg_str(&fk, CLASS "HIDClass\\0009", "DevLoader", "*ntkern");
            fake_reg_str(&fk, CLASS "HIDClass\\0009", "NTMPDriver", "hidusb.sys");
            fake_reg_str(&fk, CLASS "HIDClass\\0009", "InfPath", "HIDDEV.INF");
            fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
        }
        add_kinds(RK_BIT(RK_K_TOUCH));
        run();
        restart_windows();
        drv[0] = 0;
        fake_reg_get_str(&fk, "Enum\\" TOUCH, "Driver", drv, sizeof(drv));
        sprintf(cls, CLASS "%s", drv);
        CHECK(reg_is(cls, "NTMPDriver", "RDCTOUCH.SYS"), "refusal value: the screen on our driver");
        fake_reg_str(&fk, cls, "RdcHidRefusal", "cleared");
        if (i) {
            /* One that cannot be deleted fails the hand-back, which a later
               removal does again. */
            strcpy(fk.fail_del, "RdcHidRefusal");
            remove_all();
            rc = run();
            CHECK(rc != 3 && reg_is(cls, "NTMPDriver", "RDCTOUCH.SYS"),
                  "refusal value: a failed delete keeps the hand-back to do");
            fk.fail_del[0] = 0;
        }
        remove_all();
        rc = run();
        CHECK(rc == 3 && !fake_reg_get_str(&fk, cls, "RdcHidRefusal", got, sizeof(got)),
              "refusal value: the removal takes it from the screen's key");
    }
}

/* One stop: Windows starts, then Setup again (variant 0, which must leave
   the USB device bound) or the remover alone (variant 1) and the remover
   finish. NULL, or what failed. */
static const char *after_stop(int variant, int need_usb)
{
    const char *why = start_broken();
    int rc;
    if (why) return why;
    if (variant == 0) {
        reset_opt();
        rc = run();
        start_again();
        if (!ended(rc)) return "Setup again did not complete";
        if ((why = start_broken()) != 0) return why;
        if (file_has(REC, "Pending=job")) return "Setup again left a device job unresolved";
        if (need_usb && !usb_ours()) return "Setup again left the USB device without its driver";
    }
    if (!rec_readable()) return variant ? removal_left() : "Setup again left no record";
    remove_all();
    rc = run();
    start_again();
    if (!ended(rc)) return "the removal did not complete";
    return removal_left();
}

/* Item: a stop at each change of a USB device install (its job, the row
   written ahead of it, the readback) and of a handback (record 0033
   section 6.2): Windows starts with a whole set, and Setup again or the
   remover completes. Writes to Setup's own files tear at the stop. */
/* A PS/2 device whose class key another device shares: its install job
   gets a fresh key once Setup has removed its Driver (allocate_class). */
static void shared_base(void)
{
    base(0);
    fake_reg_str(&fk, CLASS "Mouse\\0000\\Settings", "Speed", "5");
    fake_device(&fk, "Root\\*PNP0F99\\0000", "*PNP0F99", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F99\\0000", "Driver", "Mouse\\0000");
}

static void t_device_job_interrupted(void)
{
    unsigned long k;
    int variant, tried = 0, bad = 0;

    for (variant = 0; variant < 4; variant++) {
        for (k = 1; k < 4000; k++) {
            const char *why;
            int crashed;
            if (variant < 2) usb_base();
            else shared_base();
            strcpy(fk.tear_dir, "C:\\");
            fk.crash_after = k;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            fk.tear_dir[0] = 0;
            start_again();
            if (!crashed) break;
            tried++;
            why = after_stop(variant % 2, variant < 2);
            if (why && bad < 2) fprintf(stderr, "%s", out);
            if (why && bad++ < 6)
                fprintf(stderr, "  %s install stopped at change %lu, %s: %s\n", variant < 2 ? "USB" : "shared PS/2",
                        k, variant % 2 ? "remover" : "Setup again", why);
        }
    }
    CHECK(tried > 60, "device install: stopped at every change");
    printf("  device installs: %d stops, %d left the PS/2 node for Windows to bind at the start\n", tried,
           redetected);
    CHECK(!bad, "device install stopped anywhere: Windows starts whole, Setup again and the remover complete");
    if (bad) fprintf(stderr, "  %d stops failed\n", bad);

    tried = bad = 0;
    for (variant = 0; variant < 2; variant++) {
        for (k = 1; k < 4000; k++) {
            const char *why;
            int crashed;
            usb_installed();
            remove_all();
            strcpy(fk.tear_dir, "C:\\");
            fk.crash_after = k;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            fk.tear_dir[0] = 0;
            start_again();
            if (!crashed) break;
            tried++;
            why = after_stop(variant, 1);
            if (why && bad < 2) fprintf(stderr, "%s", out);
            if (why && bad++ < 6)
                fprintf(stderr, "  removal stopped at change %lu, %s: %s\n", k,
                        variant ? "remover" : "Setup again", why);
        }
    }
    CHECK(tried > 30, "handback: stopped at every change");
    CHECK(!bad, "handback stopped anywhere: Windows starts whole, Setup again and the remover complete");
    if (bad) fprintf(stderr, "  %d stops failed\n", bad);
}

/* Item: the readback has keys of its own; an older record without them
   stays readable and its device row is unverifiable until /verify. */
static void t_rec_applied_keys(void)
{
    struct s9x_rec r;
    struct s9x_obj *o = 0;
    int rc;

    usb_installed();
    rc = s9x_rec_read(&sys, REC, &r);
    if (rc == S9X_OK) o = s9x_rec_find(&r, S9X_OBJ_DEVICE, UDEV);
    CHECK(o && o->applied_class && o->applied_inf && o->applied_section && !o->original &&
          !o->original_sha && !o->version && file_has(REC, "AppliedClass=") &&
          file_has(REC, "AppliedInf=") && file_has(REC, "AppliedSection="),
          "record: what a device install applied under AppliedClass, AppliedInf, AppliedSection");
    if (o) {
        s9x_set(&sys, &o->applied_class, 0);
        s9x_set(&sys, &o->applied_inf, 0);
        s9x_set(&sys, &o->applied_section, 0);
        s9x_rec_write(&sys, REC, &r);
    }
    s9x_rec_free(&sys, &r);
    remove_all();
    rc = run();
    CHECK(rc == 4 && strstr(out, "Not handed back yet") && file_has(REC, "Path=" UDEV) && usb_ours(),
          "older record without the keys: read, the device row kept pending");
    reset_opt();
    opt.verify = 1;
    rc = run();
    o = 0;
    if (s9x_rec_read(&sys, REC, &r) == S9X_OK) o = s9x_rec_find(&r, S9X_OBJ_DEVICE, UDEV);
    CHECK(rc == 0 && o && o->applied_class, "older record: /verify reads back what was applied");
    s9x_rec_free(&sys, &r);
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && !removal_left(), "older record: then the removal hands the device back");
}

/* Item: a helper job that does not end stops the run at once: no change
   after it, no rollback, no record write, the text of S9X_TEXT_HELPER_
   PENDING, result 2; after the restart Setup goes on from the record. */
static void t_helper_pending_stops(void)
{
    char *before, *after;
    int rc, n;

    /* At the probe, the static install and the PS/2 device install. */
    for (n = 1; n <= 3; n++) {
        base(0);
        restart_windows(); /* the snapshots compare after a start */
        before = fake_snapshot(&fk);
        fk.pend_job = n;
        rc = run();
        CHECK(rc == 2 && strstr(out, S9X_TEXT_HELPER_PENDING) && fk.frozen == 0 && !strstr(out, "Not undone"),
              "helper pending: result 2, its text, nothing tried after the job");
        CHECK(there(INST "\\RDCHSET.LCK"), "helper pending: the lock stays");
        if (n == 1) CHECK(!file_has(WIN "\\SYSTEM.INI", "[RDCHID]"), "pending probe: no backup written");
        if (n == 2) CHECK(!fake_key_exists(&fk, 0, VXD_REG), "pending static job: no fallback registration");
        if (n == 3)
            CHECK(file_has(REC, "Phase=applying") && file_has(REC, "Path=" PS2) && file_has(REC, "Pending=job") &&
                  file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"),
                  "pending device job: the row written ahead stays, nothing undone");
        fake_power_on(&fk);
        fk.pend_job = 0;
        restart_windows();
        CHECK(!start_broken(), "helper pending: Windows starts whole");
        reset_opt();
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") && !file_has(REC, "Pending=job"),
              "helper pending: Setup again after the restart completes");
        remove_all();
        rc = run();
        restart_windows();
        after = fake_snapshot(&fk);
        CHECK(rc == 3 && !strcmp(before, after), "helper pending: then the removal restores the original");
        if (strcmp(before, after)) show_diff(before, after);
        free(before);
        free(after);
    }

    /* During a removal's handback: nothing of the second device either. */
    usb_base();
    fake_device(&fk, UDEV2, UIDS, 1);
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    fk.pend_job = fk.jobs + 2; /* the probe, then the first handback */
    remove_all();
    rc = run();
    CHECK(rc == 2 && strstr(out, S9X_TEXT_HELPER_PENDING) && fk.frozen == 0 && file_has(REC, "Path=" UDEV) &&
          there(SYS "\\RDCHID.VXD"), "pending handback: the removal stops, the record and drivers stay");
    fake_power_on(&fk);
    fk.pend_job = 0;
    restart_windows();
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && !removal_left(), "pending handback: the removal after the restart completes");
}

/* Item: /verify that finds the rename done drops the hash of the bytes
   it replaced, so those bytes are not taken for Setup's later. */
static void t_verify_clears_live_sha(void)
{
    int rc;
    deferred_upgrade();
    CHECK(file_has(REC, "LiveSha256="), "deferred: the replaced bytes' hash recorded");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !file_has(REC, "LiveSha256=") && !file_has(REC, "Pending="),
          "verify after the rename: pending and the replaced hash both cleared");
    fake_text(&fk, SYS "\\RDCHID.VXD", "RDCHID VxD 1.0");
    remove_all();
    run();
    CHECK(file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.0") && strstr(out, "Kept (changed since Setup placed it): "),
          "the replaced bytes put back later are someone else's");
}

/* A stop at each change of a removal that brings a first original back:
   the rerun finds the original in place and settles it, without naming
   it as changed by someone else or as what a stop left, and without a
   copy of it. */
static void t_first_original_removal_interrupted(void)
{
    unsigned long k;
    int bad = 0, tried = 0;
    for (k = 1; k < 4000; k++) {
        int crashed, rc;
        struct ffile *x;
        base(0);
        ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
        run();
        restart_windows();
        remove_all();
        fk.crash_after = k;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        tried++;
        if (!rec_readable()) continue;
        remove_all();
        rc = run();
        restart_windows();
        x = fake_find(&fk, SYS "\\RDCMOU.DRV");
        if (!ended(rc) || !x || x->len != 0x140 || memcmp(x->data + 0x100, "old", 3) ||
            strstr(out, "Kept (changed since Setup placed it): " SYS "\\RDCMOU.DRV") ||
            strstr(out, "Not finished by a stopped Setup, or changed since: " SYS "\\RDCMOU.DRV")) {
            if (bad++ < 4) fprintf(stderr, "  removal stopped at change %lu: rc %d\n%s", k, rc, out);
        }
    }
    CHECK(tried > 20 && !bad, "a stopped removal's rerun settles a restored first original quietly");
}

/* The bound SMBus original of the tests below: an INF and no DevLoader saved. */
static void smbus_bound_base(void)
{
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    fake_reg_str(&fk, "Enum\\" SMB, "Driver", "System\\0004");
    fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "SMBVEND.INF");
    fake_reg_str(&fk, CLASS "System\\0004", "InfSection", "SMBUS_DRV");
}

static int smbus_bound_back(void)
{
    char drv[64], cls[200];
    if (!fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv))) return 0;
    sprintf(cls, CLASS "%s", drv);
    return reg_is(cls, "DevLoader", "SMBVEND.VXD") && reg_is(cls, "InfPath", "SMBVEND.INF") &&
           reg_is(cls, "InfSection", "SMBUS_DRV");
}

/* A removal stopped between clearing the SMBus binding and the job that
   binds the saved original again: the next run must still put it back and
   not retire the saved copy with the controller left without its driver. */
static void t_smbus_removal_stopped(void)
{
    char drv[64], mark[8];
    unsigned long k;
    int rc, bad = 0, tried = 0, part, partial = 0, unmarked = 0, restored = 0, again = 0, other = 0, section = 0;
    static const char saved[] = "[SMBus1]\r\nInstance=" SMB "\r\nState=bound\r\nInf=SMBVEND.INF\r\n"
                                "Driver=SMBVEND.VXD\r\nSection=SMBUS_DRV\r\n\r\n";

    /* part 0: as the cut left it. Then what the job may have written and no
       more: 1 the INF's name, 2 the loader, 3 both without the section. */
    for (part = 0; part < 4; part++) {
        for (k = 1; k < 4000; k++) {
            int crashed, marked;
            smbus_bound_base();
#ifdef S9X_FAMILY_95
            /* The first 95 copies an INF as OEMn.INF: ours all the same. */
            fk.numbered_copies = !part;
#endif
            run();
            restart_windows();
            /* The original had its loader: the set as it would be saved. */
            s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
            remove_all();
            fk.crash_after = k;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (!crashed) break;
            tried++;
            if (!rec_readable()) continue;
            marked = fake_reg_get_str(&fk, "Enum\\" SMB, RDCHUP_HANDBACK, mark, sizeof(mark));
            if (part) {
                if (!marked || fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv))) continue;
                fake_reg_str(&fk, "Enum\\" SMB, "Driver", "System\\0007");
                if (part != 2) fake_reg_str(&fk, CLASS "System\\0007", "InfPath", "SMBVEND.INF");
                if (part != 1) fake_reg_str(&fk, CLASS "System\\0007", "DevLoader", "SMBVEND.VXD");
                partial++;
            } else if (!marked && !unmarked &&
                       fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv))) {
                /* Stopped before the controller was touched, and unbound by
                   the user since: it stays so. */
                unmarked = 1;
                fake_reg_delete_value(&fk, "Enum\\" SMB, "Driver");
                remove_all();
                rc = run();
                CHECK(rc == 3 && !fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv)),
                      "a controller unbound after an early stop is left unbound");
                continue;
            }
            again = 0;
            if (part == 3 && marked && !section) {
                /* Another section of the same INF, put on since: it stays. */
                section = 1;
                fake_reg_str(&fk, CLASS "System\\0007", "InfSection", "OTHER_SECTION");
                remove_all();
                rc = run();
                CHECK(rc == 3 && reg_is(CLASS "System\\0007", "InfSection", "OTHER_SECTION"),
                      "another section put on after a stopped removal stays");
                continue;
            }
            if (!part && marked && smbus_bound_back()) {
                /* Bound back already: no second job. */
                again = 1;
                restored++;
            } else if (part == 1 && marked && !other) {
                /* Another driver put on since the stop stays. */
                other = 1;
                fake_reg_str(&fk, CLASS "System\\0007", "InfPath", "OTHER.INF");
                fake_reg_str(&fk, CLASS "System\\0007", "DevLoader", "OTHER.VXD");
                remove_all();
                rc = run();
                CHECK(rc == 3 && reg_is(CLASS "System\\0007", "DevLoader", "OTHER.VXD"),
                      "a replacement driver put on after a stopped removal stays");
                continue;
            }
            remove_all();
            fk.last_job[0] = 0;
            rc = run();
            if (rc != 3 || !smbus_bound_back() || (again && strstr(fk.last_job, "SMBVEND.INF")) ||
                fake_reg_get_str(&fk, "Enum\\" SMB, RDCHUP_HANDBACK, mark, sizeof(mark))) {
                if (bad++ < 3) fprintf(stderr, "  part %d, stopped at change %lu: rc %d\n%s", part, k, rc, out);
            }
        }
    }
    /* (A lazy registry loses the job's binding with the cut.) */
    CHECK(tried > 20 && partial && unmarked && other && section && (restored || fake_lazy) && !bad,
          "a stopped removal's rerun binds the saved SMBus original");

    /* No removal stopped: a controller the user unbound stays unbound. */
    smbus_bound_base();
    run();
    restart_windows();
    fake_reg_delete_value(&fk, "Enum\\" SMB, "Driver");
    remove_all();
    rc = run();
    CHECK(rc == 3 && !fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv)),
          "a controller the user unbound is left unbound by the removal");
}

/* An update over an older version names its entry in Add/Remove Programs anew
   under the same key; the removal leaves none. */
static unsigned arp_entries(void)
{
    static const char *const path[] = { "Software", "Microsoft", "Windows", "CurrentVersion", "Uninstall" };
    struct fkey *k = &fk.hklm;
    unsigned i, n = 0;
    for (i = 0; k && i < sizeof(path) / sizeof(path[0]); i++)
        for (k = k->child; k && _stricmp(k->name, path[i]); k = k->next) {}
    for (k = k ? k->child : 0; k; k = k->next) n += !_strnicmp(k->name, "RDC", 3);
    return n;
}

/* ---- the folder the user chooses (record 0050) ---- */
#define OWN "E:\\Own programs\\RDC"
#define OWN_BRIEF "E:\\OWNPRO~1\\RDC"
#define OWN_KEY "Software\\RDC\\WinHid Setup"

static const struct s9x_ui *paged;      /* the run has the window */

/* Straight to the run, whatever folder the other tests use. */
static int run_dir(const char *dir)
{
    int rc;
    outlen = 0;
    out[0] = 0;
    fake_reg_written(&fk);
    strcpy(opt.folder, dir);
    rc = s9x_run(&sys, &env, &opt, paged ? paged : &ui);
    CHECK(fk.live_allocs == 0, "folder: every allocation released");
    fk.live_allocs = 0;
    return rc;
}

static int says_folder(enum setup_folder_code code, const char *dir)
{
    return strstr(out, setup_folder_sentence(code)) && strstr(out, dir);
}

static void to_remove(void)
{
    reset_opt();
    opt.uninstall = 1;
}

/* A file of Setup's in the default folder. */
static int in_default(void)
{
    unsigned i;
    for (i = 0; i < FMAX_FILES; i++)
        if (fk.files[i].used && !_strnicmp(fk.files[i].path, "C:\\RDCHID\\", 10)) return 1;
    return 0;
}

static int in_own(void)
{
    unsigned i;
    for (i = 0; i < FMAX_FILES; i++)
        if (fk.files[i].used && (!_strnicmp(fk.files[i].path, OWN_BRIEF "\\", sizeof(OWN_BRIEF)) ||
                                 !_strnicmp(fk.files[i].path, OWN "\\", sizeof(OWN)))) return 1;
    return 0;
}

static void t_folder_chosen(void)
{
    char *first, *before, *after;
    int rc;

    base(0);
    restart_windows();
    first = fake_snapshot(&fk);
    opt.list = 1;
    rc = run_dir(OWN);
    CHECK(strstr(out, "Install in: " OWN) != 0, "folder: the plan names it");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(first, after), "folder: /list writes nothing");
    free(after);
    reset_opt();
    rc = run_dir(OWN);
    CHECK(rc == 3 && reg_is(OWN_KEY, "Folder", OWN) && reg_is(OWN_KEY, "Short", OWN_BRIEF),
          "folder: installed, both names written");
    CHECK(there(OWN_BRIEF "\\SETUP.EXE") && there(OWN_BRIEF "\\RDCH9X.REC") && !in_default(),
          "folder: all of it is there, nothing in the default one");
    CHECK(reg_is(S9X_UNINSTALL_KEY, "UninstallString", OWN_BRIEF "\\SETUP.EXE /uninstall"),
          "folder: the remover's command has no blank");
    restart_windows();

    before = fake_snapshot(&fk);
    reset_opt();
    rc = run_dir("E:\\Other");
    CHECK(rc == 1 && says_folder(FOLDER_MOVE, OWN), "folder: another one is refused once installed");
    reset_opt();
    rc = run_dir("C:\\RDCHID");
    CHECK(rc == 1 && says_folder(FOLDER_MOVE, OWN), "folder: and so is the default");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "folder: a refusal writes nothing");
    free(before);
    free(after);

    reset_opt();
    rc = run_dir(OWN_BRIEF);
    CHECK(ended(rc) && reg_is(OWN_KEY, "Folder", OWN), "folder: its 8.3 name is the same folder");
    restart_windows();
    reset_opt();
    rc = run_dir("");
    CHECK(ended(rc) && !in_default(), "folder: an update finds it by itself");
    restart_windows();

    /* An old registry was put back: the folder with the record is known again
       when the user names it, and only then. */
    fake_reg_delete_tree(&fk, 0, OWN_KEY);
    reset_opt();
    opt.list = 1;
    rc = run_dir("E:\\Other");
    CHECK(rc == 0 && strstr(out, "Install in: E:\\Other"), "folder: with an old registry another one can be named");
    fk.look_says = S9X_LOOK_NO_DISK;
    reset_opt();
    rc = run_dir(OWN);
    CHECK(rc == 1 && says_folder(FOLDER_NO_DISK, OWN), "folder: a record does not make a disk one to install on");
    fk.look_says = 0;
    reset_opt();
    rc = run_dir(OWN);
    CHECK(ended(rc) && reg_is(OWN_KEY, "Folder", OWN) && reg_is(OWN_KEY, "Short", OWN_BRIEF) && !in_default(),
          "folder: with an old registry the one with the record is taken up again");
    restart_windows();

    /* A copy of the disk gave it another 8.3 name: the record's paths are wrong. */
    fake_reg_str(&fk, OWN_KEY, "Short", "E:\\OWNPRO~2\\RDC");
    to_remove();
    rc = run_dir("");
    CHECK(rc == 1 && says_folder(FOLDER_RENAMED, "E:\\OWNPRO~2\\RDC"), "folder: another 8.3 name is refused");
    fake_reg_str(&fk, OWN_KEY, "Short", OWN_BRIEF);
    /* Its disk is not there. */
    fk.look_says = S9X_LOOK_NO_DISK;
    rc = run_dir("");
    CHECK(rc == 1 && says_folder(FOLDER_GONE, OWN), "folder: a disk that is gone is named");
    /* Unless Setup runs from the folder with the record: the registry is an
       old one then. */
    strcpy(env.kitdir, OWN_BRIEF);
    fake_reg_str(&fk, OWN_KEY, "Folder", "F:\\Before");
    opt.verify = 1;
    opt.uninstall = -1;
    opt.nopause = -1;
    rc = run_dir("");
    CHECK(ended(rc), "folder: the copy in it finds its own record");
    to_remove();
    fake_reg_str(&fk, OWN_KEY, "Folder", OWN);
    strcpy(env.kitdir, KIT);
    fk.look_says = 0;
    rc = run_dir(OWN);
    CHECK(rc == 1, "folder: /dir= does not go with /uninstall");

    to_remove();
    opt.purge = 1;
    strcpy(env.kitdir, OWN_BRIEF);
    rc = run_dir("");
    strcpy(env.kitdir, KIT);
    CHECK(rc == 3 && !fake_key_exists(&fk, 0, "Software\\RDC"), "folder: removed, its name last");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(first, after), "folder: the removal leaves all as it was");
    if (strcmp(first, after)) show_diff(first, after);
    free(first);
    free(after);
}

static void t_folder_refused(void)
{
    static const struct { const char *dir; enum setup_folder_code code; } bad[] = {
        { WIN, FOLDER_WINDOWS }, { WIN "\\RDC", FOLDER_WINDOWS }, { SYS "\\RDC", FOLDER_WINDOWS }
    };
    static const struct { int says; enum setup_folder_code code; } disk[] = {
        { S9X_LOOK_HELD, FOLDER_HELD }, { S9X_LOOK_NO_DISK, FOLDER_NO_DISK }, { S9X_LOOK_FAIL, FOLDER_UNREAD }
    };
    char *before, *after, shown[S9X_PATH];
    static struct s9x_eng e;
    unsigned i;
    int fixed;

    base(0);
    before = fake_snapshot(&fk);
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        reset_opt();
        CHECK(run_dir(bad[i].dir) == 1 && says_folder(bad[i].code, bad[i].dir), "folder: not in Windows' own");
    }
    for (i = 0; i < sizeof(disk) / sizeof(disk[0]); i++) {
        fk.look_says = disk[i].says;
        reset_opt();
        CHECK(run_dir(OWN) == 1 && says_folder(disk[i].code, OWN), "folder: what the disk says");
        reset_opt();
        opt.list = 1;
        CHECK(run_dir("") == 0, "folder: the default needs no look");
    }
    fk.look_says = 0;
    /* Files a power cut brought back empty are nobody's. */
    fake_text(&fk, OWN_BRIEF "\\RDCHPS.SET", "");
    fake_text(&fk, OWN_BRIEF "\\PKG\\RDCHID.VXD", "");
    reset_opt();
    opt.list = 1;
    CHECK(run_dir(OWN) == 0, "folder: emptied files do not hold it");
    fake_text(&fk, OWN_BRIEF "\\NOTES.TXT", "mine");
    fake_text(&fk, OWN_BRIEF "\\RDCH9X.REC", "");
    reset_opt();
    CHECK(run_dir(OWN) == 1 && says_folder(FOLDER_HELD, OWN), "folder: one with something in it does");
    fake_delete(&fk, OWN_BRIEF "\\RDCHPS.SET");
    fake_delete(&fk, OWN_BRIEF "\\PKG\\RDCHID.VXD");
    fake_delete(&fk, OWN_BRIEF "\\NOTES.TXT");
    fake_delete(&fk, OWN_BRIEF "\\RDCH9X.REC");
    fk.longest = 12;
    reset_opt();
    CHECK(run_dir(OWN) == 1 && says_folder(FOLDER_SHORT, OWN), "folder: a disk with 8.3 names alone");
    fk.longest = 0;
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "folder: no refusal writes");

    /* The page's calls. */
    reset_opt();
    opt.folder[0] = 0;
    memset(&e, 0, sizeof(e));
    e.sys = &sys;
    e.env = &env;
    e.opt = &opt;
    CHECK(s9x_find_folder(&e) && !strcmp(s9x_folder_shown(&e, &fixed), "C:\\RDCHID") && !fixed,
          "folder page: the default is offered");
    CHECK(s9x_folder_default(&e, shown, sizeof(shown)) && !strcmp(shown, "C:\\RDCHID"), "folder page: the suggested one");
    CHECK(s9x_folder_choose(&e, OWN "\\") == FOLDER_TAKEN && !strcmp(s9x_folder_shown(&e, &fixed), OWN),
          "folder page: another is taken");
    CHECK(s9x_folder_choose(&e, WIN) == FOLDER_WINDOWS && s9x_folder_choose(&e, "x") == FOLDER_NAME &&
          !strcmp(s9x_folder_shown(&e, &fixed), OWN) && !strcmp(e.recpath, OWN "\\RDCH9X.REC"),
          "folder page: a refused one leaves the choice before");
    CHECK(s9x_find_folder(&e) && !strcmp(e.folder, OWN), "folder page: read again, the choice stays");
    free(after);
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "folder page: nothing is written");
    free(before);
    free(after);
}

/* Stopped at every change of a first installation in it, and of its removal. */
static void t_folder_stopped(void)
{
    unsigned long k;
    int removing, way, tried = 0, bad = 0;
    for (removing = 0; removing < 2; removing++)
        for (k = 1; k < 4000; k++) {
            char *first, *after;
            const char *why = 0;
            int rc, crashed;
            way = (int)(k % 3);
            base(0);
            restart_windows();
            first = fake_snapshot(&fk);
            if (removing) {
                run_dir(OWN);
                restart_windows();
                to_remove();
            }
            fk.crash_after = k;
            fk.changes = 0;
            run_dir(removing ? "" : OWN);
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (crashed) {
                tried++;
                reset_opt();
                /* Again; without the switch; with another folder. */
                rc = run_dir(way == 0 ? OWN : way == 1 ? "" : "E:\\Other");
                if (way == 2 && rc == 1) {
                    if (!says_folder(FOLDER_MOVE, OWN)) why = "refused for another reason";
                    reset_opt();
                    rc = run_dir("");
                    if (in_default()) why = "a part of it is in the default folder";
                } else if (way == 2 && in_own()) why = "a part of it is left in the first folder";
                if (!ended(rc)) why = "not finished";
                restart_windows();
                to_remove();
                opt.purge = 1;
                rc = run_dir("");
                /* What the stop left of a save of an INI file, and Windows' own
                   copy of the INF of a stopped job, is so in any folder. */
                fake_delete(&fk, WIN "\\INF\\OTHER\\RDCMOU.INF");
                fake_delete(&fk, WIN "\\INF\\OTHER\\RDCMOU.PNF");
                fake_delete(&fk, WIN "\\SYSTEM.~IN");
                fake_delete(&fk, WIN "\\WIN.~IN");
                after = fake_snapshot(&fk);
                if (!why && (rc != 3 || strcmp(first, after))) {
                    why = "not removed whole";
                    if (bad < 2 && rc == 3) show_diff(first, after);
                }
                free(after);
                if (why && bad++ < 4)
                    fprintf(stderr, "  removing %d way %d stopped at change %lu: %s\n%s\n", removing, way, k, why, out);
            }
            free(first);
            if (!crashed) break;
        }
    printf("  a chosen folder: %d stops\n", tried);
    CHECK(tried > 200 && !bad, "folder: stopped anywhere, it is finished and removed whole");
}

/* ---- the pages of the window (s9xtalk.c, s9xview.c) ---- */
static struct {
    /* What the user does: the task, the kinds to tick and to clear, the folder,
       where he goes back once, and where he leaves. */
    int task, purge;
    unsigned tick, untick;              /* 1 << enum wiz_kind */
    const char *folder;
    int back_at, leave_at, look, change;
    /* What the pages showed. */
    char shown[64];
    struct wiz_state state;
    struct wiz_devices devices;
    struct wiz_plan plan;
    struct wiz_result result;
    struct wiz_stop stop;
    int folder_code, restarts, asks, asks_open, steps[40];
    unsigned step_count, promised;
} pg;

static int pg_page(char name)
{
    size_t n = strlen(pg.shown);
    if (n + 1 < sizeof(pg.shown)) pg.shown[n] = name;
    if (pg.back_at == name) {
        pg.back_at = 0;
        return WA_BACK;
    }
    return pg.leave_at == name ? WA_CANCEL : WA_NEXT;
}

static int pg_start(struct wiz_state *s)
{
    int a = pg_page('S');
    pg.state = *s;
    if (pg.task >= 0) s->task = (BYTE)pg.task;
    return a;
}

static void pg_look(void) {}

static int pg_choose(struct wiz_devices *d)
{
    unsigned i, bit;
    int a;
    if (pg.look) {
        pg.look = 0;
        return WA_LOOK;
    }
    a = pg_page('D');
    pg.devices = *d;
    for (i = 0; i < d->rows; i++) {
        bit = 1U << d->row[i].kind;
        if ((pg.tick & bit) && !d->row[i].on && !d->row[i].locked) d->row[i].on = 1;
        else if ((pg.untick & bit) && d->row[i].on && !d->row[i].locked) d->row[i].on = 0;
        else continue;
        d->ticked(d, i);
    }
    return a;
}

static int pg_folder(struct wiz_folder *f)
{
    int a = pg_page('F');
    CHECK(f->judge(f, "C:\\WINDOWS\\X") == WD_WINDOWS && f->judge(f, "C:") == WD_NAME, "pages: the folder is judged by codes");
    pg.folder_code = f->judge(f, pg.folder ? pg.folder : f->path);
    return a;
}

static int pg_check(struct wiz_plan *p)
{
    int a = pg_page('C');
    pg.plan = *p;
    if (pg.purge) p->purge = 1;
    if (a == WA_NEXT && pg.change) {
        /* While the page is open. */
        pg.change = 0;
        fake_reg_str(&fk, CLASS "Mouse\\0000", "InfSection", "PS2_Other_Inst");
    }
    return a;
}

static void pg_changed(void) { pg_page('!'); }
static void pg_work(int task, unsigned steps) { (void)task; pg.promised = steps; }
static void pg_step(int step, int kind, int twin)
{
    (void)kind; (void)twin;
    if (pg.step_count < 40) pg.steps[pg.step_count++] = step;
}
static void pg_asks(int on) { pg.asks_open += on ? 1 : -1; pg.asks++; }
static int pg_finish(struct wiz_result *r) { pg_page('E'); pg.result = *r; return WA_RESTART; }
static int pg_stop(struct wiz_stop *s) { pg_page('X'); pg.stop = *s; return WA_CANCEL; }
static void pg_restart(void *ctx) { (void)ctx; pg.restarts++; }
static void pg_settings(void *ctx, const char *folder) { (void)ctx; (void)folder; }

static int run_pages(void)
{
    static const struct s9x_pages pages = { pg_start, pg_look, pg_choose, pg_folder, pg_check, pg_changed, pg_work,
                                            pg_step, pg_asks, pg_finish, pg_stop, pg_restart, pg_settings };
    static struct s9x_ui window;
    int rc;
    opt.yes = -1;
    window = ui;
    window.pages = &pages;
    window.choose = 0;
    window.confirm = 0;
    paged = &window;
    rc = run_dir("");
    paged = 0;
    CHECK(!pg.asks_open, "pages: each asks(1) has its end");
    return rc;
}

static void pg_zero(int task)
{
    memset(&pg, 0, sizeof(pg));
    pg.task = task;
}

static const struct wiz_item *has(const struct wiz_item *v, unsigned n, int what, int thing, int kind)
{
    for (; n--; v++) if (v->what == what && v->thing == thing && (thing != WH_DEVICE || v->kind == kind)) return v;
    return 0;
}

static const struct wiz_row *row_is(int kind)
{
    unsigned i;
    for (i = 0; i < pg.devices.rows; i++) if (pg.devices.row[i].kind == kind) return &pg.devices.row[i];
    return 0;
}

static void t_pages_first(void)
{
    char *before, *after;
    const struct wiz_row *r;
    int rc;
    unsigned i;

    base(0);
    before = fake_snapshot(&fk);
    pg_zero(-1);
    pg.leave_at = 'D';
    rc = run_pages();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && !strcmp(pg.shown, "SD") && !strcmp(before, after), "pages: left on the devices, nothing written");
    CHECK(pg.state.was == WW_NOTHING && pg.state.task == WT_INSTALL && !strcmp(pg.state.package, RDCH_PRODUCT_VERSION),
          "pages: nothing is installed");
    r = row_is(WK_PS2);
    CHECK(r && r->found == WF_FOUND && !r->on && !r->locked && r->count == 1 && r->id[0] && r->place[0] && r->files[0],
          "pages: the PS/2 row, found and not ticked");
    r = row_is(WK_I2C);
    CHECK(r && r->found == WF_MISSING && r->locked && r->reason == WR_NO_I2C, "pages: no I2C controller");
    r = row_is(WK_SCREEN);
#ifdef S9X_FAMILY_95
    CHECK(r && r->locked && r->reason, "pages: a USB row says what it needs");
#else
    CHECK(r && r->locked, "pages: a USB row with no device");
#endif
    CHECK(row_is(WK_SERIAL) && row_is(WK_SERIAL)->found == WF_BLIND, "pages: the serial row");
    free(after);

    reset_opt();
    pg_zero(-1);
    pg.tick = 1U << WK_PS2;
    pg.look = 1;
    pg.back_at = 'C';
    pg.folder = OWN;
    rc = run_pages();
    CHECK(rc == 3 && !strcmp(pg.shown, "SDFCFCE") && pg.folder_code == WD_GOOD && pg.restarts == 1,
          "pages: installed, with one step back");
    CHECK(!pg.result.can_open, "pages: Settings are not offered before the restart");
    CHECK(there(OWN_BRIEF "\\RDCH9X.REC") && !in_default(), "pages: in the folder of the page");
    CHECK(has(pg.plan.item, pg.plan.items, WP_INSTALL, WH_DEVICE, WK_PS2) &&
          has(pg.plan.item, pg.plan.items, WP_INSTALL, WH_PROGRAMS, 0) &&
          has(pg.plan.item, pg.plan.items, WP_INSTALL, WH_FOLDER, 0) && pg.plan.can_back &&
          (pg.plan.notes & WN_RESTART) && (pg.plan.notes & WN_SILENT) && !(pg.plan.notes & WN_ASK_SPARE),
          "pages: the plan as items and notes");
    CHECK(!has(pg.plan.item, pg.plan.items, WP_REMOVE, WH_DEVICE, WK_SERIAL) &&
          !has(pg.result.item, pg.result.items, WI_GIVEN_BACK, WH_DEVICE, WK_SERIAL),
          "pages: no serial screen is removed where there was none");
    CHECK(pg.result.outcome == WO_DONE && pg.result.restart && !pg.result.nothing_changed &&
          has(pg.result.item, pg.result.items, WI_DONE, WH_DEVICE, WK_PS2) && pg.asks > 0, "pages: the result");
    for (i = 1; i < pg.step_count; i++)
        CHECK(pg.steps[i] >= pg.steps[i - 1] && (pg.promised & (1U << pg.steps[i])), "pages: the steps go forward");
    free(before);

    reset_opt();
    /* The plan of /vxdonly has no devices to choose. */
    base(0);
    pg_zero(-1);
    pg.leave_at = 'C';
    opt.vxdonly = 1;
    rc = run_pages();
    CHECK(rc == 1 && !strcmp(pg.shown, "C") && !pg.plan.can_back, "pages: /vxdonly begins with its plan");
}

/* An old registry was put back: the folder page finds the installation, and
   the first page comes again with it. */
static void t_pages_old_registry(void)
{
    int rc;
    base(0);
    rc = run_dir(OWN);
    CHECK(rc == 3, "old registry: installed");
    restart_windows();
    fake_reg_delete_tree(&fk, 0, OWN_KEY);
    reset_opt();
    pg_zero(-1);
    pg.tick = 1U << WK_PS2;
    pg.folder = OWN;
    pg.leave_at = 'C';
    rc = run_pages();
    CHECK(rc == 1 && !strcmp(pg.shown, "SDFSDC") && pg.folder_code == WD_GOOD && pg.state.was == WW_SAME &&
          pg.state.task == WT_CHANGE && !strcmp(pg.state.folder, OWN), "old registry: found on the folder page");
    /* The same with a removal that was cut. */
    fake_reg_str(&fk, OWN_KEY, "Folder", OWN);
    fake_reg_str(&fk, OWN_KEY, "Short", OWN_BRIEF);
    to_remove();
    fk.crash_after = 12;
    fk.changes = 0;
    run_dir("");
    CHECK(fk.crashed, "old registry: the removal is cut");
    fake_power_on(&fk);
    restart_windows();
    fake_reg_delete_tree(&fk, 0, OWN_KEY);
    reset_opt();
    pg_zero(-1);
    pg.tick = 1U << WK_PS2;
    pg.folder = OWN;
    rc = run_pages();
    CHECK(ended(rc) && !strncmp(pg.shown, "SDFSC", 5) && pg.state.was == WW_CUT_REMOVE && pg.plan.task == WT_REMOVE &&
          !there(OWN_BRIEF "\\RDCH9X.REC"), "old registry: a removal that was cut is finished");
}

/* A device that came after the installation: Change offers it, a repair and an
   update leave it alone. */
static void t_pages_new_device(void)
{
    static const int tasks[] = { WT_REPAIR, WT_CHANGE };
    int k, rc;
    for (k = 0; k < 2; k++) {
        base(0);
        opt.yes = 1;
        rc = run();
        CHECK(rc == 3, "new device: installed without it");
        restart_windows();
#ifdef S9X_FAMILY_95
        wdmkit();
#endif
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
        reset_opt();
        pg_zero(tasks[k]);
        pg.leave_at = 'C';
        run_pages();
        CHECK((has(pg.plan.item, pg.plan.items, WP_INSTALL, WH_DEVICE, WK_GAMEPAD) ||
               has(pg.plan.item, pg.plan.items, WP_INSTALL, WH_DEVICE, WK_SCREEN)) == 0,
              "new device: nothing is taken that was not asked for");
        CHECK(pg.plan.task == tasks[k], "new device: the task");
    }
    usb_plugged = 0;
#ifndef S9X_FAMILY_95
    /* Also one of a kind that is installed. */
    base(0);
    opt.yes = 1;
    rc = run();
    restart_windows();
    touch_pad(1);
    reset_opt();
    pg_zero(WT_REPAIR);
    rc = run_pages();
    CHECK(ended(rc) && !fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS"), "new device: no driver for another pad");
#endif
}

/* /yes with an /add: says that it left a kind out only where nothing is
   installed for it: not on an I2C bus that cannot be listed, and not where the
   part for USB screens goes in without one. */
static void blind_base(void);
static void t_asked_missing(void)
{
    static const struct { int kind; const char *route; } bus[] = {
        { RK_K_TOUCHPAD, "TOUCHPAD:I2C_POINTER" }, { RK_K_MOUSE, "MOUSE:I2C_POINTER" },
        { RK_K_TOUCH, "TOUCH:I2C_DIGITIZER" }, { RK_K_KEYBOARD, "KEYBOARD:I2C_KEYBOARD" }
    };
    unsigned i;
    int rc;
    base(0);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    opt.yes = 1;
    add_kinds(RK_BIT(RK_K_MOUSE) | RK_BIT(RK_K_TOUCH) | RK_BIT(RK_K_KEYBOARD));
    rc = run();
    CHECK(rc == 3 && strstr(out, "Not found, so not installed: KEYBOARD") &&
          !strstr(out, "Not found, so not installed: MOUSE"), "/add: names what is not here");
    CHECK(there(SYS "32\\DRIVERS\\RDCTOUCH.SYS") && !strstr(out, "Not found, so not installed: TOUCH"),
          "/add: the part for USB screens is installed, and not called missing");
    for (i = 0; i < sizeof(bus) / sizeof(bus[0]); i++) {
        blind_base();
        opt.yes = 1;
        add_kinds(RK_BIT(bus[i].kind));
        rc = run();
        CHECK(rc == 3 && there(SYS "\\PLAT.VXD") && file_has(REC, bus[i].route) &&
              !strstr(out, "Not found, so not installed"), bus[i].route);
    }
}

static void t_pages_second(void)
{
    char *before, *after;
    int rc;

    base(0);
    restart_windows();
    before = fake_snapshot(&fk);
    opt.yes = 1;
    run_dir("");
    restart_windows();

    reset_opt();
    pg_zero(-1);
    pg.leave_at = 'S';
    run_pages();
    CHECK(pg.state.was == WW_SAME && pg.state.task == WT_CHANGE &&
          has(pg.state.item, pg.state.items, 0, WH_DEVICE, WK_PS2) && !strcmp(pg.state.folder, "C:\\RDCHID"),
          "pages: what is installed");
    /* A repair puts a file in place again and has no page of devices. */
    fake_delete(&fk, WIN "\\SYSTEM\\RDCHID.VXD");
    reset_opt();
    pg_zero(WT_REPAIR);
    rc = run_pages();
    CHECK(ended(rc) && !pg.state.no_repair && !strcmp(pg.shown, "SCE") && pg.plan.task == WT_REPAIR && !pg.plan.nothing &&
          has(pg.plan.item, pg.plan.items, WP_AGAIN, WH_DEVICE, WK_PS2), "pages: a repair asks for no device");
    CHECK(there(WIN "\\SYSTEM\\RDCHID.VXD"), "pages: a repair brings a file back");
    restart_windows();
    /* An older version. */
    {
        struct s9x_rec old;
        CHECK(s9x_rec_read(&sys, "C:\\RDCHID\\RDCH9X.REC", &old) == S9X_OK && s9x_set(&sys, &old.version, "0.0.1.0") &&
              s9x_rec_write(&sys, "C:\\RDCHID\\RDCH9X.REC", &old) == S9X_OK, "pages: a record of an older version");
        s9x_rec_free(&sys, &old);
    }
    reset_opt();
    pg_zero(-1);
    rc = run_pages();
    CHECK(ended(rc) && !(pg.plan.notes & WN_RESTART) && pg.state.was == WW_OLDER && !strcmp(pg.shown, "SCE") && pg.plan.task == WT_UPDATE &&
          has(pg.plan.item, pg.plan.items, WP_AGAIN, WH_DEVICE, WK_PS2) && !strcmp(pg.plan.from, "0.0.1.0"),
          "pages: an update asks for no device");
    restart_windows();

    /* The row cleared: with nothing left that is the removal. */
    reset_opt();
    pg_zero(WT_CHANGE);
    pg.untick = 0xffff;
    pg.leave_at = 'C';
    rc = run_pages();
    CHECK(rc == 1 && !strcmp(pg.shown, "SDC") && pg.plan.task == WT_REMOVE, "pages: nothing ticked is the removal");

    /* Changed while the plan was read: asked again. */
    reset_opt();
    pg_zero(WT_REMOVE);
    pg.leave_at = '!';
    pg.purge = 1;
    rc = run_pages();
    after = fake_snapshot(&fk);
    CHECK(rc == 3 && !strcmp(pg.shown, "SCE") && pg.result.task == WT_REMOVE &&
          has(pg.result.item, pg.result.items, WI_GIVEN_BACK, WH_DEVICE, WK_PS2) &&
          !fake_key_exists(&fk, 0, S9X_SETTINGS_KEY), "pages: removed, with its settings");
    CHECK(!strcmp(before, after), "pages: all is as it was before");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

static void t_pages_changed(void)
{
    base(0);
    pg_zero(-1);
    pg.tick = 1U << WK_PS2;
    pg.change = 1;
    run_pages();
    CHECK(!strcmp(pg.shown, "SDFC!CE"), "pages: a system that changed goes back to the plan");
}

/* A first installation cut anywhere is finished or taken back by the pages. */
static void t_pages_cut(void)
{
    unsigned long k;
    int tried = 0, bad = 0;
    for (k = 1; k < 4000; k += 5) {
        char *before, *after;
        const char *why = 0;
        int rc, crashed;
        base(0);
        restart_windows();
        before = fake_snapshot(&fk);
        opt.yes = 1;
        fk.crash_after = k;
        fk.changes = 0;
        run_dir("");
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (crashed) {
            tried++;
            reset_opt();
            pg_zero(-1);
            pg.leave_at = 'S';
            run_pages();
            if (pg.state.was == WW_CUT_INSTALL) {
                if (pg.state.no_undo) why = "the first installation cannot be undone";
                else if (pg.state.task != WT_FINISH) why = "finishing is not offered";
                reset_opt();
                pg_zero(k % 2 ? WT_UNDO : WT_FINISH);
                rc = run_pages();
                if (!why && (rc != 3 || strcmp(pg.shown, "SCE"))) why = "the task did not end";
                if (!why && k % 2 && there("C:\\RDCHID\\RDCH9X.REC")) why = "a record is left";
                if (!why && !(k % 2)) {
                    restart_windows();
                    reset_opt();
                    pg_zero(-1);
                    pg.leave_at = 'S';
                    run_pages();
                    if (pg.state.was != WW_SAME) why = "it is still cut";
                }
            } else if (pg.state.was != WW_NOTHING && pg.state.was != WW_SAME) why = "an unknown state";
            if (why && bad++ < 4) fprintf(stderr, "  pages: stopped at change %lu: %s (%s)\n", k, why, pg.shown);
        }
        after = fake_snapshot(&fk);
        free(after);
        free(before);
        if (!crashed) break;
    }
    printf("  pages after a cut: %d stops\n", tried);
    CHECK(tried > 40 && !bad, "pages: a cut first installation is finished or undone");
}

/* Every line the engine can report has its codes. */
static void t_pages_lines(void)
{
    static const char *const files[] = { "s9xapp.c", "s9xapply.c", "s9xfile.c", "s9xjoy.c", "s9xrem.c", "s9xrun.c" };
    static const char *const calls[] = { "s9x_name(e, \"", "still_to_do(e, \"" };
    char path[400], line[200];
    unsigned i, j, n = 0, bare = 0;
    unsigned char is, cause;
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        char *text, *p;
        sprintf(path, "%s/src/vxd/installer", repo);
        text = load(path, files[i]);
        CHECK(text != 0, "lines: the source is read");
        if (!text) continue;
        for (j = 0; j < 2; j++)
            for (p = text; (p = strstr(p, calls[j])) != 0; ) {
                size_t k = 0;
                p += strlen(calls[j]);
                while (p[k] && p[k] != '"' && k + 1 < sizeof(line)) { line[k] = p[k]; k++; }
                line[k] = 0;
                n++;
                if (!s9x_view_line(line, &is, &cause)) {
                    fprintf(stderr, "  no code: %s\n", line);
                    bare++;
                }
            }
        free(text);
    }
    CHECK(n > 60, "lines: they were found");
    CHECK(!bare, "lines: each line of the report has a code");
}

static void t_arp_update(void)
{
    static const char *const old[] = { "RDC WinHID", "RDC WinHID 0.0.1.0" };
    unsigned i;
    int rc;

    for (i = 0; i < sizeof(old) / sizeof(old[0]); i++) {
        base(0);
        run();
        restart_windows();
        fake_reg_str(&fk, S9X_UNINSTALL_KEY, "DisplayName", old[i]);
        reset_opt();
        opt.upgrade = i & 1;
        run();
        CHECK(reg_is(S9X_UNINSTALL_KEY, "DisplayName", "RDC WinHID " RDCH_PRODUCT_VERSION) &&
              reg_is(S9X_UNINSTALL_KEY, "UninstallString", INST "\\SETUP.EXE /uninstall"),
              "update: the Add/Remove entry carries the new version");
        CHECK(arp_entries() == 1, "update: no second Add/Remove entry");
        restart_windows();
        remove_all();
        rc = run();
        CHECK(rc == 3 && !arp_entries(), "update: the removal takes the entry");
    }
}

static void rename_file(const char *from, const char *to)
{
    struct ffile *x = fake_find(&fk, from);
    if (x) strcpy(x->path, to);
}

/* Item: RDCHPS.SET and RDCHSMB.INI are read as published generations: a
   save stopped after the old set moved aside, or before the new one took
   its name, still gives the set, and removal leaves no generation. */
static void t_sets_interrupted(void)
{
    /* An unbound SMBus original comes back byte for byte. One bound by an
       INF is installed again from it, so its class key and names are the
       device installer's: there the sets must bring back what they do
       with no save interrupted (stage 0). */
    char *before, *after, *whole = 0, drv[64], cls[300];
    int rc, stage, bound, same;

    for (stage = 0; stage < 6; stage++) {
        bound = stage >= 3;
        base(0);
        fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
        if (bound) {
            fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
            fake_reg_str(&fk, "Enum\\" SMB, "Driver", "System\\0004");
            fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "SMBVEND.INF");
            fake_reg_str(&fk, CLASS "System\\0004", "InfSection", "SMBUS_DRV");
        }
        restart_windows(); /* the snapshots compare after a start */
        before = fake_snapshot(&fk);
        run();
        restart_windows();
        reset_opt();
        opt.verify = 1;
        run();
        if (stage % 3 == 1) {
            /* Old set renamed aside, the new one not written yet. */
            rename_file(INST "\\RDCHPS.SET", INST "\\RDCHPS.OLD");
            rename_file(INST "\\RDCHSMB.INI", INST "\\RDCHSMB.OLD");
        } else if (stage % 3 == 2) {
            /* The new set whole, not renamed yet, a torn one in place. */
            rename_file(INST "\\RDCHPS.SET", INST "\\RDCHPS.NEW");
            rename_file(INST "\\RDCHSMB.INI", INST "\\RDCHSMB.NEW");
            fake_text(&fk, INST "\\RDCHPS.SET", "RDCHPS-SET 1\r\nPAIR BIOS");
        }
        reset_opt();
        rc = run();
        CHECK(rc == 0 || rc == 3, "interrupted set save: Setup again over it");
        remove_all();
        rc = run();
        restart_windows();
        after = fake_snapshot(&fk);
        if (stage == 3) {
            sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv)) ? drv : "-");
            CHECK(rc == 3 && reg_is(cls, "DevLoader", "SMBVEND.VXD") && reg_is(cls, "InfPath", "SMBVEND.INF") &&
                  reg_is(cls, "InfSection", "SMBUS_DRV"), "set save: the bound original is installed again");
            whole = _strdup(after);
        }
        same = !strcmp(bound ? whole : before, after);
        CHECK(rc == 3 && same, bound ? "interrupted set save: a bound original comes back as after a whole one"
                                     : "interrupted set save: the removal restores the originals");
        if (!same) show_diff(bound ? whole : before, after);
        CHECK(!there(INST "\\RDCHPS.NEW") && !there(INST "\\RDCHPS.OLD") && !there(INST "\\RDCHSMB.NEW") &&
              !there(INST "\\RDCHSMB.OLD"), "interrupted set save: no generation left");
        free(before);
        free(after);
    }
    free(whole);
}

/* A legacy RDCHPS.* file the planner adds Driver to keeps its REGEDIT4
   form (no trailer, no .NEW or .OLD, which are RDCHPS.SET's), and a stop
   at any change of that rewrite leaves it readable. */
static void legacy_reg_no_driver(void)
{
    fake_text(&fk, SYS "\\RDCHPS.REG",
              "REGEDIT4\r\n\r\n[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000]\r\n"
              "\"DevLoader\"=\"*vmouse\"\r\n\"DriverDesc\"=\"Legacy PS/2 Mouse\"\r\n\"InfPath\"=\"MSMOUSE.INF\"\r\n"
              "\"InfSection\"=\"PS2_Inst\"\r\n\r\n[HKEY_LOCAL_MACHINE\\Enum\\BIOS\\*PNP0F13\\00]\r\n"
              "\"DeviceDesc\"=\"Standard PS/2 Port Mouse\"\r\n\"Mfg\"=\"(Standard mouse types)\"\r\n");
}

static void t_legacy_rewrite(void)
{
    unsigned long k;
    int rc, bad = 0, tried = 0;

    base(0);
    legacy_reg_no_driver();
    rc = run();
    CHECK(rc == 3 && file_has(SYS "\\RDCHPS.REG", "\"Driver\"=\"Mouse\\\\0000\"") &&
          !file_has(SYS "\\RDCHPS.REG", "[End]") && !there(SYS "\\RDCHPS.~RE") && !there(SYS "\\RDCHPS.NEW") &&
          !there(SYS "\\RDCHPS.OLD"), "legacy rewrite: Driver added, REGEDIT4 form kept, nothing beside it");
    if (rc != 3) fprintf(stderr, "%s\n", out);
    for (k = 1; k < 4000; k++) {
        int crashed;
        const char *why = 0;
        base(0);
            legacy_reg_no_driver();
        strcpy(fk.tear_dir, SYS "\\");
        fk.crash_after = k;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        fk.tear_dir[0] = 0;
        restart_windows();
        if (!crashed) break;
        tried++;
        reset_opt();
        rc = run();
        restart_windows();
        if (!ended(rc)) why = "Setup again did not complete";
        if (!why) {
            remove_all();
            rc = run();
            restart_windows();
            if (!ended(rc) || !reg_is(CLASS "Mouse\\0000", "DriverDesc", "Legacy PS/2 Mouse") ||
                !reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"))
                why = "the legacy original was not restored";
            else if (there(SYS "\\RDCHPS.REG") || there(SYS "\\RDCHPS.~RE"))
                why = "the legacy snapshot stayed";
        }
        if (why && bad++ < 5) fprintf(stderr, "  legacy rewrite stopped at change %lu: %s\n", k, why);
    }
    CHECK(tried > 10 && !bad, "legacy rewrite stopped anywhere: Setup again and the removal restore its original");
}

/* Item: the planner's own VxD-only plan (a foreign mouse driver, no
   /vxdonly) places no settings program and no Start menu item (record
   0011 section 6.1 step 11). */
static void t_planner_vxd_only_no_app(void)
{
    int rc;
    base(0);
    kit_app();
    synaptics_id();
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    rc = run();
    CHECK(rc == 3 && !there(INST "\\RDCHCF32.EXE") && !there(LINK_SETTINGS) && !there(LINK_PAD) &&
          !strstr(out, "settings program") && !strstr(out, "Start menu") && file_has(REC, "Plan=vxdonly"),
          "planner's VxD-only plan: no settings program, no Start menu item");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !there(LINK_SETTINGS) && !there(LINK_PAD), "planner's VxD-only plan: /verify adds none either");

    /* Over a full install the settings program is there, so only the plan
       keeps the item of a pad found since out of the Start menu. */
    base(0);
    kit_app();
    rc = run();
    CHECK(rc == 3 && there(LINK_SETTINGS) && !there(LINK_PAD), "planner's VxD-only plan: a full install first");
    restart_windows();
    synaptics_id();
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    reset_opt();
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Plan=vxdonly") && there(INST "\\RDCHCF32.EXE") && there(LINK_SETTINGS) &&
          !there(LINK_PAD), "planner's VxD-only plan over an install: no settings program, no Start menu item added");
}

/* Item: a record /verify cannot write gives result 2 (record 0033
   section 7), on the done path and on the rename-still-to-run path. */
static void t_verify_record_write_fails(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    strcpy(fk.fail_write, INST "\\RDCH9X.NEW");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && strstr(out, "Could not write: " REC), "verify: a record it cannot write gives 2");
    fk.fail_write[0] = 0;

    base(0);
    run();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1");
    kit_sums();
    restart_windows();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    reset_opt();
    run();
    strcpy(fk.fail_write, INST "\\RDCH9X.NEW");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && strstr(out, "Could not write: " REC), "verify with a rename to run: a record it cannot write gives 2");
    fk.fail_write[0] = 0;
}

/* ---- live files replaced as a set (record 0033 section 6.2) ---- */

/* The next version of the three files that talk to each other. */
static void upgrade_kit(void)
{
    kit_file("RDCHID.VXD", "RDCHID VxD 1.1, longer than 1.0");
    ne_file(KIT "\\RDCMOU.DRV", "RDC WinHID mouse driver 1.1.0.0", "c");
    ne_file(KIT "\\RDCWHL.EXE", "RDC WinHID wheel helper 1.1.0.0", "d");
    kit_sums();
}

/* 1 or 2 for a whole file of the first or the next kit, 0 for neither. */
static int whose_version(const char *path)
{
    struct ffile *x = fake_find(&fk, path);
    if (!x) return 0;
    if (x->len == 0x140) {
        if (!memcmp(x->data + 0x99, "1.0.0.0", 7) && (x->data[0x100] == 'a' || x->data[0x100] == 'b')) return 1;
        if (!memcmp(x->data + 0x99, "1.1.0.0", 7) && (x->data[0x100] == 'c' || x->data[0x100] == 'd')) return 2;
        return 0;
    }
    return file_is(path, "RDCHID VxD 1.0") ? 1 : file_is(path, "RDCHID VxD 1.1, longer than 1.0") ? 2 : 0;
}

/* What an upgrade may leave at a start: one version of all three files
   and whole INI files. */
static const char *set_broken(void)
{
    int v = whose_version(SYS "\\RDCHID.VXD");
    if (!v) return "RDCHID.VXD is not whole";
    if (whose_version(SYS "\\RDCMOU.DRV") != v) return "RDCMOU.DRV is not RDCHID.VXD's version";
    if (whose_version(SYS "\\RDCWHL.EXE") != v) return "RDCWHL.EXE is not RDCHID.VXD's version";
    return start_broken();
}

/* Deleted files that are back, empty, block nothing: the bus driver after
   its removal, and WININIT.INI beside the whole copy of a longer one. */
static void t_empty_files(void)
{
    int rc, plain = -1, back;

    base(0);
    run();
    restart_windows();
    fake_text(&fk, SYS "\\RDCMOU.DRV", "");
    remove_all();
    rc = run();
    CHECK(ended(rc) && !there(SYS "\\RDCMOU.DRV") && !strstr(out, "Kept (changed"), "an empty driver file: the removal takes it away");

    /* The record comes back whole with 1 and empty with 2. */
    for (back = 0; back < 3; back++) {
        i2c_done();
        remove_all();
        fake_undead = back;
        rc = run();
        fake_cut(&fk);
        fake_undead = 0;
        CHECK(ended(rc) && there(SYS "\\PLAT.VXD") == !!back, "an empty bus driver after the removal: the state is made");
        start_again();
        reset_opt();
        add_kinds(RK_BIT(RK_K_TOUCHPAD));
        rc = run();
        if (!back) plain = rc;
        CHECK(rc == plain && file_is(SYS "\\PLAT.VXD", "PLAT client-free") &&
              file_is(WIN "\\INF\\OTHER\\PLATDEV.INF", platdev_free) && !strstr(out, "Kept (not Setup's): " SYS),
              "an empty bus driver: Setup installs it again as without one");
        if (rc != plain || !file_is(SYS "\\PLAT.VXD", "PLAT client-free") || strstr(out, "Kept (not Setup's): " SYS))
            fprintf(stderr, "  back %d, result %d, without %d: %s\n", back, rc, plain, out);
    }

    base(0);
    fake_text(&fk, "C:\\APP.NEW", "new");
    fake_text(&fk, WIN "\\WININIT.INI", "");
    fake_text(&fk, WIN "\\WININIT.~RD", "[rename]\r\nC:\\APP.DLL=C:\\APP.NEW\r\n");
    CHECK(s9x_wininit_add(&sys, WIN, "NUL", "C:\\X") == S9X_OK && !there(WIN "\\WININIT.~RD") &&
          file_has(WIN "\\WININIT.INI", "C:\\APP.DLL=C:\\APP.NEW") && file_has(WIN "\\WININIT.INI", "NUL=C:\\X"),
          "an empty WININIT.INI: the other program's lines come from the whole copy");
}

/* A stop at every change of a job, after which Windows starts from its
   backup of the time before Setup: the registry, SYSTEM.INI and WIN.INI,
   and not Setup's files or its record. The remover ends, and so does an
   install. job 0 installs, 1 upgrades, 2 removes, 3 removes with a backup of
   the time Setup's driver was installed: that one can name a driver file
   that is gone, so there only the rerun is judged. */
static void t_registry_restored(void)
{
    int job, again;
    unsigned long k;

    for (job = 0; job < 4; job++)
        for (again = 0; again < 2; again++) {
            int tried = 0, bad = 0, nameless = 0;
            for (k = 1; k < 4000; k++) {
                struct fkey backup;
                struct ffile *x;
                char *sysini, *winini;
                const char *why;
                int crashed, rc;

                base(0);
                if (job == 3) {
                    run();
                    restart_windows();
                }
                fake_backup(&fk, &backup);
                x = fake_find(&fk, WIN "\\SYSTEM.INI");
                sysini = calloc(1, x->len + 1);
                memcpy(sysini, x->data, x->len);
                x = fake_find(&fk, WIN "\\WIN.INI");
                winini = calloc(1, x->len + 1);
                memcpy(winini, x->data, x->len);
                if (job == 1 || job == 2) {
                    run();
                    restart_windows();
                }
                if (job == 1) upgrade_kit();
                reset_opt();
                if (job >= 2) remove_all();
                strcpy(fk.tear_dir, "C:\\");
                fk.crash_after = k;
                fk.changes = 0;
                run();
                crashed = fk.crashed;
                fake_power_on(&fk);
                fk.tear_dir[0] = 0;
                fake_restore(&fk, &backup);
                fake_text(&fk, WIN "\\SYSTEM.INI", sysini);
                fake_text(&fk, WIN "\\WIN.INI", winini);
                free(sysini);
                free(winini);
                start_again();
                if (!crashed) break;
                tried++;
                why = start_broken();
                if (why && job == 3) {
                    nameless++;
                    why = 0;
                }
                if (!why && again) {
                    reset_opt();
                    rc = run();
                    start_again();
                    why = !ended(rc) ? "the install did not complete"
                          : !reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") ? "the install left no driver" : start_broken();
                }
                if (!why && rec_readable() && rec_present()) {
                    remove_all();
#ifdef CHOSEN
                    /* The registry does not know the folder any more: the
                       copy of Setup in it does. */
                    strcpy(env.kitdir, INST);
#endif
                    rc = run();
                    strcpy(env.kitdir, KIT);
                    start_again();
                    why = ended(rc) ? removal_left() : "the removal did not complete";
                }
                if (why && bad++ < 3)
                    fprintf(stderr, "  job %d stopped at change %lu, registry restored, %s: %s\n%s\n", job, k,
                            again ? "install" : "removal", why, out);
            }
            CHECK(tried > 30, "registry restored: stopped at every change");
            CHECK(!bad, "registry restored after a stop: the removal and the install end");
            if (nameless && !again)
                printf("  registry of the installed time restored: %d of %d stops name a file that is gone\n", nameless, tried);
            if (bad) fprintf(stderr, "  job %d: %d of %d stops failed\n", job, bad, tried);
        }
}

/* WININIT.INI deleted, and back after a power cut. */
static void t_wininit_gone(void)
{
    static const char *const dst[] = { SYS "\\RDCHID.VXD" }, *const src[] = { SYS "\\RDCHID.~VX" };
    base(0);
    fake_delete(&fk, WIN "\\WININIT.INI");
    fake_undead = 1;
    CHECK(s9x_wininit_edit(&sys, WIN, 0, 0, 0, dst, src, 1) == S9X_OK &&
          s9x_wininit_edit(&sys, WIN, dst, src, 1, 0, 0, 0) == S9X_OK && !there(WIN "\\WININIT.INI"),
          "WININIT.INI: the last line goes, and the file");
    fake_cut(&fk);
    CHECK(there(WIN "\\WININIT.INI") && !file_has(WIN "\\WININIT.INI", "RDCHID"),
          "WININIT.INI: back after a power cut it renames nothing");
    fake_undead = 0;
}

/* An install whose device install fails is rolled back over its INI edits
   and registry too. A stop at every change of that, the stopping write
   torn: Windows starts, and the remover finishes. */
static void t_rollback_interrupted(void)
{
    unsigned long k;
    int tried = 0, bad = 0;

    for (k = 1; k < 4000; k++) {
        const char *why;
        int crashed;
        base(0);
        fk.helper = H_FAIL_DEVICE;
        strcpy(fk.fail_device, PS2);
        strcpy(fk.tear_dir, "C:\\");
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        fk.tear_dir[0] = 0;
        fk.helper = H_NORMAL;
        start_again();
        if (!crashed) break;
        tried++;
        why = start_broken();
        if (!why && rec_readable()) {
            remove_all();
            why = ended(run()) ? 0 : "the removal did not complete";
            start_again();
            if (!why) why = removal_left();
        }
        if (why && bad++ < 6) fprintf(stderr, "  rollback stopped at change %lu: %s\n", k, why);
    }
    CHECK(tried > 60, "rollback: stopped at every change");
    CHECK(!bad, "rollback stopped anywhere: Windows starts whole and the remover finishes");
}

/* A stop at every change of an upgrade, the stopping write torn wherever
   it goes: Windows starts with one whole set, and Setup again finishes
   the upgrade, or the remover brings the originals back. No file is left
   for the broken-file rule: the disk here keeps what was flushed. The last
   variant's upgrade fails at RDCMOU.DRV, so its stops reach into the
   rollback. */
static void t_upgrade_interrupted(void)
{
    unsigned long k;
    int variant, tried = 0, bad = 0, first = 0, next = 0;

    base(0);
    CHECK(whose_version(SYS "\\RDCHID.VXD") == 0, "upgrade: nothing installed reads as no version");
    for (variant = 0; variant < 3; variant++) {
        for (k = 1; k < 4000; k++) {
            const char *why;
            int crashed, rc;
            base(0);
            run();
            restart_windows();
            upgrade_kit();
            reset_opt();
            if (variant == 2) strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
            strcpy(fk.tear_dir, "C:\\");
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            fk.tear_dir[0] = 0;
            fk.fail_copy[0] = 0;
            start_again();
            if (!crashed) break;
            tried++;
            why = set_broken();
            if (!why && whose_version(SYS "\\RDCHID.VXD") == 1) first++;
            else if (!why) next++;
            if (!why && variant != 1) {
                reset_opt();
                rc = run();
                start_again();
                if (!ended(rc)) why = "Setup again did not complete";
                else if (strstr(out, "Not finished by a stopped")) why = "a file was left broken";
                else if ((why = set_broken()) == 0 && whose_version(SYS "\\RDCHID.VXD") != 2)
                    why = "Setup again left the old set";
            }
            if (!why) {
                remove_all();
                rc = run();
                start_again();
                why = !ended(rc) ? "the removal did not complete"
                      : strstr(out, "Not finished by a stopped") ? "a file was left broken" : removal_left();
            }
            if (why && bad < 2) fprintf(stderr, "%s", out);
            if (why && bad++ < 6)
                fprintf(stderr, "  upgrade stopped at change %lu, %s: %s\n", k,
                        variant == 1 ? "remover" : variant ? "failing, Setup again" : "Setup again", why);
        }
    }
    CHECK(tried > 60 && first > 0 && next > 0, "upgrade: stopped at every change, before and after the switch");
    CHECK(!bad, "upgrade stopped anywhere: one whole driver set at the start, then finished or removed");
    if (bad) fprintf(stderr, "  %d of %d stops failed\n", bad, tried);
}

/* WININIT.INI is replaced whole: a stop keeps the other program's line
   and gives the new line or not, never part of either. */
static void wininit_stops(const char *pad)
{
    char old[1200];
    static const char lines[] = "[rename]\r\nC:\\APP.DLL=C:\\APP.NEW\r\nNUL=C:\\OLD.TMP\r\n";
    unsigned long k, off;
    char d[S9X_PATH], s[S9X_PATH];
    int bad = 0, with = 0, without = 0;

    sprintf(old, "%s%s", pad, lines);
    for (k = 1; k < 40; k++) {
        int app = 0, ours = 0, rc, crashed;
        base(0);
        fake_text(&fk, WIN "\\WININIT.INI", old);
        fake_text(&fk, "C:\\APP.NEW", "new");
        fake_text(&fk, "C:\\B", "b");
        strcpy(fk.tear_dir, "C:\\");
        fk.crash_after = k;
        fk.changes = 0;
        s9x_wininit_add(&sys, WIN, "C:\\A", "C:\\B");
        crashed = fk.crashed;
        fake_power_on(&fk);
        for (off = 0; (rc = s9x_wininit_next(&sys, WIN, &off, d, s, sizeof(d))) == 1;) {
            if (!strcmp(d, "C:\\APP.DLL") && !strcmp(s, "C:\\APP.NEW")) app++;
            else if (!strcmp(d, "C:\\A") && !strcmp(s, "C:\\B")) ours++;
            else if (strcmp(d, "NUL")) bad++;
        }
        if (rc || app != 1 || ours > 1) bad++;
        if (ours) with++;
        else without++;
        if (s9x_wininit_drop(&sys, WIN, "C:\\A", "C:\\B") != S9X_OK ||
            !file_has(WIN "\\WININIT.INI", "C:\\APP.DLL=C:\\APP.NEW\r\n") ||
            file_has(WIN "\\WININIT.INI", "C:\\A="))
            bad++;
        /* A copy left beside the whole file goes with the next save. */
        if (s9x_wininit_add(&sys, WIN, "NUL", "C:\\X") != S9X_OK || there(WIN "\\WININIT.~RD") ||
            there(WIN "\\WININIT.~R1"))
            bad++;
        if (!crashed) break;
    }
    CHECK(k > 2 && with && without && !bad, "WININIT.INI: a stop during a save keeps every other line");

    /* Windows ran the file since: only a rename with its staged file. */
    base(0);
    fake_delete(&fk, WIN "\\WININIT.INI");
    fake_text(&fk, WIN "\\WININIT.~RD", old);
    off = 0;
    CHECK(s9x_wininit_next(&sys, WIN, &off, d, s, sizeof(d)) == 0, "WININIT.INI: old work is not queued again");
}

/* Within one sector, and longer than one. */
static void t_wininit_interrupted(void)
{
    char pad[800];
    wininit_stops("");
    sprintf(pad, "[Other]\r\n%0700d\r\n", 0);
    wininit_stops(pad);
}

/* Only the whole copy of a stopped save is there: the next save writes
   it out though it changes nothing itself, without Setup's own lines. */
static void t_wininit_whole_copy(void)
{
    int rc;
    base(0);
    fake_delete(&fk, WIN "\\WININIT.INI");
    fake_text(&fk, "C:\\APP.NEW", "new");
    fake_text(&fk, SYS "\\RDCMOU.~DR", "staged");
    fake_text(&fk, WIN "\\WININIT.~RD", "[rename]\r\nC:\\APP.DLL=C:\\APP.NEW\r\n" SYS "\\RDCMOU.DRV="
              SYS "\\RDCMOU.~DR\r\n");
    rc = s9x_wininit_drop(&sys, WIN, "C:\\A", "C:\\B");
    CHECK(rc == S9X_OK && file_has(WIN "\\WININIT.INI", "C:\\APP.DLL=C:\\APP.NEW\r\n"),
          "WININIT.INI: the whole copy of a stopped save written out by the next one");
    CHECK(there(WIN "\\WININIT.INI") && !file_has(WIN "\\WININIT.INI", "RDCMOU"),
          "WININIT.INI: Setup's own lines in that copy not taken up");
}

/* With Setup's lines standing for files partly replaced, a save of
   WININIT.INI never leaves the disk without them. */
static void t_wininit_never_missing(void)
{
    unsigned long k;
    int bad = 0, stops = 0;
    for (k = 1; k < 40; k++) {
        const char *dst = SYS "\\RDCMOU.DRV", *src = SYS "\\RDCMOU.~DR";
        int crashed;
        base(0);
        s9x_wininit_add(&sys, WIN, dst, src);
        strcpy(fk.tear_dir, "C:\\");
        fk.crash_after = k;
        fk.changes = 0;
        s9x_wininit_add(&sys, WIN, "NUL", "C:\\LONGER\\NAME.TMP");
        s9x_wininit_drop(&sys, WIN, "NUL", "C:\\OLD.TMP");
        crashed = fk.crashed;
        fake_power_on(&fk);
        if (!file_has(WIN "\\WININIT.INI", SYS "\\RDCMOU.DRV=" SYS "\\RDCMOU.~DR\r\n")) bad++;
        if (!crashed) break;
        stops++;
    }
    CHECK(stops > 2 && !bad, "WININIT.INI: Setup's queued lines stand through every other save");
    /* The room blank lines make is used again: many saves do not grow it. */
    base(0);
    for (k = 0; k < 40; k++) {
        if (s9x_wininit_add(&sys, WIN, "C:\\WINDOWS\\SYSTEM\\RDCMOU.DRV", "C:\\WINDOWS\\SYSTEM\\RDCMOU.~DR") != S9X_OK ||
            s9x_wininit_drop(&sys, WIN, "C:\\WINDOWS\\SYSTEM\\RDCMOU.DRV", "C:\\WINDOWS\\SYSTEM\\RDCMOU.~DR") != S9X_OK)
            bad++;
    }
    CHECK(!bad && fake_find(&fk, WIN "\\WININIT.INI")->len < 150, "WININIT.INI: saves do not grow it");
}

/* A removal whose deletions wait for the restart: an install before it
   would lose its files then, so it is refused. */
static void t_reinstall_before_restart(void)
{
    char *before, *after;
    int rc;
    base(0);
    run();
    restart_windows();
    fake_find(&fk, SYS "\\RDCHID.VXD")->inuse = 1;
    remove_all();
    CHECK(run() == 3 && file_has(WIN "\\WININIT.INI", "NUL=" SYS "\\RDCHID.VXD"), "reinstall: a deletion waits");
    before = fake_snapshot(&fk);
    reset_opt();
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && strstr(out, "Restart Windows, then run Setup again") && !strcmp(before, after),
          "reinstall before the restart: refused, nothing changed");
    free(before);
    free(after);
    fake_power_on(&fk);
    restart_windows();
    reset_opt();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && there(SYS "\\RDCHID.VXD"), "reinstall after the restart: the driver stays");

    /* Another program's queued SYSTEM.INI. */
    base(0);
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\n" WIN "\\SYSTEM.INI=" WIN "\\SYSTEM.NEW\r\n");
    fake_text(&fk, WIN "\\SYSTEM.NEW", "[boot]\r\n");
    CHECK(run() == 1 && strstr(out, "Restart Windows"), "SYSTEM.INI still to be replaced: refused");
}

/* A run that ended (no restart) while it wrote a live file: the file is
   finished at the next start, and no run plans over it before that. */
static void t_torn_before_restart(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    reset_opt();
    opt.verify = 1;
    run();
    upgrade_kit();
    reset_opt();
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    rc = run();
    fk.fail_copy[0] = 0;
    CHECK(rc == 2 && !set_broken() && whose_version(SYS "\\RDCHID.VXD") == 1 &&
          !file_has(WIN "\\WININIT.INI", "RDCMOU.DRV"), "a replacement that fails: the old set back, nothing queued");

    fake_text(&fk, SYS "\\RDCMOU.DRV", "half");
    ne_file(SYS "\\RDCMOU.~DR", "RDC WinHID mouse driver 1.0.0.0", "a");
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\n" SYS "\\RDCMOU.DRV=" SYS "\\RDCMOU.~DR\r\n");
    reset_opt();
    CHECK(run() == 1 && file_is(SYS "\\RDCMOU.DRV", "half"), "a file partly written: refused until the restart");
    restart_windows();
    CHECK(!set_broken(), "a file partly written: whole after the restart");
}

/* A file another install makes in INF\\OTHER while a job runs is not
   Setup's, on a failed job and on one that worked. */
static void t_other_inf_meanwhile(void)
{
    base(0);
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    fk.fail_after_write = 1;
    strcpy(fk.other_inf, WIN "\\INF\\OTHER\\VENDOR.INF");
    CHECK(run() == 2 && there(WIN "\\INF\\OTHER\\VENDOR.INF") && !there(WIN "\\INF\\OTHER\\RDCMOU.INF"),
          "another install's INF: left by a rollback");
    fk.fail_after_write = 0;
    fk.helper = H_NORMAL;
    base(0);
    strcpy(fk.other_inf, WIN "\\INF\\OTHER\\VENDOR.INF");
    run();
    CHECK(!file_has(REC, "VENDOR.INF") && file_has(REC, "OTHER\\RDCMOU.INF"), "another install's INF: not claimed");
    fk.other_inf[0] = 0;
    remove_all();
    run();
    CHECK(there(WIN "\\INF\\OTHER\\VENDOR.INF"), "another install's INF: left by the removal");
}

/* A Have Disk row bound since through another vendor's INF that names the
   same loaders is that vendor's, and never adopted. */
static void t_manual_other_vendor(void)
{
    int rc;
    base(0);
    fk.helper = H_ABSENT;
    run();
    fk.helper = H_NORMAL;
    fake_text(&fk, WIN "\\INF\\OEM7.INF", "[Version]\r\nClass=Mouse\r\n; a vendor's own\r\n");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfPath", "OEM7.INF");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && file_has(REC, "Pending=manual") && !file_has(REC, "AppliedInf=OEM7.INF"),
          "Have Disk row on another vendor's INF: not adopted");
}

/* The USB device is unplugged as its remove job starts. */
static void t_handback_device_gone(void)
{
    int rc;
    usb_installed();
    fk.gone_at_job = 1;
    remove_all();
    rc = run();
    fk.gone_at_job = 0;
    CHECK(ended(rc) && !there(UDRV), "handback: a device gone before its job is settled");
}

/* The disk fails part way through a live file and again as rollback
   stages the old bytes: the staged new set still stands and the restart
   finishes it. */
static void t_rollback_stuck(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    upgrade_kit();
    reset_opt();
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    fk.fail_copy_torn = 1;
    strcpy(fk.fail_write, SYS "\\RDCMOU.~00");
    rc = run();
    fk.fail_copy[0] = fk.fail_write[0] = 0;
    CHECK(rc == 2 && file_is(SYS "\\RDCMOU.DRV", "half") && there(SYS "\\RDCMOU.~DR"),
          "rollback that fails: the staged set and its queue stay");
    fake_power_on(&fk);
    start_again();
    CHECK(!set_broken(), "rollback that fails: one whole set after the restart");
    if (set_broken()) fprintf(stderr, "  %s\n", set_broken());
    reset_opt();
    rc = run();
    start_again();
    CHECK(ended(rc) && !set_broken() && whose_version(SYS "\\RDCHID.VXD") == 2, "rollback that fails: Setup again finishes");

    /* The first install over someone's file: its saved copy is then the
       only one, and the removal brings it back. */
    base(0);
    fake_text(&fk, SYS "\\RDCMOU.DRV", "their driver");
    strcpy(fk.fail_copy, SYS "\\RDCMOU.DRV");
    fk.fail_copy_torn = 1;
    strcpy(fk.fail_write, SYS "\\RDCMOU.~00");
    rc = run();
    fk.fail_copy[0] = fk.fail_write[0] = 0;
    fk.fail_copy_torn = 0;
    CHECK(rc == 2 && file_is(INST "\\SAVE\\0_RDCMOU.DRV", "their driver") &&
          strstr(out, "could not be put back stays in: " INST "\\SAVE\\0_RDCMOU.DRV"),
          "rollback that fails: the saved original stays, and is named");
    fake_power_on(&fk);
    start_again();
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && file_is(SYS "\\RDCMOU.DRV", "their driver"), "rollback that fails: the removal brings the original back");
}

/* Other programs queued more than Setup can work beside. */
static void t_long_queue_refused(void)
{
    char text[700];
    int i;
    base(0);
    strcpy(text, "[rename]\r\n");
    for (i = 0; i < 8; i++) sprintf(text + strlen(text), "C:\\APP\\FILE%d.DLL=C:\\APP\\FILE%d.NEW\r\n", i, i);
    fake_text(&fk, WIN "\\WININIT.INI", text);
    CHECK(run() == 1 && file_is(WIN "\\WININIT.INI", text), "a long queue: refused until the restart");
    restart_windows();
    reset_opt();
    CHECK(run() == 3, "a long queue: installed after the restart");
}

/* The node is given another device's class key while the job runs: the
   key was there before, so a rollback leaves it. */
static void t_class_key_given(void)
{
    base(0);
    fake_reg_str(&fk, CLASS "Mouse\\0005", "DevLoader", "*vmouse");
    fake_reg_str(&fk, CLASS "Mouse\\0005", "DriverDesc", "Another mouse");
    strcpy(fk.on_job_key, ENUM_PS2);
    strcpy(fk.on_job_name, "Driver");
    strcpy(fk.on_job_value, "Mouse\\0005");
    fk.on_job_skip = 2;
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    fk.fail_after_write = 1;
    CHECK(run() == 2 && !fk.on_job_key[0] && fake_key_exists(&fk, 0, CLASS "Mouse\\0005"),
          "a class key given during a job: not deleted by the rollback");
    fk.fail_after_write = 0;
    fk.helper = H_NORMAL;
}

/* Another controller names the SMBus node's class key as the removal
   begins: the key stays whole for it. */
static void t_smbus_shared_at_removal(void)
{
    char drv[64], cls[200];
    int rc, ok;
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    run();
    ok = fake_reg_get_str(&fk, "Enum\\" SMB, "Driver", drv, sizeof(drv));
    sprintf(cls, CLASS "%s", ok ? drv : "-");
    CHECK(ok && reg_is(cls, "DevLoader", "RDCHID.VXD"), "SMBus shared at removal: bound first");
    fake_device(&fk, "PCI\\OTHERSMB\\00", "PCI\\OTHERSMB", 1);
    strcpy(fk.on_job_key, "Enum\\PCI\\OTHERSMB\\00");
    strcpy(fk.on_job_name, "Driver");
    strcpy(fk.on_job_value, drv);
    remove_all();
    rc = run();
    CHECK(!fk.on_job_key[0] && rc == 4 && reg_is(cls, "DevLoader", "RDCHID.VXD") &&
          !reg_is("Enum\\" SMB, "Driver", drv), "SMBus shared at removal: the other node's key left whole");
    CHECK(there(SYS "\\RDCHID.VXD") && reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") && there(REC) &&
          strstr(out, "Still used by a device"), "SMBus shared at removal: its driver stays with it");
    fake_reg_delete_tree(&fk, 0, "Enum\\PCI\\OTHERSMB");
    start_again();
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(SYS "\\RDCHID.VXD") && !there(REC), "SMBus shared at removal: the rerun completes");
}

/* A vendor's driver put into the USB node's class key after the facts
   were read: the node is that vendor's now. */
static void t_binding_changed_late(void)
{
    int rc;
    usb_base();
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    strcpy(fk.on_job_key, CLASS "HIDClass\\0000");
    strcpy(fk.on_job_name, "NTMPDriver");
    strcpy(fk.on_job_value, "vendorhid.sys");
    rc = run();
    CHECK(!fk.on_job_key[0] && rc == 2 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "vendorhid.sys") &&
          strstr(out, "Changed since it was read: " UDEV), "a USB binding changed since the facts: left alone");
}

/* The same change after Setup has journalled the node, just before the
   job: the vendor's values stay, and nothing saved goes back over them. */
static void t_binding_changed_at_job(void)
{
    int rc;
    usb_base();
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    strcpy(fk.on_write, "Path=" UDEV);
    strcpy(fk.on_job_key, CLASS "HIDClass\\0000");
    strcpy(fk.on_job_name, "NTMPDriver");
    strcpy(fk.on_job_value, "vendorhid.sys");
    rc = run();
    CHECK(!fk.on_job_key[0] && rc == 2 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "vendorhid.sys"),
          "a USB binding changed as the job is about to start: not undone by the rollback");
}

/* The class key a job made becomes another program's before a later step
   fails: the rollback leaves it; unchanged it goes. */
static void t_class_key_taken_over(void)
{
    int i, rc;
    for (i = 0; i < 2; i++) {
        usb_base();
        fake_device(&fk, "Root\\*PNP0F99\\0000", "*PNP0F99", 1);
        fake_reg_str(&fk, "Enum\\Root\\*PNP0F99\\0000", "Driver", "Mouse\\0000");
        if (i) {
            /* The probe, the static section and the PS/2 job come first. */
            fk.on_job_skip = 3;
            strcpy(fk.on_job_key, CLASS "Mouse\\0001");
            strcpy(fk.on_job_name, "DriverDesc");
            strcpy(fk.on_job_value, "Another mouse");
        }
        fk.helper = H_FAIL_DEVICE;
        strcpy(fk.fail_device, UDEV);
        rc = run();
        fk.helper = H_NORMAL;
        CHECK(rc == 2 && !fk.on_job_key[0] && (i ? reg_is(CLASS "Mouse\\0001", "DriverDesc", "Another mouse")
                                                 : !fake_key_exists(&fk, 0, CLASS "Mouse\\0001")),
              i ? "a job's class key another program took over: kept by the rollback"
                : "a job's class key: undone by a later failure");
    }
}

/* A file in INF\OTHER replaced between the job's end and the record. */
static void t_claim_replaced(void)
{
    struct s9x_eng e;
    struct s9x_jobguard g;
    struct s9x_undo u;
    char path[] = WIN "\\INF\\OTHER\\RDCMOU.INF";
    base(0);
    memset(&e, 0, sizeof(e));
    memset(&g, 0, sizeof(g));
    memset(&u, 0, sizeof(u));
    e.sys = &sys;
    e.env = &env;
    u.path = path;
    fake_text(&fk, path, "the job's");
    s9x_hash_file(&sys, path, u.hex);
    g.file[0] = &u;
    g.files = 1;
    g.committed = 1;
    fake_text(&fk, path, "someone else's");
    CHECK(s9x_guard_claim(&e, &g, "pointing") && !e.rec.objs, "an INF replaced after the job: not claimed");
    fake_text(&fk, path, "the job's");
    CHECK(s9x_guard_claim(&e, &g, "pointing") && e.rec.objs && s9x_ieq(e.rec.objs->sha, u.hex),
          "an INF as the job left it: claimed with that hash");
    s9x_rec_free(&sys, &e.rec);
}

/* The original driver of a USB device is there but cannot be installed:
   the device keeps Setup's, and the next removal hands it back. */
static void t_handback_install_fails(void)
{
    int rc;
    usb_base();
    fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    run();
    restart_windows();
    CHECK(usb_ours(), "handback that fails: bound first");
    fake_text(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDUSB.SYS", "the original driver");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, UDEV);
    fk.fail_install_only = 1;
    fk.fail_after_write = 1;
    remove_all();
    rc = run();
    fk.fail_install_only = fk.fail_after_write = 0;
    CHECK(rc == 2 && usb_ours() && there(UDRV) && file_has(REC, "Path=" UDEV) &&
          strstr(out, "Could not hand back: " UDEV), "handback that fails: the device, its files and its row stay");
    fk.helper = H_NORMAL;
    start_again();
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys") && !there(UDRV) && !there(REC),
          "handback that fails: the next removal completes it");
}

/* The product the original driver came with was removed first and left its
   INF behind: the device goes to Windows, and Setup's files go. */
static void t_handback_prior_gone(void)
{
    int rc;
    usb_base();
    fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    run();
    restart_windows();
    CHECK(usb_ours(), "earlier driver gone: bound first");
    fake_delete(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDUSB.SYS");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, UDEV);
    fk.fail_install_only = 1;
    fk.fail_after_write = 1;
    remove_all();
    rc = run();
    fk.fail_install_only = fk.fail_after_write = 0;
    fk.helper = H_NORMAL;
    CHECK(strstr(out, "Its original driver is no longer installed: " UDEV) != 0 && !usb_ours(),
          "earlier driver gone: the device goes to Windows");
    start_again();
    CHECK(ended(rc) && !there(UDRV) && !there(REC), "earlier driver gone: and the removal ends");
    if (!ended(rc) || there(UDRV) || there(REC)) fprintf(stderr, "rc %d %s\n", rc, out);
    /* The node cannot be removed either: it stays on Setup's driver, and the
       next removal does it. */
    usb_base();
    fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    run();
    restart_windows();
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, UDEV);
    fk.fail_after_write = 1;
    remove_all();
    rc = run();
    fk.fail_after_write = 0;
    CHECK(rc == 2 && usb_ours() && there(UDRV) && file_has(REC, "Path=" UDEV), "earlier driver gone: a node that stays is still Setup's");
    fk.helper = H_NORMAL;
    start_again();
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !usb_ours() && !there(UDRV) && !there(REC), "earlier driver gone: the next removal ends it");
}

/* A move another program queued would take the driver away at the next
   start, after this run had put it there. */
static void t_queued_move_away(void)
{
    base(0);
    run();
    restart_windows();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nC:\\BACKUP.DRV=" SYS "\\RDCMOU.DRV\r\n");
    reset_opt();
    CHECK(run() == 1 && strstr(out, "Restart Windows, then run Setup again"), "a queued move of a driver file: refused");
}

/* What the user put in RDCHID\SAVE stays; Setup's saved originals go. */
static void t_save_folder(void)
{
    int rc;
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.0.0.1", "old");
    run();
    restart_windows();
    CHECK(there(INST "\\SAVE\\0_RDCMOU.DRV"), "saved originals: one saved");
    fake_text(&fk, INST "\\SAVE\\1_RDCNOTES.TXT", "the user's");
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(INST "\\SAVE\\0_RDCMOU.DRV"), "saved originals: gone with the removal");
    CHECK(file_is(INST "\\SAVE\\1_RDCNOTES.TXT", "the user's"), "saved originals: the user's file there stays");
    /* A saved copy whose bytes changed is no longer Setup's. */
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.0.0.1", "old");
    run();
    restart_windows();
    fake_text(&fk, SYS "\\RDCMOU.DRV", "a later driver");
    tamper_saved_original();
    remove_all();
    run();
    start_again();
    CHECK(file_is(INST "\\SAVE\\0_RDCMOU.DRV", "someone else's"), "saved originals: one changed since stays");
}

/* A removal stopped after the handback and after the INF went, before
   the record was written: the device has its own driver again. */
static void t_handback_not_recorded(void)
{
    int rc;
    usb_installed();
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    fake_delete(&fk, UINF);
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(REC) && !there(UDRV) &&
          reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys"), "a handback not recorded: the next removal completes");
}

/* The planner's own VxD-only plan brings no USB row. */
static void t_usb_without_client(void)
{
    int i, rc;
    for (i = 0; i < 2; i++) {
        usb_base();
        fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
        if (i) add_kinds(UKIND);
        rc = run();
        CHECK(rc == 3 && !usb_ours() && !there(UDRV) && there(SYS "\\RDCHID.VXD") &&
              strstr(out, "SYSTEM.INI names another mouse driver") && !strstr(out, "was skipped") == !i,
              i ? "USB asked for without the client: skipped, said so" : "USB found without the client: not installed");
    }
}

/* A package without the settings program brings no USB row either: the
   device found waits for the program it needs. */
static void t_usb_without_settings_program(void)
{
    int rc;
    usb_base();
    fake_delete(&fk, KITROOT "\\TOOLS\\RDCHCF32.EXE");
    kit_sums();
    rc = run();
    CHECK(rc == 4 && !usb_ours() && !there(UDRV) && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") && strstr(out, "Not installed now: ") &&
              strstr(out, "Settings and calibration program - Not available: A package file is missing or damaged."),
          "USB with a package that lacks the settings program: not installed");
}

/* A whole removal stopped at every change: Windows starts, and then the
   remover, or with its files gone Setup again and the remover, finish. */
static void t_removal_interrupted(void)
{
    unsigned long k;
    int tried = 0, bad = 0;
    for (k = 1; k < 4000; k++) {
        const char *why;
        int crashed, rc = 0, i;
        base(0);
        run();
        restart_windows();
        remove_all();
        strcpy(fk.tear_dir, "C:\\");
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        if (!crashed) break;
        tried++;
        start_again(); /* WININIT.INI runs before Windows reads the rest */
        why = start_broken();
        for (i = 0; !why && i < 3 && removal_left(); i++) {
            remove_all();
            if (!there(REC)) reset_opt();
            rc = run();
            if (!ended(rc)) why = "a rerun did not complete";
            start_again();
        }
        if (!why) why = removal_left();
        if (why) {
            if (!bad++) fprintf(stderr, "  removal stopped at %lu (rc %d): %s\n%s\n", k, rc, why, out);
        }
    }
    CHECK(tried > 30 && !bad, "removal stopped anywhere: Windows starts whole and a rerun finishes");
}

#ifndef S9X_FAMILY_95
/* An earlier release's: the PS/2 part put in while mouse=*vmd was there, which
   it saved. The removal ends with Windows' own line, wherever it is cut. */
static void t_mouse_line_cut(void)
{
    static const char good[] = "[boot]\r\nshell=Explorer.exe\r\nmouse.drv=mouse.drv\r\n"
                               "[boot.description]\r\nmouse.drv=Standard mouse\r\n"
                               "[386Enh]\r\n" GOOD_LINE "\r\ndevice=*vpd\r\n";
    unsigned long k;
    int tried = 0, bad = 0;
    for (k = 1; k < 4000; k++) {
        const char *why;
        int crashed, i;
        base(0);
        mouse_ini("mouse.drv", "*vmd");
        run();
        restart_windows();
        remove_all();
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        start_again();
        why = start_broken();
        if (!why && !file_has(WIN "\\SYSTEM.INI", GOOD_LINE "\r\n")) why = "the line at the start after the cut";
        for (i = 0; !why && i < 3 && (removal_left() || there(REC)); i++) {
            remove_all();
            if (!there(REC)) reset_opt();
            run();
            start_again();
        }
        if (!why) why = removal_left();
        if (!why && !file_is(WIN "\\SYSTEM.INI", good)) why = "SYSTEM.INI at the end";
        if (why && !bad++) fprintf(stderr, "  removal stopped at %lu: %s\n%s\n", k, why, out);
        if (!crashed) break;
        tried++;
    }
    CHECK(tried > 30 && !bad, "mouse line: a removal stopped anywhere ends with Windows' own line");
}
#endif

/* The power goes as Setup says it is done, before Windows wrote the
   registry by itself: Windows starts whole and nothing is left to do. */
static void t_cut_when_done(void)
{
    const char *why;
    int rc;
    fake_lazy = 1;
    usb_base();
    rc = run();
    fake_cut(&fk);
    why = start_broken();
    CHECK(rc == 3 && !why, "a cut after the install: Windows starts whole");
    if (why) fprintf(stderr, "  %s\n", why);
    start_again();
    CHECK(reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") && usb_ours() &&
          reg_is(S9X_RUN_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause"),
          "a cut after the install: every key is there");
    remove_all();
    rc = run();
    fake_cut(&fk);
    start_again();
    why = removal_left();
    CHECK(ended(rc) && !why, "a cut after the removal: the originals are back");
    if (why) fprintf(stderr, "  %s\n", why);
    fake_lazy = 0;
}

/* Windows 95 writes the registry through its disk cache: the cache is out
   before the first file change that follows, in the install and in the
   removal. A system that refuses is logged, and Setup goes on. */
static void t_disk_cache(void)
{
    int rc;
    fake_lazy = 1;
    base(0);
    fk.vcache = 1;
    rc = run();
    CHECK(rc == 3 && fk.disk_flushes && !fk.early, "install: the disk cache goes out before the files");
    restart_windows();
    remove_all();
    fk.early = fk.disk_flushes = 0;
    rc = run();
    CHECK(ended(rc) && fk.disk_flushes && !fk.early, "removal: the disk cache goes out before the files");
    fake_cut(&fk);
    start_again();
    CHECK(!removal_left(), "a cut after the removal: nothing is left");
    base(0);
    run();
    restart_windows();
    fk.fail_disk_flush = 1;
    remove_all();
    rc = run();
    CHECK(ended(rc) && !there(SYS "\\RDCHID.VXD") &&
          strstr(fake_log(&fk), "The disk cache could not be written to the disk"),
          "a refused disk cache write is logged and does not stop the removal");
    fk.fail_disk_flush = 0;
    fake_lazy = 0;
}

/* The registry cannot be written: no file it still names goes. */
static void t_flush_fails(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    fk.fail_flush = 1;
    remove_all();
    rc = run();
    fk.fail_flush = 0;
    CHECK(rc == 2 && there(SYS "\\RDCHID.VXD") && there(REC), "a registry that cannot be written: the removal fails with the driver there");
}

/* The saved originals, the record and the driver are gone while the
   registry still binds both controllers: Setup repairs that, and its
   remover then finishes. */
static void t_originals_lost(void)
{
    static const char *const gone[] = { INST "\\RDCHPS.SET", INST "\\RDCHSMB.INI", REC, SYS "\\RDCHID.VXD" };
    unsigned i, from;
    int rc;
    for (from = 0; from < 2; from++) {
        base(0);
        fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
        run();
        restart_windows();
        for (i = 0; i < 4 - 2 * from; i++) fake_delete(&fk, gone[i]);
        fake_reg_str(&fk, ENUM_PS2, "Class", "Mouse");
        if (!from) {
            reset_opt();
            rc = run();
            CHECK(ended(rc) && there(SYS "\\RDCHID.VXD") && strstr(out, "Its original settings are lost"),
                  "originals lost: Setup again completes and names them");
            start_again();
        }
        remove_all();
        rc = run();
        start_again();
        CHECK(ended(rc) && !there(REC) && !there(SYS "\\RDCHID.VXD") && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse") &&
              reg_is(ENUM_PS2, "DeviceDesc", "Standard PS/2 Port Mouse") && reg_is(ENUM_PS2, "Class", "Mouse") &&
              reg_is(ENUM_PS2, "Mfg", "(Standard mouse types)") && !start_broken(), from ? "originals lost: the remover completes" : "originals lost: the remover completes after the repair");
    }
}

/* Windows' own name for the device, as its MSMOUSE.INF on this machine gives
   it: Windows Me calls *PNP0F13 by another name than 95 and 98. */
static void t_originals_lost_name(void)
{
    static const char msmouse[] =
        "[Version]\r\nProvider=%V_MS%\r\n"
        "[Manufacturer]\r\n%StdMfg%=StdMfg\r\n"
        "[StdMfg]\r\n"
        "%*pnp0f03.DeviceDesc% = PS2,*PNP0F03\r\n"
        "%*pnp0f13.DeviceDesc% = StdPS2,*PNP0F13 ; a comment\r\n"
        "[Strings]\r\nStdMfg=\"(Standard mouse types)\"\r\nV_MS=\"Microsoft\"\r\n"
        "*pnp0f03.DeviceDesc=\"Microsoft PS/2 Port Mouse\"\r\n"
        "*PNP0F13.DeviceDesc = \"PS/2 Compatible Mouse Port\"\r\n";
    int rc;
    base(0);
    fake_text(&fk, WIN "\\INF\\MSMOUSE.INF", msmouse);
    fake_reg_str(&fk, ENUM_PS2, "HardwareID", "ACPI\\*PNP0F13,*PNP0F13");
    run();
    restart_windows();
    fake_delete(&fk, INST "\\RDCHPS.SET");
    fake_delete(&fk, INST "\\RDCHSMB.INI");
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && reg_is(ENUM_PS2, "DeviceDesc", "PS/2 Compatible Mouse Port") &&
          reg_is(CLASS "Mouse\\0000", "DriverDesc", "PS/2 Compatible Mouse Port"),
          "originals lost: the name Windows' own INF gives the device");
    CHECK(reg_is(CLASS "Mouse\\0000", "InfSection", "StdPS2") &&
          reg_is(CLASS "Mouse\\0000", "MatchingDeviceId", "*PNP0F13") &&
          reg_is(CLASS "Mouse\\0000", "ProviderName", "Microsoft"),
          "originals lost: the INF section, matched id and provider a driver update goes by");
}

/* WININIT.INI takes the running SETUP.EXE but no folder: a last command takes
   the folder, which does nothing to one with a file in it. */
static void t_folder_goes(void)
{
    int rc;

    base(0);
    run();
    restart_windows();
    CHECK(fake_find(&fk, INST "\\SETUP.EXE") != 0, "folder: installed");
    fake_find(&fk, INST "\\SETUP.EXE")->inuse = 1;
    remove_all();
    rc = run();
    CHECK(rc == 3 && reg_is(S9X_RUNONCE_KEY, S9X_RMDIR_VALUE, WIN "\\COMMAND.COM /c rd " INST),
          "folder: removed after the restart");
    CHECK(reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "folder: and no check");

    base(0);
    run();
    restart_windows();
    remove_all();
    rc = run();
    CHECK(rc == 3 && reg_absent(S9X_RUNONCE_KEY, S9X_RMDIR_VALUE), "folder: emptied at once, no command");
}

/* A power cut can leave the staging copy of one of Setup's files without its
   bytes: the removal takes those, and no other file. */
static void t_empty_stages(void)
{
    int rc;
    base(0);
    run();
    restart_windows();
    fake_text(&fk, SYS "\\RDCHID.~VX", "");
    fake_text(&fk, SYS "\\RDCWHL.~EX", "");
    fake_text(&fk, SYS "\\RDCMOU.~00", "");
    fake_text(&fk, SYS "\\RDCMOU.~DR", "somebody's bytes");
    fake_text(&fk, SYS "\\OTHER.~VX", "");
    remove_all();
    rc = run();
    start_again();
    CHECK(rc == 3 && !there(SYS "\\RDCHID.~VX") && !there(SYS "\\RDCWHL.~EX") && !there(SYS "\\RDCMOU.~00"),
          "empty staging copies: gone with the removal");
    CHECK(there(SYS "\\RDCMOU.~DR") && there(SYS "\\OTHER.~VX"), "empty staging copies: nothing else goes");
}

/* The SMBus controller is no longer in the machine at removal. */
static void t_smbus_absent_at_removal(void)
{
    int rc;
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    fake_reg_str(&fk, "Enum\\" SMB, "Driver", "System\\0004");
    fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "SMBVEND.INF");
    fake_reg_str(&fk, CLASS "System\\0004", "InfSection", "SMBUS_DRV");
    run();
    restart_windows();
    CHECK(reg_is(CLASS "System\\0004", "DevLoader", "RDCHID.VXD") && file_has(INST "\\RDCHSMB.INI", "State=bound"),
          "SMBus absent at removal: bound first, over an original with an INF");
    fake_unplug(&fk, SMB);
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(REC) && !there(SYS "\\RDCHID.VXD"), "SMBus absent at removal: the removal completes");
}

/* The power goes in the job that first binds the controller, and of what it
   wrote the loader is on the disk and the INF's name is not, the other way
   round (4 and up), or neither (8 and up). Setup again, or the removal, goes
   on from there. */
static void t_smbus_bind_cut(void)
{
    static const char ids[] = "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05";
    static const char key[] = "Enum\\" SMB;
    char drv[64], cls[300], v[64];
    unsigned long k, at[2] = { 1, 1 };  /* the change the job is, found once */
    int rc, i;

    for (i = 0; i < 12; i++) {
        for (k = at[i & 1]; k < 4000; k++) {
            base(0);
            fake_device(&fk, SMB, ids, 1);
            if (i & 1) {
                fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
                fake_reg_str(&fk, key, "Driver", "System\\0004");
                fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "SMBVEND.INF");
                fake_reg_str(&fk, CLASS "System\\0004", "InfSection", "SMBUS_DRV");
            }
            fk.crash_after = k;
            run();
            if (!fk.crashed) break;
            fake_power_on(&fk);
            sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) ? drv : "-");
            if (fake_reg_get_str(&fk, cls, "DevLoader", v, sizeof(v)) && !strcmp(v, "RDCHID.VXD")) break;
        }
        CHECK(k < 4000 && file_has(REC, "Pending=job"), "SMBus bind cut: in the job");
        at[i & 1] = k;
        if (i / 4 != 1) {
            fake_reg_delete_value(&fk, cls, "InfPath");
            fake_reg_delete_value(&fk, cls, "InfSection");
        }
        if (i / 4) fake_reg_delete_value(&fk, cls, "DevLoader");
        start_again();
        if (!(i & 2)) {
            reset_opt();
            rc = run();
            start_again();
            CHECK(ended(rc) && fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) &&
                  (sprintf(cls, CLASS "%s", drv), reg_is(cls, "DevLoader", "RDCHID.VXD")) &&
                  reg_is(cls, "InfPath", "RDCSMBD.INF"), "SMBus bind cut: Setup again binds it whole");
        }
        remove_all();
        rc = run();
        start_again();
        CHECK(ended(rc) && !there(REC) && !there(SYS "\\RDCHID.VXD"), "SMBus bind cut: the removal ends");
        if (i & 1)
            CHECK(fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) &&
                  (sprintf(cls, CLASS "%s", drv), reg_is(cls, "DevLoader", "SMBVEND.VXD")) &&
                  reg_is(cls, "InfPath", "SMBVEND.INF"), "SMBus bind cut: its driver is back");
        else
            CHECK(reg_absent(key, "Driver") && !reg_absent(key, "Class") && !reg_absent(key, "DeviceDesc"),
                  "SMBus bind cut: it has no driver again, and its name and class");
    }
}

/* And again at any change of the installation that goes on from there. */
static void t_smbus_bind_cut_twice(void)
{
    static const char key[] = "Enum\\" SMB;
    char drv[64], cls[300];
    unsigned long k, job = 1;           /* the change the job is */
    int rc, crashed = 1, bad = 0;

    for (k = 1; crashed && k < 4000; k++) {
        for (;; job++) {
            base(0);
            fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
            fk.crash_after = job;
            run();
            fake_power_on(&fk);
            sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) ? drv : "-");
            if (reg_is(cls, "DevLoader", "RDCHID.VXD") || job > 4000) break;
        }
        /* Of what the job wrote, the INF's name without the loader. */
        fake_reg_delete_value(&fk, cls, "DevLoader");
        start_again();
        reset_opt();
        fk.crash_after = k;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        start_again();
        reset_opt();
        rc = run();
        sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) ? drv : "-");
        if ((!ended(rc) || !reg_is(cls, "DevLoader", "RDCHID.VXD") || !reg_is(cls, "InfPath", "RDCSMBD.INF")) &&
            bad++ < 3)
            fprintf(stderr, "  cut again at change %lu: rc %d\n", k, rc);
    }
    CHECK(!crashed && k > 20 && !bad, "SMBus bind cut twice: Setup binds it whole");
}

/* A removed SMBus controller is found by the next Setup: it has its name and
   class again, those it had, or Windows' own where an earlier Setup's removal
   left it none. One the device installer still leaves out is named at the
   end. */
static void t_smbus_again(void)
{
    static const char ids[] = "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05";
    static const char key[] = "Enum\\" SMB, key2[] = "Enum\\" SMB "2";
    static const char old[] = "[SMBus1]\r\nInstance=" SMB "\r\nState=unbound\r\n\r\n";
    char drv[64], cls[300];
    int rc, i;

    for (i = 0; i < 2; i++) {
        const char *desc = i ? "SMBus-Controller" : "PCI System Management Bus";
        base(0);
        fake_device(&fk, SMB, ids, 1);
        fake_reg_str(&fk, key, "DeviceDesc", desc);
        run();
        restart_windows();
        CHECK(!reg_absent(key, "Driver") && !reg_is(key, "DeviceDesc", desc), "SMBus again: bound first");
        remove_all();
        rc = run();
        restart_windows();
        CHECK(ended(rc) && reg_absent(key, "Driver") && reg_is(key, "DeviceDesc", desc) &&
              reg_is(key, "Class", "Unknown"), "SMBus again: the removal gives its name and class back");
        reset_opt();
        rc = run();
        sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) ? drv : "-");
        CHECK(rc == 3 && reg_is(cls, "DevLoader", "RDCHID.VXD"), "SMBus again: installed again, the controller too");
    }

    /* As the removal of an earlier Setup left it. */
    base(0);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_delete_value(&fk, key, "DeviceDesc");
    fake_reg_delete_value(&fk, key, "Class");
    rc = run();
    CHECK(rc == 3 && !reg_absent(key, "Driver"), "SMBus again: a controller without name and class is bound");
    restart_windows();
    remove_all();
    run();
    CHECK(reg_absent(key, "Driver") && reg_is(key, "DeviceDesc", "PCI System Management Bus") &&
          reg_is(key, "Class", "Unknown"), "SMBus again: such a one has Windows' own name and class after it");

    /* Installed over by this Setup, with the set an earlier one saved (0) or
       this one's (1), written anew for a second controller. */
    for (i = 0; i < 2; i++) {
        base(0);
        fake_device(&fk, SMB, ids, 1);
        fake_reg_str(&fk, key, "DeviceDesc", "First controller");
        fake_reg_str(&fk, key, "Class", "Other");
        run();
        restart_windows();
        if (!i) s9x_write_safe(&sys, INST "\\RDCHSMB.INI", old, strlen(old));
        fake_device(&fk, SMB "2", ids, 1);
        fake_reg_str(&fk, key2, "DeviceDesc", "Second controller");
        reset_opt();
        rc = run();
        restart_windows();
        CHECK(rc == 3 && !reg_absent(key, "Driver") && !reg_absent(key2, "Driver") &&
              file_has(INST "\\RDCHSMB.INI", "First controller") == i &&
              file_has(INST "\\RDCHSMB.INI", "Second controller"), "SMBus again: updated in place, one more set up");
        remove_all();
        rc = run();
        CHECK(rc == 3 && reg_absent(key, "Driver") && reg_absent(key2, "Driver") &&
              reg_is(key, "DeviceDesc", i ? "First controller" : "PCI System Management Bus") &&
              reg_is(key, "Class", i ? "Other" : "Unknown") && reg_is(key2, "DeviceDesc", "Second controller"),
              "SMBus again: then removed, both have a name and class");
    }

    /* The driver it had before cannot be bound: it stays Setup's, whole. */
    base(0);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_str(&fk, key, "Driver", "System\\0004");
    fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "SMBVEND.INF");
    fake_reg_str(&fk, CLASS "System\\0004", "InfSection", "SMBUS_DRV");
    run();
    restart_windows();
    fk.unlisted = 1;
    remove_all();
    rc = run();
    CHECK(rc == 2 && reg_is(CLASS "System\\0004", "DevLoader", "RDCHID.VXD") && reg_is(key, "Driver", "System\\0004") &&
              reg_is(key, "DeviceDesc", "Installed device") && reg_is(key, "Class", "System") && there(REC) &&
              there(SYS "\\RDCHID.VXD") && file_has(INST "\\RDCHSMB.INI", "State=bound"),
          "SMBus again: there but not listed is no end of the hand-back");
    fk.unlisted = 0;
    start_again();
    remove_all();
    rc = run();
    sprintf(cls, CLASS "%s", fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) ? drv : "-");
    CHECK(ended(rc) && reg_is(cls, "InfPath", "SMBVEND.INF"), "SMBus again: the next removal binds its driver");

    /* The power goes at any change of the removal: after the next one the
       controller is as after a whole one. */
    {
        unsigned long k;
        int crashed = 1, bad = 0;
        for (k = 1; crashed && k < 4000; k++) {
            base(0);
            fake_device(&fk, SMB, ids, 1);
            run();
            restart_windows();
            remove_all();
            fk.crash_after = k;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            start_again();
            if (rec_present()) {
                remove_all();
                run();
                start_again();
            }
            if (!reg_absent(key, "Driver") || !reg_absent(key, "Mfg") ||
                !reg_is(key, "DeviceDesc", "PCI System Management Bus") || !reg_is(key, "Class", "Unknown") ||
                fake_key_exists(&fk, 0, CLASS "System\\0001")) {
                bad++;
                fprintf(stderr, "SMBus again: cut at change %lu\n", k);
            }
        }
        CHECK(!crashed && !bad, "SMBus again: a removal cut at any change, run again, ends the same");
    }

    base(0);
    fake_device(&fk, SMB, ids, 1);
    fk.unlisted = 1;
    rc = run();
    CHECK(rc == 4 && strstr(out, SMB ": open Device Manager") != 0, "SMBus again: one left out is named at the end");
    base(0);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_delete_value(&fk, key, "Class");
    strcpy(fk.unplug_src, INST "\\PKG\\RDCWHL.EXE");
    strcpy(fk.unplug_dev, SMB);
    rc = run();
    CHECK(reg_absent(key, "Class"), "SMBus again: one that is gone stays as it was");
    CHECK(rc == 3 && !fk.unplug_src[0] && strstr(fk.logtext, "Not present, left as it is: PCI") &&
              !strstr(out, "Device Manager"), "SMBus again: one that is gone is not named");
    /* Without the helper it is set up by hand, and must be listed for that. */
    base(0);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_delete_value(&fk, key, "DeviceDesc");
    fake_reg_delete_value(&fk, key, "Class");
    fk.helper = H_ABSENT;
    rc = run();
    CHECK(rc == 4 && strstr(out, SMB ": open Device Manager") && reg_is(key, "Class", "Unknown") &&
              reg_is(key, "DeviceDesc", "PCI System Management Bus"), "SMBus again: listed for Have Disk");
    base(0);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_delete_value(&fk, key, "Class");
    strcpy(fk.unplug_src, INST "\\PKG\\RDCWHL.EXE");
    strcpy(fk.unplug_dev, SMB);
    fk.helper = H_ABSENT;
    run();
    CHECK(!fk.unplug_src[0] && reg_absent(key, "Class") && !strstr(out, SMB ": open Device Manager"),
          "SMBus again: one that is gone, without the helper, is left as it was and not named");
    /* A name of more than one line would be more than a name in the set, and
       one longer than a path is not read. */
    for (i = 0; i < 2; i++) {
        char name[400];
        memset(name, 'x', sizeof(name));
        name[sizeof(name) - 1] = 0;
        base(0);
        fake_device(&fk, SMB, ids, 1);
        fake_reg_str(&fk, key, "DeviceDesc", i ? name : "SMBus\r\nState=bound");
        rc = run();
        CHECK(rc == 3 && !reg_absent(key, "Driver"), "SMBus again: set up whatever its name");
        restart_windows();
        remove_all();
        rc = run();
        CHECK(rc == 3 && reg_absent(key, "Driver") && reg_is(key, "DeviceDesc", "PCI System Management Bus"),
              "SMBus again: a name the set cannot hold does not spoil it");
    }
    /* Another driver put on just before the job stays, also where Setup had
       written the class. */
    base(0);
    fake_device(&fk, SMB, ids, 1);
    fake_reg_delete_value(&fk, key, "Class");
    strcpy(fk.on_write, "Path=PCI\\VEN_8086");
    strcpy(fk.on_job_key, key);
    strcpy(fk.on_job_name, "Driver");
    strcpy(fk.on_job_value, "OTHER\\0000");
    rc = run();
    CHECK(rc == 2 && reg_is(key, "Driver", "OTHER\\0000"), "SMBus again: a driver put on meanwhile stays");
    /* A key the user gave other things is no leftover of a stopped removal. */
    for (i = 0; i < 2; i++) {
        base(0);
        fake_device(&fk, SMB, ids, 1);
        run();
        restart_windows();
        fake_reg_delete_value(&fk, key, "Driver");
        fake_reg_str(&fk, CLASS "System\\0001", i ? "DevLoader" : "InfPath", i ? "OTHER.VXD" : "OTHER.INF");
        remove_all();
        run();
        CHECK(reg_is(CLASS "System\\0001", i ? "DevLoader" : "InfPath", i ? "OTHER.VXD" : "OTHER.INF") &&
                  reg_is(CLASS "System\\0001", "InfSection", "RDC.Install"), "SMBus again: another's class key stays whole");
    }
}

/* The INF of the USB device's original driver cannot be looked at. */
static void t_prior_inf_unreadable(void)
{
    int rc;
    usb_base();
    fake_text(&fk, WIN "\\INF\\HIDDEV.INF", hiddev);
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0000");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "HIDDEV.INF");
    run();
    restart_windows();
    strcpy(fk.fail_size, WIN "\\INF\\HIDDEV.INF");
    remove_all();
    rc = run();
    fk.fail_size[0] = 0;
    CHECK(rc == 4 && usb_ours() && there(UDRV) && file_has(REC, "Path=" UDEV) && strstr(out, "original driver cannot be read"),
          "an unreadable original INF: the device waits for the next removal");
}

/* Selected work that could not be done is still open after the restart. */
static void t_verify_unresolved(void)
{
    int rc;
    base(0);
#ifdef S9X_FAMILY_95
    add_kinds(UKIND);
#else
    /* The platform's Setup manages the bus, and its driver is not there. */
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
#endif
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Unresolved=1"), "unresolved: recorded");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 4 && !file_has(REC, "Phase=done") && strstr(out, "not installed yet"), "unresolved: /verify does not say done");
}

/* A deselection the helper could not hand back stays open: the device
   and files wait in the record, and the next run finishes it. */
static void t_deselection_held(void)
{
    int rc;
    usb_installed();
    fk.helper = H_ABSENT;
    reset_opt();
    drop_kinds(UKIND);
    rc = run();
    CHECK(rc == 4 && usb_ours() && there(UDRV) && file_has(REC, "Path=" UDEV) && file_has(REC, "Unresolved=1"),
          "deselection held: result 4, the device and its rows stay");
    CHECK(strstr(out, "Then run Setup again, before Windows restarts.") != 0, "deselection held: what to do next");
    fk.helper = H_NORMAL;
    start_again();
    reset_opt();
    rc = run();
    start_again();
    CHECK(ended(rc) && !usb_ours() && !there(UDRV) && !file_has(REC, "Path=" UDEV),
          "deselection held: a later run with no switch finishes it");
}

static void blind_base(void);
static void window_run(int click);

/* The installed version's helper refuses another version's Setup: a removal
   by a newer download takes the helper beside it. */
static void t_removal_other_version(void)
{
    char key[200];
    int rc;
    usb_installed();
    strcpy(fk.refuse_dir, INST);
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !usb_ours() && !there(UDRV) && !removal_left(),
          "other version: the removal goes on with the helper of the download");
    CHECK(!strstr(out, "Device Manager"), "other version: nothing is left to do by hand");
    /* No helper runs at all: the step by hand is named, a restart is not
       made before it goes on, and it ends then. */
    usb_installed();
    fk.helper = H_ABSENT;
    remove_all();
    rc = run();
    CHECK(rc == 4 && usb_ours() && strstr(out, UDEV ": remove the device in Device Manager") &&
              strstr(out, "Then remove RDC WinHID again, before Windows restarts."),
          "other version: without any helper the device is named");
    CHECK(!strstr(out, S9X_TEXT_RESTART), "other version: no restart is asked for before that");
    sprintf(key, "Enum\\%s", UDEV);
    fake_reg_delete_tree(&fk, 0, key);
    reset_opt();
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(UDRV) && !removal_left(), "other version: it ends once the device is taken out by hand");
    /* The mouse driver was in use and waits for the restart: the second
       removal does not name it as kept. */
    blind_base();
    window_run(1);
    fake_find(&fk, SYS "\\RDCMOU.DRV")->inuse = 1;
    fk.helper = H_ABSENT;
    reset_opt();
    remove_all();
    rc = run();
    CHECK(rc == 4 && file_has(WIN "\\WININIT.INI", "NUL=" SYS "\\RDCMOU.DRV"),
          "other version: the mouse driver goes at the restart");
    reset_opt();
    remove_all();
    rc = run();
    CHECK(rc == 4 && there(SYS "\\RDCMOU.DRV") && !strstr(out, "not placed by Setup"),
          "other version: a file that goes at the restart is not named as kept");
}

/* A VxD-only run looks at no component, so it settles none. */
static void t_unresolved_past_vxdonly(void)
{
    base(0);
#ifdef S9X_FAMILY_95
    add_kinds(UKIND);
#else
    /* The platform's Setup manages the bus, and its driver is not there. */
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
#endif
    run();
    restart_windows();
    reset_opt();
    opt.vxdonly = 1;
    CHECK(run() == 4 && file_has(REC, "Phase=pending"), "unresolved: a VxD-only run says it is still open");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 4 && file_has(REC, "Unresolved=1"), "unresolved: a VxD-only run does not settle it");
}

/* The I2C bus comes out after the client that uses it: with the pointing
   removal held, the bus is as it was. */
static void t_bus_after_client(void)
{
    int rc;
    char saved[600];
    base(1);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    add_kinds(RK_BIT(RK_K_TOUCHPAD));
    run();
    CHECK(there(SYS "\\PLAT.VXD"), "bus after client: the bus installed");
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    fk.helper = H_ABSENT;
    remove_all();
    rc = run();
    CHECK(rc == 4 && there(SYS "\\RDCHID.VXD") && there(SYS "\\PLAT.VXD") && file_has(REC, "PLAT.VXD"),
          "bus after client: a held client keeps its bus");
    fk.helper = H_NORMAL;
    remove_all();
    rc = run();
    start_again();
    CHECK(ended(rc) && !there(SYS "\\RDCHID.VXD") && !there(SYS "\\PLAT.VXD"), "bus after client: both gone at the end");
}

/* A staged copy a stopped run never queued: no start will use it, and
   the check says so rather than waiting for one. */
static void t_verify_unqueued_stage(void)
{
    int rc;
    deferred_upgrade();
    fake_power_on(&fk);
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nNUL=C:\\OLD.TMP\r\n");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && strstr(out, "Not finished; run Setup again: " SYS "\\RDCHID.VXD") &&
          !reg_is(S9X_RUN_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause"),
          "verify: a staged copy nothing will queue is named, not waited for");
}

/* ---- the choice by device kind (record 0011 section 3.5, record 0033
   section 5.1) ---- */

#define K_PAD   RK_BIT(RK_K_TOUCHPAD)
#define K_MOUSE RK_BIT(RK_K_MOUSE)
#define K_KBD   RK_BIT(RK_K_KEYBOARD)
/* With one of the sets below on a first run: only rows are cleared, none is
   named, so the pointer kinds stay on PS/2 and the I2C bus is left alone. */
#define K_PS2   0x4000u
/* K_BUS uses more than the PS/2 port: on 98 the touch kind takes the
   I2C bus without the pointers, on 95 the USB screen is what is found.
   K_OTHER changes everything against the pointer kinds. */
#ifdef S9X_FAMILY_95
#define K_BUS   (K_PAD | UKIND | K_SET)
#else
#define K_BUS   (K_TOUCH | UKIND | K_SET)
#endif
#define K_OTHER (UKIND | K_SET)
#define K_TOUCH RK_BIT(RK_K_TOUCH)
#define K_SET   RK_BIT(RK_K_SETTINGS)
#define WINHID  "Software\\RDC\\WinHid"

/* /DROP:ALL /ADD:kinds */
static void only_kinds(unsigned kinds)
{
    if (kinds & K_PS2) {
        drop_kinds(RK_ALL_KINDS & ~kinds);
        return;
    }
    add_kinds(kinds);
    opt.sw.seen_drop = opt.sw.drop_all = 1;
}

/* Every bus has something: a PS/2 pointing device, an I2C controller and
   the folder's USB device. */
static void kinds_base(void)
{
    base(1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = bus_there = 1;
}

static int line_in_rec(const char *key, const char *value)
{
    char t[600];
    sprintf(t, "\r\n%s=%s\r\n", key, value);
    return file_has(REC, t);
}

static unsigned long touch_value(void)
{
    unsigned char v[4];
    unsigned long type, size = 4;
    if (sys.reg_get(sys.ctx, S9X_HKLM, WINHID, "TouchEnable", &type, v, &size) != S9X_OK || size != 4) return 99;
    return v[0] | ((unsigned long)v[1] << 8) | ((unsigned long)v[2] << 16) | ((unsigned long)v[3] << 24);
}

static int lpss_ours(void)
{
    char drv[200], cls[300], v[200];
    if (!fake_reg_get_str(&fk, "Enum\\" LPSS, "Driver", drv, sizeof(drv))) return 0;
    sprintf(cls, CLASS "%s", drv);
    return fake_reg_get_str(&fk, cls, "DevLoader", v, sizeof(v)) && !_stricmp(v, "PLAT.VXD");
}

static int ps2_ours(void)
{
    char drv[200], cls[300], v[200];
    if (!fake_reg_get_str(&fk, ENUM_PS2, "Driver", drv, sizeof(drv))) return 0;
    sprintf(cls, CLASS "%s", drv);
    return fake_reg_get_str(&fk, cls, "DevLoader", v, sizeof(v)) && !_stricmp(v, "RDCHID.VXD");
}

/* A file with something in it: a deleted one can be back, empty, after a
   power cut, and nothing loads it. */
static int whole(const char *path)
{
    struct ffile *x = fake_find(&fk, path);
    return x && x->len;
}

/* What is installed is what the kinds need: NULL, or what is not so. */
static const char *kinds_wrong(unsigned kinds)
{
    int pointer = (kinds & (K_PAD | K_MOUSE)) != 0, usb = (kinds & UKIND) != 0;
    int touch = (kinds & K_TOUCH) != 0, screen = touch && UROW != RK_K_TOUCH;
    int bus = (pointer && !(kinds & K_PS2)) || screen, driver = pointer || screen || (USB_DRIVER && usb);
    char v[200];
    if (ps2_ours() != pointer) return "the PS/2 binding";
    /* On 95 the USB screen is found, so none on the I2C bus is planned. */
    if (whole(SYS "\\RDCWHL.EXE") != pointer) return "RDCWHL.EXE";
    if (file_has(WIN "\\WIN.INI", "RDCWHL.EXE") != pointer) return "the wheel helper in WIN.INI";
    if (whole(SYS "\\RDCMOU.DRV") != driver) return "RDCMOU.DRV";
    if (file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv") != driver) return "the mouse driver in SYSTEM.INI";
    if (whole(SYS "\\RDCHID.VXD") != driver) return "RDCHID.VXD";
    if (reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") != driver) return "RDCHID.VXD's registration";
    if (whole(SYS "\\PLAT.VXD") != bus || lpss_ours() != bus) return "the I2C bus driver";
    if (whole(UDRV) != usb || usb_ours() != usb) return "the USB row";
    if (whole(INST "\\RDCHCF32.EXE") != ((kinds & K_SET) != 0) || whole(LINK_SETTINGS) != ((kinds & K_SET) != 0))
        return "the settings program";
    if (pointer) {
        int notp = fake_reg_get_str(&fk, WINHID, "Options", v, sizeof(v)) && strstr(v, "/NOTP") != 0;
        if (notp != !(kinds & K_PAD)) return "/NOTP";
    }
    if (bus && (screen || !touch) && (touch_value() == 0) == touch) return "TouchEnable";
    return 0;
}

static void t_kinds_first_run(void)
{
    int rc;
    base(0);
    rc = run();
    CHECK(rc == 3 && line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS") && !file_has(REC, "Declined="),
          "kinds: the rows of a first install recorded");
    CHECK(file_has(REC, "MOUSE:PS2_POINTER") && file_has(REC, "TOUCHPAD:PS2_POINTER") &&
          file_has(REC, "SETTINGS:SETTINGS"), "kinds: the routes recorded");
    CHECK(strstr(out, "[x] Mice - Possibly present: PS/2 pointing device (touch pad or mouse)") &&
          strstr(out, "[-] Status program (tray icon) - Not available"), "kinds: the rows shown");

    base(0);
    synaptics_id();
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - Found: PS/2 touch pad") &&
          strstr(out, "[ ] Mice - Not found"), "kinds: a pad known by its PnP id is no mouse");

    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    rc = run();
    CHECK(rc == 1 && strstr(out, "Select at least one item to install.") && !rec_present(),
          "kinds: nothing found and nothing asked for is refused");
    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    add_kinds(K_MOUSE);
    rc = run();
    CHECK(rc == 1 && strstr(out, "nothing to install on this computer") && !rec_present(),
          "kinds: a kind with nothing to install is refused");
    base(0);
    opt.sw.seen_drop = opt.sw.drop_all = 1;
    CHECK(run() == 1 && strstr(out, "Select at least one item") && !rec_present(), "kinds: /DROP:ALL on a first run");

    /* A greyed kind asked for is skipped and changes nothing else. */
    base(0);
    add_kinds(K_KBD);
    rc = run();
    CHECK(rc == 3 && strstr(out, "KEYBOARD is not available on this system and was skipped.") &&
          line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS"), "kinds: a greyed kind asked for is skipped");
}

/* Every selection from nothing and from another one, and the removal. */
static void t_kinds_changes(void)
{
    static const unsigned sets[] = {
        K_PAD | K_MOUSE | K_SET | K_PS2, K_PAD, UKIND | K_SET, K_BUS, K_MOUSE | K_PS2, K_PAD | K_MOUSE | UKIND | K_SET
    };
    unsigned a, b;
    const char *why;
    char *before, *after;
    for (a = 0; a < sizeof(sets) / sizeof(sets[0]); a++)
        for (b = 0; b < sizeof(sets) / sizeof(sets[0]); b++) {
            int rc;
            if (a == b) continue;
            kinds_base();
            before = fake_snapshot(&fk);
            only_kinds(sets[a]);
            rc = run();
            why = !ended(rc) ? "the first install" : kinds_wrong(sets[a]);
            start_again();
            if (!why) {
                reset_opt();
                only_kinds(sets[b] & ~K_PS2);
                rc = run();
                start_again();
                why = !ended(rc) ? "the change's result" : start_broken();
                if (!why) why = kinds_wrong(sets[b] & ~K_PS2);
            }
            if (!why) { /* a run with no switch keeps the choice */
                reset_opt();
                rc = run();
                start_again();
                why = !ended(rc) ? "a run after it" : kinds_wrong(sets[b] & ~K_PS2);
            }
            CHECK(!why, "kinds: a change installs what the new kinds need and takes out the rest");
            if (why) fprintf(stderr, "  %02x to %02x: %s\n%s", sets[a], sets[b], why, out);
            remove_all();
            rc = run();
            start_again();
            fake_delete(&fk, WIN "\\WININIT.INI");
            /* The rig runs WININIT.INI's own line and enumerates the USB device again. */
            why = ended(rc) ? removal_left() : "the removal's result";
            if (!why && (there(SYS "\\PLAT.VXD") || there(INST "\\RDCHCF32.EXE"))) why = "a file stayed";
            CHECK(!why, "kinds: the removal after a change brings the originals back");
            if (why) fprintf(stderr, "  %02x to %02x: %s\n%s", sets[a], sets[b], why, out);
            after = fake_snapshot(&fk);
            free(before);
            free(after);
        }
}

/* The PS/2 port kept for mice only: /NOTP is Setup's while it added it. */
static void t_kinds_notp(void)
{
    int rc;
    base(0);
    fake_reg_str(&fk, WINHID, "Options", "/D");
    run();
    start_again();
    reset_opt();
    drop_kinds(K_PAD);
    rc = run();
    CHECK(rc == 3 && reg_is(WINHID, "Options", "/D /NOTP") && file_has(REC, "AddedNotp=1") &&
          line_in_rec("Declined", "TOUCHPAD") && line_in_rec("Kinds", "MOUSE,SETTINGS"),
          "notp: touch pads left out, the port kept for mice");
    CHECK(strstr(out, "[ ] Touch pads and pointing sticks - The touch pad works as a plain mouse."), "notp: said in the row");
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && reg_is(WINHID, "Options", "/D /NOTP") && line_in_rec("Kinds", "MOUSE,SETTINGS"),
          "notp: a declined kind stays off though its device may be there");
    CHECK(strstr(out, "/DROP") == 0 && ps2_ours(), "notp: the mouse stays served");
    start_again();
    reset_opt();
    add_kinds(K_PAD);
    rc = run();
    CHECK(ended(rc) && reg_is(WINHID, "Options", "/D") && !file_has(REC, "AddedNotp") &&
          !file_has(REC, "Declined="), "notp: selected again, the option goes");
    start_again();
    reset_opt();
    drop_kinds(K_PAD);
    run();
    start_again();
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(ended(rc) && reg_is(WINHID, "Options", "/D"), "notp: the removal takes it out of the settings it keeps");

    /* The user's own /NOTP is not Setup's to take out. */
    base(0);
    fake_reg_str(&fk, WINHID, "Options", "/NOTP /D");
    drop_kinds(K_PAD);
    run();
    CHECK(!file_has(REC, "AddedNotp"), "notp: one that was there is not claimed");
    start_again();
    reset_opt();
    add_kinds(K_PAD);
    run();
    CHECK(reg_is(WINHID, "Options", "/NOTP /D"), "notp: one that was there stays");
}

static void t_kinds_touch_enable(void)
{
    static const unsigned char two[4] = { 2, 0, 0, 0 };
    int rc;
    kinds_base();
    only_kinds(K_PAD);
    rc = run();
    CHECK(rc == 3 && touch_value() == 0 && file_has(REC, "PriorTouchEnable=1"),
          "touch: left out beside an I2C pointer, TouchEnable off");
    start_again();
    reset_opt();
    opt.uninstall = 1;
    run();
    CHECK(touch_value() == 1, "touch: the removal puts TouchEnable back");

    kinds_base();
    fake_reg_set(&fk, 0, WINHID, "TouchEnable", S9X_REG_DWORD, two, 4);
    add_kinds(K_PAD);
    drop_kinds(K_TOUCH | RK_BIT(RK_K_GAMEPAD));
    run();
    CHECK(touch_value() == 0 && file_has(REC, "PriorTouchEnable=2"), "touch: the user's own value saved");
    start_again();
    reset_opt();
    drop_kinds(K_PAD | K_MOUSE);
    add_kinds(UKIND);
    rc = run();
    CHECK(ended(rc) && !there(SYS "\\PLAT.VXD") && touch_value() == 2 && !file_has(REC, "PriorTouchEnable"),
          "touch: without the driver the exclusion goes with it");
#ifdef S9X_FAMILY_98ME
    kinds_base();
    fake_device(&fk, "ACPI\\PNP0C50\\1", "ACPI\\PNP0C50", 1);
    only_kinds(K_PAD);
    run();
    CHECK(touch_value() == 0, "touch: off with an I2C device that could be one");
    start_again();
    reset_opt();
    only_kinds(K_TOUCH);
    rc = run();
    CHECK(ended(rc) && touch_value() == 1 && file_has(REC, "TOUCH:I2C_DIGITIZER") && there(SYS "\\RDCMOU.DRV") &&
          !there(SYS "\\RDCWHL.EXE") && !file_has(WIN "\\WIN.INI", "RDCWHL") && !ps2_ours(),
          "touch: selected alone, on again, with the mouse driver and neither the wheel helper nor the PS/2 device");
#endif
}

#ifdef S9X_FAMILY_98ME
/* The I2C row's pointer waited: it brings no screen's kind with it, though
   the record holds that kind and nothing serves it. */
static void t_kinds_waiting_row(void)
{
    struct s9x_rec rec;
    char *waiting, *kinds;
    base(1);
    kit_app();
    run();
    memset(&rec, 0, sizeof(rec));
    CHECK(s9x_rec_read(&sys, REC, &rec) == S9X_OK && rec.kinds, "row: installed");
    if (!rec.kinds) return;
    kinds = rec.kinds;
    waiting = rec.waiting;
    rec.kinds = "TOUCHPAD,MOUSE,TOUCH,SETTINGS";
    rec.waiting = "4";                  /* the I2C pointer */
    CHECK(s9x_rec_write(&sys, REC, &rec) == S9X_OK, "row: the record written");
    rec.kinds = kinds;
    rec.waiting = waiting;
    s9x_rec_free(&sys, &rec);
    start_again();
    fake_device(&fk, "ACPI\\PNP0C50\\1", "ACPI\\PNP0C50", 1);
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    conn_name = "-";
    run();
    conn_name = 0;
    tick_found = 1;
    CHECK(i2c_seen_on || strstr(seen_on, "I2C"), "row: the I2C row starts ticked");
    CHECK(file_has(REC, "Kinds=") && !file_has(REC, "TOUCH,") && !file_has(REC, ",TOUCH\r\n"),
          "row: the screen's kind does not come back");
}

/* The mouse alone was chosen and the I2C pointer waits: /upgrade does not
   bring the touch pad kind, which the route serves too. */
static void t_kinds_waiting_mouse(void)
{
    struct s9x_rec rec;
    char *waiting, *kinds;
    base(1);
    kit_app();
    run();
    memset(&rec, 0, sizeof(rec));
    CHECK(s9x_rec_read(&sys, REC, &rec) == S9X_OK && rec.kinds, "mouse: installed");
    if (!rec.kinds) return;
    kinds = rec.kinds;
    waiting = rec.waiting;
    rec.kinds = "MOUSE,SETTINGS";
    rec.waiting = "4";                  /* the I2C pointer */
    CHECK(s9x_rec_write(&sys, REC, &rec) == S9X_OK, "mouse: the record written");
    rec.kinds = kinds;
    rec.waiting = waiting;
    s9x_rec_free(&sys, &rec);
    start_again();
    fake_device(&fk, "ACPI\\PNP0C50\\1", "ACPI\\PNP0C50", 1);
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(file_has(REC, "Kinds=MOUSE") && !file_has(REC, "TOUCHPAD,"), "mouse: no touch pad kind is added");
}
#endif

/* The settings program is locked while a kind needs it. */
static void t_kinds_locked(void)
{
    int rc;
    usb_base();
    drop_kinds(K_SET);
    rc = run();
    CHECK(rc == 1 && strstr(out, "It cannot be left out.") && !rec_present(), "locked: a named drop is refused");
    usb_base();
    run();
    start_again();
    reset_opt();
    drop_kinds(UKIND | K_SET);
    rc = run();
    CHECK(ended(rc) && !there(UDRV) && !there(INST "\\RDCHCF32.EXE") && !there(LINK_SETTINGS) && ps2_ours(),
          "locked: goes with the kind that needed it");
}

/* A kind whose route waits: the rest is applied, result 4, and the run
   after the prerequisite is there completes it. */
#ifdef S9X_FAMILY_95
static void t_kinds_waiting(void)
{
    int rc;
    base(0);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    rc = run();
    CHECK(rc == 4 && ps2_ours() && !there(UDRV) && strstr(out, "Not installed now: Touch screens and pens") &&
          line_in_rec("Kinds", "TOUCHPAD,MOUSE,TOUCH,SETTINGS") && file_has(REC, "Unresolved=1"),
          "waiting: the rest installed, the kind recorded, result 4");
    start_again();
    wdmkit();
    reset_opt();
    opt.upgrade = 1;
    rc = run();
    CHECK(ended(rc) && usb_ours() && !file_has(REC, "Unresolved"), "waiting: completed once rdc-winwdm is there");
    /* rdc-winwdm gone again: what is installed stays. */
    start_again();
    fake_delete(&fk, WDMDIR "\\WINWDM.386");
    reset_opt();
    rc = run();
    CHECK(rc == 4 && usb_ours() && there(UDRV) && file_has(REC, "TOUCH:USB_TOUCH"), "waiting: an installed row is held");

    /* On the page a waiting row has no box to tick: it is not declined. */
    base(0);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    conn_name = "PS/2 touch pad or mouse";
    conn_tick = 1;
    rc = run();
    conn_name = 0;
    tick_found = 1;
    CHECK(rc == 3 && ps2_ours() && !there(UDRV) && !file_has(REC, "Declined=") && !file_has(REC, "Unresolved") &&
              !strstr(seen_on, "USB"), "waiting: a row that cannot be ticked stays out and is not declined");
    start_again();
    wdmkit();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && usb_ours(), "waiting: a later unattended run adds it");

    /* An installed screen that is cleared brings no serial driver. */
    base(0);
    wdmkit();
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    rc = run();
    CHECK(rc == 3 && usb_ours(), "cleared: the screen is installed");
    start_again();
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    conn_name = "USB touch screen";
    conn_tick = 0;
    run();
    conn_name = 0;
    tick_found = 1;
    CHECK(!file_has(REC, "SERIAL_TOUCH"), "cleared: no serial driver in its place");

    /* A connection that was not waiting starts clear, though its kind is. */
    base(1);
    kit_app();
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    rc = run();
    CHECK(rc == 4, "waiting: the screen recorded as pending");
    start_again();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    bus_there = 1;
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    click_cancel = 1;
    run();
    click_cancel = 0;
    tick_found = 1;
    CHECK(i2c_seen_offered && !i2c_seen_on && !strstr(seen_on, "I2C"), "waiting: a new I2C controller starts clear");

    /* Only a connection with its device is recorded as waiting. */
    base(0);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    platform_setup_arrives();
    reset_opt();
    rc = run();
    CHECK(rc == 4 && file_has(REC, "Waiting=64\r\n"), "waiting: the screen alone, not the I2C bus without a device");

    /* A port set by hand does not tick the serial box beside a waiting
       screen. */
    base(0);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    run();
    start_again();
    fake_reg_str(&fk, WINHID, "SerialTouch", "COM2");
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    click_cancel = 1;
    strcpy(seen_on, "?");
    run();
    click_cancel = 0;
    tick_found = 1;
    CHECK(!strstr(seen_on, "serial;"), "waiting: the serial box starts clear");

    /* A screen that was waiting starts ticked on a later page. Cleared, it
       stays out and no serial driver comes for it. */
    {
        int clear;
        for (clear = 0; clear < 2; clear++) {
            base(0);
            fake_device(&fk, UDEV, UIDS, 1);
            usb_plugged = 1;
            reset_opt();
            rc = run();
            CHECK(rc == 4, "waiting: recorded as pending");
            start_again();
            wdmkit();
            reset_opt();
            opt.yes = 0;
            opt.upgrade = 1;
            tick_found = 0;
            if (clear) {
                conn_name = "USB touch screen";
                conn_tick = 0;
            }
            run();
            conn_name = 0;
            tick_found = 1;
            CHECK(strstr(seen_on, "USB touch screen") != 0, "waiting: the recorded row starts ticked");
            if (clear) {
                start_again();
                reset_opt();
                run();
                CHECK(!there(UDRV) && !file_has(REC, "SERIAL_TOUCH"), "waiting: cleared, it stays out");
            } else {
                CHECK(usb_ours() && !file_has(REC, "Unresolved") && !file_has(REC, "SERIAL_TOUCH"),
                      "waiting: accepted, it is installed");
            }
        }
    }
}

/* A ticked screen that is unplugged while Setup runs again is not forgotten:
   the next window has it ticked, and so does the next /yes /upgrade. The run
   while it is away asks in the window, asks nothing, or drops the kind, which
   ends the request. */
static void t_kinds_waiting_away(void)
{
    int rc, way, n;
    for (n = 0; n < 6; n++) {
        way = n % 3;
        base(0);
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
        reset_opt();
        rc = run();
        CHECK(rc == 4 && file_has(REC, "Waiting=64\r\n"), "away: recorded as waiting");
        start_again();
        usb_plugged = 0;
        fake_unplug(&fk, UDEV);
        reset_opt();
        if (way == 1) {
            opt.yes = 0;
            opt.upgrade = 1;
            tick_found = 0;
            conn_name = "-";           /* the window as it is: no row touched */
        } else if (way == 2) {
            opt.sw.drop = K_TOUCH;
            opt.sw.seen_drop = 1;
        }
        run();
        tick_found = 1;
        conn_name = 0;
        CHECK(file_has(REC, "Waiting=64\r\n") == (way != 2), "away: the mark stays unless the kind is dropped");
        CHECK(way != 1 || !file_has(REC, "Unresolved"), "away: the window's run leaves nothing undone");
        start_again();
        wdmkit();
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
        reset_opt();
        opt.upgrade = 1;
        if (n < 3) {
            opt.yes = 0;
            tick_found = 0;
            conn_name = "-";
        }
        rc = run();
        tick_found = 1;
        conn_name = 0;
        CHECK(ended(rc) && usb_ours() == (way != 2), "away: connected again, it starts ticked and is installed");
    }
}

/* The power goes during a run in which the user cleared a waiting screen: a
   later unattended run does not bring it. */
static void t_kinds_cut_unticked(void)
{
    unsigned long k;
    int crashed = 1, tried = 0, bad = 0;
    for (k = 1; crashed && k < 4000; k++) {
        base(0);
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
        reset_opt();
        run();
        start_again();
        wdmkit();
        reset_opt();
        opt.yes = 0;
        opt.upgrade = 1;
        tick_found = 0;
        conn_name = "USB touch screen";
        conn_tick = 0;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        conn_name = 0;
        tick_found = 1;
        fake_power_on(&fk);
        start_again();
        if (!crashed) break;
        if (!file_has(REC, "Phase=applying")) continue;
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        reset_opt();
        run();
        if (usb_ours() && bad++ < 5)
            fprintf(stderr, "  stop at change %lu: /yes installed the cleared screen\n%s\n", k, out);
    }
    CHECK(tried > 5 && !bad, "a stopped run: /yes leaves the cleared screen out");
}

#endif

/* The last touch row cleared, and the power goes at any change of that run:
   a later unattended update brings no driver for a serial screen in its
   place. */
static void t_kinds_cut_last_touch(void)
{
    unsigned long k;
    int crashed = 1, applying = 0, bad = 0;
    for (k = 1; crashed && k < 4000; k++) {
        base(0);
#ifdef S9X_FAMILY_95
        wdmkit();
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
#else
        kit_app();
        touch_screen("000D_U:0004");
#endif
        reset_opt();
        run();
        if (k == 1) CHECK(file_has(REC, "TOUCH:USB_TOUCH"), "last touch: the screen is installed");
        start_again();
        reset_opt();
        opt.yes = 0;
        tick_found = 0;
        conn_name = "USB touch screen";
        conn_tick = 0;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        conn_name = 0;
        tick_found = 1;
        if (!crashed) break;
        fake_power_on(&fk);
        start_again();
        /* A cut before the choice is in the record leaves the old choice,
           with its screen. */
        if (file_has(REC, ",TOUCH,") || file_has(REC, "Kinds=TOUCH,")) {
            if (!file_has(REC, "Phase=applying")) continue;
        }
        if (file_has(REC, "Phase=applying")) applying++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        reset_opt();
        opt.upgrade = 1;
        run();
        if ((file_has(REC, "SERIAL_TOUCH") || strstr(out, "serial touch")) && bad++ < 5)
            fprintf(stderr, "  stop at change %lu: a serial driver was planned\n%s\n", k, out);
    }
    CHECK(applying > 5 && !bad, "last touch: cut, no serial driver");
}

/* The choice is in the record before anything is placed. A run with a later
   kit is stopped at every change; what is checked is each stop after which
   the record changed or a file of the kit was placed.
   way 0: the device's row left clear on a first install; 1: left clear over
   an installation; 2: ticked over an installation; 3 (Windows 95): a row that
   waited, cleared. A run without questions then takes what was ticked and
   not what was left clear. */
/* The choice the record holds, as Setup reads it. */
static void rec_choice(char *out, unsigned size)
{
    struct s9x_rec r;
    memset(&r, 0, sizeof(r));
    out[0] = 0;
    if (s9x_rec_read(&sys, REC, &r) != S9X_OK) return;
    _snprintf(out, size - 1, "%s|%s|%s|%s|%s|%s", r.phase ? r.phase : "", r.kinds ? r.kinds : "",
              r.declined ? r.declined : "", r.off ? r.off : "", r.waiting ? r.waiting : "",
              r.wait_for ? r.wait_for : "");
    out[size - 1] = 0;
    s9x_rec_free(&sys, &r);
}

static void t_kinds_cut_choice(void)
{
#ifdef S9X_FAMILY_95
    static const char row[] = "USB touch screen";
    const int ways = 4;
#else
    static const char row[] = "USB game pad";
    const int ways = 3;
#endif
    int way;
    for (way = 0; way < ways; way++) {
        unsigned long k;
        int crashed = 1, tried = 0, bad = 0, shown = 0;
        static char before[600], after[600];
        for (k = 1; crashed && k < 6000; k++) {
            usb_base();
            kit_app();
            if (way == 3) {
                base(0);
                kit_app();
                fake_device(&fk, UDEV, UIDS, 1);
                usb_plugged = 1;
                reset_opt();
                run();
                start_again();
#ifdef S9X_FAMILY_95
                wdmkit();
#endif
            } else if (way) {
                usb_plugged = 0;
                fake_unplug(&fk, UDEV);
                reset_opt();
                run();
                start_again();
                fake_device(&fk, UDEV, UIDS, 1);
                usb_plugged = 1;
            }
            kit_file("RDCHID.VXD", "RDCHID VxD 2.0");
            kit_sums();
            rec_choice(before, sizeof(before));
            reset_opt();
            opt.yes = 0;
            tick_found = way == 0;
            conn_name = row;
            conn_tick = way == 2;
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            conn_name = 0;
            tick_found = 1;
            if (!crashed) break;
            fake_power_on(&fk);
            start_again();
            /* Before the record changed and before a file was placed, nothing
               of the run is there. */
            if ((!there(INST "\\PKG\\RDCHID.VXD") || file_is(INST "\\PKG\\RDCHID.VXD", "RDCHID VxD 1.0")) &&
                (rec_choice(after, sizeof(after)), !strcmp(before, after)))
                continue;
            tried++;
            /* The next window shows the tick. */
            if (way == 2 && !shown++) {
                fake_delete(&fk, INST "\\RDCHSET.LCK");
                reset_opt();
                opt.yes = 0;
                tick_found = 0;
                click_cancel = 1;
                run();
                click_cancel = 0;
                tick_found = 1;
                if (!strstr(seen_on, row)) {
                    bad++;
                    fprintf(stderr, "  way 2, stop at change %lu: the tick is not shown\n", k);
                }
            }
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            reset_opt();
            opt.upgrade = way == 2 ? 1 : opt.upgrade;
            run();
            if (usb_ours() != (way == 2) && bad++ < 5)
                fprintf(stderr, "  way %d, stop at change %lu: /yes and the row disagree\n%s\n", way, k, out);
        }
        CHECK(tried > 5 && !bad, "cut choice: the choice holds");
    }
}

/* A row cleared, the power cut before the device was given back, then ticked
   again on the page and the power cut a second time: the tick is in the
   record, so a run without questions does not take the device away. */
static void t_kinds_cut_ticked_again(void)
{
#ifdef S9X_FAMILY_95
    static const char row[] = "USB touch screen";
#else
    static const char row[] = "USB game pad";
#endif
    static char before[600], after[600];
    unsigned long first, k;
    int crashed = 1, tried = 0, bad = 0, upgrade;
    for (first = 1; first < 4000; first++) {
        usb_base();
        reset_opt();
        run();
        start_again();
        reset_opt();
        opt.yes = 0;
        tick_found = 0;
        conn_name = row;
        conn_tick = 0;
        fk.crash_after = first;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        conn_name = 0;
        tick_found = 1;
        fake_power_on(&fk);
        start_again();
        /* The first stop with the row recorded as cleared and the device
           still ours. */
        if (!crashed || (!file_has(REC, "Off=0\r\n") && usb_ours() && there(UDRV))) break;
    }
    CHECK(crashed && first < 4000, "ticked again: a stop with the row cleared and the device still ours");
    for (upgrade = 0; upgrade < 2; upgrade++)
    for (crashed = 1, k = 1; crashed && k < 4000; k++) {
        unsigned long j;
        usb_base();
        reset_opt();
        run();
        start_again();
        reset_opt();
        opt.yes = 0;
        tick_found = 0;
        conn_name = row;
        conn_tick = 0;
        fk.crash_after = first;
        fk.changes = 0;
        run();
        fake_power_on(&fk);
        start_again();
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        kit_file("RDCHID.VXD", "RDCHID VxD 2.0");
        kit_sums();
        rec_choice(before, sizeof(before));
        reset_opt();
        opt.yes = 0;
        conn_name = row;
        conn_tick = 1;
        j = k;
        fk.crash_after = j;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        conn_name = 0;
        tick_found = 1;
        if (!crashed) break;
        fake_power_on(&fk);
        start_again();
        /* From the first stop on that left the tick in the record. */
        rec_choice(after, sizeof(after));
        if (!strcmp(before, after)) continue;
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        reset_opt();
        if (upgrade) opt.upgrade = 1;
        run();
        if ((!usb_ours() || !there(UDRV)) && bad++ < 5)
            fprintf(stderr, "  second stop at change %lu: /yes took the ticked device away\n%s\n", k, out);
    }
    CHECK(tried > 5 && !bad, "ticked again: the tick holds");
}

/* The page of a run of the user, a row of it clicked (tick) or none (row 0). */
static int page_run(const char *row, int tick)
{
    int rc;
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    conn_name = row;
    conn_tick = tick;
    rc = run();
    conn_name = 0;
    tick_found = 1;
    return rc;
}

/* The row's device installed, its row cleared, and the power cut once the
   record has the choice and before the device is given back. */
static int cleared_and_cut(const char *row)
{
    static char before[600], after[600];
    unsigned long k;
    for (k = 1; k < 400; k++) {
        usb_base();
        reset_opt();
        run();
        start_again();
        rec_choice(before, sizeof(before));
        fk.crash_after = k;
        fk.changes = 0;
        page_run(row, 0);
        if (!fk.crashed) return 0;
        fake_power_on(&fk);
        start_again();
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        rec_choice(after, sizeof(after));
        if (strcmp(before, after)) return usb_ours();
    }
    return 0;
}

/* What the user chose on the Devices page outlives a stop, a failed run, a
   damaged package and a device that is away. */
static void t_choice_outlives(void)
{
#ifdef S9X_FAMILY_95
    static const char row[] = "USB touch screen";
#else
    static const char row[] = "USB game pad";
#endif
    static char before[600], after[600];
    unsigned long k;
    int rc;

    /* The next page shows the row clear, and Next takes the device out. */
    CHECK(cleared_and_cut(row), "kept choice: cleared, cut, the device still ours");
    page_run(0, 0);
    CHECK(!strstr(seen_on, row), "kept choice: the row is shown clear");
    CHECK(!usb_ours() && !file_has(REC, "Off=0\r\n"), "kept choice: accepted, the device goes and stays cleared");

    /* Ticked again, the power cut again, and the device unplugged: the tick
       waits for it. */
    for (k = 1; k < 400; k++) {
        CHECK(cleared_and_cut(row), "kept tick: cleared, cut, the device still ours");
        rec_choice(before, sizeof(before));
        fk.crash_after = k;
        fk.changes = 0;
        page_run(row, 1);
        rc = fk.crashed;
        fake_power_on(&fk);
        start_again();
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        rec_choice(after, sizeof(after));
        if (!rc || strcmp(before, after)) break;
    }
    CHECK(rc && k < 400, "kept tick: a stop with the tick in the record");
    fake_unplug(&fk, UDEV);
    usb_plugged = 0;
    reset_opt();
    opt.upgrade = 1;
    run();
    start_again();
    CHECK(file_has(REC, ":USB_"), "kept tick: it waits while the device is away");
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(usb_ours(), "kept tick: the device is set up when it is back");

    /* A run that clears the row and fails is undone, but not the choice. */
    usb_base();
    kit_app();
    reset_opt();
    run();
    start_again();
    fake_delete(&fk, INST "\\RDCHCF32.EXE");
    strcpy(fk.fail_copy, INST "\\RDCHCF32.~EX");
    rc = page_run(row, 0);
    CHECK(rc == 2 && usb_ours(), "failed run: undone, the device is still ours");
    CHECK(!file_has(REC, "Off=0\r\n") && !file_has(REC, "Phase=applying"), "failed run: the cleared row stays recorded");
    fk.fail_copy[0] = 0;
    reset_opt();
    run();
    CHECK(!usb_ours(), "failed run: a run without questions takes the device out");

#ifdef S9X_FAMILY_95
    /* A package whose file for the waiting row is damaged. */
    base(0);
    fake_device(&fk, UDEV, UIDS, 1);
    usb_plugged = 1;
    reset_opt();
    run();
    start_again();
    CHECK(file_has(REC, "TOUCH:USB_TOUCH") && !usb_ours(), "damaged package: the screen waits");
    fake_text(&fk, KIT "\\RDCTOUCH.SYS", "damaged");
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(file_has(REC, "TOUCH:USB_TOUCH"), "damaged package: it waits still");
    kit_file("RDCTOUCH.SYS", "touch minidriver");
    wdmkit();
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(usb_ours(), "damaged package: a whole one sets it up");
#endif
}

static void blind_base(void);

/* The row of an I2C bus nobody can look at stands for three connections, and
   the record's routes name the one that was asked for. */
static void t_choice_outlives_blind(void)
{
    static const char row[] = "&I2C touch pad, mouse or touch screen";
    static char before[600], after[600];
    unsigned long k;
    int undone;

    for (undone = 0; undone < 2; undone++) {
        for (k = 1; k < 400; k++) {
            blind_base();
            reset_opt();
            add_kinds(RK_BIT(RK_K_TOUCHPAD));
            run();
            start_again();
            first_start();
            rec_choice(before, sizeof(before));
            if (undone) {
                fake_delete(&fk, INST "\\RDCHCF32.EXE");
                strcpy(fk.fail_copy, INST "\\RDCHCF32.~EX");
            } else fk.crash_after = k;
            fk.changes = 0;
            page_run(row, 0);
            fk.fail_copy[0] = 0;
            fake_power_on(&fk);
            start_again();
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            rec_choice(after, sizeof(after));
            if (undone || strcmp(before, after)) break;
        }
        CHECK(k < 400 && there(SYS "\\PLAT.VXD"), "blind bus: cleared, stopped, the driver still there");
        /* The fake system's undo loses a file's version, Windows does not. */
        fake_version(&fk, SYS "\\PLAT.VXD", 0x00000003UL, 0);
        seen_on[0] = 0;
        page_run("-", 0);
        CHECK(seen_on[0] && !strstr(seen_on, row), "blind bus: the row is shown clear");
        CHECK(!file_has(REC, "KEYBOARD:I2C") && !file_has(REC, "TOUCH:I2C") && !file_has(REC, "Off=0\r\n"),
              "blind bus: nothing nobody chose is added");
        bus_there = 0;
    }
}

/* A first run with one row ticked: what a later run without questions does
   with a device plugged in since is the same after a stop as after its end. */
static void t_first_run_stopped(void)
{
    int cut, took[2];
    for (cut = 0; cut < 2; cut++) {
        usb_base();
        fake_unplug(&fk, UDEV);
        usb_plugged = 0;
        reset_opt();
        opt.yes = 0;
        if (cut) {
            unsigned long k;
            for (k = 1; k < 400; k++) {
                usb_base();
                fake_unplug(&fk, UDEV);
                usb_plugged = 0;
                reset_opt();
                opt.yes = 0;
                fk.crash_after = k;
                fk.changes = 0;
                run();
                fake_power_on(&fk);
                if (file_has(REC, "Phase=applying")) break;
            }
            CHECK(k < 400, "first run: a stop with the choice recorded");
        } else {
            run();
        }
        start_again();
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        fake_device(&fk, UDEV, UIDS, 1);
        usb_plugged = 1;
        reset_opt();
        run();
        took[cut] = usb_ours();
    }
    CHECK(took[0] == took[1], "first run: the same after a stop as after its end");
}

/* The port may be set after the installation: without one the row can be
   selected and says so, and the driver is installed for it. */
static void t_kinds_serial_later(void)
{
    int rc;
    base(0);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0,
          "serial later: no port and no screen: the row says what to set");
    reset_opt();
    only_kinds(K_TOUCH);
    rc = run();
    CHECK(rc == 3 && file_has(REC, "TOUCH:SERIAL_TOUCH") && there(SYS "\\RDCHID.VXD") && there(SYS "\\RDCMOU.DRV") &&
          there(INST "\\RDCHCF32.EXE") && !ps2_ours() && touch_value() == 1 && !file_has(REC, "Unresolved"),
          "serial later: selected without a port, installed whole");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(strstr(out, "[x] Touch screens and pens - Not found") != 0,
          "serial later: the ticked row says it too");
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && file_has(REC, "TOUCH:SERIAL_TOUCH") && there(SYS "\\RDCHID.VXD") &&
          strstr(out, "[x] Touch screens and pens - Installed") != 0, "serial later: a run after it keeps the route");
    fake_reg_str(&fk, WINHID, "SerialTouch", "COM2");
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && file_has(REC, "TOUCH:SERIAL_TOUCH") && reg_is(WINHID, "SerialTouch", "COM2"),
          "serial later: the port set since stays");
    reset_opt();
    opt.uninstall = 1;
    opt.purge = 1;
    rc = run();
    start_again();
    CHECK(ended(rc) && !removal_left(), "serial later: the removal takes it out");

    /* A serial screen needs our mouse driver. */
    base(0);
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    add_kinds(K_TOUCH);
    rc = run();
    CHECK(rc == 3 && strstr(out, "[-] Touch screens and pens - Not available: SYSTEM.INI names another mouse driver.") != 0 &&
          !file_has(REC, "SERIAL_TOUCH"), "serial later: not beside another product's mouse driver");

    /* A port in the registry already: nothing to be told. */
    base(0);
    fake_reg_str(&fk, WINHID, "SerialTouch", "COM1");
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Cannot be detected. Select it if the device is connected.") != 0,
          "serial later: not with a port set");
#ifdef S9X_FAMILY_95
    /* A USB screen that waits is what the row is for: no serial route comes with it. */
    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    fake_device(&fk, UDEV, UIDS, 1);
    rc = run();
    CHECK(rc == 4 && !file_has(REC, "SERIAL_TOUCH") && !there(SYS "\\RDCHID.VXD"),
          "serial later: not for a USB screen that waits");
#else
    CHECK(strstr(out, "Serial touch screens need a COM port") == 0, "serial later: the old reason is gone");
    base(0);
    strcpy(env.version_number, "4.90.3000");
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Touch screens and pens - Not found") != 0,
          "serial later: on Me too");
#endif
}

/* The only pointer changes from a serial touch screen to an I2C mouse and
   back, stopped at each change: Windows always starts with one of them, so
   touch is never off while the I2C controller is not on the bus driver. The
   bus stays for touch screens, as an I2C screen behind a controller alone
   cannot be listed. */
static void t_kinds_only_pointer(void)
{
    unsigned long k;
    int way, bad = 0, tried = 0;
    for (way = 0; way < 2; way++) {
        unsigned from = way ? K_MOUSE : K_TOUCH, to = way ? K_TOUCH : K_MOUSE;
        for (k = 1; k < 4000; k++) {
            int crashed, rc, touch, bus;
            base(1);
#ifdef S9X_FAMILY_95
            wdmkit();
#endif
            fake_reg_delete_tree(&fk, 0, ENUM_PS2);
            /* A controller there at the first run for touch would be bound
               for an I2C screen, which cannot be listed: it comes with the
               mouse. */
            if (way) fake_device(&fk, LPSS, LPSS_IDS, 1);
            fake_reg_str(&fk, WINHID, "SerialTouch", "COM1");
            only_kinds(from);
            run();
            restart_windows();
            if (k == 1)
                CHECK((touch_value() == 0) == way && lpss_ours() == way, "only pointer: the first one served alone");
            if (!way) fake_device(&fk, LPSS, LPSS_IDS, 1);
            reset_opt();
            only_kinds(to);
            fk.crash_after = k;
            fk.changes = 0;
            rc = run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            touch = touch_value() != 0;
            bus = lpss_ours() && whole(SYS "\\PLAT.VXD");
            if (!whole(SYS "\\RDCHID.VXD") || (!touch && !bus)) {
                if (bad++ < 4) fprintf(stderr, "  way %d stopped at change %lu: no pointer\n", way, k);
            }
            if (crashed) {
                tried++;
                continue;
            }
            CHECK(ended(rc) && touch == way && bus, "only pointer: the change completed");
            break;
        }
    }
    CHECK(tried > 40 && !bad, "only pointer changed, stopped anywhere: Windows starts with one of the two");
}

/* The I2C bus beside a PS/2 pointing device that hides it: for a pointer
   kind named with /ADD:, and kept from the record. */
static void t_kinds_i2c_asked(void)
{
    int rc;
    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    bus_there = 1;
    rc = run();
    CHECK(rc == 3 && ps2_ours() && !there(SYS "\\PLAT.VXD") && !file_has(REC, "I2C_POINTER"),
          "i2c asked: not without the switch");
    start_again();
    reset_opt();
    add_kinds(K_PAD);
    rc = run();
    CHECK(ended(rc) && ps2_ours() && lpss_ours() && there(SYS "\\PLAT.VXD") && file_has(REC, "TOUCHPAD:I2C_POINTER") &&
          !file_has(REC, "MOUSE:I2C_POINTER") && file_has(REC, "MOUSE:PS2_POINTER"), "i2c asked: both buses");
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && ps2_ours() && lpss_ours() && file_has(REC, "TOUCHPAD:I2C_POINTER"), "i2c asked: kept by a run without it");
    start_again();
    reset_opt();
    drop_kinds(K_PAD);
    rc = run();
    CHECK(ended(rc) && ps2_ours() && !lpss_ours() && !there(SYS "\\PLAT.VXD") && !file_has(REC, "I2C_POINTER"),
          "i2c asked: goes with the kind");

    base(1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    synaptics_id();
    add_kinds(K_MOUSE);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - Found: PS/2 touch pad") != 0 &&
          strstr(out, "[x] Mice - I2C controller found. Cannot be detected.") != 0, "i2c asked: the row claims no device");
}

#ifdef S9X_FAMILY_95
static void t_kinds_serial(void)
{
    int rc;
    base(0);
    fake_reg_str(&fk, WINHID, "SerialTouch", "COM1");
    only_kinds(K_TOUCH);
    rc = run();
    /* The serial screen finishes the row: its hosted USB route, which needs
       rdc-winwdm, waits for nothing. */
    CHECK(rc == 3 && !strstr(out, "Not installed now") && !file_has(REC, "Unresolved=1") &&
          file_has(REC, "TOUCH:SERIAL_TOUCH") && there(SYS "\\RDCHID.VXD") && there(SYS "\\RDCMOU.DRV") &&
          !ps2_ours() && !there(SYS "\\RDCWHL.EXE") && touch_value() == 1, "serial: a configured port brings the driver");
    CHECK(there(INST "\\RDCHCF32.EXE"), "serial: with the calibration program");
}
#endif

/* The dialog's clicks. */
static void t_kinds_dialog(void)
{
    char *before, *after;
    int rc;
    base(0);
    before = fake_snapshot(&fk);
    opt.yes = -1;
    click_shown = 0;
    click_cancel = 1;
    clicks = K_PAD;
    rc = run();
    after = fake_snapshot(&fk);
    CHECK(rc == 1 && click_shown == 1 && !strcmp(before, after), "dialog: Cancel changes nothing");
    free(before);
    free(after);
    click_cancel = 0;
    rc = run();
    CHECK(rc == 3 && line_in_rec("Kinds", "MOUSE,SETTINGS") && line_in_rec("Declined", "TOUCHPAD") &&
          reg_is(WINHID, "Options", "/NOTP"), "dialog: a cleared row is left out");
    start_again();
    reset_opt();
    opt.yes = -1;
    clicks = K_PAD | K_MOUSE | K_KBD; /* a greyed row takes no click */
    rc = run();
    CHECK(ended(rc) && line_in_rec("Kinds", "TOUCHPAD,SETTINGS") && line_in_rec("Declined", "MOUSE"),
          "dialog: a row ticked, one cleared, a greyed one left");
    start_again();
    reset_opt();
    opt.yes = -1;
    clicks = K_PAD | K_SET;
    rc = run();
    start_again();
    CHECK(ended(rc) && strstr(out, "Result: 3") && !rec_present() && !removal_left(), "dialog: every row cleared is the removal");
    clicks = 0;
    base(0);
    opt.yes = -1;
    clicks = K_PAD | K_MOUSE | K_SET;
    CHECK(run() == 1 && !rec_present(), "dialog: every row cleared on a first run is refused");
    clicks = 0;
    /* The program a kind needs: locked it takes no click, and a tick the
       lock gave is no request once the kind is cleared again. */
    {
        static const int locked[] = { RK_K_SETTINGS, UROW, -1 };
        static const int given[] = { UROW, RK_K_SETTINGS, UROW, UROW, -1 };
        usb_base();
        opt.yes = -1;
        click_order = locked;
        run();
        CHECK(line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS"), "dialog: a locked row takes no click");
        usb_base();
        opt.yes = -1;
        click_order = given;
        run();
        CHECK(line_in_rec("Kinds", "TOUCHPAD,MOUSE") && !there(INST "\\RDCHCF32.EXE"),
              "dialog: a lock's tick goes with the lock");
        click_order = 0;
    }
    /* Back from the plan shows the rows again; the removal an empty choice
       asked for goes with it. */
    base(0);
    opt.yes = -1;
    click_shown = 0;
    back_times = 2;
    CHECK(run() == 3 && click_shown == 3 && rec_present(), "dialog: back to the rows and on");
    base(0);
    run();
    reset_opt();
    opt.yes = -1;
    clicks = K_PAD | K_MOUSE | K_SET;
    click_shown = 0;
    back_times = 1;
    CHECK(ended(run()) && click_shown == 2 && rec_present(), "dialog: back from a removal keeps the installation");
    clicks = 0;
    back_times = 0;
    /* Not in a run that does not ask. */
    click_shown = 0;
    base(0);
    run();
    reset_opt();
    opt.yes = -1;
    opt.vxdonly = 1;
    run();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    run();
    CHECK(!click_shown, "dialog: not with /yes, /vxdonly or /uninstall");
}

/* A device on the older platform input refuses the install, also when no
   kind selected would touch it. */
static void t_kinds_old_platform(void)
{
    kinds_base();
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "PLAT.VXD");
    only_kinds(UKIND | K_SET);
    CHECK(run() == 5 && !rec_present(), "older platform input: refused whatever is chosen");
}

static void t_kinds_purge(void)
{
    int way, keep, rc, gone;
    /* keep: the pointer kinds alone are left out. Where the USB row needs
       the driver (95), it and its settings then stay, purge or not. */
    for (keep = 0; keep < 1 + USB_DRIVER; keep++)
        for (way = 0; way < 2; way++) {
            usb_base();
            run();
            start_again();
            fake_reg_str(&fk, WINHID, "SeedPurge", "1");
            reset_opt();
            gone = !(USB_DRIVER && keep);
            drop_kinds(K_PAD | K_MOUSE | (USB_DRIVER && !keep ? UKIND : 0));
            if (way) opt.purge = 1;
            rc = run();
            CHECK(ended(rc) && usb_ours() == !(USB_DRIVER && !keep) && there(SYS "\\RDCHID.VXD") == !gone &&
                      reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") == !gone &&
                      fake_key_exists(&fk, 0, WINHID) == !(gone && way) && there(INST "\\RDCHCF32.EXE"),
                  "purge: a driver that goes with its kinds takes its settings only when asked");
            if (USB_DRIVER && keep)
                CHECK(whole(UDRV) && whole(SYS "\\RDCMOU.DRV") &&
                          file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv") &&
                          reg_is(WINHID, "SeedPurge", "1"),
                      "purge: a screen kept keeps its driver, the mouse driver and the settings");
            if (USB_DRIVER && !keep) {
                char path[300];
                sprintf(path, "Enum\\%s", UDEV);
                CHECK(!file_has(REC, "TOUCH:USB_TOUCH") && reg_absent(path, "Driver") && !there(UDRV),
                      "purge: the screen left out is Windows' to find again and its driver is gone");
            }
        }
}

static void t_kinds_all_off(void)
{
    char *before, *after;
    int rc;
    base(0);
    before = fake_snapshot(&fk);
    run();
    reset_opt();
    opt.purge = 1;
    drop_kinds(K_PAD);
    CHECK(run() == 3 && ps2_ours() && fake_key_exists(&fk, 0, WINHID), "all off: /purge keeps the settings of a driver that stays");
    reset_opt();
    opt.purge = 1;
    opt.sw.seen_drop = opt.sw.drop_all = 1;
    rc = run();
    CHECK(rc == 3 && strstr(out, "No items are selected. This removes RDC WinHID."), "all off: the removal, said so");
    after = fake_snapshot(&fk);
    CHECK(!strcmp(before, after), "all off: the originals are back exactly");
    if (strcmp(before, after)) show_diff(before, after);
    free(before);
    free(after);
}

/* The SMBus controller belongs to touch pads alone. */
static void t_kinds_smbus(void)
{
    char key[300], saved[600];
    int rc;
    sprintf(key, "Enum\\%s", SMB);
    base(0);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    run();
    CHECK(!reg_absent(key, "Driver") && file_has(REC, "TOUCHPAD:SMB_PAD"), "smbus: bound for touch pads");
    start_again();
    reset_opt();
    drop_kinds(K_PAD);
    rc = run();
    CHECK(ended(rc) && reg_absent(key, "Driver") && !file_has(REC, "SMB_PAD") && !file_has(REC, SMB) && ps2_ours(),
          "smbus: given back with touch pads left out, the mouse kept");

    /* Its original can be bound by the helper only: held, then finished. */
    base(1);
    fake_text(&fk, WIN "\\INF\\SMBVEND.INF", smbvend);
    fake_device(&fk, SMB, "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05", 1);
    fake_device(&fk, LPSS, LPSS_IDS, 1);
    add_kinds(K_PAD);
    run();
    sprintf(saved, "[SMBus1]\r\nInstance=%s\r\nState=bound\r\nInf=SMBVEND.INF\r\nDriver=SMBVEND.VXD\r\n"
                   "Section=SMBUS_DRV\r\n\r\n", SMB);
    s9x_write_safe(&sys, INST "\\RDCHSMB.INI", saved, strlen(saved));
    start_again();
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    strcpy(fk.fail_size, WIN "\\INF\\SMBVEND.INF");
    reset_opt();
    only_kinds(UKIND);
    rc = run();
    CHECK(rc == 4 && there(SYS "\\RDCHID.VXD") && there(SYS "\\PLAT.VXD") && file_has(REC, "TOUCHPAD:SMB_PAD"),
          "smbus: a controller that cannot be given back keeps the driver and the bus");
    fk.fail_size[0] = 0;
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && there(SYS "\\RDCHID.VXD") == USB_DRIVER && !there(SYS "\\PLAT.VXD") &&
          !file_has(REC, "SMB_PAD"), "smbus: the next run finishes it");
    {
        char drv[200], cls[300], v[200];
        CHECK(fake_reg_get_str(&fk, key, "Driver", drv, sizeof(drv)) && sprintf(cls, CLASS "%s", drv) &&
                  fake_reg_get_str(&fk, cls, "DevLoader", v, sizeof(v)) && !_stricmp(v, "SMBVEND.VXD") &&
                  reg_is(cls, "InfPath", "SMBVEND.INF") && reg_is(cls, "InfSection", "SMBUS_DRV"),
              "smbus: the controller is back on its vendor's driver, INF and section");
    }
    CHECK(usb_ours() && whole(UDRV) && (!USB_DRIVER || (there(SYS "\\RDCMOU.DRV") && reg_is(VXD_REG, "StaticVxD", "RDCHID.VXD") &&
                                         file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"))),
          "smbus: the USB device keeps its driver and what it needs");
    if (!ended(rc)) fprintf(stderr, "%s", out);
}

/* The record: an older one without the choice, a first install that never
   finished, the reduced retry, another product's mouse driver. */
static void t_kinds_record(void)
{
    unsigned stop;
    struct s9x_rec r;
    int rc;
    base(0);
    run();
    start_again();
    s9x_rec_read(&sys, REC, &r);
    s9x_set(&sys, &r.kinds, 0);
    s9x_set(&sys, &r.routes, 0);
    s9x_rec_write(&sys, REC, &r);
    s9x_rec_free(&sys, &r);
    fk.live_allocs = 0;
    reset_opt();
    opt.upgrade = 1;
    rc = run();
    CHECK(ended(rc) && line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS") && ps2_ours() && there(INST "\\RDCHCF32.EXE"),
          "record: without the choice, the kinds its bindings show");

    /* /upgrade adds nothing by itself; it says what it found. */
    fake_device(&fk, UDEV, UIDS, 1);
    start_again();
    reset_opt();
    opt.upgrade = 1;
    rc = run();
#ifdef S9X_FAMILY_95
    CHECK(ended(rc) && !there(UDRV), "record: /upgrade keeps the recorded kinds");
#else
    CHECK(ended(rc) && !there(UDRV) && strstr(out, "[ ] Game pads - Found, not installed"),
          "record: /upgrade keeps the recorded kinds");
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && usb_ours() && line_in_rec("Kinds", "TOUCHPAD,MOUSE,GAMEPAD,SETTINGS"),
          "record: a run without it adds what is found now");
#endif
    start_again();
    reset_opt();
    opt.vxdonly = 1;
    drop_kinds(K_MOUSE);
    CHECK(run() == 1, "record: the reduced retry takes no choice");

    /* A first install that stopped made no choice yet: the run after it
       starts as a first one. */
    for (stop = 1; ; stop++) {
        base(0);
        fk.crash_after = stop;
        run();
        fake_power_on(&fk);
        start_again();
        s9x_rec_read(&sys, REC, &r);
        if (r.exists || stop == 4000) break;
        s9x_rec_free(&sys, &r);
    }
    CHECK(r.exists && !r.kinds && s9x_ieq(r.phase, "applying"), "record: a stopped first install has no choice");
    s9x_rec_free(&sys, &r);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS") && there(INST "\\RDCHCF32.EXE"),
          "record: the run after it installs what a first one does");
    /* A stopped change leaves the choice before it. */
    start_again();
    reset_opt();
    drop_kinds(K_PAD);
    fk.crash_after = 30;
    fk.changes = 0;
    run();
    fake_power_on(&fk);
    s9x_rec_read(&sys, REC, &r);
    CHECK(s9x_ieq(r.phase, "applying") && s9x_ieq(r.kinds, "TOUCHPAD,MOUSE,SETTINGS") && !r.declined,
          "record: a stopped change keeps the choice before it");
    s9x_rec_free(&sys, &r);

    base(0);
    opt.vxdonly = 1;
    rc = run();
    CHECK(rc == 3 && line_in_rec("Kinds", "TOUCHPAD,MOUSE,SETTINGS") && !file_has(REC, "Routes=") && !ps2_ours() &&
          there(SYS "\\RDCHID.VXD"), "record: a VxD-only first run records the choice and no route");
    start_again();
    reset_opt();
    opt.upgrade = 1;
    rc = run();
    CHECK(ended(rc) && ps2_ours() && there(INST "\\RDCHCF32.EXE"), "record: the full run after it installs it");

    base(0);
    run();
    start_again();
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    reset_opt();
    run();
    CHECK(ps2_ours() && there(SYS "\\RDCMOU.DRV") && there(INST "\\RDCHCF32.EXE") && file_has(REC, "MOUSE:PS2_POINTER"),
          "record: another product's mouse driver since: nothing of the install is taken out");
}

/* A stop at every change of a kind change, both ways: Windows starts, with
   a keyboard and a pointer. Way 0: the same run again completes it, way 1:
   a run with no choice ends in the kinds before it or the new ones, way 2:
   nothing; and then the remover brings the originals back (record 0011
   section 3.5.9). Each stop goes one way, and the registry and disk the
   test runs with take the next one, so that all are tried. */
static const char *kinds_stop(unsigned from, unsigned to, int variant)
{
    const char *why = start_broken();
    int rc;
    if (!why && lpss_ours() && !there(SYS "\\PLAT.VXD")) why = "the I2C controller on PLAT.VXD without it";
    if (why) return why;
    if (variant == 0) {
        reset_opt();
        only_kinds(to);
        rc = run();
        start_again();
        if (!ended(rc)) return "the change again did not complete";
        why = start_broken();
        if (!why) why = kinds_wrong(to);
        if (why) return why;
    } else if (variant == 1) {
        reset_opt();
        opt.upgrade = 1;
        rc = run();
        start_again();
        if (!ended(rc)) return "Setup with no choice did not complete";
        if (kinds_wrong(from) && kinds_wrong(to)) {
            fprintf(stderr, "  not the old (%s) nor the new (%s)\n", kinds_wrong(from), kinds_wrong(to));
            return "neither choice is installed";
        }
    }
    if (!rec_readable()) return "no record";
    remove_all();
    rc = run();
    start_again();
    if (!ended(rc)) return "the removal did not complete";
    if (whole(SYS "\\PLAT.VXD") || lpss_ours()) return "the I2C bus driver stayed";
    return removal_left();
}

static void t_kinds_interrupted(void)
{
    static const unsigned sets[][2] = {
        { K_PAD | K_MOUSE | K_SET, K_OTHER },
        { K_OTHER, K_PAD | K_MOUSE | K_SET },
        { K_PAD | K_MOUSE | K_SET, K_MOUSE },
        { K_PAD | K_PS2, K_PAD | K_SET },
        { K_PAD | K_PS2, K_BUS }
    };
    unsigned long k;
    unsigned i, mode = fake_lazy ? 1 : fake_undead ? (unsigned)fake_undead + 1 : 0;
    int tried = 0, bad = 0;
    for (i = 0; i < sizeof(sets) / sizeof(sets[0]); i++) {
        /* The first two pairs change everything; the others are a part. */
        if (i > 1 && mode != 1 && mode != 2) continue;
        for (k = 1; k < 4000; k++) {
            const char *why;
            int crashed, way = (int)((k + mode) % 3);
            kinds_base();
            only_kinds(sets[i][0]);
            run();
            start_again();
            reset_opt();
            only_kinds(sets[i][1]);
            strcpy(fk.tear_dir, "C:\\");
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            fk.tear_dir[0] = 0;
            start_again();
            if (!crashed) break;
            tried++;
            why = kinds_stop(sets[i][0], sets[i][1], way);
            if (why && bad++ < 4)
                fprintf(stderr, "  %02x to %02x stopped at change %lu, way %d: %s\n%s", sets[i][0], sets[i][1],
                        k, way, why, out);
        }
    }
    printf("  kind changes: %d stops\n", tried);
    CHECK(tried > 300, "kind change: stopped at every change");
    CHECK(!bad, "kind change stopped anywhere: Windows starts whole, and Setup or the remover ends it");
    if (bad) fprintf(stderr, "  %d stops failed\n", bad);
}

/* ---- game pads on Windows 95: the joystick settings (s9xjoy.c) ---- */

#ifdef S9X_FAMILY_95
#define MEDIA_CLASS CLASS "Media"
#define ROOT_MEDIA "Enum\\Root\\Media"
#define JOYS "System\\CurrentControlSet\\control\\MediaResources\\joystick"
#define JOYSET(num) JOYS "\\msjstick.drv<" num ">\\CurrentJoystickSettings"
#define OEMS "System\\CurrentControlSet\\control\\MediaProperties\\PrivateProperties\\Joystick\\OEM"
#define GAMEPORT "ISAPNP\\CTL0024\\00000001"
#define PADVXD SYS "\\RDCUPAD.VXD"

static const char *const joy_keys[] = { MEDIA_CLASS, ROOT_MEDIA, JOYS, OEMS };

/* The joystick part of the registry as one text. */
static char *joy_text(void)
{
    struct s9x_buf b;
    char *t;
    unsigned i;
    s9x_buf_init(&b, &sys);
    s9x_buf_str(&b, "-");
    for (i = 0; i < 4; i++) {
        struct s9x_tree tree;
        if (s9x_tree_capture(&sys, S9X_HKLM, joy_keys[i], &tree) == S9X_OK) {
            s9x_tree_export(&tree, &b);
            s9x_tree_free(&sys, &tree);
        }
    }
    t = _strdup(b.data);
    s9x_buf_free(&b);
    return t;
}

static void pads_base(void)
{
    unsigned i;
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    fake_text(&fk, SYS "\\VJOYD.VXD", "vjoyd");
    fake_text(&fk, SYS "\\MSJSTICK.DRV", "msjstick");
    fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
    /* A sound card holds the first number of the class. */
    fake_reg_str(&fk, MEDIA_CLASS "\\0000", "DriverDesc", "Sound card");
    for (i = 1; i < 4; i++) fake_reg_key(&fk, joy_keys[i]);
}

static unsigned char config_of(const char *key, unsigned n, unsigned at)
{
    unsigned char d[256];
    unsigned long t, size = sizeof(d);
    char name[40];
    sprintf(name, "Joystick%uConfiguration", n);
    memset(d, 0xEE, sizeof(d));
    sys.reg_get(sys.ctx, S9X_HKLM, key, name, &t, d, &size);
    return size == 112 ? d[at] : 0xEE;
}

static int pad_joysticks(const char *key, unsigned mask)
{
    unsigned n;
    for (n = 1; n <= 4; n++) {
        char name[40], v[260];
        int ours;
        sprintf(name, "Joystick%uOEMName", n);
        ours = fake_reg_get_str(&fk, key, name, v, sizeof(v)) && !strcmp(v, "RDCUPAD");
        sprintf(name, "Joystick%uOEMCallout", n);
        if (ours) ours = fake_reg_get_str(&fk, key, name, v, sizeof(v)) && !strcmp(v, "rdcupad.vxd");
        if (ours) ours = config_of(key, n, 104) == 1 && config_of(key, n, 8) == 6;
        if (ours != ((mask >> n) & 1)) return 0;
    }
    return 1;
}

static void joystick(const char *key, unsigned n, const char *oem, unsigned type)
{
    unsigned char d[112];
    char name[40];
    memset(d, 0, sizeof(d));
    d[0] = 3;
    d[104] = (unsigned char)type;
    sprintf(name, "Joystick%uConfiguration", n);
    fake_reg_set(&fk, 0, key, name, S9X_REG_BINARY, d, sizeof(d));
    sprintf(name, "Joystick%uOEMName", n);
    if (oem) fake_reg_str(&fk, key, name, oem);
}

/* Windows' own game port device, as JOYSTICK.INF sets it up. */
static void game_port(void)
{
    fake_device(&fk, GAMEPORT, "*PNPB02F", 1);
    fake_reg_str(&fk, "Enum\\" GAMEPORT, "Driver", "Media\\0001");
    fake_reg_str(&fk, MEDIA_CLASS "\\0001", "DriverDesc", "Gameport Joystick");
    fake_reg_str(&fk, MEDIA_CLASS "\\0001", "Driver", "vjoyd.vxd");
    fake_reg_str(&fk, MEDIA_CLASS "\\0001\\Drivers\\joystick\\msjstick.drv", "Driver", "msjstick.drv");
    fake_reg_str(&fk, JOYS "\\msjstick.drv<0001>", "Driver", "msjstick.drv");
    fake_reg_key(&fk, JOYSET("0001"));
}

static void uninstall(void)
{
    reset_opt();
    opt.uninstall = 1;
}

static int joy_same(const char *before)
{
    char *now = joy_text();
    int same = !strcmp(before, now);
    if (!same) fprintf(stderr, "--- before\n%s\n--- now\n%s\n", before, now);
    free(now);
    return same;
}

/* A USB device of rdc-usb-windows on its generic HID driver, marked as a
   touch pad or not. */
static void hid_device(const char *path, const char *cls, unsigned long mark)
{
    char key[300], c[300];
    unsigned char v[4];
    v[0] = (unsigned char)mark;
    v[1] = v[2] = v[3] = 0;
    fake_device(&fk, path, "USB\\VID_1209&PID_000C,USB\\CLASS_03", 1);
    sprintf(key, "Enum\\%s", path);
    fake_reg_str(&fk, key, "Driver", cls);
    fake_reg_str(&fk, key, "Class", "HIDClass");
    if (mark) fake_reg_set(&fk, 0, key, "RdcUsbHidTouchPad", S9X_REG_DWORD, v, 4);
    sprintf(c, CLASS "%s", cls);
    fake_reg_str(&fk, c, "DevLoader", "*WDMKIT");
    fake_reg_str(&fk, c, "NTMPDriver", "rdcuhdu.sys");
    fake_reg_str(&fk, c, "InfPath", "RDCUHDU.INF");
    fake_reg_str(&fk, c, "InfSection", "HidMini");
    fake_text(&fk, WIN "\\INF\\RDCUHDU.INF",
              "[Version]\r\nSignature=\"$CHICAGO$\"\r\nClass=HIDClass\r\n[Manufacturer]\r\nx=Models\r\n"
              "[Models]\r\nHid=HidMini,USB\\Class_03\r\n[HidMini]\r\nAddReg=HidMini.Reg\r\n[HidMini.Reg]\r\n"
              "HKR,,DevLoader,,*WDMKIT\r\nHKR,,NTMPDriver,,rdcuhdu.sys\r\n");
}

static int driver_is(const char *path, const char *driver)
{
    char key[300], cls[300];
    sprintf(key, "Enum\\%s", path);
    if (!fake_reg_get_str(&fk, key, "Driver", cls, sizeof(cls))) return 0;
    sprintf(key, CLASS "%s", cls);
    return reg_is(key, "NTMPDriver", driver);
}

#define TPAD95 "USB\\VID_1209&PID_000C\\5"
#define MOUSE95 "USB\\VID_0627&PID_0001\\3"
static void t_touchpads_95(void)
{
    int rc;
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
    hid_device(MOUSE95, "HIDClass\\0001", 0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "No USB touch pad found. Plug it in, then run Setup again.") != 0, "95: no marked pad, said so");
    hid_device(TPAD95, "HIDClass\\0000", 1);
    run();
    CHECK(!strstr(out, "No USB touch pad found") && strstr(out, "Install: USB touch pads") != 0, "95: a marked pad is found");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcutpad.sys") &&
              reg_is(CLASS "HIDClass\\0001", "NTMPDriver", "rdcuhdu.sys") && strstr(rdcutpw, "HKR,,HostedWheel,"),
          "95: the pad is bound, the mouse is not");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(there(INST "\\RDCHMON.EXE"), "95: the status program scrolls, so it is installed");
    start_again();
    remove_all();
    run();
    CHECK(!there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") &&
              reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys"), "95: the pad goes back to rdc-usb-windows");
    /* Stopped after the loaders, before the INF's name: with the name the key
       had before, and with none. */
    for (rc = 0; rc < 2; rc++) {
        struct s9x_rec r;
        struct s9x_obj *o = 0;
        base(0);
        wdmkit_is("1.7");
        fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
        kit_mon("status program");
        hid_device(TPAD95, "HIDClass\\0000", 1);
        run();
        start_again();
        CHECK(s9x_rec_read(&sys, REC, &r) == S9X_OK && (o = s9x_rec_find(&r, S9X_OBJ_DEVICE, TPAD95)) != 0,
              "95: the pad has its row");
        s9x_set(&sys, &o->pending, "job");
        s9x_set(&sys, &S9X_APPLIED_CLASS(o), 0);
        s9x_set(&sys, &S9X_APPLIED_INF(o), 0);
        s9x_set(&sys, &S9X_APPLIED_SECTION(o), 0);
        s9x_rec_write(&sys, REC, &r);
        s9x_rec_free(&sys, &r);
        if (rc) sys.reg_delete_value(sys.ctx, CLASS "HIDClass\\0000", "InfPath");
        else fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "RDCUHDU.INF");
        if (rc) sys.reg_delete_value(sys.ctx, CLASS "HIDClass\\0000", "InfSection");
        else fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "HidMini");
        remove_all();
        run();
        CHECK(!there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") &&
                  reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys"),
              "95: an install stopped before the INF's name goes back too");
        if (there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS")) fprintf(stderr, "%s\n", out);
    }
    /* A class key the pad shares with the mouse. */
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
    hid_device(MOUSE95, "HIDClass\\0001", 0);
    hid_device(TPAD95, "HIDClass\\0001", 1);
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0001", "NTMPDriver", "rdcuhdu.sys") &&
              !reg_is("Enum\\" TPAD95, "Driver", "HIDClass\\0001"), "95: a mouse on the same class key keeps its driver");
    /* The other device on the class key is a game pad: each ends on its own driver. */
    pads_base();
    kit_mon("status program");
    hid_device(TPAD95, "HIDClass\\0001", 1);
    fake_reg_str(&fk, "Enum\\" PAD, "Driver", "HIDClass\\0001");
    rc = run();
    CHECK(rc == 3 && driver_is(PAD, "rdcupad.sys") && driver_is(TPAD95, "rdcutpad.sys"),
          "95: a game pad and a touch pad on one class key");
    /* No rdc-winwdm and no USB pad: the PS/2 pad is all there is to install. */
    base(0);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - Possibly present: PS/2") != 0 &&
              !strstr(out, "Not installed now: Touch pads"), "95: no USB pad, so nothing waits for rdc-winwdm");
    /* An older rdc-winwdm. */
    base(0);
    wdmkit_is("1.6");
    hid_device(TPAD95, "HIDClass\\0000", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - " S9X_TEXT_WDMKIT_OLD) != 0,
          "95: a USB pad waits for rdc-winwdm");
    CHECK(strstr(out, "USB touch pads (" S9X_TEXT_WDMKIT_OLD ")") != 0 &&
              !strstr(out, "Install: USB touch pads"), "95: rdc-winwdm 1.7 is needed");
    /* The HID class where WINWDM.386 does not read it. */
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDCLASS.SYS", "hid class");
    hid_device(TPAD95, "HIDClass\\0000", 1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Touch pads and pointing sticks - Needs rdc-usb-windows for USB touch pads") != 0,
          "95: a USB pad waits for a later rdc-usb-windows");
}

#define SCREEN95 "USB\\VID_1209&PID_0005\\5"
static void t_screens_95(void)
{
    unsigned char v[4] = { 1, 0, 0, 0 };
    int rc;
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
    hid_device(MOUSE95, "HIDClass\\0001", 0);
    hid_device(SCREEN95, "HIDClass\\0000", 0);
    fake_reg_str(&fk, "Enum\\" SCREEN95, "HardwareID", "USB\\VID_1209&PID_0005");
    opt.list = 1;
    run();
    CHECK(strstr(out, "No USB touch screen found. Plug it in, then run Setup again.") != 0, "95: no marked screen, said so");
    v[0] = 0;
    fake_reg_set(&fk, 0, "Enum\\" SCREEN95, "RdcUsbHidTouchScreen", S9X_REG_DWORD, v, 4);
    run();
    CHECK(!strstr(out, "Install: USB touch screens"), "95: a screen with a keyboard is left alone");
    v[0] = 1;
    fake_reg_set(&fk, 0, "Enum\\" SCREEN95, "RdcUsbHidTouchScreen", S9X_REG_DWORD, v, 4);
    run();
    CHECK(!strstr(out, "No USB touch screen found") && strstr(out, "Install: USB touch screens") != 0, "95: a marked screen is found");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") &&
              reg_is(CLASS "HIDClass\\0001", "NTMPDriver", "rdcuhdu.sys"), "95: the screen is bound, the mouse is not");
    /* Its pointer goes through our mouse driver (record 0040). */
    CHECK(there(SYS "\\RDCHID.VXD") && there(SYS "\\RDCMOU.DRV") &&
              file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"), "95: the screen brings the VxD and the mouse driver");
    start_again();
    remove_all();
    run();
    CHECK(!there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
              reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys"), "95: and goes back to rdc-usb-windows");
}

/* With another product's mouse driver RDCMOU.DRV is not installed, so the
   screen's pointer would have no way: it keeps the driver it has. */
static void t_screens_95_other_mouse(void)
{
    unsigned char v[4] = { 1, 0, 0, 0 };
    int rc;
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nmouse.drv=logimous.drv\r\n[386Enh]\r\nmouse=lmouse.vxd\r\n");
    hid_device(SCREEN95, "HIDClass\\0000", 0);
    fake_reg_set(&fk, 0, "Enum\\" SCREEN95, "RdcUsbHidTouchScreen", S9X_REG_DWORD, v, 4);
    opt.list = 1;
    run();
    CHECK(!strstr(out, "Install: USB touch screens") && strstr(out, "SYSTEM.INI names another mouse driver.") != 0,
          "95 other mouse: the screen is not offered, with the reason");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys") &&
              !there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") &&
              file_has(WIN "\\SYSTEM.INI", "mouse.drv=logimous.drv"),
          "95 other mouse: the screen and the mouse driver stay");
}

/* With the switch off a screen on USB is left to the driver it has, and
   touch pads and the other touch routes stay. */
static void t_screens_95_off(void)
{
    unsigned char v[4] = { 1, 0, 0, 0 };
    int rc, marked;
    CHECK(S9X_USB_SCREENS_95 == 1, "95: USB screens are offered in the program");
    for (marked = 0; marked < 2; marked++) {
        base(1);
        env.usb_screens_95 = 0;
        wdmkit_is("1.7");
        fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
        kit_mon("status program");
        kit_app();
        hid_device(SCREEN95, "HIDClass\\0000", 0);
        if (marked) {
            fake_reg_set(&fk, 0, "Enum\\" SCREEN95, "RdcUsbHidTouchScreen", S9X_REG_DWORD, v, 4);
            fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
        }
        opt.list = 1;
        run();
        CHECK(!strstr(out, "USB touch screen"), "95 off: no line about USB touch screens");
        CHECK(strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0,
              "95 off: the row stays for the serial route, unticked");
        reset_opt();
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys"), "95 off: the screen keeps its driver");
        CHECK(!there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") && !there(WIN "\\INF\\OTHER\\RDCTOUCW.INF"),
              "95 off: neither driver nor INF is placed");
        CHECK(!fake_find(&fk, LINK_TOUCH), "95 off: no calibration item for a USB screen");
    }
    /* A marked touch pad beside it is served as before. */
    base(0);
    env.usb_screens_95 = 0;
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
    hid_device(TPAD95, "HIDClass\\0000", 1);
    hid_device(SCREEN95, "HIDClass\\0001", 0);
    fake_reg_set(&fk, 0, "Enum\\" SCREEN95, "RdcUsbHidTouchScreen", S9X_REG_DWORD, v, 4);
    rc = run();
    CHECK(rc == 3 && !reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcuhdu.sys") &&
              reg_is(CLASS "HIDClass\\0001", "NTMPDriver", "rdcuhdu.sys"), "95 off: the touch pad is taken, the screen is not");
}

#ifdef S9X_FAMILY_95
/* The rows of the Devices page: what is ticked is what the plan names and
 * what gets installed, also where two rows are of one kind. */
static void t_conn_rows(void)
{
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    hid_device(TPAD95, "HIDClass\\0002", 1);
    opt.yes = 0;
    conn_name = "USB touch pad";
    conn_tick = 0;
    run();
    CHECK(strstr(confirm_plan, "  PS/2 touch pad or mouse\r\n") != 0 && !strstr(confirm_plan, "  USB touch pad\r\n") &&
              !there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") && there(SYS "\\RDCHID.VXD"),
          "95 rows: the USB touch pad unticked, the PS/2 pad installed alone");
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    hid_device(TPAD95, "HIDClass\\0002", 1);
    opt.yes = 0;
    conn_name = "PS/2 touch pad or mouse";
    run();
    CHECK(!strstr(confirm_plan, "  PS/2 touch pad or mouse\r\n") && strstr(confirm_plan, "  USB touch pad\r\n") != 0 &&
              there(WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS") && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"),
          "95 rows: the PS/2 mouse unticked keeps Windows' driver, the USB pad installed");
    conn_name = 0;
}
#endif

#ifdef S9X_FAMILY_95
static int stand_in_pads;

static int fk_hid_pads(void *ctx)
{
    (void)ctx;
    return stand_in_pads;
}

/* HID game pads, with no pad of the pad driver's among Windows' devices. */
static void hid_pads_base(int pads)
{
    unsigned i;
    base(0);
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    fake_text(&fk, SYS "\\VJOYD.VXD", "vjoyd");
    fake_text(&fk, SYS "\\MSJSTICK.DRV", "msjstick");
    fake_reg_str(&fk, MEDIA_CLASS "\\0000", "DriverDesc", "Sound card");
    for (i = 1; i < 4; i++) fake_reg_key(&fk, joy_keys[i]);
    stand_in_pads = pads;
    sys.hid_pads = fk_hid_pads;
}

static void t_pads_95_hid(void)
{
    int rc;

    /* No stand-in answers: as without one. */
    hid_pads_base(-1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[ ] Game pads - Not found") != 0, "95 HID pads: no stand-in, not found");
    /* It shows a pad: found, ticked, installed. */
    hid_pads_base(1);
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - Found: USB game pad") != 0, "95 HID pads: a shown pad is found");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && there(SYS "\\RDCUPAD.VXD"), "95 HID pads: and its joystick files installed");
    /* It shows none: unticked at the start, and the row can be ticked. */
    hid_pads_base(0);
    reset_opt();
    rc = run();
    CHECK(!there(SYS "\\RDCUPAD.VXD"), "95 HID pads: none shown, nothing taken unasked");
    hid_pads_base(0);
    opt.yes = 0;
    conn_name = "USB game pad";
    conn_tick = 1;
    run();
    CHECK(there(SYS "\\RDCUPAD.VXD"), "95 HID pads: none shown, the row can be ticked");
    /* A page accepted with the row left as it was is no refusal: the pad is
       taken on a later run. */
    hid_pads_base(0);
    opt.yes = 0;
    conn_name = "Keyboard that is not on the page";
    run();
    CHECK(!there(SYS "\\RDCUPAD.VXD"), "95 HID pads: a page left alone takes none");
    stand_in_pads = 1;
    reset_opt();
    rc = run();
    CHECK(there(SYS "\\RDCUPAD.VXD"), "95 HID pads: and a pad found later is taken");
    conn_name = 0;
    conn_tick = 0;
    sys.hid_pads = 0;
}
#endif

static void t_pads_95_needs(void)
{
    int rc;
    pads_base();
    wdmkit_is("1.6");
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - " S9X_TEXT_WDMKIT_OLD) != 0 &&
              strstr(out, "(" S9X_TEXT_WDMKIT_OLD ")") != 0, "95 pads: rdc-winwdm 1.6 is too old");
    wdmkit_is("1.10");
    run();
    CHECK(strstr(out, "[x] Game pads - Found: USB game pad") != 0, "95 pads: rdc-winwdm 1.10 is newer than 1.7");
    wdmkit_is("1.x");
    run();
    CHECK(strstr(out, "[x] Game pads - " S9X_TEXT_WDMKIT_OLD) != 0, "95 pads: a version that is no number is none");
    wdmkit_is("1.7.0.1");
    run();
    CHECK(strstr(out, "[x] Game pads - Found: USB game pad") != 0, "95 pads: a longer version is one");
    wdmkit_is("1.7.broken");
    run();
    CHECK(strstr(out, "[x] Game pads - " S9X_TEXT_WDMKIT_OLD) != 0, "95 pads: nor one with text for its third number");
    wdmkit_is("1.7broken");
    run();
    CHECK(strstr(out, "[x] Game pads - " S9X_TEXT_WDMKIT_OLD) != 0, "95 pads: nor one with other text after it");
    wdmkit_is("1.7");
    fake_text(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDCLASS.SYS", "older hid class");
    run();
    CHECK(strstr(out, "[x] Game pads - Found: USB game pad") != 0, "95 pads: an older copy elsewhere does no harm");
    fake_delete(&fk, WDMDIR "\\HIDCLASS.SYS");
    run();
    CHECK(strstr(out, "[x] Game pads - Needs rdc-usb-windows for USB game pads") != 0,
          "95 pads: the HID class where WINWDM.386 does not read it is not enough");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "");
    run();
    CHECK(strstr(out, "[x] Game pads - Needs rdc-usb-windows for USB game pads") != 0, "95 pads: nor an empty one");
    fake_delete(&fk, WDMDIR "\\HIDCLASS.SYS");
    fake_delete(&fk, WIN "\\SYSTEM32\\DRIVERS\\HIDCLASS.SYS");
    run();
    CHECK(strstr(out, "[x] Game pads - Needs rdc-usb-windows for USB game pads") != 0, "95 pads: the HID class is needed");
    pads_base();
    fake_text(&fk, SYS "\\VMM32\\NTKERN.VXD", "ntkern");
    opt.list = 1;
    run();
    CHECK(strstr(out, "[-] Game pads - Not available: The Windows 95 USB supplement (NTKERN.VXD) is installed.") != 0,
          "95 pads: not beside the USB supplement");

    /* Windows' joystick driver missing: an unattended run asks for no CD. */
    pads_base();
    fake_delete(&fk, SYS "\\VJOYD.VXD");
    rc = run();
    CHECK(rc == 4 && strstr(out, S9X_TEXT_JOY_FILES) && file_has(REC, "Unresolved=1") && !file_has(REC, "Kind=joystick") &&
              !strstr(fk.logtext, "RDC.Joystick"),
          "95 pads: no joystick driver, unattended: named, unfinished, nothing asked");
    restart_windows();
    reset_opt();
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - Not installed now") != 0, "95 pads: and not called installed after that");
    /* The fake Windows copies from beside the INF. */
    pads_base();
    fake_delete(&fk, SYS "\\VJOYD.VXD");
    fake_text(&fk, WIN "\\INF\\OTHER\\VJOYD.VXD", "vjoyd");
    fake_text(&fk, WIN "\\INF\\OTHER\\MSJSTICK.DRV", "msjstick");
    opt.yes = -1;
    rc = run();
    CHECK(rc == 3 && file_is(SYS "\\VJOYD.VXD", "vjoyd") && pad_joysticks(JOYSET("0001"), 0x1E),
          "95 pads: with the user there Windows copies its joystick driver");
    restart_windows();
    reset_opt();
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - Installed") != 0, "95 pads: then they are installed");
    /* The device lost its registration with Windows' joystick driver. */
    fake_reg_delete_tree(&fk, 0, MEDIA_CLASS "\\0001\\Drivers");
    restart_windows();
    reset_opt();
    opt.list = 1;
    run();
    CHECK(strstr(out, "[x] Game pads - Not installed now") != 0, "95 pads: and not without Windows' registration");
}

static void t_pads_95_new_device(void)
{
    char *before;
    unsigned char calibrated[112];
    int rc;
    pads_base();
    before = joy_text();
    rc = run();
    CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "rdcupad.sys") && file_is(PADVXD, "pad joysticks") &&
              file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS", "pad minidriver"), "95 pads: bound, the files placed");
    CHECK(strstr(out, "Add a joystick device for the game pads") != 0, "95 pads: the plan names the device");
    CHECK(reg_is(ROOT_MEDIA "\\0001", "Driver", "Media\\0001") && reg_is(ROOT_MEDIA "\\0001", "HardwareID", "*RDCUPAD") &&
              reg_is(MEDIA_CLASS "\\0001", "Driver", "vjoyd.vxd") && reg_is(MEDIA_CLASS "\\0000", "DriverDesc", "Sound card") &&
              reg_is(OEMS "\\RDCUPAD", "OEMCallout", "rdcupad.vxd"), "95 pads: a joystick device under a free number");
    CHECK(pad_joysticks(JOYSET("0001"), 0x1E), "95 pads: its four joysticks show the pads");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && file_has(REC, "Phase=done"), "95 pads: the check after the restart ends done");
    /* The user calibrated joystick 1: an upgrade keeps it. */
    memset(calibrated, 7, sizeof(calibrated));
    calibrated[104] = 1;
    calibrated[105] = calibrated[106] = calibrated[107] = 0;
    fake_reg_set(&fk, 0, JOYSET("0001"), "Joystick1Configuration", S9X_REG_BINARY, calibrated, sizeof(calibrated));
    reset_opt();
    rc = run();
    CHECK(ended(rc) && config_of(JOYSET("0001"), 1, 20) == 7 && !fake_key_exists(&fk, 0, ROOT_MEDIA "\\0002"),
          "95 pads: an upgrade keeps the device and the calibration");
    uninstall();
    rc = run();
    CHECK(rc == 3 && joy_same(before) && !fake_find(&fk, PADVXD), "95 pads: removal leaves the registry as it was");
    free(before);

    /* A joystick the user set up on Setup's device keeps the device. */
    pads_base();
    run();
    joystick(JOYSET("0001"), 3, "Other stick", 1);
    fake_reg_str(&fk, JOYSET("0001"), "Joystick3OEMCallout", "other.vxd");
    uninstall();
    rc = run();
    CHECK(rc == 3 && reg_is(ROOT_MEDIA "\\0001", "Driver", "Media\\0001") && reg_is(JOYSET("0001"), "Joystick3OEMName", "Other stick") &&
              pad_joysticks(JOYSET("0001"), 0) && strstr(out, "Kept (a joystick you set up uses it)") != 0,
          "95 pads: removal keeps the device a joystick of the user's uses");

    /* Deselected: it goes with the kind. */
    pads_base();
    before = joy_text();
    run();
    reset_opt();
    drop_kinds(RK_BIT(RK_K_GAMEPAD));
    rc = run();
    CHECK(rc == 3 && joy_same(before) && !file_has(REC, "Kind=joystick"), "95 pads: cleared, the joystick settings go");
    free(before);
}

static void t_pads_95_game_port(void)
{
    char *before;
    int rc;
    pads_base();
    game_port();
    joystick(JOYSET("0001"), 1, 0, 2);          /* a 2-axis, 2-button joystick */
    joystick(JOYSET("0001"), 3, "", 0);         /* None, chosen in the Control Panel */
    before = joy_text();
    rc = run();
    CHECK(rc == 3 && pad_joysticks(JOYSET("0001"), 0x1C) && config_of(JOYSET("0001"), 1, 104) == 2 &&
              !fake_key_exists(&fk, 0, ROOT_MEDIA "\\0002"), "95 pads: the free joysticks of the game port device");
    CHECK(strstr(out, "Use the free joysticks of the joystick device for the game pads") != 0, "95 pads: the plan says so");
    /* Joystick 4 is given another controller later. */
    fake_reg_str(&fk, JOYSET("0001"), "Joystick4OEMName", "Other stick");
    uninstall();
    rc = run();
    CHECK(rc == 3 && reg_is(JOYSET("0001"), "Joystick4OEMName", "Other stick") && pad_joysticks(JOYSET("0001"), 0),
          "95 pads: removal keeps a joystick changed since");
    free(before);

    pads_base();
    game_port();
    joystick(JOYSET("0001"), 1, 0, 2);
    joystick(JOYSET("0001"), 3, "", 0);
    before = joy_text();
    run();
    uninstall();
    rc = run();
    CHECK(rc == 3 && joy_same(before), "95 pads: removal gives the game port's joysticks back");
    free(before);

    pads_base();
    game_port();
    joystick(JOYSET("0001"), 1, 0, 2);
    joystick(JOYSET("0001"), 2, "Other stick", 1);
    joystick(JOYSET("0001"), 3, 0, 2);
    joystick(JOYSET("0001"), 4, 0, 2);
    before = joy_text();
    rc = run();
    CHECK(rc == 4 && joy_same(before) && strstr(out, S9X_TEXT_JOY_FULL) && file_has(REC, "Unresolved=1"),
          "95 pads: no free joystick: nothing changed, named, unfinished");
    free(before);
}

/* Stopped at every change of the installation and of the removal: the run
   after it ends whole, and the removal leaves the registry as it was. */
static void t_pads_95_interrupted(void)
{
    unsigned long k;
    int port, removing, tried = 0, bad = 0;
    for (port = 0; port < 2; port++) {
        /* Deleted files that are back: the longer way alone. */
        if (fake_undead && port) continue;
        for (removing = 0; removing < 2; removing++) {
            for (k = 1; k < 4000; k++) {
                char *before;
                const char *why = 0;
                int crashed, rc, user = 1;
                pads_base();
                if (port) {
                    game_port();
                    joystick(JOYSET("0001"), 1, 0, 2);
                    joystick(JOYSET("0001"), 3, "", 0);
                }
                before = joy_text();
                if (removing) {
                    run();
                    restart_windows();
                    uninstall();
                }
                strcpy(fk.tear_dir, "C:\\");
                fk.crash_after = k;
                fk.changes = 0;
                run();
                crashed = fk.crashed;
                fake_power_on(&fk);
                fk.tear_dir[0] = 0;
                restart_windows();
                if (port) user = config_of(JOYSET("0001"), 1, 104) == 2;
                if (crashed) {
                    tried++;
                    if (!user) why = "the user's joystick changed";
                    if (!removing || (k & 1)) {
                        /* Windows finds the pad again after its node went. */
                        if (!fake_key_exists(&fk, 0, "Enum\\" PAD)) fake_device(&fk, PAD, "USB\\VID_045E&PID_028E", 1);
                        reset_opt();
                        rc = run();
                        if (!ended(rc) || !pad_joysticks(JOYSET("0001"), port ? 0x1C : 0x1E)) why = "not finished by a rerun";
                        restart_windows();
                    }
                    /* A stop between the two renames of a save leaves the record
                       under its other names only; the remover reads those. */
                    if (fake_find(&fk, REC) || fake_find(&fk, INST "\\RDCH9X.NEW") ||
                        fake_find(&fk, INST "\\RDCH9X.OLD")) {
                        uninstall();
                        rc = run();
                        /* An emptied record that is back is of a finished removal. */
                        if (rc != 3 && !strstr(out, "No RDC WinHID installation was found.")) why = "not removed";
                    }
                    if (!why && !joy_same(before)) why = "the registry is not as it was";
                    if (why && bad++ < 4)
                        fprintf(stderr, "  port %d removing %d stopped at change %lu: %s\n%s\n", port, removing, k, why, out);
                }
                free(before);
                if (!crashed) break;
            }
        }
    }
    printf("  game pads on Windows 95: %d stops\n", tried);
    CHECK(tried > 200 && !bad, "95 pads: stopped anywhere, Setup or the remover ends it");
}

static void t_pads_95_not_whole(void)
{
    /* Read as text it would be empty. */
    static const unsigned char odd[4] = { 0, 2, 3, 4 };
    unsigned char d[8];
    unsigned long t, n = sizeof(d);
    char *before;
    int rc;
    /* A name of another registry type is the user's. */
    pads_base();
    game_port();
    fake_reg_set(&fk, 0, JOYSET("0001"), "Joystick2OEMName", S9X_REG_BINARY, odd, sizeof(odd));
    before = joy_text();
    run();
    CHECK(pad_joysticks(JOYSET("0001"), 0x1A) && sys.reg_get(sys.ctx, S9X_HKLM, JOYSET("0001"), "Joystick2OEMName", &t, d, &n) == S9X_OK &&
              t == S9X_REG_BINARY && n == 4, "95 pads: a value of another type is left alone");
    uninstall();
    rc = run();
    CHECK(rc == 3 && joy_same(before), "95 pads: and is there after the removal");
    free(before);

    /* The game port device is gone: its joysticks are given back when
       another device is used. */
    pads_base();
    game_port();
    run();
    CHECK(pad_joysticks(JOYSET("0001"), 0x1E), "95 pads: the game port's four joysticks");
    fake_reg_delete_tree(&fk, 0, "Enum\\ISAPNP");
    restart_windows();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && pad_joysticks(JOYSET("0001"), 0) && pad_joysticks(JOYSET("0002"), 0x1E),
          "95 pads: another device: the old one's joysticks given back");

    /* And when the other device has none free. */
    pads_base();
    game_port();
    run();
    fake_reg_delete_tree(&fk, 0, "Enum\\ISAPNP");
    restart_windows();
    fake_device(&fk, "ISAPNP\\CTL0025\\00000001", "*PNPB02F", 1);
    fake_reg_str(&fk, "Enum\\ISAPNP\\CTL0025\\00000001", "Driver", "Media\\0002");
    fake_reg_str(&fk, MEDIA_CLASS "\\0002", "Driver", "vjoyd.vxd");
    fake_reg_str(&fk, MEDIA_CLASS "\\0002\\Drivers\\joystick\\msjstick.drv", "Driver", "msjstick.drv");
    {
        unsigned i;
        for (i = 1; i <= 4; i++) joystick(JOYSET("0002"), i, 0, 2);
    }
    reset_opt();
    rc = run();
    CHECK(rc == 4 && pad_joysticks(JOYSET("0001"), 0) && strstr(out, S9X_TEXT_JOY_FULL) != 0,
          "95 pads: another device, full: the old one's joysticks given back");

    /* Windows' joystick files missing: the old one's are given back too. */
    pads_base();
    game_port();
    run();
    fake_reg_delete_tree(&fk, 0, "Enum\\ISAPNP");
    restart_windows();
    fake_delete(&fk, SYS "\\MSJSTICK.DRV");
    reset_opt();
    rc = run();
    CHECK(rc == 4 && pad_joysticks(JOYSET("0001"), 0) && strstr(out, S9X_TEXT_JOY_FILES) != 0,
          "95 pads: no joystick driver: the old device's joysticks given back");

    /* Stopped anywhere in the installation, and in one that moves to
       another device, /verify never says done of joysticks not there. */
    {
        unsigned long k;
        int bad = 0, tried = 0, crashed, moving;
        for (moving = 0; moving < 2; moving++) for (crashed = 1, k = 1; crashed && k < 4000; k++) {
            const char *now = moving ? JOYSET("0002") : JOYSET("0001");
            pads_base();
            game_port();
            if (moving) {
                run();
                fake_reg_delete_tree(&fk, 0, "Enum\\ISAPNP");
                restart_windows();
                reset_opt();
            }
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            /* A run that had not begun left the record of the one before. */
            if (!crashed || !file_has(REC, "Phase=applying")) continue;
            tried++;
            reset_opt();
            opt.verify = 1;
            rc = run();
            if (rc == 0 && file_has(REC, "Phase=done") && file_has(REC, "Component=pads") && !pad_joysticks(now, 0x1E) &&
                bad++ < 3)
                fprintf(stderr, "  /verify after change %lu says done\n%s", k, out);
        }
        CHECK(tried > 100 && !bad, "95 pads: /verify after a stop does not say done of joysticks not there");
    }

    /* /verify over a joystick not written whole, and over one a stopped run
       had not begun. */
    pads_base();
    run();
    restart_windows();
    fake_reg_str(&fk, JOYSET("0001"), "Joystick2OEMCallout", "");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && strstr(out, "Not finished; run Setup again: ") != 0 && !file_has(REC, "Phase=done"),
          "95 pads: /verify names a joystick not written whole");
    reset_opt();
    rc = run();
    CHECK(ended(rc) && pad_joysticks(JOYSET("0001"), 0x1E), "95 pads: and Setup writes it");

    /* The twelfth joystick of Setup's device is the user's. */
    pads_base();
    run();
    joystick(JOYSET("0001"), 12, 0, 2);
    uninstall();
    run();
    CHECK(reg_is(ROOT_MEDIA "\\0001", "Driver", "Media\\0001") && config_of(JOYSET("0001"), 12, 104) == 2,
          "95 pads: a joystick past the ninth keeps the device too");
}

/* A record of an earlier Setup has no such row, and one with a row this
   Setup does not know is not read as if the row were not there. */
static void t_pads_95_record(void)
{
    struct s9x_rec r;
    pads_base();
    run();
    CHECK(s9x_rec_read(&sys, REC, &r) == S9X_OK && file_has(REC, "Kind=joystick"), "95 pads: the rows are read back");
    s9x_rec_free(&sys, &r);
    fake_text(&fk, "C:\\R.REC", "[Setup]\r\nVersion=1\r\n\r\n[Object1]\r\nKind=later\r\nPath=x\r\n");
    CHECK(s9x_rec_read(&sys, "C:\\R.REC", &r) == S9X_FAIL && r.exists, "record: a kind it does not know: not read");
    s9x_rec_free(&sys, &r);
}
#endif

/* A third argument runs the one test it names. */
/* Pads that Windows bound by itself after Setup ran: two of one model, one
   of them unplugged, and a part of a composite device go with the removal;
   one that has another driver by now stays as it is. */
#define LATE1 "USB\\VID_045E&PID_028E\\LATE1"
#define LATE2 "USB\\VID_045E&PID_028E\\LATE2"
#define LATE3 "USB\\VID_045E&PID_028E&MI_00\\LATE3"
#define LATE4 "USB\\VID_045E&PID_028E\\LATE4"
#ifdef S9X_FAMILY_95
#define LATE_LOADER "*WDMKIT"
#define LATE_INF "RDCUPADW.INF"
#else
#define LATE_LOADER "*ntkern"
#define LATE_INF "RDCUPAD9.INF"
#endif
static void bound_by_windows(const char *path, const char *cls, int present, const char *driver, const char *inf)
{
    char key[300];
    fake_device(&fk, path, "USB\\VID_045E&PID_028E", present);
    sprintf(key, "Enum\\%s", path);
    fake_reg_str(&fk, key, "Driver", cls);
    sprintf(key, CLASS "%s", cls);
    fake_reg_str(&fk, key, "DevLoader", LATE_LOADER);
    fake_reg_str(&fk, key, "NTMPDriver", driver);
    fake_reg_str(&fk, key, "InfPath", inf);
    fake_reg_str(&fk, key, "InfSection", "RDCUPAD");
}

static void late_base(void)
{
#ifdef S9X_FAMILY_95
    pads_base();
    fake_reg_delete_tree(&fk, 0, "Enum\\" PAD);
#else
    base(0);
#endif
    add_kinds(RK_BIT(RK_K_GAMEPAD));
    run();
    restart_windows();
    bound_by_windows(LATE1, "HIDClass\\0011", 1, "rdcupad.sys", LATE_INF);
    bound_by_windows(LATE2, "HIDClass\\0012", 0, "rdcupad.sys", LATE_INF);
    bound_by_windows(LATE3, "HIDClass\\0013", 1, "rdcupad.sys", LATE_INF);
    bound_by_windows(LATE4, "HIDClass\\0014", 1, "hidusb.sys", "HIDDEV.INF");
}

static int late_whole(const char *path, const char *cls)
{
    char key[300];
    sprintf(key, "Enum\\%s", path);
    if (!fake_key_exists(&fk, 0, key)) return 1;
    if (!reg_is(key, "Driver", cls)) return reg_absent(key, "Driver");
    sprintf(key, CLASS "%s", cls);
    return reg_is(key, "NTMPDriver", "rdcupad.sys") && reg_is(key, "DevLoader", LATE_LOADER) &&
           reg_is(key, "InfPath", LATE_INF);
}

/* The check after a restart looks at one that Windows bound by itself too. */
static void t_late_failed_start(void)
{
    late_base();
    fake_problem(&fk, LATE1, 10);
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(strstr(out, "The driver did not start: USB\\VID_045E&PID_028E\r\n") != 0 && reg_absent("Enum\\" LATE1, "Driver") &&
              reg_is("Enum\\" LATE3, "Driver", "HIDClass\\0013") && !file_has(REC, "Path=" LATE1) &&
              file_has(REC, "Path=" LATE3), "a device bound later is given back when its driver does not start");
    CHECK(strstr(out, S9X_TEXT_RESTART) != 0, "verify: a device given back asks for the restart");
}

/* A rename still to run and another file that is wrong: the check fails, and
   comes again all the same. */
static void t_verify_failed_and_owed(void)
{
    int rc;
    deferred_upgrade();
    fake_text(&fk, SYS "\\RDCMOU.DRV", "changed");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && strstr(out, "RDCMOU.DRV") != 0, "verify: the wrong file is named");
    CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "verify: failed with a rename to run, it comes again");
}

/* A device with a row goes back while another file is wrong: the row is gone
   from the record, and the next check passes once the file is right. */
/* The device runs on Windows' HID driver when Setup comes. */
static void before_setup(void)
{
    fake_reg_str(&fk, "Enum\\" UDEV, "Driver", "HIDClass\\0007");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "HIDDEV.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "HID_Inst");
}

#ifndef S9X_FAMILY_95
/* The switch as shipped: Me leaves a USB screen, by its id or by what it
   reports, to Windows; 98 and 98 SE take it. */
static void t_screens_me(void)
{
    static const char *const versions[] = { "4.10.1998", "4.10.2222", "4.90.3000" };
    unsigned i;
    CHECK(S9X_USB_SCREENS_ME == 1, "Me: USB screens are offered in the program");
    for (i = 0; i < 12; i++) {
        /* the switch both ways; me: Me with it off */
        int on = i >= 6, me = i % 6 / 2 == 2 && !on, listed = i & 1, rc;
        base(0);
        env.usb_screens_me = on;
        strcpy(env.version_number, versions[i % 6 / 2]);
        kit_app();
        touch_screen("000D_U:0004");
        if (listed) fake_reg_str(&fk, "Enum\\" SCREEN, "HardwareID", "USB\\VID_0430&PID_056A");
        opt.list = 1;
        run();
        CHECK(!strstr(out, "USB touch screen") == me, "the switch: only Me names no USB touch screen");
        CHECK(!me || strstr(out, "[ ] Touch screens and pens - Not found\r\n") != 0,
              "Me: the row stays for the serial route");
        reset_opt();
        fk.loglen = 0;
        fk.logtext[0] = 0;
        rc = run();
        CHECK(rc == 3 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", me ? "hidusb.sys" : "RDCTOUCH.SYS"),
              "the switch: Me keeps Windows' driver on the screen, 98 and 98 SE get ours");
        CHECK(there(WIN "\\SYSTEM32\\DRIVERS\\RDCTOUCH.SYS") == !me && there(WIN "\\INF\\OTHER\\RDCTCH9X.INF") == !me &&
                  (fake_find(&fk, LINK_TOUCH) != 0) == !me, "the switch: driver, INF and calibration item");
        CHECK(!strstr(fake_log(&fk), "Left to Windows (Setup does not set up USB touch screens on this version): "
                      "USB\\VID_1209&PID_0005") == !me,
              "the switch: the log says so on Me alone");
        CHECK(reg_is(SPART1, "Driver", "Mouse\\0001") == me, "Me: the screen's collections are not touched");
    }
    /* A screen and nothing else: Me takes RDCHID.VXD for its guard, 98 SE
       does not; and a later run that drops the pointing kinds keeps it. */
    for (i = 0; i < 4; i++) {
        int me = i & 1, later = i >= 2;
        base(0);
        env.usb_screens_me = S9X_USB_SCREENS_ME;
        strcpy(env.version_number, me ? "4.90.3000" : "4.10.2222");
        kit_app();
        touch_screen("000D_U:0004");
        if (later) {
            run();
            reset_opt();
        }
        drop_kinds(RK_BIT(RK_K_TOUCHPAD) | RK_BIT(RK_K_MOUSE));
        run();
        CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"), "a screen alone is set up");
        CHECK(!me || (there(SYS "\\RDCHID.VXD") &&
                      reg_is("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD", "RDCHID.VXD")),
              "Me: a screen alone brings RDCHID.VXD");
        if (!me) {
            restart_windows();
            CHECK(!there(SYS "\\RDCHID.VXD") &&
                      reg_absent("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD"),
                  "98 SE: a screen alone brings no RDCHID.VXD, and a later run takes it out");
        }
    }
    /* The collection RDCTOUCH.SYS leaves without a usage keeps what Windows
       gave it: Setup makes no mouse of it. */
    base(0);
    env.usb_screens_me = S9X_USB_SCREENS_ME;
    strcpy(env.version_number, "4.90.3000");
    kit_app();
    touch_screen("000D_U:0004");
    run();
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_UP:0001_U:0000,HID_DEVICE");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "HIDClass");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "HIDClass\\0002");
    reset_opt();
    run();
    CHECK(reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "HIDClass\\0002") &&
              reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "HIDClass"),
          "Me: the collection with no usage is left to what it has");
    /* An earlier install made it a mouse; Windows has added the new ids
       behind the old. It loses binding and ids, and Windows looks again. */
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002,HID_DEVICE,"
                 "HID_DEVICE_UP:0001_U:0000");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "Mouse");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001");
    reset_opt();
    run();
    CHECK(reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver") &&
              reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class") &&
              reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID"),
          "Me: a mouse left on the collection with no usage is taken off it");
    /* 98 SE: the same names are left as they are. */
    base(0);
    env.usb_screens_me = S9X_USB_SCREENS_ME;
    strcpy(env.version_number, "4.10.2222");
    kit_app();
    touch_screen("000D_U:0004");
    run();
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0000");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001");
    reset_opt();
    run();
    CHECK(reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001"),
          "98 SE: a mouse on the third collection stays");
    /* Me, Setup over an earlier installation: the node still has the ids and
       the mouse it got then. Both go, once, for Windows to look again; a check
       after a restart leaves the mouse Windows then gives it. */
    base(0);
    env.usb_screens_me = S9X_USB_SCREENS_ME;
    strcpy(env.version_number, "4.90.3000");
    kit_app();
    touch_screen("000D_U:0004");
    run();
    restart_windows();
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002,HID_DEVICE");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "Mouse");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001");
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001"),
          "Me: the check leaves a mouse Windows gave the third collection");
    reset_opt();
    run();
    CHECK(reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver") &&
              reg_absent("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID"),
          "Me: a later Setup takes the mouse and its ids off the third collection");
    /* Windows gives a device that moves relatively its mouse again: the
       next Setup leaves it. */
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002,HID_DEVICE");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Class", "Mouse");
    fake_reg_str(&fk, "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001");
    reset_opt();
    run();
    CHECK(reg_is("Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, "Driver", "Mouse\\0001"),
          "Me: a mouse Windows gave again stays");
    /* Me, the screen dropped with the pointing kinds: while its handback has
       to wait, RDCHID.VXD stays; once it is given back, the driver goes. */
    base(0);
    env.usb_screens_me = S9X_USB_SCREENS_ME;
    strcpy(env.version_number, "4.90.3000");
    kit_app();
    touch_screen("000D_U:0004");
    run();
    fk.helper = H_ABSENT;
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCH) | RK_BIT(RK_K_TOUCHPAD) | RK_BIT(RK_K_MOUSE));
    i = run();
    CHECK(i == 4 && reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS") && there(SYS "\\RDCHID.VXD") &&
              reg_is("System\\CurrentControlSet\\Services\\VxD\\RDCHID", "StaticVxD", "RDCHID.VXD"),
          "Me: a screen still bound keeps RDCHID.VXD");
    fk.helper = H_NORMAL;
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCH) | RK_BIT(RK_K_TOUCHPAD) | RK_BIT(RK_K_MOUSE));
    run();
    restart_windows();
    CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys") && !there(SYS "\\RDCHID.VXD"),
          "Me: with the screen given back RDCHID.VXD goes");
    /* A listed screen that does not say what it is; and a device that is no
       screen at all is not named. */
    for (i = 0; i < 2; i++) {
        base(0);
        env.usb_screens_me = 0;
        strcpy(env.version_number, "4.90.3000");
        kit_app();
        touch_screen("0001_U:0002");
        if (!i) fake_reg_str(&fk, "Enum\\" SCREEN, "HardwareID", "USB\\VID_0430&PID_056A");
        run();
        CHECK(reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "hidusb.sys") &&
                  (strstr(fake_log(&fk), "Left to Windows (Setup does not set up USB touch screens on this version): "
                          "USB\\VID_1209&PID_0005") != 0) == !i && !strstr(fake_log(&fk), "INST_0"),
              "the switch: the log names a listed screen by its id alone");
    }
}
#endif

static void t_back_at_restart(void)
{
    int rc, n;
    /* A removal: the old driver takes over at the restart, so Windows does not
       install its collections beside the next job. */
    usb_base();
    before_setup();
    run();
    restart_windows();
    remove_all();
    n = fk.jobs;
    rc = run();
    CHECK(rc == 3 && fk.jobs > n && reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys"), "removal: the old driver is back");
#ifdef S9X_FAMILY_95
    CHECK(!strstr(fk.back_job, "nocm"), "removal: 95 has no collection nodes to wait for");
#else
    CHECK(strstr(fk.back_job, "FLAGS quiet nocm\r\n") != 0, "removal: it takes over at the restart");
#endif
    /* One goes back and another cannot: the restart is asked for all the same,
       also when only this kind is taken out. On 95 the device is back at once,
       and the run that takes the kind out still ends with what a restart is
       asked for after a whole run (result 3). */
    for (n = 0; n < 2; n++) {
        usb_base();
        before_setup();
        fake_device(&fk, UDEV2, UIDS, 1);
        run();
        restart_windows();
        fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "OTHER.INF");
        if (n) {
            reset_opt();
            drop_kinds(UKIND);
        } else {
            remove_all();
        }
        rc = run();
        CHECK(rc == 4 && strstr(out, S9X_TEXT_RESTART) != 0, "removal: with something left the restart is asked for too");
        if (rc != 4) fprintf(stderr, "%d: rc %d %s\n", n, rc, out);
    }
    /* The check after a restart gives a device back to be used at once. */
    usb_base();
    before_setup();
    run();
    restart_windows();
    fake_problem(&fk, UDEV, 10);
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(reg_is(CLASS "HIDClass\\0007", "NTMPDriver", "hidusb.sys") && strstr(fk.back_job, "HIDDEV.INF") != 0 &&
              !strstr(fk.back_job, "nocm"), "check after a restart: it takes over at once");
}

static void t_verify_back_and_failed(void)
{
    struct ffile *x;
    char *was;
    unsigned long len;
    int rc;
    usb_base();
    run();
    restart_windows();
    CHECK(file_has(REC, "Path=" UDEV), "verify, back and failed: the device has a row");
    fake_problem(&fk, UDEV, 10);
    x = fake_find(&fk, SYS "\\RDCMOU.DRV");
    was = malloc(len = x->len);
    memcpy(was, x->data, len);
    fake_text(&fk, SYS "\\RDCMOU.DRV", "changed");
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 2 && reg_absent("Enum\\" UDEV, "Driver") && !file_has(REC, "Path=" UDEV),
          "verify, back and failed: the row went with the device");
    fake_problem(&fk, UDEV, 0);
    fake_file(&fk, SYS "\\RDCMOU.DRV", was, len);
    free(was);
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !strstr(out, "Not bound as the INF writes it"), "verify, back and failed: then the next check passes");
    if (rc) fprintf(stderr, "rc %d %s\n", rc, out);

    /* The record cannot be saved after the give-back: said so, and running
       Setup again, as the text asks, puts all right. */
    usb_base();
    run();
    restart_windows();
    fake_problem(&fk, UDEV, 10);
    strcpy(fk.fail_write, INST "\\RDCH9X.NEW");
    reset_opt();
    opt.verify = 1;
    rc = run();
    fk.fail_write[0] = 0;
    CHECK(rc == 2 && strstr(out, "Could not write: " REC) != 0 && !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE),
          "verify, record not saved: said so, and the next check comes");
    fake_problem(&fk, UDEV, 0);
    fake_device(&fk, UDEV, UIDS, 1);
    reset_opt();
    rc = run();
    CHECK(rc == 3 && file_has(REC, "Path=" UDEV), "verify, record not saved: Setup again takes the device");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0, "verify, record not saved: and its check passes");
}

/* A check that owes another one keeps it registered at every moment, and one
   that owes none says so when the registration stays. */
/* Twice without a pointer: Windows gets the device back, with no switch from
   the user. A device that is only late at one start keeps the driver. */
static void t_handed_back(void)
{
    int rc;

    base(0);
    kit_app();
    CHECK(run() == 3, "handed back: installed");
    fk.evidence_empty = 1;
    CHECK(first_start() == 4, "handed back: the first check only says it");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "handed back: one check changes nothing");
    rc = first_start();
    CHECK(rc == 3 && strstr(out, "Windows has its own driver for it again"), "handed back: said, and to restart");
    CHECK(!file_has(REC, "Restart=none"), "handed back: the restart is owed");
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse") &&
          reg_is(ENUM_PS2, "DeviceDesc", "Standard PS/2 Port Mouse") &&
          file_has(WIN "\\SYSTEM.INI", "mouse.drv=mouse.drv") && !start_broken(), "handed back: Windows' own mouse driver");
    CHECK(reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE) && file_has(INST "\\RDCH9X.REC", "Phase=done"),
          "handed back: no further check");
    start_again();
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !there(SYS "\\RDCMOU.DRV") && 
              !file_has(REC, "Path=" SYS "\\RDCMOU.DRV") && !file_has(REC, "Path=" SYS "\\RDCWHL.EXE"),
          "handed back: a later check by hand finds nothing missing");
    start_again();
    fk.evidence_empty = 0;
    reset_opt();
    CHECK(run() == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "handed back: Setup again installs it again");
    start_again();
    reset_opt();
    opt.uninstall = 1;
    CHECK(run() == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "handed back, installed again: removal");

    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    first_start();
    first_start();
    start_again();
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    start_again();
    CHECK(rc == 3 && !there(REC) && !there(SYS "\\RDCHID.VXD") && !start_broken(), "handed back: removal completes");

    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    first_start();
    fk.evidence_empty = 0;
    CHECK(first_start() == 0 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") &&
          reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "a pad that is late once stays with the driver");
    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    first_start();
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 4 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") &&
          !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "a check run by hand before the restart does not count");

    /* A touch screen needs Setup's mouse driver too: the device stays. */
    base(0);
    kit_app();
    opt.serial_choice[0] = 0;
    add_kinds(RK_BIT(RK_K_TOUCH));
    run();
    fk.evidence_empty = 1;
    first_start();
    CHECK(!strstr(out, "takes the device back by itself"), "a touch screen chosen: not said to go back by itself");
#ifndef S9X_FAMILY_95
    /* On 95 the serial part is still to be installed here, and that is said instead. */
    CHECK(strstr(out, NO_POINTER_KEPT) != 0, "a touch screen chosen: the way out is to remove");
#endif
    first_start();
    CHECK(reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") && !start_broken(),
          "a touch screen chosen: nothing is handed back");

    /* A power cut in the hand-back leaves a system that starts. */
    {
        unsigned long k;
        int crashed = 1, tried = 0, bad = 0;
        const char *why;
        for (k = 1; crashed && k < 4000; k++) {
            base(0);
            kit_app();
            run();
            fk.evidence_empty = 1;
            first_start();
            fk.crash_after = k;
            fk.changes = 0;
            first_start();
            crashed = fk.crashed;
            fake_power_on(&fk);
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            start_again();
            if ((why = start_broken()) != 0 && bad++ < 5) fprintf(stderr, "  stop at change %lu: %s\n", k, why);
            fk.crash_after = 0;
            fk.evidence_empty = 1;
            if (!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE)) first_start();
            start_again();
            if ((why = start_broken()) != 0 && bad++ < 10) fprintf(stderr, "  after the next check, %lu: %s\n", k, why);
            tried++;
        }
        CHECK(tried > 1 && !bad, "handed back: a power cut anywhere leaves a system that starts");
    }

    /* The count does not last: a later install starts anew. */
    reset_opt();
    run();
    start_again();
    fk.evidence_empty = 1;
    CHECK(first_start() == 4 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"), "... and the next install counts anew");
}

static void t_no_pointer_and_owed(void)
{
    int rc;

    /* A USB device that Windows starts at the next restart does not hide it. */
    usb_base();
    kit_app();
    CHECK(run() == 3, "no pointer, USB device owed: installed");
    restart_windows();
    fk.evidence_empty = 1;
    fake_problem(&fk, UDEV, 14);
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 4 && strstr(out, NO_POINTER) && strstr(out, NO_POINTER_RUN), "no pointer, USB device owed: said too");
    CHECK(strstr(out, S9X_TEXT_RESTART) && strstr(fake_log(&fk), "Restart: needed: Windows waits to start a device (code 14): "),
          "no pointer, USB device owed: its restart is asked for");
    CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "no pointer, USB device owed: the check comes again");

    /* A driver file still to be replaced: its pointers are the next start's. */
    deferred_upgrade();
    fk.evidence_empty = 1;
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 4 && !strstr(out, NO_POINTER) && !fk.waited_ms, "a rename still to run: no word on the pointer yet");
}

static void t_verify_runonce(void)
{
    unsigned long k;
    int crashed = 1, tried = 0, lost = 0, rc;
    for (k = 1; crashed && k < 4000; k++) {
        late_base();
        fake_problem(&fk, LATE1, 14); /* starts only after another restart */
        reset_opt();
        opt.verify = 1;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        /* Before the first change the value Windows used up is what it was. */
        if (k > 1 && reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE) && lost++ < 5)
            fprintf(stderr, "  stop at change %lu: no next check\n", k);
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        tried++;
    }
    CHECK(tried > 1 && !lost, "verify: the check that is owed stays registered");
    late_base();
    reset_opt();
    opt.verify = 1;
    strcpy(fk.fail_del, S9X_RUNONCE_VALUE);
    rc = run();
    fk.fail_del[0] = 0;
    CHECK(rc == 2 && strstr(out, S9X_RUNONCE_VALUE) != 0, "verify: a registration that stays is named");
}

/* The give-back of the check after a restart does not end: nothing is
   written beside it, and the check comes again at the next start. */
static void t_verify_helper_pending(void)
{
    char *before, *after;
    int rc, n;
    for (n = 1; n <= 2; n++) { /* the probe, then the give-back */
        late_base();
        fake_problem(&fk, LATE1, 10);
        sys.reg_delete_value(sys.ctx, S9X_RUN_KEY, S9X_RUNONCE_VALUE);
        fk.pend_job = fk.jobs + n;
        reset_opt();
        opt.verify = 1;
        rc = run();
        CHECK(rc == 2 && strstr(out, S9X_TEXT_HELPER_PENDING) != 0, "verify, pending job: result 2 and its text");
        CHECK(fk.frozen == 0, "verify, pending job: nothing is written after it");
        CHECK(there(INST "\\RDCHSET.LCK"), "verify, pending job: the lock stays");
        /* Its row is not in the record yet: the next check finds it again. */
        CHECK(file_has(REC, "Phase=") && !file_has(REC, "Phase=done"), "verify, pending job: the record stays as it was");
        CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "verify, pending job: it comes again");
        fake_power_on(&fk);
        fk.pend_job = 0;
        restart_windows();
        reset_opt();
        opt.verify = 1;
        run();
        CHECK(reg_absent("Enum\\" LATE1, "Driver") && !file_has(REC, "Path=" LATE1),
              "verify, pending job: done after the next start");
    }
    /* Without the next check registered nothing is begun. */
    late_base();
    fake_problem(&fk, LATE1, 10);
    sys.reg_delete_value(sys.ctx, S9X_RUN_KEY, S9X_RUNONCE_VALUE);
    n = fk.jobs;
    before = fake_snapshot(&fk);
    fk.fail_set = 1;
    reset_opt();
    opt.verify = 1;
    rc = run();
    fk.fail_set = 0;
    after = fake_snapshot(&fk);
    CHECK(rc == 2 && fk.jobs == n && !strcmp(before, after) && reg_is("Enum\\" LATE1, "Driver", "HIDClass\\0011"),
          "verify: nothing is begun without the next check");
    free(before);
    free(after);
}

static void t_late_pads(void)
{
    unsigned long k;
    int rc, crashed = 1, tried = 0, bad = 0, torn = 0;

    late_base();
    CHECK(file_is(WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS", "pad minidriver"), "late pads: the driver is there without a pad");
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(rc == 3, "late pads: removal");
    CHECK(!fake_key_exists(&fk, 0, "Enum\\" LATE1) && !fake_key_exists(&fk, 0, "Enum\\" LATE3), "late pads: plugged ones");
    CHECK(!fake_key_exists(&fk, 0, "Enum\\" LATE2), "late pads: one that is not plugged in");
    CHECK(reg_is("Enum\\" LATE4, "Driver", "HIDClass\\0014") && reg_is(CLASS "HIDClass\\0014", "NTMPDriver", "hidusb.sys"),
          "late pads: another driver stays");
    CHECK(!fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS"), "late pads: the driver is gone");

    for (k = 1; crashed && k < 4000; k++) {
        late_base();
        reset_opt();
        opt.uninstall = 1;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        tried++;
        if (!late_whole(LATE1, "HIDClass\\0011") || !late_whole(LATE2, "HIDClass\\0012")) {
            if (torn++ < 5) fprintf(stderr, "  stop at change %lu: a binding is not whole\n", k);
        }
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        if (!rec_present()) continue;
        reset_opt();
        opt.uninstall = 1;
        run();
        restart_windows();
        if (fake_key_exists(&fk, 0, "Enum\\" LATE1) || fake_key_exists(&fk, 0, "Enum\\" LATE2) ||
            fake_key_exists(&fk, 0, "Enum\\" LATE3) || fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS") ||
            !reg_is(CLASS "HIDClass\\0014", "NTMPDriver", "hidusb.sys")) {
            if (bad++ < 5) fprintf(stderr, "  stop at change %lu: not finished by the next removal\n%s\n", k, out);
        }
    }
    CHECK(tried > 20 && !bad, "late pads: a removal stopped anywhere is finished by the next");
    CHECK(!torn, "late pads: and leaves each pad bound or taken out, not half");
    printf("  late pads: %d stops\n", tried);
}

/* ---- the serial touch screen (record 0011 section 7.6.9) ---- */

#define WINHID_S "Software\\RDC\\WinHid"
#define COMNODE(n) "BIOS\\*PNP0501\\0" n

static void com_port(const char *node, const char *name, const char *cls, int present)
{
    char key[300], drv[64];
    static int n = 7;
    sprintf(key, "Enum\\%s", node);
    fake_device(&fk, node, "*PNP0501", present);
    fake_reg_str(&fk, key, "Class", "Ports");
    fake_reg_str(&fk, key, "PortName", name);
    sprintf(drv, "%s\\%04d", cls, n++);
    fake_reg_str(&fk, key, "Driver", drv);
}

static void serial_base(void)
{
    base(0);
    kit_app();
    /* A USB screen row that waits for rdc-winwdm is not what these read. */
    env.usb_screens_95 = 0;
    com_port(COMNODE("D"), "COM1", "Ports", 1);
    com_port(COMNODE("E"), "COM2", "Ports", 1);
    com_port(COMNODE("F"), "COM3", "Ports", 1);
}

static void serial_opt(const char *choice)
{
    reset_opt();
    opt.serial = 1;
    strcpy(opt.serial_choice, choice);
}

static void serial_off(void)
{
    reset_opt();
    opt.noserial = 1;
}

static int serial_is(const char *value)
{
    /* No port: no value, or the empty one the INFs seed. */
    return value ? reg_is(WINHID_S, "SerialTouch", value)
                 : reg_absent(WINHID_S, "SerialTouch") || reg_is(WINHID_S, "SerialTouch", "");
}

static void remove_it(void)
{
    reset_opt();
    opt.uninstall = 1;
    run();
    restart_windows();
}

static void t_serial_switch(void)
{
    int rc;

    serial_base();
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 3 && serial_is("COM2"), "serial: /serial= writes the port");
    CHECK(strstr(out, "Serial touch screen: COM2") != 0, "serial: the plan names it");
    CHECK(there(SYS "\\RDCHID.VXD") && there(SYS "\\RDCMOU.DRV") && there(INST "\\RDCHCF32.EXE"),
          "serial: the drivers and the program it needs");
    CHECK(fake_find(&fk, LINK_TOUCH) != 0, "serial: the calibration item at once");
    CHECK(file_has(REC, "SerialSet==COM2|") && file_has(REC, "PriorSerialTouch=-") &&
          !file_has(REC, "SerialFrom="), "serial: recorded with what stood there");
    restart_windows();
    reset_opt();
    opt.upgrade = 1;
    rc = run();
    CHECK(ended(rc) && serial_is("COM2") && fake_find(&fk, LINK_TOUCH), "serial: an upgrade keeps it");
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(fake_find(&fk, LINK_TOUCH) != 0, "serial: the check keeps the item");
    serial_opt("COM3 9600 elo");
    rc = run();
    CHECK(rc == 3 && serial_is("COM3 9600 elo") && file_has(REC, "PriorSerialTouch=-"),
          "serial: another port, the first value still the prior");
    remove_it();
    CHECK(serial_is(0), "serial: the removal takes out what Setup set");
}

/* The calibration item is there only while Setup keeps a screen that can be
   calibrated. */
static void t_app_touch_gone_serial(void)
{
    int rc;

    serial_base();
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, LINK_TOUCH), "item gone: a serial screen has it");
    restart_windows();
    /* The driver still serves the port until the restart. */
    evidence(0, 16 /* serial touch */, 1 /* served */, 0);
    serial_off();
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, LINK_TOUCH) && fake_find(&fk, LINK_SETTINGS),
          "item gone: /noserial takes the calibration item out, the settings item stays");
    restart_windows();
    fk.evidence_len = 0;
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(!fake_find(&fk, LINK_TOUCH), "item gone: the check does not put it back");
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 3 && fake_find(&fk, LINK_TOUCH), "item gone: a screen set up again has it again");

    /* Taken out by someone with another profile. */
    restart_windows();
    fk.programs = "C:\\WINDOWS\\Profiles\\other\\Start Menu\\Programs";
    serial_off();
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, LINK_TOUCH), "item gone: from the profile it was made in too");
    fk.programs = 0;
}

/* A screen the driver reports keeps the item over a later run. */
static void t_app_touch_i2c_kept(void)
{
    int rc;

    base(0);
    kit_app();
    rc = run();
    CHECK(rc == 3 && !fake_find(&fk, LINK_TOUCH), "item: none without a screen");
    restart_windows();
    evidence(0, 13 /* I2C touch screen */, 2 /* fallback */, 0);
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(fake_find(&fk, LINK_TOUCH), "item: the check adds it for the driver's I2C screen");
    reset_opt();
    rc = run();
    CHECK(ended(rc) && fake_find(&fk, LINK_TOUCH), "item: a later run keeps it");
}

static void t_serial_hand(void)
{
    int rc;

    serial_base();
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM3 penmount");
    add_kinds(K_TOUCH);
    rc = run();
    CHECK(rc == 3 && serial_is("COM3 penmount") && !file_has(REC, "SerialSet="),
          "serial: a value set by hand is kept and not claimed");
    CHECK(fake_find(&fk, LINK_TOUCH) != 0, "serial: its calibration item");
    serial_opt("COM2");
    run();
    CHECK(serial_is("COM2") && file_has(REC, "PriorSerialTouch==COM3 penmount|"), "serial: a switch replaces it");
    reset_opt();
    opt.uninstall = 1;
    opt.list = 1;
    run();
    CHECK(strstr(out, "Serial touch screen: COM3 penmount") != 0, "serial: the removal plan names what comes back");
    remove_it();
    CHECK(serial_is("COM3 penmount"), "serial: the removal brings the hand value back");

    serial_base();
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM3");
    add_kinds(K_TOUCH);
    run();
    serial_off();
    rc = run();
    CHECK(serial_is(0) && strstr(out, "Remove the serial touch screen port") != 0, "serial: /noserial removes it");
    remove_it();
    CHECK(serial_is("COM3"), "serial: and the removal brings it back");

    serial_base();
    serial_opt("COM2");
    run();
    serial_off();
    run();
    CHECK(serial_is(0) && !fake_find(&fk, INST "\\RDCHSET.LCK"), "serial: /noserial after /serial=");
    remove_it();
    CHECK(serial_is(0), "serial: nothing to bring back");

    serial_base();
    serial_opt("COM2");
    run();
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM1 elo");
    remove_it();
    CHECK(serial_is("COM1 elo"), "serial: a value changed since is the user's");

    serial_base();
    serial_opt("COM2");
    run();
    reset_opt();
    drop_kinds(K_TOUCH);
    run();
    CHECK(serial_is(0) && !file_has(REC, "SerialSet="), "serial: leaving out touch screens gives it back");

    /* Blanks at the end come back as they were. */
    serial_base();
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM3 elo ");
    serial_opt("COM2");
    run();
    remove_it();
    CHECK(serial_is("COM3 elo "), "serial: the prior value is kept to the byte");

    /* No driver in the plan: /noserial holds all the same. */
    serial_base();
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM3");
    serial_off();
    only_kinds(K_SET);
    run();
    CHECK(serial_is(0), "serial: /noserial without the driver");
    restart_windows();
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(serial_is(0), "serial: and a later run keeps it removed");
    remove_it();
    CHECK(serial_is("COM3"), "serial: until the removal");

    serial_base();
    serial_off();
    rc = run();
    CHECK(rc == 3 && serial_is(0) && !file_has(REC, "SerialSet="), "serial: /noserial on a clean system");
}

static void serial_refused(const char *choice, const char *what)
{
    int rc;
    serial_opt(choice);
    rc = run();
    CHECK(rc == 1 && serial_is(0) && !rec_present() &&
          strstr(out, "No touch screen can be used on this serial port.") != 0, what);
}

static void t_serial_ports(void)
{
    int rc;

    serial_base();
    serial_refused("COM5", "serial: a port Windows does not have");

    serial_base();
    com_port(COMNODE("9"), "COM123", "Ports", 1);
    serial_refused("COM1234", "serial: a longer name than a port's");

    serial_base();
    fake_device(&fk, "Root\\*PNP0F0C\\0000", "*PNP0F0C", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "Class", "Mouse");
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "Driver", "Mouse\\0007");
    fake_reg_str(&fk, CLASS "Mouse\\0007", "PortName", "COM2");
    serial_refused("COM2", "serial: a mouse whose class key names the port");

    serial_base();
    com_port(COMNODE("9"), "COM6", "Ports", 0);
    serial_refused("COM6", "serial: a port that is not present");

    serial_base();
    fake_device(&fk, "Root\\*PNP0F0C\\0000", "*PNP0F0C", 1);
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "Class", "Mouse");
    fake_reg_str(&fk, "Enum\\Root\\*PNP0F0C\\0000", "PortName", "COM2");
    serial_refused("COM2", "serial: a serial mouse's port");

    serial_base();
    fake_device(&fk, "Root\\Modem\\0000", "PNPC000", 1);
    fake_reg_str(&fk, "Enum\\Root\\Modem\\0000", "Class", "Modem");
    fake_reg_str(&fk, "Enum\\Root\\Modem\\0000", "Driver", "Modem\\0000");
    fake_reg_str(&fk, CLASS "Modem\\0000", "AttachedTo", "COM2");
    serial_refused("COM2", "serial: a modem's port");

    serial_base();
    fake_reg_str(&fk, WINHID_S, "Options", "/D /COM1");
    serial_refused("COM1", "serial: COM1 kept for the driver's log");

    serial_base();
    fake_reg_str(&fk, WINHID_S, "Options", "/D /COM1");
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 3 && serial_is("COM2"), "serial: /COM1 keeps no other port");

    serial_base();
    fake_text(&fk, WIN "\\SYSTEM.INI",
              "[boot]\r\nmouse.drv=vendor.drv\r\n[386Enh]\r\nmouse=*vmouse, msmouse.vxd\r\n");
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 1 && serial_is(0) && strstr(out, "SYSTEM.INI names another mouse driver.") != 0,
          "serial: refused beside another mouse driver");

    serial_base();
    serial_opt("COM2");
    opt.list = 1;
    rc = run();
    CHECK(rc == 0 && serial_is(0) && !rec_present() && strstr(out, "Serial touch screen: COM2") != 0,
          "serial: /list shows it and writes nothing");
}

static void t_serial_window(void)
{
    serial_base();
    opt.yes = 0;
    serial_click = 1;
    serial_click_port = "COM2";
    serial_click_ctl = "penmount6000";
    run();
    CHECK(serial_seen_usable && !serial_seen_on && !strcmp(serial_seen_port, "COM1") &&
          !strcmp(serial_seen_ctl, "auto"), "serial window: clear, COM1 and auto at first");
    CHECK(serial_is("COM2 penmount6000") && fake_find(&fk, LINK_TOUCH), "serial window: the box sets it");
    reset_opt();
    opt.yes = 0;
    serial_click = -1;
    run();
    CHECK(serial_seen_on && !strcmp(serial_seen_port, "COM2") && !strcmp(serial_seen_ctl, "penmount6000") &&
          serial_is("COM2 penmount6000"), "serial window: it shows what is set, and keeps it");
    reset_opt();
    opt.yes = 0;
    serial_click = 0;
    serial_click_port = "COM2";
    serial_click_ctl = "penmount6000";
    run();
    CHECK(serial_is(0), "serial window: the box cleared removes it");
    serial_click = -1;

    serial_base();
    serial_opt("COM2 9600 elo");
    opt.yes = 0;
    serial_click = 1;
    serial_click_port = "COM3";
    serial_click_ctl = "elo";
    run();
    CHECK(serial_is("COM3 9600 elo"), "serial window: the baud rate stays with its controller");
    serial_click = -1;

    /* The box ticked and cleared in one window leaves no calibration item
       in the plan, and the run goes on. */
    serial_base();
    opt.yes = 0;
    serial_twice = 1;
    serial_click = 1;
    serial_click_port = "COM2";
    serial_click_ctl = "auto";
    run();
    CHECK(serial_is(0) && rec_present() && !fake_find(&fk, LINK_TOUCH),
          "serial window: ticked and cleared again installs without it");
    serial_click = -1;
    serial_twice = 0;
}

/* A cut at any change: the value ends as it was before Setup. */
static void t_serial_interrupted(void)
{
    unsigned long k;
    int crashed = 1, tried = 0, bad = 0, again;
    for (again = 0; again < 2; again++) {
        for (k = 1, crashed = 1; crashed && k < 4000; k++) {
            serial_base();
            fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM3 elo");
            serial_opt("COM2");
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (!crashed) break;
            tried++;
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            if (again) {
                serial_opt("COM1");
                run();
                restart_windows();
            }
            if (rec_present()) remove_it();
            if (!serial_is("COM3 elo") && bad++ < 5)
                fprintf(stderr, "  stop at change %lu (%d): SerialTouch is not as it was\n%s\n", k, again, out);
        }
    }
    CHECK(tried > 40 && !bad, "serial: a cut run leaves nothing of its own in SerialTouch");
}

/* ---- the I2C row: a controller, and nothing lists what is on it ---- */

static void blind_base(void)
{
    base(1);
    kit_app();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    bus_there = 1;
}

static void window_run(int click)
{
    reset_opt();
    opt.yes = 0;
    i2c_click = click;
    run();
    i2c_click = -1;
    restart_windows();
}

/* A later kit: other bytes for both bus files. */
static void second_bus_kit(void)
{
    char *t = malloc(strlen(platdev_free) + 32);
    sprintf(t, "%s\r\n; second kit\r\n", platdev_free);
    kit_file("PLATDEV.INF", t);
    free(t);
    kit_file("PLAT.VXD", "PLAT second kit");
    fake_version(&fk, KIT "\\PLAT.VXD", 0x00000003UL, 1);
    kit_sums();
}

#define PLAN_I2C "  Install: I2C bus driver\r\n"

#define IDEV "ACPI\\PNP0C50\\1"
#define IIDS "ACPI\\PNP0C50"

/* A ticked I2C device that waits for the bus and is away while the window is
   accepted is not forgotten; a click on its row while it is away ends the
   request. */
static void t_i2c_row_waiting_away(void)
{
    int way;
    for (way = 0; way < 3; way++) {
        blind_base();
        fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
        fake_device(&fk, IDEV, IIDS, 1);
        window_run(1);
        CHECK(file_has(REC, "Waiting=") && !file_has(REC, "Waiting=0\r\n") && !there(SYS "\\PLAT.VXD"),
              "i2c away: recorded as waiting");
        fake_reg_delete_tree(&fk, 0, S9X_PLATFORM_SETUP_KEY);
        fake_unplug(&fk, IDEV);
        start_again();
        tick_found = 0;
        conn_name = "-";          /* the Devices page, accepted */
        window_run(way == 2 ? 0 : -1);
        conn_name = 0;
        tick_found = 1;
        CHECK(file_has(REC, "Waiting=0\r\n") == (way == 2) && !there(SYS "\\PLAT.VXD"),
              "i2c away: the mark stays unless the row is clicked clear");
        fake_device(&fk, IDEV, IIDS, 1);
        start_again();
        reset_opt();
        if (way == 1) {
            opt.upgrade = 1;
        } else {
            opt.yes = 0;
            tick_found = 0;
            conn_name = "-";
        }
        run();
        conn_name = 0;
        tick_found = 1;
#ifdef S9X_FAMILY_95
        /* Windows 95 lists no I2C device: the row starts clear again, and
           the mark is what is left of the request. */
        CHECK(file_has(REC, "Waiting=20\r\n") == (way != 2), "i2c away: the request is still recorded");
#else
        CHECK(!!there(SYS "\\PLAT.VXD") == (way != 2) && (way == 2 || file_has(REC, "Waiting=0\r\n")),
              "i2c away: connected again, it is installed");
#endif
   }
}

#ifdef S9X_FAMILY_98ME
/* Mice alone waits on the I2C pointer, in a record that does not name the
   kinds a wait asked for, and no PS/2 device is there. The window is
   accepted while the device is away, which takes the kind out of Kinds: what
   was asked is still what comes back, at whatever change of that run the
   power goes. */
static void mice_wait(void)
{
    struct s9x_rec rec;
    char *waiting, *kinds;
    base(1);
    kit_app();
    fake_unplug(&fk, PS2);
    add_kinds(K_SET);
    run();
    memset(&rec, 0, sizeof(rec));
    CHECK(s9x_rec_read(&sys, REC, &rec) == S9X_OK && rec.kinds, "mice: installed");
    if (!rec.kinds) return;
    kinds = rec.kinds;
    waiting = rec.waiting;
    rec.kinds = "MOUSE,SETTINGS";
    rec.waiting = "4";                  /* the I2C pointer */
    CHECK(s9x_rec_write(&sys, REC, &rec) == S9X_OK, "mice: the record written");
    rec.kinds = kinds;
    rec.waiting = waiting;
    s9x_rec_free(&sys, &rec);
    start_again();
}

static void t_kinds_waiting_mice_away(void)
{
    unsigned long k;
    int crashed = 1, tried = 0, bad = 0;
    for (k = 1; crashed && k < 4000; k++) {
        mice_wait();
        reset_opt();
        opt.yes = 0;
        tick_found = 0;
        conn_name = "-";
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        conn_name = 0;
        tick_found = 1;
        if (crashed) {
            fake_power_on(&fk);
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            tried++;
        }
        start_again();
        fake_device(&fk, IDEV, IIDS, 1);
        reset_opt();
        opt.upgrade = 1;
        run();
        /* A cut run may lose the request; it must not widen it. */
        if ((file_has(REC, "TOUCHPAD") || (!crashed && !file_has(REC, "MOUSE:I2C_POINTER"))) && bad++ < 5)
            fprintf(stderr, "  stop at change %lu (%d)\n%s\n", k, crashed, out);
    }
    CHECK(tried > 5 && !bad, "mice: Mice alone comes back");
}
#endif

#ifdef S9X_FAMILY_98ME
/* A record that names no kinds for its wait and lists none of the I2C
   pointer's: the declined one leaves the other, which is what was asked. */
static void t_kinds_waiting_declined(void)
{
    struct s9x_rec rec;
    char *waiting, *kinds, *declined;
    base(1);
    kit_app();
    fake_unplug(&fk, PS2);
    add_kinds(K_SET);
    run();
    memset(&rec, 0, sizeof(rec));
    CHECK(s9x_rec_read(&sys, REC, &rec) == S9X_OK && rec.kinds, "declined: installed");
    if (!rec.kinds) return;
    kinds = rec.kinds;
    waiting = rec.waiting;
    declined = rec.declined;
    rec.kinds = "SETTINGS";
    rec.waiting = "4";                  /* the I2C pointer */
    rec.declined = "TOUCHPAD";
    CHECK(s9x_rec_write(&sys, REC, &rec) == S9X_OK, "declined: the record written");
    rec.kinds = kinds;
    rec.waiting = waiting;
    rec.declined = declined;
    s9x_rec_free(&sys, &rec);
    start_again();
    fake_device(&fk, IDEV, IIDS, 1);
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(file_has(REC, "MOUSE:I2C_POINTER") && !file_has(REC, "TOUCHPAD:I2C_POINTER"),
          "declined: mice come back on the I2C pointer");
}
#endif

/* The record names the kinds a wait asked for: with touch pads left out the
   I2C pointer, asked for with /add:MOUSE, waits for mice alone. */
static void t_kinds_waiting_for(void)
{
    blind_base();
    fake_reg_str(&fk, S9X_PLATFORM_SETUP_KEY "\\0.3.0.0", "Version", "0.3.0.0");
    add_kinds(K_MOUSE);
    drop_kinds(K_PAD);
    run();
    CHECK(file_has(REC, "Waiting=4\r\n") && file_has(REC, "WaitingFor=MOUSE:I2C_POINTER\r\n"),
          "waiting for: the kinds asked are recorded");
}

/* ---- the restart is asked for only where something waits for one ---- */

#define VXD_KEY "System\\CurrentControlSet\\Services\\VxD\\RDCHID"
#define NOTHING_WAITS "nothing that waits for one was changed or found"

/* The last Restart line of the log begins with this. */
static int restart_line(const char *text)
{
    const char *p, *last = 0;
    for (p = fk.logtext; (p = strstr(p, "Restart: ")) != 0; p++) last = p;
    return last && !strncmp(last, text, strlen(text));
}

/* A run of the user. */
static int user_run(void)
{
    reset_opt();
    opt.yes = 0;
    restarts_asked = 0;
    return run();
}

/* It asks for the restart, and the log says for what. */
static void needs(const char *why, const char *what)
{
    char line[300];
    user_run();
    sprintf(line, "Restart: needed: %s", why);
    CHECK(restarts_asked == 1, what);
    CHECK(restart_line(line), what);
    if (!restart_line(line)) fprintf(stderr, "  not: %s\n", line);
    CHECK(!file_has(REC, "Restart=none"), what);
}

static void quiet(const char *what)
{
    int rc = user_run();
    CHECK((rc == 0 || rc == 4) && !restarts_asked && !strstr(out, S9X_TEXT_RESTART), what);
    CHECK(restart_line("Restart: not needed: " NOTHING_WAITS), what);
    if (restarts_asked) fprintf(stderr, "  %s\n", strstr(fk.logtext, "Restart: "));
    CHECK(file_has(REC, "Restart=none"), what);
    CHECK(reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), what);
}

/* Windows starts, and the check runs. */
static void started_again(void)
{
    restart_windows();
    first_start();
    fk.loglen = 0;
    fk.logtext[0] = 0;
}

/* Installed, started again and checked. */
static void settled(void)
{
    base(1);
    kit_app();
    fake_delete(&fk, WIN "\\WININIT.INI");
    needs("file: C:\\WINDOWS\\", "restart need: a first install asks");
    started_again();
}

static void t_restart_need(void)
{
    settled();
    quiet("restart need: nothing changed, nothing asked");
    quiet("restart need: nor at the next run");
    CHECK(user_run() == 0, "restart need: the result of an unchanged run is 0");

    /* Files Windows or a driver loads. */
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: C:\\WINDOWS\\SYSTEM\\RDCHID", "restart need: a repaired driver file asks");
    needs("an earlier run's restart", "restart need: asked again before the restart");
    started_again();
    quiet("restart need: and nothing after it");
    fake_delete(&fk, INST "\\RDCHMON.EXE");
    needs("file: " INST "\\RDCHMON", "restart need: the status program, which Windows starts, asks");
    started_again();
    /* Files only Setup and the user's programs read. */
    fake_delete(&fk, INST "\\RDCHDI.EXE");
    fake_delete(&fk, INST "\\SETUP.EXE");
    fake_delete(&fk, INST "\\RDCHCF32.EXE");
    fake_delete(&fk, INST "\\PKG\\RDCMOU.INF");
    quiet("restart need: Setup's own files ask nothing");
    CHECK(file_is(INST "\\RDCHDI.EXE", "helper") && file_is(INST "\\SETUP.EXE", "setup") &&
          file_is(INST "\\RDCHCF32.EXE", "settings program") && there(INST "\\PKG\\RDCMOU.INF"),
          "restart need: though they were put right");
    /* One of them in use waits in WININIT.INI. */
    fake_text(&fk, KITROOT "\\TOOLS\\RDCHCF32.EXE", "settings program 2");
    kit_sums();
    fake_find(&fk, INST "\\RDCHCF32.EXE")->inuse = 1;
    needs("file: C:\\WINDOWS\\WININIT", "restart need: a file in use asks");
    started_again();

    /* SYSTEM.INI and WIN.INI. */
    fake_text(&fk, WIN "\\SYSTEM.INI", "[boot]\r\nshell=Explorer.exe\r\nmouse.drv=mouse.drv\r\n"
              "[boot.description]\r\nmouse.drv=Standard mouse\r\n[386Enh]\r\nmouse=*vmouse, msmouse.vxd\r\n");
    needs("file: C:\\WINDOWS\\SYSTEM.", "restart need: SYSTEM.INI asks");
    started_again();

    /* The registry the driver reads: wrong, gone, of another type. */
    fake_reg_str(&fk, VXD_KEY, "StaticVxD", "OTHER.VXD");
    needs("registry: " VXD_KEY, "restart need: a wrong StaticVxD asks");
    started_again();
    fake_reg_delete_value(&fk, VXD_KEY, "StaticVxD");
    needs("registry: " VXD_KEY, "restart need: a missing StaticVxD asks");
    started_again();
    fake_reg_set(&fk, 0, VXD_KEY, "StaticVxD", S9X_REG_BINARY, "RDCHID.VXD", 11);
    needs("registry: " VXD_KEY, "restart need: a StaticVxD of another type asks");
    started_again();
    fk.helper = H_ABSENT;                   /* Setup writes the lines itself */
    fake_reg_str(&fk, VXD_KEY, "StaticVxD", "OTHER.VXD");
    needs("registry: " VXD_KEY, "restart need: ... also without the helper");
    fk.helper = H_NORMAL;
    started_again();
    fake_reg_delete_value(&fk, S9X_SETTINGS_KEY, "DebugLevel");
    needs("registry: Software\\RDC\\WinHid", "restart need: a setting the static install seeds asks");
    started_again();
    fake_reg_delete_value(&fk, S9X_UNINSTALL_KEY, "DisplayName");
    quiet("restart need: the Add/Remove entry asks nothing");

    /* The rename queue, of another program too. */
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nC:\\OTHER.DLL=C:\\OTHER.TMP\r\n");
    needs("WININIT.INI still has work for: C:\\OTHER.DLL", "restart need: another program's rename asks");
    fake_delete(&fk, WIN "\\WININIT.INI");
    started_again();
    quiet("restart need: and nothing once it ran");

    /* A device Windows waits to start. */
    other_mouse("HID\\VID_046D&PID_C016\\1", 1);
    fake_reg_set(&fk, 1, "Config Manager\\Enum\\C29AFFFF", "Problem", S9X_REG_DWORD, "\016\0\0\0", 4);
    needs("Windows waits to start a device (code 14): HID\\VID_046D&PID_C016", "restart need: code 14 asks");
    started_again();
    needs("Windows waits to start a device (code 14)", "restart need: and again while it stays");
}

/* A device bound anew, and one left to Have Disk. */
static void t_restart_need_devices(void)
{
    settled();
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    needs("a device's driver was installed or removed: BIOS", "restart need: a device bound anew asks");
    started_again();
    quiet("restart need: and nothing once it is bound");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    fk.helper = H_ABSENT;
    needs("a device is left to Have Disk: ", "restart need: a device left to Have Disk asks");
}

static void code_14(void)
{
    other_mouse("HID\\VID_046D&PID_C016\\1", 1);
    fake_reg_set(&fk, 1, "Config Manager\\Enum\\C29AFFFF", "Problem", S9X_REG_DWORD, "\016\0\0\0", 4);
}

static int (*real_helper)(void *ctx, const char *dir, const char *job, char *result, unsigned size);

static int late_helper(void *ctx, const char *dir, const char *job, char *result, unsigned size)
{
    code_14();
    return real_helper(ctx, dir, job, result, size);
}

static int (*real_delete)(void *ctx, const char *path);
static const char *kept_file;

static int kept_delete(void *ctx, const char *path)
{
    return _stricmp(path, kept_file) ? real_delete(ctx, path) : S9X_FAIL;
}

/* A device that comes while Setup works, a removal that stops half way, and
   what the log says beside a refusal. */
/* The check of a start: once in a start, for two starts at most, and never
   under RunOnce, which Windows works through until it is empty. */
static char *whole_rec;
static void (*real_wait)(void *, unsigned long);

static void rec_back(void *ctx, unsigned long ms)
{
    if (whole_rec) fake_text(&fk, REC, whole_rec);
    whole_rec = 0;
    real_wait(ctx, ms);
}

static void t_check_once_a_start(void)
{
    int rc, n;

    /* No pointer: logons without a start in between count as nothing. */
    base(0);
    kit_app();
    run();
    CHECK(reg_absent(S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE), "check: nothing under RunOnce");
    fk.evidence_empty = 1;
    CHECK(logon() == 0 && !out[0], "check: a logoff before the restart is no start");
    CHECK(first_start() == 4 && strstr(out, NO_POINTER), "check: the first start says it");
    for (n = 0; n < 3; n++)
        CHECK(logon() == 0 && !out[0] && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD"),
              "check: logons after it say and do nothing");
    CHECK(first_start() == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "check: the second start gives it back");
    CHECK(first_start() == 0 && !out[0], "check: and then none comes");
    fk.evidence_empty = 0;

    /* A rename that never runs: said at two starts, then no more. */
    settled();
    kit_mon("status program 2");
    fake_find(&fk, INST "\\RDCHMON.EXE")->inuse = 1;
    needs("file: ", "check: a file in use");
    for (n = 0; n < 4; n++) {
        rc = first_start();                 /* the queue is not run */
        CHECK(n < 2 ? rc == 4 && strstr(out, "Still to be replaced at the next start: ") != 0 : !rc && !out[0],
              n < 2 ? "check: the waiting file is said" : "check: at two starts only");
        CHECK(logon() == 0 && !out[0], "check: once in each");
    }

    /* An install in between counts the starts afresh. */
    usb_base();
    kit_app();
    run();
    restart_windows();
    fake_problem(&fk, UDEV, 14);
    CHECK(first_start() == 4, "check: the waiting device, first start");
    reset_opt();
    run();
    CHECK(first_start() == 4 && first_start() == 4 && first_start() == 0,
          "check: two starts again after another run");

    /* A file gone beside the one that waits: said at two starts as well. */
    settled();
    kit_mon("status program 2");
    fake_find(&fk, INST "\\RDCHMON.EXE")->inuse = 1;
    user_run();
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    CHECK(first_start() == 2 && first_start() == 2 && first_start() == 0 && !out[0],
          "check: a failed one that waits, at two starts only");

    /* What the check cannot check it says once. */
    for (n = 0; n < 3; n++) {
        char was[32];
        settled();
        fake_delete(&fk, SYS "\\RDCHID.VXD");
        user_run();
        strcpy(was, env.version_number);
        if (n == 0) fake_text(&fk, REC, "[Setup]\r\nPhase=restart\r\n[Object1]\r\nKind=zzz\r\n");
        else if (n == 1) fake_delete(&fk, REC);
        else strcpy(env.version_number, "9.99.9999");
        CHECK(logon() == 0 && !out[0], "check: nothing to check, a logon before the restart is silent");
        CHECK(first_start() == 1 && out[0] && reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE),
              "check: nothing to check, said once");
        CHECK(first_start() == 0 && !out[0], "check: nothing to check, then no more");
        strcpy(env.version_number, was);
    }

    /* The hand-back of the second check fails: said once. */
    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    CHECK(first_start() == 4, "check: no pointer, first start");
    strcpy(fk.fail_write, WIN "\\SYSTEM.~IN");
    CHECK(first_start() == 2 && reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD") && strstr(out, NO_POINTER_BACK) &&
              strstr(out, NO_POINTER_RUN), "check: the hand-back failed, said with what comes and the way out");
    CHECK(!file_has(REC, "Restart=none"), "check: what it did and undid can wait for a restart");
    CHECK(first_start() == 2 && !strstr(out, NO_POINTER_BACK) && strstr(out, NO_POINTER_KEPT) &&
              strstr(out, NO_POINTER_RUN), "check: failed again, only the way out is left");
    fk.fail_write[0] = 0;
    CHECK(first_start() == 0 && !out[0], "check: and no more of it");

    /* Failed at the driver file, after the device had gone back. */
    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    first_start();
    real_delete = sys.file_delete;
    kept_file = SYS "\\RDCMOU.DRV";
    sys.file_delete = kept_delete;
    CHECK(first_start() == 2 && strstr(out, NO_POINTER_BACK) && strstr(out, NO_POINTER_RUN),
          "check: the file stays, what comes and the way out are said");
    CHECK(first_start() == 2 && strstr(out, NO_POINTER_KEPT) && strstr(out, NO_POINTER_RUN),
          "check: the file stays again, the way out is said");
    sys.file_delete = real_delete;

    /* Failed once only. */
    base(0);
    kit_app();
    run();
    fk.evidence_empty = 1;
    first_start();
    strcpy(fk.fail_write, WIN "\\SYSTEM.~IN");
    first_start();
    fk.fail_write[0] = 0;
    CHECK(first_start() == 3 && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"), "check: the third start gives it back");
    CHECK(first_start() == 0 && !out[0], "check: and then none comes after it");

    /* Stopped in the hand-back, once the device has the other driver. */
    for (n = 1; n < 400; n++) {
        base(0);
        kit_app();
        run();
        fk.evidence_empty = 1;
        first_start();
        fk.crash_after = n;
        fk.changes = 0;
        first_start();
        rc = fk.crashed;
        fake_cut(&fk);
        fk.crash_after = 0;
        fk.crashed = 0;
        if (!rc || !reg_is(CLASS "Mouse\\0000", "DevLoader", "RDCHID.VXD")) break;
    }
    CHECK(rc && !file_has(REC, "Restart=none"), "check: stopped in the hand-back, the restart is owed");
    fk.evidence_empty = 0;

    /* A record that cannot be read for a moment only. */
    settled();
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    user_run();
    {
        struct ffile *f = fake_find(&fk, REC);
        char *t = malloc(f->len + 1);
        memcpy(t, f->data, f->len);
        t[f->len] = 0;
        whole_rec = t;
        fake_text(&fk, REC, "[Setup]\r\nPhase=restart\r\n[Object1]\r\nKind=zzz\r\n");
        real_wait = sys.wait_ms;
        sys.wait_ms = rec_back;
        CHECK(first_start() == 0 && file_has(REC, "Phase=done"), "check: it looks twice before it gives up");
        sys.wait_ms = real_wait;
        whole_rec = 0;
        free(t);
    }

    /* The value the first release left. */
    settled();
    fake_reg_str(&fk, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause");
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: ", "check: an update over the first release");
    CHECK(reg_absent(S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE) && !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE),
          "check: its value goes, ours is there");
    fake_reg_str(&fk, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause");
    CHECK(first_start() == 0, "check: started by it, once and no more");
    fake_reg_str(&fk, S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause");
    fake_reg_str(&fk, S9X_RUN_KEY, S9X_RUNONCE_VALUE, INST "\\SETUP.EXE /verify /nopause");
    remove_all();
    CHECK(run() == 3 && reg_absent(S9X_RUNONCE_KEY, S9X_RUNONCE_VALUE) && reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE),
          "check: a removal takes both");
}

static void t_restart_need_late(void)
{
    int rc, n;
    settled();
    real_helper = sys.helper;
    sys.helper = late_helper;
    user_run();
    sys.helper = real_helper;
    CHECK(restarts_asked == 1 && restart_line("Restart: needed: Windows waits to start a device (code 14)"),
          "late device: asked for");

    /* The driver file cannot be deleted; the INF beside it is gone by then. */
    usb_base();
    fake_delete(&fk, WIN "\\WININIT.INI");
    run();
    start_again();
    fake_reg_delete_tree(&fk, 0, "Enum\\" UDEV);
    usb_plugged = 0;
    fake_reg_delete_value(&fk, S9X_RUN_KEY, S9X_RUNONCE_VALUE);
    real_delete = sys.file_delete;
    kept_file = UDRV;
    sys.file_delete = kept_delete;
    remove_all();
    opt.yes = 0;
    restarts_asked = 0;
    rc = run();
    sys.file_delete = real_delete;
    CHECK(rc == 2 && there(UDRV) && restarts_asked == 1, "half a removal: asked for");

    /* The save of the originals is queued and the run then fails. */
    for (n = 1; n < 200; n++) {
        base(0);
        fake_delete(&fk, WIN "\\WININIT.INI");
        fake_find(&fk, WIN "\\SYSTEM.INI")->inuse = 1;
        strcpy(fk.fail_write, INST "\\RDCH9X.NEW");
        fk.fail_write_skip = n;
        rc = user_run();
        fk.fail_write[0] = 0;
        if (file_has(WIN "\\WININIT.INI", "SYSTEM.INI=")) break;
    }
    CHECK(rc == 2 && n < 200 && !there(SYS "\\RDCHID.VXD"), "queued original: the run failed and left it");
    CHECK(restarts_asked == 1, "queued original: asked for");

    /* The files of a stopped run are queued: the refusal and the log agree. */
    settled();
    fake_text(&fk, WIN "\\WININIT.INI", "[rename]\r\nC:\\WINDOWS\\SYSTEM\\RDCHID.VXD=C:\\OTHER.TMP\r\n");
    rc = user_run();
    CHECK(rc == 1 && strstr(out, S9X_TEXT_QUEUED) != 0, "queued: refused");
    CHECK(last_end("End: result 1, restart needed") && restart_line("Restart: needed: WININIT.INI"),
          "queued: the log says it too");
}

/* A Start menu item asks nothing, and a device that only the running driver
   knows gets its item in a run that changes nothing else, also with a part
   of an earlier run left to do. A port taken out asks. */
static void t_restart_need_items(void)
{
    settled();
    CHECK(!there(LINK_PAD), "restart need: no touch pad item yet");
    evidence(0, 4 /* Synaptics */, 1 /* served */, 0);
    quiet("restart need: an item asks nothing");
    CHECK(there(LINK_PAD), "restart need: the item of the device the driver knows");

    base(1);
    kit_app();
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    bus_there = 1;
    fake_delete(&fk, WIN "\\WININIT.INI");
    fake_unplug(&fk, LPSS);
    i2c_click = 1;
    needs("", "restart need: I2C ticked without a controller, the first run asks");
    i2c_click = -1;
    started_again();
    CHECK(file_has(REC, "Phase=pending"), "restart need: the I2C part is left to do");
    evidence(0, 4 /* Synaptics */, 1 /* served */, 0);
    i2c_click = 1;
    quiet("restart need: I2C ticked without a controller, the next run asks nothing");
    i2c_click = -1;
    CHECK(there(LINK_PAD), "restart need: and the item is made there too");
    fk.evidence_len = 0;
    bus_there = 0;

    serial_base();
    fake_delete(&fk, WIN "\\WININIT.INI");
    serial_opt("COM2");
    run();
    started_again();
    reset_opt();
    opt.noserial = 1;
    run();
#ifdef S9X_FAMILY_95
    CHECK(serial_is(0) && restart_line("Restart: needed: registry: Software\\RDC\\WinHid"),
          "restart need: a port taken out asks");
#else
    /* The USB screens' driver comes there in the same run, before it. */
    CHECK(serial_is(0) && restart_line("Restart: needed: "), "restart need: a port taken out asks");
#endif
}

/* When an earlier restart counts as come. */
static void t_restart_need_earlier(void)
{
    char *t;
    struct ffile *x;

    /* Windows started again, and the check did not run. */
    base(1);
    kit_app();
    fake_delete(&fk, WIN "\\WININIT.INI");
    needs("", "earlier restart: installed");
    needs("an earlier run's restart", "earlier restart: not come yet");
    restart_windows();
    user_run();
    CHECK(!restarts_asked && file_has(REC, "Restart=none"), "earlier restart: come");

    /* Cancelled while one is owed: the log does not deny it. */
    settled();
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: ", "earlier restart: owed");
    fk.loglen = 0;
    fk.logtext[0] = 0;
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    click_cancel = 0;
    CHECK(restart_line("Restart: not asked by this run: an earlier") && !strstr(fake_log(&fk), "no restart needed"),
          "earlier restart: a cancelled run says it is still owed");

    /* The check by hand, and a logoff, are no restart. */
    settled();
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: ", "earlier restart: a repair asks");
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(file_has(REC, "Phase=done") && !file_has(REC, "Restart=none"), "earlier restart: owed after a check by hand");
    CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "earlier restart: the check of the start is still to come");
    needs("an earlier run's restart", "earlier restart: asked after a check by hand");
    CHECK(logon() == 0 && !out[0], "earlier restart: a logon without a start says nothing");
    CHECK(!reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "earlier restart: and leaves the check to the start");
    needs("an earlier run's restart", "earlier restart: asked after a logoff");
    started_again();
    CHECK(file_has(REC, "Restart=none"), "earlier restart: the check of a start settles it");
    quiet("earlier restart: and none is asked");

    /* An older record has no such line. */
    x = fake_find(&fk, REC);
    t = malloc(x->len + 1);
    memcpy(t, x->data, x->len);
    t[x->len] = 0;
    {
        char *line = strstr(t, "Restart=none\r\n"), *end = strstr(t, "[End]\r\n");
        CHECK(line && end, "earlier restart: the line is in the record");
        if (line && end) {
            *end = 0;
            memmove(line, line + 14, strlen(line + 14) + 1);
            s9x_write_safe(&sys, REC, t, (unsigned long)strlen(t));
        }
    }
    free(t);
    needs("an earlier run's restart", "earlier restart: a record without the line asks");
    started_again();
    quiet("earlier restart: once");

    /* The mark cannot be made: no restart is ever known to have come by its
       absence, and no check runs, as a second one would not know the start. */
    fk.no_mark = 1;
    fk.mark = 0;
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: ", "no mark: a repair asks");
    CHECK(file_has(REC, "Restart=unmarked"), "no mark: the record says so");
    CHECK(first_start() == 0 && !out[0] && !reg_absent(S9X_RUN_KEY, S9X_RUNONCE_VALUE), "no mark: no check, it waits");
    needs("an earlier run's restart", "no mark: asked again");
    fk.no_mark = 0;
    needs("an earlier run's restart", "no mark: once more where it can be made");
    started_again();
    quiet("no mark: then settled");
}

/* A run that ended at change n, and one that failed. */
static void t_restart_need_unfinished(void)
{
    unsigned long n, total;
    int live;

    settled();
    upgrade_kit();
    fk.changes = 0;
    fk.crash_after = 100000UL;              /* they are counted only then */
    user_run();
    total = fk.changes;
    CHECK(total > 20 && total < 2000, "unfinished run: the changes were counted");
    for (n = 1; n <= 2 * total; n++) {
        int owed, again = n > total;        /* Windows started again, or not */
        settled();
        upgrade_kit();
        fk.changes = 0;
        fk.crash_after = again ? n - total : n;
        user_run();
        fake_cut(&fk);
        if (!again) fk.mark = 1;            /* as if the power had not gone */
        fk.crash_after = 0;
        fk.crashed = 0;
        if (again) restart_windows();
        /* The same kit again; the check did not run. */
        owed = file_has(REC, "Phase=applying") || !file_is(SYS "\\RDCHID.VXD", "RDCHID VxD 1.1, longer than 1.0") ||
               (!again && !file_has(REC, "Restart=none"));
        user_run();
        /* With the files of the first still queued it refuses, and says to
           restart. */
        if (!again && strstr(out, S9X_TEXT_QUEUED)) owed = 0;
        CHECK(!owed || restarts_asked == 1, "unfinished run: the run that ends it asks");
        if (owed && restarts_asked != 1) fprintf(stderr, "  cut at %lu\n", n);
    }

    /* Undone whole: nothing waits, and the record says so. */
    settled();
    upgrade_kit();
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    CHECK(user_run() == 2 && !restarts_asked && file_has(REC, "Restart=none"), "failed run undone: none is asked");
    CHECK(restart_line("Restart: not needed: what was changed was undone"), "failed run undone: the log says it");

    /* With a restart owed from before it stays owed. */
    settled();
    fake_delete(&fk, SYS "\\RDCHID.VXD");
    needs("file: ", "failed run: owed before it");
    upgrade_kit();
    fake_reg_str(&fk, CLASS "Mouse\\0000", "DevLoader", "*vmouse");
    fk.helper = H_FAIL_DEVICE;
    strcpy(fk.fail_device, PS2);
    CHECK(user_run() == 2 && restarts_asked == 1 && !file_has(REC, "Restart=none"),
          "failed run: what an earlier one owes is asked for");

    /* Undone whole, but a job had changed what runs. */
    for (live = 0; live < 2; live++) {
        settled();
        fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
        bus_there = 1;
        i2c_click = live;
        if (live) fake_delete(&fk, INST "\\RDCHCF32.EXE");
        strcpy(fk.fail_copy, live ? INST "\\RDCHCF32.~EX" : "");
        CHECK(user_run() == (live ? 2 : 0), live ? "live job: the run failed" : "live job: the control ended");
        i2c_click = -1;
        CHECK(restarts_asked == live, live ? "live job: undone, and still asked" : "live job: none without it");
        CHECK(!file_has(REC, "Restart=none") == live, live ? "live job: and recorded" : "live job: none recorded");
        bus_there = 0;
    }
}

/* The folder of INFs cannot be listed after a job that ran: what it wrote is
   not known, so the run's undo is not whole. */
static void t_restart_need_overflow(void)
{
    int failed_job;
    for (failed_job = 0; failed_job < 2; failed_job++) {
        base(0);
        fake_delete(&fk, WIN "\\WININIT.INI");
        if (failed_job) {
            fk.helper = H_FAIL_DEVICE;
            fk.fail_after_write = 1;
            strcpy(fk.fail_device, PS2);
        }
        fk.dir_after_job = 1;
        CHECK(user_run() == 2 && !fk.dir_after_job && !fk.dir_fails, "guard overflow: the folder was not listed");
        CHECK(restarts_asked == 1 && last_end("End: result 2, restart needed"),
              failed_job ? "guard overflow: asked after a job that failed" : "guard overflow: asked after a job that installed");
    }
}

static void t_i2c_row(void)
{
    blind_base();
    window_run(-1);
    CHECK(i2c_seen_offered && !i2c_seen_on && !there(SYS "\\PLAT.VXD"),
          "i2c row: offered, clear, and nothing of the bus beside a PS/2 pointer");
    reset_opt();
    opt.list = 1;
    run();
    CHECK(strstr(out, "I2C touch pad, mouse or touch screen: Setup cannot look") != 0, "i2c row: /list says it");
    window_run(1);
    CHECK(there(SYS "\\PLAT.VXD") && file_has(REC, ":I2C_POINTER") && file_has(REC, ":I2C_DIGITIZER"),
          "i2c row: ticked it installs the bus and both kinds of device");
    window_run(-1);
    CHECK(i2c_seen_on && there(SYS "\\PLAT.VXD") && file_has(REC, ":I2C_POINTER"),
          "i2c row: a later run shows it ticked and keeps it");
    reset_opt();
    opt.upgrade = 1;
    run();
    CHECK(there(SYS "\\PLAT.VXD"), "i2c row: an upgrade keeps it");
    restart_windows();
    window_run(0);
    CHECK(!there(SYS "\\PLAT.VXD") && !file_has(REC, ":I2C_POINTER") && !file_has(REC, ":I2C_DIGITIZER"),
          "i2c row: cleared, it goes");
    window_run(1);
    remove_it();
    CHECK(!there(SYS "\\PLAT.VXD") && !there(SYS "\\RDCHID.VXD"), "i2c row: the removal takes it");

    /* Installed, and the controller is gone at a later run. */
    blind_base();
    window_run(1);
    fake_unplug(&fk, LPSS);
    second_bus_kit();
    reset_opt();
    opt.upgrade = 1;
    opt.yes = 0;
    run();
    CHECK(strstr(confirm_plan, PLAN_I2C) != 0, "i2c row: the Summary lists a bus an earlier run installed");
    CHECK(strstr(out, "Setup found no I2C controller that it supports. "
                      "Windows may list one only after a restart: restart and run Setup again. "
                      "The I2C devices were not set up.\r\n") &&
          !strstr(out, "No I2C controller is bound"),
          "i2c row: the controller gone, Setup says it found none");
    CHECK(there(SYS "\\PLAT.VXD") && there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
          "i2c row: what an earlier run installed stays");
    CHECK(file_is(SYS "\\PLAT.VXD", "PLAT second kit") && file_has(WIN "\\INF\\OTHER\\PLATDEV.INF", "; second kit"),
          "i2c row: and the upgrade replaces it");

    /* The last page names the part that was not set up. */
    blind_base();
    fake_unplug(&fk, LPSS);
    reset_opt();
    pg_zero(-1);
    pg.tick = 1U << WK_I2C;
    run_pages();
    CHECK(has(pg.result.item, pg.result.items, WI_NOT, WH_DEVICE, WK_I2C) &&
          has(pg.result.item, pg.result.items, WI_NOT, WH_DEVICE, WK_I2C)->cause == WC_NO_I2C &&
          !has(pg.result.item, pg.result.items, WI_DONE, WH_DEVICE, WK_I2C),
          "i2c row: the last page names the I2C row that was not set up");

    /* A first install that sees no controller: its node is in the registry
       and not in the list, as on Windows 95 after its wizard was cancelled. */
    blind_base();
    fake_unplug(&fk, LPSS);
    window_run(1);
    CHECK(strstr(out, "Setup found no I2C controller that it supports.") != 0,
          "i2c row: a node not in the list is no controller");
#ifdef S9X_FAMILY_95
    CHECK(confirms && !strstr(confirm_plan, PLAN_I2C), "i2c row: and the Summary does not list the bus");
#else
    CHECK(confirms && strstr(confirm_plan, PLAN_I2C), "i2c row: the Summary lists the bus");
#endif
#ifdef S9X_FAMILY_95
    /* Left there, the INF would make Windows ask for PLAT.VXD at the start. */
    CHECK(!there(SYS "\\PLAT.VXD") && !there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
          "i2c row: and nothing of the bus is left");
#else
    CHECK(there(SYS "\\PLAT.VXD") && there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
          "i2c row: the bus files wait for Windows' wizard");
#endif
    fake_device(&fk, LPSS, "PCI\\VEN_8086&DEV_9D60&SUBSYS_00000000&REV_21,PCI\\VEN_8086&DEV_9D60", 1);
    window_run(-1);
    CHECK(i2c_seen_on && there(SYS "\\PLAT.VXD") && there(WIN "\\INF\\OTHER\\PLATDEV.INF") &&
          !strstr(out, "I2C controller"),
          "i2c row: the next run finds the controller and sets it up");
    CHECK(strstr(confirm_plan, PLAN_I2C) != 0, "i2c row: with a controller the Summary lists the bus");
    remove_it();
    CHECK(!there(SYS "\\PLAT.VXD") && !there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
          "i2c row: and the removal takes it");

#ifdef S9X_FAMILY_95
    /* The wizard cancelled while Setup copies files: before the bus files
       are staged, and after it. */
    {
        static const char *const at[] = { KIT "\\RDCHID.VXD", INST "\\PKG\\PLATDEV.INF" };
        int i;
        for (i = 0; i < 2; i++) {
            blind_base();
            strcpy(fk.unplug_src, at[i]);
            strcpy(fk.unplug_dev, LPSS);
            window_run(1);
            CHECK(!fk.unplug_src[0] && strstr(out, "Setup found no I2C controller that it supports.") != 0,
                  "i2c row: cancelled during the copies, Setup says it found none");
            CHECK(!there(SYS "\\PLAT.VXD") && !there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
                  "i2c row: cancelled during the copies, nothing of the bus is left");
        }
        /* What an earlier run installed is not taken out. */
        blind_base();
        window_run(1);
        second_bus_kit();
        strcpy(fk.unplug_src, INST "\\PKG\\PLATDEV.INF");
        strcpy(fk.unplug_dev, LPSS);
        reset_opt();
        opt.upgrade = 1;
        run();
        CHECK(!fk.unplug_src[0] && file_is(SYS "\\PLAT.VXD", "PLAT second kit") &&
                  there(WIN "\\INF\\OTHER\\PLATDEV.INF"),
              "i2c row: cancelled during an upgrade, the bus files stay");
        /* An earlier run placed PLAT.VXD and left someone else's INF, which
           has gone since: the INF staged now goes, the driver stays. */
        blind_base();
        fake_text(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF", "someone else's");
        window_run(1);
        fake_delete(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF");
        CHECK(there(SYS "\\PLAT.VXD"), "i2c row: the driver beside a foreign INF");
        strcpy(fk.unplug_src, INST "\\PKG\\PLATDEV.INF");
        strcpy(fk.unplug_dev, LPSS);
        window_run(1);
        CHECK(!fk.unplug_src[0] && !there(WIN "\\INF\\OTHER\\PLATDEV.INF") && there(SYS "\\PLAT.VXD"),
              "i2c row: cancelled, only the INF of this run goes");
    }
    /* A row whose INF is not on the disk is no earlier run's INF: deleted
       by hand, or a run stopped after it took the bus out again. */
    blind_base();
    window_run(1);
    fake_delete(&fk, WIN "\\INF\\OTHER\\PLATDEV.INF");
    fake_unplug(&fk, LPSS);
    window_run(1);
    CHECK(!there(WIN "\\INF\\OTHER\\PLATDEV.INF") && !strstr(confirm_plan, PLAN_I2C) &&
              strstr(out, "Setup found no I2C controller that it supports."),
          "i2c row: a deleted INF is not staged again without a controller");
    {
        unsigned long k;
        int gone = 0, bad = 0, cut = 1;
        for (k = 1; cut && k < 2000; k++) {
            blind_base();
            strcpy(fk.unplug_src, INST "\\PKG\\PLATDEV.INF");
            strcpy(fk.unplug_dev, LPSS);
            fk.crash_after = k;
            window_run(1);
            cut = fk.crashed;
            fake_power_on(&fk);
            fk.crash_after = 0;
            fk.unplug_src[0] = 0;
            fake_unplug(&fk, LPSS);
            if (!cut || there(WIN "\\INF\\OTHER\\PLATDEV.INF") ||
                !file_has(REC, WIN "\\INF\\OTHER\\PLATDEV.INF"))
                continue;
            gone++;
            confirm_plan[0] = 0;
            window_run(1);
            if (there(WIN "\\INF\\OTHER\\PLATDEV.INF") || strstr(confirm_plan, PLAN_I2C)) bad++;
        }
        CHECK(!cut && gone && !bad, "i2c row: stopped after the bus was taken out, nothing is placed again");
    }
    /* A run that could not stage the INF leaves nothing a later one keeps. */
    blind_base();
    fake_unplug(&fk, LPSS);
    window_run(1);
    remove_it();
    CHECK(!there(SYS "\\PLAT.VXD") && !there(WIN "\\INF\\OTHER\\PLATDEV.INF") && !rec_present(),
          "i2c row: the removal after such a run leaves nothing");
#endif

    /* No controller: no row. */
    base(1);
    kit_app();
    window_run(-1);
    CHECK(!i2c_seen_offered, "i2c row: not without a controller");
}

#ifdef S9X_FAMILY_95
/* Windows 95 without rdc-winwdm: the USB part of the touch row cannot be
   had. A serial or I2C screen finishes the row all the same. */
static void t_touch_row_serial_95(void)
{
    int rc;
    serial_base();
    env.usb_screens_95 = 1;
    serial_opt("COM2");
    rc = run();
    CHECK(rc == 3 && !strstr(out, "Not installed now") && file_has(REC, "SERIAL_TOUCH") &&
              !file_has(REC, "Unresolved=1"),
          "95, serial screen, no USB route: the row is finished");
    restart_windows();
    reset_opt();
    opt.verify = 1;
    CHECK(run() == 0 && !strstr(out, "not installed"), "95, serial screen: the next start finds it complete");
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && !strstr(out, "Not installed now") && file_has(REC, "SERIAL_TOUCH"),
          "95, serial screen: a later run keeps the row and the screen");
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    restart_windows();
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && !strstr(out, "Not installed now") && there(SYS "32\\DRIVERS\\RDCTOUCH.SYS") &&
              file_has(REC, "RDCTOUCW.INF") && file_has(REC, "TOUCH:USB_TOUCH") && file_has(REC, "SERIAL_TOUCH"),
          "95: with rdc-winwdm later, Setup again installs the USB part too");
}

/* A port value already there and a USB screen: the row stays ticked. */
static void t_touch_row_value_95(void)
{
    int rc;
    serial_base();
    env.usb_screens_95 = 1;
    fake_reg_str(&fk, WINHID_S, "SerialTouch", "COM2");
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    rc = run();
    CHECK(rc == 3 && !strstr(out, "Not installed now") && file_has(REC, "TOUCH:SERIAL_TOUCH"),
          "95, a port value and a USB screen: the serial screen finishes the row");
}

static void t_touch_row_i2c_95(void)
{
    int rc;
    blind_base();
    env.usb_screens_95 = 1;
    add_kinds(RK_BIT(RK_K_TOUCH));
    rc = run();
    CHECK(rc == 3 && !strstr(out, "Not installed now") && file_has(REC, "I2C_DIGITIZER") &&
              !file_has(REC, "Unresolved=1"),
          "95, /add:TOUCH for an I2C screen, no USB route: the row is finished");
}

static void t_touch_row_usb_95(void)
{
    int rc;
    base(0);
    kit_app();
    env.usb_screens_95 = 1;
    com_port(COMNODE("E"), "COM2", "Ports", 1);
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    add_kinds(RK_BIT(RK_K_TOUCH));
    rc = run();
    CHECK(rc == 4 && strstr(out, "Not installed now: Touch screens and pens"),
          "95, no serial or I2C screen: the USB screen still waits");
    restart_windows();
    reset_opt();
    rc = run();
    CHECK(rc == 4, "95, no port set: the recorded serial route is no serial screen");

    /* A bus that cannot be listed beside a USB screen that is there. */
    blind_base();
    env.usb_screens_95 = 1;
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    add_kinds(RK_BIT(RK_K_TOUCH));
    CHECK(run() == 4, "95, a USB screen and an I2C controller: the USB screen still waits");
    restart_windows();
    reset_opt();
    CHECK(run() == 4, "95, and waits on a later run");

    /* The I2C row ticked by hand beside a USB screen. */
    blind_base();
    env.usb_screens_95 = 1;
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    window_run(1);
    CHECK(file_has(REC, "I2C_DIGITIZER") && !file_has(REC, "Unresolved=1"),
          "95, I2C row ticked beside a USB screen: the row is finished");
    restart_windows();
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && !strstr(out, "Not installed now"), "95, and stays finished on a later run");
}

/* A USB screen that was installed, rdc-winwdm then taken away. */
static void t_touch_row_lost_95(void)
{
    int rc;
    serial_base();
    env.usb_screens_95 = 1;
    wdmkit();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
    serial_opt("COM2");
    CHECK(run() == 3 && file_has(REC, "TOUCH:USB_TOUCH"), "95: serial and USB screens installed");
    restart_windows();
    fake_delete(&fk, WDMDIR "\\WINWDM.386");
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && !strstr(out, "Not installed now") && file_has(REC, "TOUCH:USB_TOUCH"),
          "95: rdc-winwdm gone, the serial screen still finishes the row and the binding stays");
}
#endif

/* One test runs alone by its name, or by its name and variant as --list
   prints them (run_s9x.py runs them side by side): t_x/plain, t_x/lazy, t_x/undead1. */
static int chosen(const char *wanted, const char *test)
{
    char full[160];
    sprintf(full, fake_undead ? "%s/undead%d" : fake_lazy ? "%s/lazy" : "%s/plain", test, fake_undead);
    if (!wanted) return 1;
    if (strcmp(wanted, "--list")) return !strcmp(wanted, test) || !strcmp(wanted, full);
    printf("%s\n", full);
    return 0;
}

#define RUN(test) do { \
    if (chosen(argc < 4 ? 0 : argv[3], #test)) { \
        test(); \
        ran++; \
    } \
} while (0)

/* The same again with the registry written only when Setup flushes it. */
#define RUN_LAZY(test) do { \
    fake_lazy = 1; \
    RUN(test); \
    fake_lazy = 0; \
} while (0)

/* And with the files it deleted back after the power cut. */
#define RUN_UNDEAD(test) do { \
    fake_undead = 1; \
    RUN(test); \
    fake_undead = 2; \
    RUN(test); \
    fake_undead = 0; \
} while (0)

/* Windows' own copies of the staged INF (OEMn.INF), from which its first 95
   release binds a pad plugged in later. */
#define COPY(n) WIN "\\INF\\OEM" n ".INF"
static void copies_base(void)
{
    struct ffile *f;
    char *text;
    late_base();
    f = fake_find(&fk, WIN "\\INF\\OTHER\\" LATE_INF);
    text = malloc(f->len + 16);
    memcpy(text, f->data, f->len);
    text[f->len] = 0;
    fake_text(&fk, COPY("1"), text);
    fake_text(&fk, COPY("12"), text);
    fake_text(&fk, COPY("255"), text);
    strcat(text, ";");              /* one byte more */
    fake_text(&fk, COPY("0"), text);
    text[0] ^= 1;                   /* the same size, another first byte */
    text[f->len] = 0;
    fake_text(&fk, COPY("2"), text);
    fake_text(&fk, COPY("3"), "[Version]\r\n");
    free(text);
    fake_reg_str(&fk, CLASS "HIDClass\\0011", "InfPath", "OEM1.INF");
}

static int copies_left(void)
{
    return !!fake_find(&fk, COPY("1")) + !!fake_find(&fk, COPY("12")) + !!fake_find(&fk, COPY("255"));
}

static int others_there(void)
{
    return fake_find(&fk, COPY("0")) && fake_find(&fk, COPY("2")) && fake_find(&fk, COPY("3"));
}

static int row_hash_is(const char *path, const char *hex)
{
    struct s9x_rec r;
    struct s9x_obj *o;
    int same;
    if (s9x_rec_read(&sys, REC, &r) != S9X_OK) return -1;
    o = s9x_rec_find(&r, S9X_OBJ_INF, path);
    same = o && o->sha && s9x_ieq(o->sha, hex);
    s9x_rec_free(&sys, &r);
    return same;
}

static void newer_kit_inf(void)
{
    struct ffile *f = fake_find(&fk, KIT "\\" LATE_INF);
    char *inf = malloc(f->len + 32);
    memcpy(inf, f->data, f->len);
    strcpy(inf + f->len, "; a newer build\r\n");
    fake_text(&fk, KIT "\\" LATE_INF, inf);
    free(inf);
    kit_sums();
}

/* A foreign INF of our name, and Windows' copy of it, before Setup ever ran. */
#define FOREIGN_INF "[Version]\r\n; somebody else's\r\n"
static void foreign_base(void)
{
#ifdef S9X_FAMILY_95
    pads_base();
    fake_reg_delete_tree(&fk, 0, "Enum\\" PAD);
#else
    base(0);
#endif
    add_kinds(RK_BIT(RK_K_GAMEPAD));
    fake_text(&fk, WIN "\\INF\\OTHER\\" LATE_INF, FOREIGN_INF);
    fake_text(&fk, COPY("4"), FOREIGN_INF);
}

/* An install over a foreign INF, stopped at every change, then run again when
   asked and removed: the foreign copy is never taken for Setup's. */
static void foreign_copies(int again)
{
    unsigned long k;
    int crashed = 1, tried = 0, bad = 0, rc, there_was;
    for (k = 1; crashed && k < 4000; k++) {
        foreign_base();
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        if (again) {
            reset_opt();
            add_kinds(RK_BIT(RK_K_GAMEPAD));
            rc = run();
            if (rc != 3 && rc != 0) {
                if (bad++ < 5) fprintf(stderr, "  install stopped at change %lu: the retry ends with %d\n", k, rc);
            }
            restart_windows();
        }
        if (file_has(REC, "OEM4.INF")) bad++;
        there_was = rec_present();
        reset_opt();
        opt.uninstall = 1;
        rc = run();
        if (there_was && rc != 3) {
            if (bad++ < 5) fprintf(stderr, "  install stopped at change %lu: the removal ends with %d\n", k, rc);
        }
        restart_windows();
        if (!file_is(COPY("4"), FOREIGN_INF)) {
            if (bad++ < 5) fprintf(stderr, "  install stopped at change %lu: the foreign copy is gone\n", k);
        }
    }
    CHECK(tried > 20 && !crashed && !bad, again ? "INF copies: a foreign one outlives a stopped install, its retry and the removal"
                                                : "INF copies: a foreign one outlives a stopped install and the removal");
}

static void t_inf_copies(void)
{
    unsigned long k;
    int rc, crashed = 1, tried = 0, bad = 0;
    char staged[65], now[65];

    copies_base();
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && !fake_key_exists(&fk, 0, "Enum\\" LATE1), "INF copies: a pad bound from one is taken out");
    CHECK(!copies_left(), "INF copies: they go with the INF");
    CHECK(others_there(), "INF copies: others stay, by length, by one byte and by all");

    /* An upgrade brings another INF: the copy of the older one is known. */
    copies_base();
    s9x_hash_file(&sys, WIN "\\INF\\OTHER\\" LATE_INF, staged);
    newer_kit_inf();
    reset_opt();
    rc = run();
    CHECK((rc == 0 || rc == 3) && copies_left() == 3, "INF copies: an upgrade leaves them");
    if (rc != 0 && rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    restart_windows();
    CHECK(s9x_hash_file(&sys, WIN "\\INF\\OTHER\\" LATE_INF, now) == S9X_OK && strcmp(now, staged),
          "INF copies: the upgrade replaced the staged INF");
    CHECK(reg_is(CLASS "HIDClass\\0011", "InfPath", "OEM1.INF") && reg_is("Enum\\" LATE1, "Driver", "HIDClass\\0011"),
          "INF copies: the pad still names the older one");
    CHECK(file_has(REC, "OEM1.INF") && file_has(REC, "OEM12.INF") && file_has(REC, "OEM255.INF") &&
              !file_has(REC, "OEM0.INF") && !file_has(REC, "OEM2.INF") && !file_has(REC, "OEM3.INF"),
          "INF copies: the record has these three");
    /* Taken away by somebody: no fault. */
    fake_delete(&fk, COPY("12"));
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !strstr(out, "OEM"), "INF copies: /verify asks for none");
    if (rc) fprintf(stderr, "rc %d %s\n", rc, out);
    /* Its number used again by another driver. */
    fake_text(&fk, COPY("12"), FOREIGN_INF);
    reset_opt();
    opt.verify = 1;
    rc = run();
    CHECK(rc == 0 && !strstr(out, "OEM") && file_is(COPY("12"), FOREIGN_INF),
          "INF copies: /verify leaves another INF of that number alone");
    if (rc) fprintf(stderr, "rc %d %s\n", rc, out);
    fake_delete(&fk, COPY("12"));
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(rc == 3 && !copies_left() && others_there(), "INF copies: removed after an upgrade too");

    /* The number of one that went is used again: for a copy of the newer INF,
       and for somebody else's. */
    for (k = 0; k < 2; k++) {
        struct ffile *f;
        char *text;
        copies_base();
        newer_kit_inf();
        reset_opt();
        run();
        restart_windows();
        f = fake_find(&fk, WIN "\\INF\\OTHER\\" LATE_INF);
        text = malloc(f->len + 1);
        memcpy(text, f->data, f->len);
        text[f->len] = 0;
        fake_text(&fk, COPY("12"), k ? FOREIGN_INF : text);
        free(text);
        reset_opt();
        run();
        CHECK(s9x_hash_file(&sys, COPY("12"), now) == S9X_OK && row_hash_is(COPY("12"), k ? staged : now) == 1,
              k ? "INF copies: a stale row takes no foreign file" : "INF copies: a stale row is renewed");
        reset_opt();
        opt.uninstall = 1;
        rc = run();
        CHECK(rc == 3 && !!fake_find(&fk, COPY("12")) == (int)k && !fake_find(&fk, COPY("1")) && others_there(),
              k ? "INF copies: and the foreign file stays" : "INF copies: and that copy goes");
        if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    }
    foreign_copies(0);
    foreign_copies(1);

    for (k = 1; crashed && k < 4000; k++) {
        copies_base();
        reset_opt();
        opt.uninstall = 1;
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        if (rec_present()) {
            reset_opt();
            opt.uninstall = 1;
            run();
            restart_windows();
        }
        if (copies_left() || !others_there() || fake_key_exists(&fk, 0, "Enum\\" LATE1) ||
            fake_find(&fk, WIN "\\SYSTEM32\\DRIVERS\\RDCUPAD.SYS")) {
            if (bad++ < 5) fprintf(stderr, "  stop at change %lu: not finished by the next removal\n%s\n", k, out);
        }
    }
    CHECK(tried > 20 && !crashed && !bad, "INF copies: a removal stopped anywhere is finished by the next");
    printf("  INF copies: %d stops\n", tried);

    for (tried = bad = 0, crashed = 1, k = 1; crashed && k < 4000; k++) {
        copies_base();
        newer_kit_inf();
        reset_opt();
        fk.crash_after = k;
        fk.changes = 0;
        run();
        crashed = fk.crashed;
        fake_power_on(&fk);
        restart_windows();
        if (!crashed) break;
        tried++;
        fake_delete(&fk, INST "\\RDCHSET.LCK");
        reset_opt();
        opt.uninstall = 1;
        run();
        restart_windows();
        if (copies_left() || !others_there() || fake_key_exists(&fk, 0, "Enum\\" LATE1)) {
            if (bad++ < 5) fprintf(stderr, "  upgrade stopped at change %lu: copies left\n%s\n", k, out);
        }
    }
    CHECK(tried > 20 && !crashed && !bad, "INF copies: an upgrade stopped anywhere loses none for the removal");
    printf("  INF copies: %d stops of an upgrade\n", tried);
}

/* The staged INF of the touch pads names the pads that Setup bound (record 0034
   section 4): Windows gives the driver to such a pad in another port itself. */
#ifdef S9X_FAMILY_95
#define PAD_INF WIN "\\INF\\OTHER\\RDCUTPW.INF"
#define PAD_LOADER "*WDMKIT"
#define PAD_GENERIC "rdcuhdu.sys"
#else
#define PAD_INF WIN "\\INF\\OTHER\\RDCUTP9X.INF"
#define PAD_LOADER "*ntkern"
#define PAD_GENERIC "hidusb.sys"
#endif
#define PAD_SYS WIN "\\SYSTEM32\\DRIVERS\\RDCUTPAD.SYS"
#define PAD_TEXT INST "\\TPADINF.TXT"
#define PAD_ID "USB\\VID_1209&PID_000C"
#define PAD_ONE PAD_ID "\\INST_0"
#define PAD_LATE PAD_ID "\\INST_1"
#define PAD_OTHER "USB\\VID_046D&PID_00AA&MI_01\\INST_0"

static void one_pad(const char *path, const char *ids, const char *cls)
{
    char key[300], c[300], part[300];
    const char *tail = strchr(path, '\\') + 1;
    fake_device(&fk, path, ids, 1);
    sprintf(key, "Enum\\%s", path);
    fake_reg_str(&fk, key, "Driver", cls);
    fake_reg_str(&fk, key, "Class", "HIDClass");
    sprintf(c, CLASS "%s", cls);
    fake_reg_str(&fk, c, "DevLoader", PAD_LOADER);
    fake_reg_str(&fk, c, "NTMPDriver", PAD_GENERIC);
#ifdef S9X_FAMILY_95
    {
        unsigned char v[4] = { 1, 0, 0, 0 };
        fake_reg_set(&fk, 0, key, "RdcUsbHidTouchPad", S9X_REG_DWORD, v, 4);
        fake_reg_str(&fk, c, "InfPath", "RDCUHDU.INF");
        fake_reg_str(&fk, c, "InfSection", "HidMini");
        fake_text(&fk, WIN "\\INF\\RDCUHDU.INF",
                  "[Version]\r\nSignature=\"$CHICAGO$\"\r\nClass=HIDClass\r\n[Manufacturer]\r\nx=Models\r\n"
                  "[Models]\r\nHid=HidMini,USB\\Class_03\r\n[HidMini]\r\nAddReg=HidMini.Reg\r\n[HidMini.Reg]\r\n"
                  "HKR,,DevLoader,,*WDMKIT\r\nHKR,,NTMPDriver,,rdcuhdu.sys\r\n");
        (void)part;
        (void)tail;
    }
#else
    {
        char name[200], *s;
        fake_reg_str(&fk, c, "InfPath", "HIDDEV.INF");
        fake_reg_str(&fk, c, "InfSection", "HID_Inst");
        /* A collection's node names its USB node with & for each backslash. */
        sprintf(name, "%s", path);
        while ((s = strchr(name, '\\')) != 0) *s = '&';
        sprintf(part, "HID\\%.*s\\0000%s", (int)(strchr(tail, '\\') - tail), tail, name);
        fake_device(&fk, part, "HID\\Pad,HID_DEVICE_UP:000D_U:0005,HID_DEVICE", 1);
        sprintf(part, "HID\\%.*s\\0002%s", (int)(strchr(tail, '\\') - tail), tail, name);
        fake_device(&fk, part, "HID\\Pad,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002", 1);
        sprintf(key, "Enum\\%s", part);
        fake_reg_str(&fk, key, "Driver", "Mouse\\0001");
        fake_reg_str(&fk, key, "Class", "Mouse");
    }
#endif
}

static void ids_base(void)
{
    base(0);
#ifdef S9X_FAMILY_95
    wdmkit_is("1.7");
    fake_text(&fk, WDMDIR "\\HIDCLASS.SYS", "hid class");
    kit_mon("status program");
#endif
    one_pad(PAD_ONE, PAD_ID "&REV_0100," PAD_ID ",USB\\CLASS_03", "HIDClass\\0000");
}

/* What Windows does with a pad in another port while the INF names it. */
static void windows_binds(const char *path, const char *cls)
{
    char key[300];
    fake_device(&fk, path, PAD_ID "&REV_0100," PAD_ID ",USB\\CLASS_03", 1);
    sprintf(key, "Enum\\%s", path);
    fake_reg_str(&fk, key, "Driver", cls);
    fake_reg_str(&fk, key, "Class", "HIDClass");
    sprintf(key, CLASS "%s", cls);
    fake_reg_str(&fk, key, "DevLoader", PAD_LOADER);
    fake_reg_str(&fk, key, "NTMPDriver", "rdcutpad.sys");
    fake_reg_str(&fk, key, "InfPath", strrchr(PAD_INF, '\\') + 1);
    fake_reg_str(&fk, key, "InfSection", "RDCUTPAD");
}

/* How many model lines of the staged INF name id, or -1 without the INF. */
static int named(const char *id)
{
    struct ffile *x = fake_find(&fk, PAD_INF);
    char line[200], *t, *p;
    int n = 0;
    if (!x) return -1;
    t = malloc(x->len + 1);
    memcpy(t, x->data, x->len);
    t[x->len] = 0;
    sprintf(line, "\n%%Pad%%=RDCUTPAD,%s\r\n", id);
    for (p = t; (p = strstr(p, line)) != 0; p++) n++;
    free(t);
    return n;
}

static int models(void)
{
    struct ffile *x = fake_find(&fk, PAD_INF);
    char *t, *p;
    int n = 0;
    if (!x) return -1;
    t = malloc(x->len + 1);
    memcpy(t, x->data, x->len);
    t[x->len] = 0;
    for (p = t; (p = strstr(p, "\n%Pad%=")) != 0; p++) n++;
    free(t);
    return n;
}

static int pad_driver_is(const char *path, const char *driver)
{
    char key[300], cls[300];
    sprintf(key, "Enum\\%s", path);
    if (!fake_reg_get_str(&fk, key, "Driver", cls, sizeof(cls))) return 0;
    sprintf(key, CLASS "%s", cls);
    return reg_is(key, "NTMPDriver", driver);
}

/* A pad that Windows finds now gets a driver that is there. */
static int inf_sound(void)
{
    return (named(PAD_ID) <= 0 && named("USB\\VID_046D&PID_00AA&MI_01") <= 0) || there(PAD_SYS);
}

static int nothing_left(void)
{
    return !there(PAD_INF) && !there(PAD_SYS) && !there(PAD_TEXT);
}

#ifdef S9X_FAMILY_95
/* The first Windows 95 does not look into INF\\OTHER (record 0033 section 6.1): the INFs
   are in INF there, are found again by a second run and go with the removal. */
static void t_inf_folder_first_95(void)
{
    static const char inf[] = WIN "\\INF\\RDCUTPW.INF";
    int rc, first;

    for (first = 0; first < 2; first++) {
        const char *in = first ? inf : PAD_INF, *out_of = first ? PAD_INF : inf;
        const char *v = first ? "4.00.950" : "4.00.1111";
        ids_base();
        strcpy(env.version_number, v);
        fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", v);
        fake_text(&fk, WIN "\\INF\\MAKER.INF", "[Version]\r\n");
        rc = run();
        CHECK(rc == 3 && pad_driver_is(PAD_ONE, "rdcutpad.sys"), "INF folder: the pad is bound");
        CHECK(there(in) && !there(out_of) && file_has(in, "RDCUTPAD," PAD_ID), "INF folder: the INF is where this Windows looks");
        restart_windows();
        reset_opt();
        rc = run();
        CHECK((rc == 0 || rc == 3) && there(in) && !there(out_of), "INF folder: the same after a second run");
        restart_windows();
        reset_opt();
        opt.uninstall = 1;
        rc = run();
        restart_windows();
        CHECK((rc == 0 || rc == 3) && !there(in) && !there(out_of) && !there(PAD_SYS), "INF folder: gone with the removal");
        CHECK(there(WIN "\\INF\\MAKER.INF") && there(WIN "\\INF\\RDCUHDU.INF"), "INF folder: other INFs stay");
    }
}

static void system_is(const char *v)
{
    strcpy(env.version_number, v);
    fake_reg_str(&fk, "Software\\Microsoft\\Windows\\CurrentVersion", "VersionNumber", v);
}

/* 1 when a mouse class key names inf. */
static int class_from(const char *inf)
{
    char key[200];
    int n;
    for (n = 0; n < 20; n++) {
        sprintf(key, CLASS "Mouse\\%04d", n);
        if (reg_is(key, "InfPath", inf)) return 1;
    }
    return 0;
}

/* A job whose INF Windows copies to INF\\OEMn.INF: copy and class key are the job's both. */
static void t_inf_numbered_95(void)
{
    char *before, *after;
    int bad;
    for (bad = 0; bad < 2; bad++) {
        base(0);
        system_is("4.00.950");
        fake_text(&fk, WIN "\\INF\\OEM0.INF", "[Version]\r\n");
        fk.numbered_copies = 1;
        restart_windows();
        before = fake_snapshot(&fk);
        if (bad) {
            fk.helper = H_FAIL_DEVICE;
            strcpy(fk.fail_device, PS2);
            fk.fail_after_write = 1;
        }
        CHECK(run() == (bad ? 2 : 3), bad ? "numbered copy: the job fails" : "numbered copy: installed");
        fk.fail_after_write = 0;
        fk.helper = H_NORMAL;
        if (!bad) CHECK(there(WIN "\\INF\\OEM1.INF") && file_has(REC, "INF\\OEM1.INF"), "numbered copy: claimed");
        else CHECK(!there(WIN "\\INF\\OEM1.INF") && !class_from("OEM1.INF"), "numbered copy: gone with the rollback, its class key too");
        CHECK(there(WIN "\\INF\\OEM0.INF"), "numbered copy: another program's stays");
        restart_windows();
        remove_all();
        run();
        restart_windows();
        after = fake_snapshot(&fk);
        /* The saved originals stay after a failure, for the next try. */
        CHECK(bad || !strcmp(before, after), "numbered copy: everything as before Setup");
        if (!bad && strcmp(before, after)) show_diff(before, after);
        free(before);
        free(after);
        fk.numbered_copies = 0;
    }
}

/* The same for a device that had no class key: the new one is the job's, and one that
   names another INF of that kind is not. */
static void t_inf_numbered_class_95(void)
{
    static const char job[] = "D:\\KIT\\JOB.INF";
    int other;
    for (other = 0; other < 2; other++) {
        struct s9x_eng e;
        struct s9x_jobguard g;
        base(0);
        memset(&e, 0, sizeof(e));
        memset(&g, 0, sizeof(g));
        e.sys = &sys;
        e.env = &env;
        s9x_copy(e.infdir, sizeof(e.infdir), WIN "\\INF");
        s9x_copy(e.infother, sizeof(e.infother), WIN "\\INF\\OTHER");
        e.infput = e.infdir;
        fake_text(&fk, job, "the job's");
        fake_text(&fk, WIN "\\INF\\OEM0.INF", "someone else's");
        CHECK(s9x_guard_begin(&e, &g, 0, job), "numbered copy, new class key: the guard begins");
        fake_text(&fk, WIN "\\INF\\OEM1.INF", "the job's");
        fake_reg_str(&fk, "Enum\\X\\Y\\0", "Driver", "Mouse\\0007");
        fake_reg_str(&fk, CLASS "Mouse\\0007", "InfPath", other ? "OEM0.INF" : "OEM1.INF");
        s9x_guard_settle(&e, &g, "X\\Y\\0");
        CHECK(g.files == 1 && g.cls_used == !other, "numbered copy, new class key: the job's by the bytes of the INF");
        CHECK(s9x_guard_rollback(&e, &g) && !there(WIN "\\INF\\OEM1.INF") && there(WIN "\\INF\\OEM0.INF") &&
                  reg_absent(CLASS "Mouse\\0007", "InfPath") == !other, "numbered copy, new class key: undone together");
        s9x_guard_free(&e, &g);
    }
}
#endif

static void t_pad_ids(void)
{
    unsigned long k;
    int rc, crashed, tried, bad, way;

    ids_base();
    rc = run();
    CHECK(rc == 3 && pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: the pad is bound");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(named(PAD_ID) == 1 && named("USB\\RDCUTPAD_PICK") == 1 && models() == 2 && !file_has(PAD_INF, "CLASS_03"),
          "pad ids: the INF names this pad and no other");
    CHECK(!file_has(PAD_INF, "\nCopyFiles") && file_has(PAD_INF, "\nAddReg=RDCUTPAD.AddReg") &&
              file_has(PAD_INF, "HKR,,NTMPDriver,,rdcutpad.sys"), "pad ids: it copies no file");
    CHECK(file_has(INST "\\PKG\\" S9X_TPAD_INF, "USB\\RDCUTPAD_PICK") && !file_has(INST "\\PKG\\" S9X_TPAD_INF, PAD_ID),
          "pad ids: the package's INF is as it was");

    /* The first pad is away; another one, an interface of its device, is there. */
    restart_windows();
    fake_unplug(&fk, PAD_ONE);
    one_pad(PAD_OTHER, "USB\\VID_046D&PID_00AA&REV_0100&MI_01,USB\\VID_046D&PID_00AA&MI_01,USB\\CLASS_03", "HIDClass\\0007");
    reset_opt();
    rc = run();
    CHECK(rc == 3 && pad_driver_is(PAD_OTHER, "rdcutpad.sys"), "pad ids: a second run binds the other pad");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(named(PAD_ID) == 1 && named("USB\\VID_046D&PID_00AA&MI_01") == 1 && !named("USB\\VID_046D&PID_00AA") && models() == 3,
          "pad ids: both pads are named, of the composite one its interface alone");
    restart_windows();
    reset_opt();
    run();
    CHECK(named(PAD_ID) == 1 && models() == 3, "pad ids: once each after a further run");

    /* Someone gave the pad another driver: its id goes. */
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "NTMPDriver", "maker.sys");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfPath", "MAKER.INF");
    fake_reg_str(&fk, CLASS "HIDClass\\0007", "InfSection", "Maker_Inst");
    reset_opt();
    run();
    CHECK(named(PAD_ID) == 1 && models() == 2, "pad ids: a pad on another maker's driver is not named");

    /* Removal with the pad unplugged, and with one Windows bound itself. */
    for (way = 0; way < 2; way++) {
        ids_base();
        run();
        restart_windows();
        if (way) windows_binds(PAD_LATE, "HIDClass\\0009");
        else fake_unplug(&fk, PAD_ONE);
        remove_all();
        rc = run();
        restart_windows();
        CHECK(rc == 3 && nothing_left() && !pad_driver_is(PAD_LATE, "rdcutpad.sys"),
              way ? "pad ids: a pad Windows bound goes back too" : "pad ids: removal with the pad unplugged");
        if (rc != 3 || !nothing_left()) fprintf(stderr, "rc %d %s\n", rc, out);
    }

    /* The driver does not start: the pad goes back and is not named any more. */
    ids_base();
    run();
    restart_windows();
    fake_problem(&fk, PAD_ONE, 10);
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(!named(PAD_ID) && named("USB\\RDCUTPAD_PICK") == 1 && !pad_driver_is(PAD_ONE, "rdcutpad.sys"),
          "pad ids: a pad whose driver does not start is not named");

    /* Windows holds the INF open: the driver file waits for the restart with it. */
    ids_base();
    run();
    restart_windows();
    fake_unplug(&fk, PAD_ONE);
    fake_find(&fk, PAD_INF)->inuse = 1;
    remove_all();
    rc = run();
    CHECK(rc == 3 && there(PAD_INF) && inf_sound(), "pad ids: an INF in use keeps its driver file until the restart");
    if (fake_find(&fk, PAD_INF)) fake_find(&fk, PAD_INF)->inuse = 0;
    restart_windows();
    CHECK(nothing_left(), "pad ids: and both go at the restart");
    /* With the pad there it keeps everything, until a removal finds the INF free. */
    ids_base();
    run();
    restart_windows();
    fake_find(&fk, PAD_INF)->inuse = 1;
    remove_all();
    rc = run();
    CHECK(rc != 0 && rc != 3 && pad_driver_is(PAD_ONE, "rdcutpad.sys") && there(PAD_SYS),
          "pad ids: a removal does not give a pad back while an INF in use names it");
    if (fake_find(&fk, PAD_INF)) fake_find(&fk, PAD_INF)->inuse = 0;
    restart_windows();
    CHECK(there(PAD_SYS), "pad ids: and its driver file stays over the restart");
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && nothing_left() && !pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: the next removal takes all of it");
    /* The same for a pad that has to go back: it keeps the driver meanwhile. */
    ids_base();
    run();
    restart_windows();
    fake_problem(&fk, PAD_ONE, 10);
    fake_find(&fk, PAD_INF)->inuse = 1;
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: not handed back while an INF in use names it");
    if (fake_find(&fk, PAD_INF)) fake_find(&fk, PAD_INF)->inuse = 0;
    restart_windows();
    fake_problem(&fk, PAD_ONE, 10);
    reset_opt();
    opt.verify = 1;
    run();
    CHECK(!named(PAD_ID) && !pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: handed back at the next start");
    /* A saved original driver file does not come back over the driver either. */
    ids_base();
    fake_text(&fk, PAD_SYS, "somebody's driver");
    run();
    restart_windows();
    fake_unplug(&fk, PAD_ONE);
    fake_find(&fk, PAD_INF)->inuse = 1;
    remove_all();
    run();
    CHECK(there(PAD_INF) && file_is(PAD_SYS, "touch pad minidriver"), "pad ids: the original driver file waits with an INF in use");
    if (fake_find(&fk, PAD_INF)) fake_find(&fk, PAD_INF)->inuse = 0;
    restart_windows();
    CHECK(!there(PAD_INF) && file_is(PAD_SYS, "somebody's driver"), "pad ids: and is back after the restart");
    /* Touch pads cleared while the rest stays: the run ends well. */
    ids_base();
    run();
    restart_windows();
    reset_opt();
    drop_kinds(RK_BIT(RK_K_TOUCHPAD));
    rc = run();
    CHECK((rc == 0 || rc == 3) && !pad_driver_is(PAD_ONE, "rdcutpad.sys"),
          "pad ids: touch pads cleared, the rest stays");
    if (rc != 0 && rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    restart_windows();
    CHECK(nothing_left() && rec_present(), "pad ids: and only their files went");
    /* A copy that somebody changed holds up no removal and stays; one Windows
       made of an earlier text goes. */
    ids_base();
    run();
    restart_windows();
    {
        struct ffile *x = fake_find(&fk, PAD_INF);
        char *text = malloc(x->len + 200), *p;
        memcpy(text, x->data, x->len);
        text[x->len] = 0;
        fake_text(&fk, COPY("4"), text);
        reset_opt();
        run();                          /* the copy is in the record now */
        restart_windows();
        strcat(text, "Mine=1\r\n");
        fake_text(&fk, COPY("4"), text);
        text[x->len] = 0;
        p = strstr(text, "PID_000C");
        memcpy(p, "PID_00BB", 8);       /* it named another pad then */
        fake_text(&fk, COPY("6"), text);
        strcat(text, "; mine\r\n");
        fake_text(&fk, COPY("7"), text);        /* a comment is somebody's too */
        strcpy(text + x->len, "[Mine]\r\nCopyFiles=Mine\r\n");
        fake_text(&fk, COPY("8"), text);
        text[x->len] = 0;
        p = strstr(text, "PID_00BB");
        while (p > text && p[-1] != '\n') p--;
        memcpy(p, "%Mad%", 5);          /* the pad's line, its name edited */
        fake_text(&fk, COPY("9"), text);
        memcpy(p, "%Pad%", 5);
        p = strchr(p, '\n') + 1;        /* and a pad of somebody's own below a comment */
        memmove(p + 50, p, strlen(p) + 1);
        memcpy(p, "; mine too\r\n%Pad%=RDCUTPAD,USB\\VID_1111&PID_2222\r\n", 50);
        fake_text(&fk, COPY("5"), text);
        memcpy(p, "          \r\n", 12);   /* the same below an empty line */
        fake_text(&fk, COPY("10"), text);
        memcpy(p, "; mine too\r\n", 12);
        CHECK(strstr(text, "; mine too\r\n%Pad%=RDCUTPAD,USB\\VID_1111&PID_2222\r\n") != 0, "pad ids: the rig's own text");
        free(text);
    }
    remove_all();
    rc = run();
    restart_windows();
    CHECK(rc == 3 && nothing_left() && !pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: a changed copy holds up no removal");
    if (rc != 3) fprintf(stderr, "rc %d %s\n", rc, out);
    CHECK(there(COPY("4")) && !there(COPY("6")), "pad ids: it stays, a copy of an earlier text goes");
    CHECK(there(COPY("7")) && there(COPY("8")), "pad ids: a copy with a comment or a section more stays");
    CHECK(there(COPY("9")), "pad ids: and one with another name for the pad");
    CHECK(there(COPY("5")) && there(COPY("10")), "pad ids: and one with a pad of somebody's own");
    /* Another loader under the same class key and INF name: not Setup's pad. */
    ids_base();
    run();
    restart_windows();
    fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
    one_pad(PAD_OTHER, "USB\\VID_046D&PID_00AA&MI_01,USB\\CLASS_03", "HIDClass\\0007");
    reset_opt();
    run();
    CHECK(!named(PAD_ID) && named("USB\\VID_046D&PID_00AA&MI_01") == 1, "pad ids: a pad with another loader is not named");
    /* Windows' own copies of an earlier text (OEMn.INF) that name a pad which
       has gone to another driver, or whose driver does not start, go; one of
       another maker stays. */
    for (way = 0; way < 2; way++) {
        struct ffile *x;
        char *text;
        ids_base();
        one_pad(PAD_OTHER, "USB\\VID_046D&PID_00AA&MI_01,USB\\CLASS_03", "HIDClass\\0007");
        run();
        restart_windows();
        x = fake_find(&fk, PAD_INF);
        text = malloc(x->len + 1);
        memcpy(text, x->data, x->len);
        text[x->len] = 0;
        fake_text(&fk, COPY("4"), text);
        free(text);
        fake_text(&fk, COPY("5"), "[Manufacturer]\r\nx=Models\r\n[Models]\r\nPad=Other," PAD_ID "\r\n");
        if (way) {
            fake_problem(&fk, PAD_ONE, 10);
            reset_opt();
            opt.verify = 1;
        } else {
            fake_reg_str(&fk, CLASS "HIDClass\\0000", "NTMPDriver", "maker.sys");
            fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfPath", "MAKER.INF");
            fake_reg_str(&fk, CLASS "HIDClass\\0000", "InfSection", "Maker_Inst");
            reset_opt();
        }
        run();
        CHECK(!named(PAD_ID) && named("USB\\VID_046D&PID_00AA&MI_01") == 1 && !there(COPY("4")) && there(COPY("5")),
              way ? "pad ids: a failed start leaves no copy that names the pad" :
                    "pad ids: a copy that names a pad of another driver goes");
        CHECK(!way || !pad_driver_is(PAD_ONE, "rdcutpad.sys"), "pad ids: and the pad is handed back");
        CHECK(pad_driver_is(PAD_OTHER, "rdcutpad.sys"), "pad ids: the other pad keeps its driver");
    }

    /* The settings of the pad's class key go with /purge alone. */
    for (way = 0; way < 2; way++) {
        unsigned char one[4] = { 1, 0, 0, 0 };
        ids_base();
        run();
        restart_windows();
        fake_reg_set(&fk, 0, CLASS "HIDClass\\0000", "TouchpadTap", S9X_REG_DWORD, one, 4);
        fake_reg_set(&fk, 0, CLASS "HIDClass\\0000", "HostedWheel", S9X_REG_DWORD, one, 4);
        remove_all();
        opt.purge = way;
        rc = run();
        CHECK(rc == 3 && reg_absent(CLASS "HIDClass\\0000", "TouchpadTap") == way &&
                  reg_absent(CLASS "HIDClass\\0000", "HostedWheel") == way,
              way ? "pad ids: /purge takes the pad's settings" : "pad ids: a removal keeps the pad's settings");
    }

    /* A pad removed in Device Manager whose class key a second pad has by now:
       /purge leaves the key while that pad is not handed back. */
    {
        unsigned char one[4] = { 1, 0, 0, 0 };
        ids_base();
        run();
        restart_windows();
        fake_reg_delete_value(&fk, "Enum\\" PAD_ONE, "Driver");
        windows_binds(PAD_LATE, "HIDClass\\0000");
        fake_reg_set(&fk, 0, CLASS "HIDClass\\0000", "TouchpadTap", S9X_REG_DWORD, one, 4);
        fake_reg_set(&fk, 0, CLASS "HIDClass\\0000", "HostedWheel", S9X_REG_DWORD, one, 4);
        fk.helper = H_FAIL_DEVICE;
        strcpy(fk.fail_device, PAD_LATE);
        remove_all();
        opt.purge = 1;
        rc = run();
        fk.helper = H_NORMAL;
        CHECK(rc == 2 && pad_driver_is(PAD_LATE, "rdcutpad.sys") &&
                  !reg_absent(CLASS "HIDClass\\0000", "TouchpadTap") &&
                  !reg_absent(CLASS "HIDClass\\0000", "HostedWheel"),
              "pad ids: /purge leaves a class key that another pad still uses");
    }

    /* A setting that cannot be deleted keeps the pad's row for the next removal. */
    {
        unsigned char one[4] = { 1, 0, 0, 0 };
        ids_base();
        run();
        restart_windows();
        fake_reg_set(&fk, 0, CLASS "HIDClass\\0000", "TouchpadTap", S9X_REG_DWORD, one, 4);
        strcpy(fk.fail_del, "TouchpadTap");
        remove_all();
        opt.purge = 1;
        rc = run();
        CHECK(rc != 0 && rc != 3 && file_has(REC, "Path=" PAD_ONE), "pad ids: /purge that cannot delete keeps the row");
        fk.fail_del[0] = 0;
        restart_windows();
        remove_all();
        opt.purge = 1;
        run();
        CHECK(reg_absent(CLASS "HIDClass\\0000", "TouchpadTap"), "pad ids: and the next removal deletes it");
    }

    /* Power cuts: an install, an upgrade that finds a second pad, a removal. */
    for (way = 0; way < 3; way++) {
        for (tried = bad = 0, crashed = 1, k = 1; crashed && k < 6000; k++) {
            ids_base();
            if (way) {
                run();
                restart_windows();
                if (way == 1)
                    one_pad(PAD_OTHER, "USB\\VID_046D&PID_00AA&MI_01,USB\\CLASS_03", "HIDClass\\0007");
            }
            if (way == 2) remove_all();
            else reset_opt();
            fk.crash_after = k;
            fk.changes = 0;
            run();
            crashed = fk.crashed;
            fake_power_on(&fk);
            restart_windows();
            if (!crashed) break;
            tried++;
            if (!inf_sound() && bad++ < 5) fprintf(stderr, "  way %d, stop at %lu: the INF names a driver that is gone\n", way, k);
            fake_delete(&fk, INST "\\RDCHSET.LCK");
            if (way < 2) {
                reset_opt();
                rc = run();
                if ((named(PAD_ID) != 1 || models() != 2 + way) && bad++ < 5)
                    fprintf(stderr, "  way %d, stop at %lu: the next run leaves a wrong INF (rc %d, %d models)\n%s\n", way, k, rc,
                            models(), out);
                restart_windows();
            }
            if (rec_present()) {
                remove_all();
                run();
                restart_windows();
            } else if (named(PAD_ID) <= 0) {
                /* The removal was through: what the cut brings back is empty. */
                continue;
            }
            /* Deleted files that the cut brings back are empty, and the record had
               done with them: an empty INF names no driver. */
            if (fake_undead && way == 2 && there(PAD_INF) && !fake_find(&fk, PAD_INF)->len) continue;
            if (!nothing_left() && bad++ < 5) fprintf(stderr, "  way %d, stop at %lu: left after the removal\n%s\n", way, k, out);
        }
        CHECK(tried > 20 && !crashed && !bad, "pad ids: a stop anywhere is put right");
        printf("  pad ids: %d stops of %s\n", tried, way == 2 ? "a removal" : way ? "an upgrade" : "an install");
    }
}

/* The Finish page says every result in words; other output keeps the number. */
static void t_result_page(void)
{
    static const char *const words[] = { "has finished.", "did not make", "could not finish.",
                                         "almost finished.", "Part of the work", "did not make" };
    struct s9x_ui window = ui;
    char number[16];
    int code, rc;

    for (code = 0; code < 6; code++)
        CHECK(strstr(s9x_result_page(code), words[code]) && !strstr(s9x_result_page(code), "Result"),
              "result page: each code has its words");

    base(1);
    opt.yes = 1;
    rc = run();
    sprintf(number, "Result: %d", rc);
    CHECK(strstr(out, number), "result page: other output keeps the number");

    base(1);
    opt.yes = 1;
    window.window = 1;
    outlen = 0;
    out[0] = 0;
    fake_reg_written(&fk);
    rc = s9x_run(&sys, &env, &opt, &window);
    CHECK(strstr(out, s9x_result_page(rc)) && !strstr(out, "Result:"), "result page: the window shows words");
}

#define SMBCTL "PCI\\VEN_8086&DEV_A123&SUBSYS_00000000&REV_31,PCI\\CC_0C0500,PCI\\CC_0C05"
#define ROW_PS2 "PS/2 touch pad or mouse"
#define ROW_SMB "SMBus touch pad"

/* The page starts with only what is installed ticked. */
static void t_conn_start(void)
{
    char key[300];
    int rc;
    sprintf(key, "Enum\\%s", SMB);
    tick_found = 0;

    base(0);
    fake_device(&fk, SMB, SMBCTL, 1);
    opt.yes = 0;
    click_cancel = 1;
    strcpy(seen_on, "?");
    run();
    CHECK(!seen_on[0], "start: nothing is ticked on a first install");
    /* The switches name the choice; a run that does not ask selects as before. */
    add_kinds(K_PAD);
    run();
    CHECK(strstr(seen_on, ROW_PS2) && strstr(seen_on, ROW_SMB), "start: /ADD keeps the found rows ticked");
    reset_opt();
    opt.yes = 0;
    opt.serial = 1;
    strcpy(opt.serial_choice, "COM1");
    run();
    CHECK(!strcmp(seen_on, "serial;"), "start: /serial= ticks the serial screen alone");
    click_cancel = 0;
    reset_opt();
    rc = run();
    CHECK(rc == 3 && !reg_absent(key, "Driver") && file_has(REC, "PS2_POINTER") && file_has(REC, "SMB_PAD"),
          "start: an unattended run selects what is found");

    /* A switch ticks what it names and no other found row. */
    base(0);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    add_kinds(K_PAD);
    strcpy(seen_on, "?");
    run();
    CHECK(!strcmp(seen_on, ROW_PS2 ";"), "start: /ADD ticks its own rows alone");
    reset_opt();
    opt.yes = 0;
    drop_kinds(K_MOUSE);
    strcpy(seen_on, "?");
    run();
    CHECK(!seen_on[0], "start: /DROP on a first install ticks nothing");
    click_cancel = 0;

    /* One of the two rows of a pad. */
    base(0);
    fake_device(&fk, SMB, SMBCTL, 1);
    opt.yes = 0;
    conn_name = ROW_PS2;
    conn_tick = 1;
    rc = run();
    CHECK(rc == 3 && ps2_ours() && reg_absent(key, "Driver") && !file_has(REC, "SMB_PAD"),
          "start: the PS/2 row alone");
    conn_name = 0;
    start_again();
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    CHECK(!strcmp(seen_on, ROW_PS2 ";"), "start: a second run ticks what is installed");
    click_cancel = 0;
    reset_opt();
    rc = run();
    CHECK(ended(rc) && reg_absent(key, "Driver") && !file_has(REC, "SMB_PAD"),
          "start: a row left unticked stays out of a later unattended run");

    base(0);
    fake_device(&fk, SMB, SMBCTL, 1);
    opt.yes = 0;
    conn_name = ROW_SMB;
    rc = run();
    CHECK(rc == 3 && !reg_absent(key, "Driver") && file_has(REC, "TOUCHPAD:SMB_PAD") &&
              !file_has(REC, "PS2_POINTER") && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse") &&
              there(SYS "\\RDCHID.VXD") && there(SYS "\\RDCMOU.DRV") &&
              strstr(confirm_plan, "  " ROW_SMB) && !strstr(confirm_plan, ROW_PS2),
          "start: the SMBus row alone binds the controller and leaves the PS/2 device to Windows");
    conn_name = 0;

    /* A row offered and left clear stays out, also one the plan of an
       unattended run would not have had then. */
    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    fake_device(&fk, SMB, SMBCTL, 1);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    opt.yes = 0;
    conn_name = UROW == RK_K_TOUCH ? "USB touch screen" : "USB game pad";
    conn_tick = 1;
    run();
    CHECK(rec_present() && reg_absent(key, "Driver"), "start: a device alone, the SMBus row left clear");
    conn_name = 0;
    start_again();
    fake_device(&fk, PS2, "*PNP0F13", 1);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && reg_absent(key, "Driver") && !file_has(REC, "SMB_PAD"),
          "start: an SMBus row left clear stays out when a PS/2 device is found later");

    /* The same where a switch gave the first ticks. */
    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    fake_device(&fk, SMB, SMBCTL, 1);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    reset_opt();
    opt.yes = 0;
    drop_kinds(K_MOUSE);
    conn_name = UROW == RK_K_TOUCH ? "USB touch screen" : "USB game pad";
    run();
    conn_name = 0;
    start_again();
    fake_device(&fk, PS2, "*PNP0F13", 1);
    reset_opt();
    rc = run();
    CHECK(ended(rc) && reg_absent(key, "Driver") && !file_has(REC, "SMB_PAD"),
          "start: a row left clear beside a switch stays out too");

    /* A device found later is shown unticked. */
    base(0);
    run();
    start_again();
    fake_device(&fk, SMB, SMBCTL, 1);
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    CHECK(!strcmp(seen_on, ROW_PS2 ";"), "start: a newly found device is not ticked");
    click_cancel = 0;


    /* A connection left clear declines that connection, not its kind. */
    base(0);
    fake_device(&fk, SMB, SMBCTL, 1);
    reset_opt();
    opt.yes = 0;
    conn_name = ROW_SMB;
    run();
    conn_name = 0;
    CHECK(file_has(REC, "Kinds=") && !file_has(REC, "Declined="), "start: a clear row declines no kind");
    base(0);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    reset_opt();
    opt.yes = 0;
    conn_name = UROW == RK_K_TOUCH ? "USB touch screen" : "USB game pad";
    run();
    conn_name = 0;
    CHECK(rec_present() && !file_has(REC, "Declined=") && !ps2_ours(),
          "start: a pad left clear is recorded by its connection alone");

    /* A screen left clear brings in nothing for it on a later run. */
    base(0);
    fake_reg_delete_tree(&fk, 0, ENUM_PS2);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    fake_device(&fk, SMB, SMBCTL, 1);
    reset_opt();
    opt.yes = 0;
    conn_name = ROW_SMB;
    run();
    conn_name = 0;
    start_again();
    reset_opt();
    rc = run();
    CHECK(ended(rc) && !there(UDRV) && !file_has(REC, "SERIAL_TOUCH:") && !file_has(REC, "TOUCH:USB_TOUCH"),
          "start: a device left clear brings in no driver by another way");


#ifdef S9X_FAMILY_98ME
    /* /untried-touch over a connection left clear: the switch asks for it,
       so the page shows it ticked, and going on installs the panel. */
    base(0);
    fake_device(&fk, "USB\\VID_0430&PID_056A\\5&1&0&1", "USB\\VID_0430&PID_056A", 1);
    reset_opt();
    opt.yes = 0;
    conn_name = ROW_PS2;
    run();
    conn_name = 0;
    start_again();
    untried_panel(UNTRIED, "HIDClass\\0007");
    reset_opt();
    opt.yes = 0;
    opt.untried_touch = 1;
    click_cancel = 1;
    run();
    CHECK(untried_seen.on && strstr(seen_on, "USB touch screen;") && UNTAKEN,
          "start: /untried-touch shows the connection left out ticked");
    click_cancel = 0;
    reset_opt();
    opt.yes = 0;
    opt.untried_touch = 1;
    rc = run();
    CHECK(ended(rc) && TAKEN, "start: going on installs the panel");
#endif

    /* A first install stopped before its choice was recorded: what it put
       in is not shown clear. */
    base(0);
    run();
    start_again();
    {
        struct s9x_rec r;
        s9x_rec_read(&sys, REC, &r);
        s9x_set(&sys, &r.kinds, 0);
        s9x_set(&sys, &r.routes, 0);
        s9x_set(&sys, &r.phase, "applying");
        s9x_rec_write(&sys, REC, &r);
        s9x_rec_free(&sys, &r);
        fk.live_allocs = 0;
    }
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    CHECK(strstr(seen_on, ROW_PS2 ";") != 0, "start: a stopped first install keeps what was found ticked");
    click_cancel = 0;
    /* An update that stopped: what it bound meanwhile stays ticked. */
    base(0);
    fake_device(&fk, SMB, SMBCTL, 1);
    run();
    start_again();
    {
        struct s9x_rec r;
        s9x_rec_read(&sys, REC, &r);
        s9x_set(&sys, &r.routes, "TOUCHPAD:PS2_POINTER,MOUSE:PS2_POINTER,SETTINGS:SETTINGS");
        s9x_set(&sys, &r.phase, "applying");
        s9x_rec_write(&sys, REC, &r);
        s9x_rec_free(&sys, &r);
        fk.live_allocs = 0;
    }
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    CHECK(strstr(seen_on, ROW_SMB ";") != 0, "start: a stopped update keeps what is found ticked");
    click_cancel = 0;
    /* The next needs a finished installation again. */
    base(0);
    run();
    start_again();

    /* A pad the record's choice does not name, as after the check at the
       next start completed it: it is installed, and stays ticked. */
    usb_base();
    run();
    start_again();
    {
        struct s9x_rec r;
        s9x_rec_read(&sys, REC, &r);
        s9x_set(&sys, &r.kinds, "TOUCHPAD,MOUSE,SETTINGS");
        s9x_set(&sys, &r.routes, "TOUCHPAD:PS2_POINTER,MOUSE:PS2_POINTER,SETTINGS:SETTINGS");
        s9x_rec_write(&sys, REC, &r);
        s9x_rec_free(&sys, &r);
        fk.live_allocs = 0;
    }
    reset_opt();
    opt.yes = 0;
    click_cancel = 1;
    run();
    CHECK(strstr(seen_on, UROW == RK_K_TOUCH ? "USB touch screen;" : "USB game pad;") != 0,
          "start: an installed pad the choice does not name stays ticked");
    /* The same where an earlier run had left its connection out. */
    {
        struct s9x_rec r;
        char off[16];
        sprintf(off, "%u", (unsigned)RK_BIT(UROW == RK_K_TOUCH ? RK_R_USB_TOUCH : RK_R_USB_PAD));
        s9x_rec_read(&sys, REC, &r);
        s9x_set(&sys, &r.off, off);
        s9x_set(&sys, &r.kinds, "TOUCHPAD,MOUSE,SETTINGS");
        s9x_set(&sys, &r.declined, UROW == RK_K_TOUCH ? "TOUCH" : "GAMEPAD");
        s9x_rec_write(&sys, REC, &r);
        s9x_rec_free(&sys, &r);
        fk.live_allocs = 0;
    }
    reset_opt();
    opt.yes = 0;
    run();
    CHECK(strstr(seen_on, UROW == RK_K_TOUCH ? "USB touch screen;" : "USB game pad;") != 0,
          "start: also one an earlier run had left out");
    click_cancel = 0;
    base(0);
    run();
    start_again();

    /* A pad left as a plain mouse by /DROP:TOUCHPAD stays one. */
    base(0);
    drop_kinds(K_PAD);
    run();
    start_again();
    reset_opt();
    opt.yes = 0;
    rc = run();
    CHECK(ended(rc) && reg_is(WINHID, "Options", "/NOTP") && line_in_rec("Declined", "TOUCHPAD"),
          "start: a second run keeps a pad as the plain mouse it was made");
    base(0);
    run();
    start_again();

    /* /DROP that leaves nothing is the removal, with no page to stop at. */
    reset_opt();
    opt.yes = 0;
    opt.sw.seen_drop = opt.sw.drop_all = 1;
    click_shown = 0;
    rc = run();
    CHECK(rc == 3 && !click_shown && strstr(confirm_plan, "No items are selected. This removes RDC WinHID."),
          "start: /DROP:ALL asks about the removal without the page");
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = 0;
    drop_kinds(K_PAD | K_MOUSE);
    click_shown = 0;
    rc = run();
    CHECK(ended(rc) && !click_shown && !ps2_ours(), "start: /DROP that leaves no device asks without the page");
    /* A pad that was left out is still found: it does not bring the page. */
    base(0);
    usb_plugged = 1;
    fake_device(&fk, UDEV, UIDS, 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    reset_opt();
    opt.yes = 0;
    conn_name = ROW_PS2;
    run();
    conn_name = 0;
    start_again();
    reset_opt();
    opt.yes = 0;
    drop_kinds(K_PAD | K_MOUSE);
    click_shown = 0;
    rc = run();
    CHECK(ended(rc) && !click_shown && !ps2_ours(), "start: /DROP with a device left out asks without the page");
    tick_found = 1;
}

static void a_node_arrives(void)
{
    fake_device(&fk, "Root\\*PNP0C08\\0000", "*PNP0C08", 1);
}

static void a_node_settles(void)
{
    fake_problem(&fk, "Root\\*PNP0C08\\0000", 22);
}

static void another_ini_writer(void)
{
    static const char more[] = "[OtherProgram]\r\nLine=1\r\n";
    struct ffile *f = fake_find(&fk, WIN "\\SYSTEM.INI");
    char *text = malloc(f->len + sizeof(more));
    memcpy(text, f->data, f->len);
    strcpy(text + f->len, more);
    fake_text(&fk, WIN "\\SYSTEM.INI", text);
    free(text);
}

static void a_saved_value_changes(void)
{
    struct ffile *f = fake_find(&fk, WIN "\\SYSTEM.INI");
    char *text = malloc(f->len + 1), *at;
    memcpy(text, f->data, f->len);
    text[f->len] = 0;
    at = strstr(text, "Old386Mouse=");
    if (at) at[12] = at[12] == 'x' ? 'y' : 'x';
    fake_text(&fk, WIN "\\SYSTEM.INI", text);
    free(text);
}

static void the_mouse_line_changes(void)
{
    struct ffile *f = fake_find(&fk, WIN "\\SYSTEM.INI");
    char *text = malloc(f->len + 1), *at;
    memcpy(text, f->data, f->len);
    text[f->len] = 0;
    at = strstr(text, "mouse.drv=rdcmou.drv");
    if (at) at[10] = 'x';
    fake_text(&fk, WIN "\\SYSTEM.INI", text);
    free(text);
}

static void a_vendor_takes_the_mouse(void)
{
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfPath", "OEM7.INF");
    fake_reg_str(&fk, CLASS "Mouse\\0000", "ProviderName", "Vendor");
}

static void another_model_of_the_inf(void)
{
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfSection", "PS2_Other_Inst");
}

static void windows_moves_the_mouse(void)
{
    fake_reg_str(&fk, CLASS "Mouse\\0001", "DevLoader", "*vmouse");
    fake_reg_str(&fk, CLASS "Mouse\\0001", "DriverDesc", "Moved PS/2 Port Mouse");
    fake_reg_str(&fk, CLASS "Mouse\\0001", "InfPath", "MSMOUSE.INF");
    fake_reg_str(&fk, CLASS "Mouse\\0001", "InfSection", "PS2_Inst");
    fake_reg_str(&fk, CLASS "Mouse\\0001", "ProviderName", "Microsoft");
    fake_reg_str(&fk, ENUM_PS2, "Driver", "Mouse\\0001");
}

static void the_usb_device_goes(void)
{
    fake_unplug(&fk, UDEV);
}

static void a_second_usb_device_arrives(void)
{
    fake_device(&fk, UDEV "A", UIDS, 1);
}

static void the_usb_device_fails(void)
{
    fake_problem(&fk, UDEV, 10);
}

#ifdef S9X_FAMILY_98ME
/* A composite touch screen and other USB devices settle. */
static void usb_settles(void)
{
    fake_device(&fk, "HID\\VID_1209&PID_0005&COL04\\0003" SCREEN_TAIL,
                "HID\\Vid_1209&Pid_0005&Col04,HID_DEVICE_UP:01FF_U:0002,HID_DEVICE", 1);
    fake_problem(&fk, "HID\\VID_1209&PID_0005&COL01\\0000" SCREEN_TAIL, 10);
    fake_problem(&fk, "HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL, 22);
    fake_device(&fk, "USB\\VID_1234&PID_5678\\1", "USB\\VID_1234&PID_5678", 1);
    fake_reg_str(&fk, "Enum\\USB\\VID_1234&PID_5678\\1", "Driver", "USB\\0007");
    fake_reg_str(&fk, CLASS "USB\\0007", "DevLoader", "*ntkern");
    fake_reg_str(&fk, CLASS "USB\\0007", "NTMPDriver", "rdcusbser.sys");
    fake_problem(&fk, "USB\\VID_1234&PID_5678\\1", 10);
}
#endif

#ifdef S9X_FAMILY_98ME
static void a_collection_goes(void)
{
    fake_unplug(&fk, "HID\\VID_1209&PID_0005&COL02\\0001" SCREEN_TAIL);
}
#endif

static void the_pointer_is_disabled(void)
{
    fake_problem(&fk, PS2, 22);
}

static void the_pointer_goes(void)
{
    fake_unplug(&fk, PS2);
}

/* While consent is pending: what the plan does not rest on changes, and the
   run goes on from what is there now. */
/* Me: a mouse on the installed touch screen's third collection comes off,
   whether it was there before the run or came while the Summary was open. */
#ifndef S9X_FAMILY_95
#define SPART2 "Enum\\HID\\VID_1209&PID_0005&COL03\\0002" SCREEN_TAIL
static void a_collection_takes_a_mouse(void)
{
    fake_reg_str(&fk, SPART2, "HardwareID",
                 "HID\\Vid_1209&Pid_0005&Col03,HID_DEVICE_SYSTEM_MOUSE,HID_DEVICE_UP:0001_U:0002,HID_DEVICE");
    fake_reg_str(&fk, SPART2, "Class", "Mouse");
    fake_reg_str(&fk, SPART2, "Driver", "Mouse\\0001");
}
#endif

#ifndef S9X_FAMILY_95
static void t_unmouse_orders(void)
{
    int late, rc[2];
    for (late = 0; late < 2; late++) {
        base(0);
        env.usb_screens_me = S9X_USB_SCREENS_ME;
        strcpy(env.version_number, "4.90.3000");
        kit_app();
        touch_screen("000D_U:0004");
        run();
        restart_windows();
        reset_opt();
        if (late) {
            opt.yes = -1;
            confirm_hook = a_collection_takes_a_mouse;
        } else {
            a_collection_takes_a_mouse();
        }
        rc[late] = run();
        confirm_hook = 0;
        CHECK(!strstr(out, "The system changed") && reg_absent(SPART2, "Driver") && reg_absent(SPART2, "Class") &&
                  reg_absent(SPART2, "HardwareID"),
              late ? "Me: a mouse that came meanwhile comes off" : "Me: a mouse there before the run comes off");
    }
    CHECK(rc[0] == rc[1], "Me: the run ends the same in both orders");
}
#endif

static int changes;

/* Another model of the INF, a new one at every Summary. */
static void the_model_changes_again(void)
{
    char section[32];
    sprintf(section, "PS2_Other%d_Inst", ++changes);
    fake_reg_str(&fk, CLASS "Mouse\\0000", "InfSection", section);
}

static void (*once)(void);

static void one_change(void)
{
    confirm_hook = 0;
    once();
}

static void change_once(void (*what)(void))
{
    once = what;
    confirm_hook = one_change;
}

/* /yes has no Summary: the change comes when the plan is written. */
static void (*written_hook)(void);

static void written_out(void *ctx, const char *text)
{
    ui_out(ctx, text);
    if (written_hook && strstr(text, "RDC WinHID Setup ")) {
        void (*what)(void) = written_hook;
        written_hook = 0;
        what();
    }
}

static int run_written(void (*what)(void))
{
    struct s9x_ui u = ui;
    u.out = written_out;
    written_hook = what;
    outlen = 0;
    out[0] = 0;
    fk.loglen = 0;
    fk.logtext[0] = 0;
    fake_reg_written(&fk);
    return s9x_run(&sys, &env, &opt, &u);
}

static void other_setup_installs(void)
{
    struct s9x_options o;
    memset(&o, 0xff, sizeof(o));
    memset(&o.sw, 0, sizeof(o.sw));
    o.log_path = 0;
    o.serial_choice[0] = o.folder[0] = 0;
#ifdef CHOSEN
    strcpy(o.folder, INST_NAME);
#endif
    o.yes = 1;
    CHECK(s9x_run(&sys, &env, &o, &ui) == 3, "again: the other Setup installs it");
    /* As in other_setup_removes: the log's table is taken back. */
    {
        static struct s9x_sys wrapped;
        s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
    }
}

/* The system changes while the Summary is shown: the new plan is shown, and
   nothing is done without a new agreement. */
static const char *lost_msmouse;

static void another_provider(void)
{
    fake_text(&fk, WIN "\\INF\\MSMOUSE.INF", lost_msmouse);
}

/* The import made up for a lost original comes from MSMOUSE.INF: another one
   under the same plan text is not what was shown. */
static void t_originals_lost_changed(void)
{
    static const char first[] =
        "[Version]\r\nProvider=One\r\n[Manufacturer]\r\nM=M\r\n[M]\r\nMouse = S,*PNP0F13\r\n";
    int rc;
    base(0);
    fake_text(&fk, WIN "\\INF\\MSMOUSE.INF", first);
    fake_reg_str(&fk, ENUM_PS2, "HardwareID", "*PNP0F13");
    run();
    restart_windows();
    fake_delete(&fk, INST "\\RDCHPS.SET");
    remove_all();
    lost_msmouse =
        "[Version]\r\nProvider=Two\r\n[Manufacturer]\r\nM=M\r\n[M]\r\nMouse = S,*PNP0F13\r\n";
    rc = run_written(another_provider);
    CHECK(rc == 1 && ps2_ours() && strstr(out, "The system changed"),
          "originals lost: /uninstall /yes ends when the made-up import changed");
}

static void marks_the_controller(void)
{
    fake_reg_str(&fk, "Enum\\" SMB, RDCHUP_HANDBACK, "1");
}

/* The mark is on the disk before the binding is cleared, a job's "installed"
   is read back before the saved original goes, and a mark that came since
   the plan was shown is another removal. */
static void t_smbus_handback_checks(void)
{
    int rc;

    smbus_bound_base();
    run();
    restart_windows();
    strcpy(fk.guard_del, CLASS "System\\0004");
    strcpy(fk.guard_key, "Enum\\" SMB);
    strcpy(fk.guard_name, RDCHUP_HANDBACK);
    remove_all();
    fake_lazy++;
    rc = run();
    fake_lazy--;
    CHECK(rc == 3 && !fk.unguarded && smbus_bound_back(), "the mark is flushed before the binding is cleared");

    smbus_bound_base();
    run();
    restart_windows();
    fk.hollow_install = 1;
    remove_all();
    rc = run();
    CHECK(rc == 2 && fake_find(&fk, INST "\\RDCHSMB.INI") && reg_is(CLASS "System\\0004", "DevLoader", "RDCHID.VXD"),
          "a job that says installed and binds nothing keeps the saved original");
    fk.hollow_install = 0;
    remove_all();
    rc = run();
    CHECK(rc == 3 && smbus_bound_back(), "and the next removal binds it");

    smbus_bound_base();
    run();
    start_again();
    remove_all();
    rc = run_written(marks_the_controller);
    CHECK(rc == 1 && strstr(out, "The system changed"),
          "/uninstall /yes ends when a controller was marked under the same plan");

    /* A removal of the pointing parts alone, stopped after it cleared the
       controller: /DROP again finds it by its mark. */
    smbus_bound_base();
    fake_device(&fk, TOUCH, "USB\\VID_0430&PID_056A", 1);
#ifdef S9X_FAMILY_95
    wdmkit();
#endif
    add_kinds(RK_BIT(RK_K_TOUCH));
    run();
    restart_windows();
    marks_the_controller();
    fake_reg_delete_value(&fk, "Enum\\" SMB, "Driver");
    fake_reg_delete_tree(&fk, 0, CLASS "System\\0004");
    reset_opt();
    opt.sw.seen_drop = 1;
    opt.sw.drop = RK_BIT(RK_K_MOUSE) | RK_BIT(RK_K_TOUCHPAD);
    rc = run();
    CHECK(rc == 3 && smbus_bound_back(), "/DROP run again binds a marked controller's original");

    /* What the job had written of a binding: a copy of the original's INF
       under Windows' name, or the loader before the INF was named. */
    {
        int half;
        for (half = 0; half < 2; half++) {
            smbus_bound_base();
            run();
            restart_windows();
            marks_the_controller();
            fake_reg_delete_tree(&fk, 0, CLASS "System\\0004");
            if (half) {
                fake_reg_str(&fk, CLASS "System\\0004", "DevLoader", "SMBVEND.VXD");
            } else {
                fake_text(&fk, WIN "\\INF\\OEM5.INF", smbvend);
                fake_reg_str(&fk, CLASS "System\\0004", "InfPath", "OEM5.INF");
            }
            remove_all();
            rc = run();
            CHECK(rc == 3 && smbus_bound_back(),
                  half ? "a loader written alone is finished" : "a copy of the original's INF is finished");
        }
    }
}

static void t_again(void)
{
    int rc;
    agree_again = 1;

    /* The device goes; the user's ticks stay, the page is not shown again. */
    usb_base();
    reset_opt();
    opt.yes = 0;
    click_shown = 0;
    change_once(the_usb_device_goes);
    rc = run();
    CHECK(ended(rc) && told == 1 && confirms == 2 && click_shown == 1 && ps2_ours() && !usb_ours(),
          "again: a device that went, agreed again");

    /* A row the user left clear stays clear. */
    usb_base();
    reset_opt();
    opt.yes = 0;
    conn_name = ROW_PS2;
    conn_tick = 0;
    change_once(the_usb_device_goes);
    rc = run();
    conn_name = 0;
    CHECK(told == 1 && !strstr(confirm_plan, ROW_PS2) && !ps2_ours(), "again: the ticks stay");

    /* Another driver for the mouse. */
    base(0);
    reset_opt();
    opt.yes = 0;
    change_once(a_vendor_takes_the_mouse);
    rc = run();
    CHECK(told == 1 && confirms == 2, "again: another driver, the Summary once more");

    /* The record or a saved original. */
    base(0);
    ne_file(SYS "\\RDCMOU.DRV", "RDC WinHID mouse driver 0.9.0.0", "old");
    run();
    reset_opt();
    opt.yes = -1;
    change_once(tamper_saved_original);
    rc = run();
    CHECK(ended(rc) && told == 1 && confirms == 2, "again: a saved original changed, agreed again");

    base(0);
    reset_opt();
    opt.yes = -1;
    change_once(another_model_of_the_inf);
    agree_again = 0;
    rc = run();
    agree_again = 1;
    CHECK(rc == 1 && told == 1 && confirms == 2 && !rec_present() && !ps2_ours() &&
              strstr(out, "Cancelled; nothing was changed."),
          "again: cancel at the second Summary");
    CHECK(!fake_dir_listed(&fk, "C:\\RDCHID"), "again: and no folder of Setup's is left");

    /* Back after a change goes to the Devices page. */
    base(0);
    reset_opt();
    opt.yes = 0;
    click_shown = 0;
    change_once(another_model_of_the_inf);
    back_at = 2;
    rc = run();
    back_at = 0;
    CHECK(rc == 3 && told == 1 && confirms == 3 && click_shown == 2 && ps2_ours(), "again: Back after a change");

    /* Three returns, then the end. */
    base(0);
    reset_opt();
    opt.yes = -1;
    changes = 0;
    confirm_hook = the_model_changes_again;
    rc = run();
    confirm_hook = 0;
    CHECK(rc == 1 && told == 3 && confirms == 4 && !rec_present() && !ps2_ours() &&
              strstr(out, "The system changed"),
          "again: the fourth change ends the run");
    reset_opt();
    CHECK(run() == 3 && ps2_ours(), "again: no lock is left");

    /* A removal. */
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    change_once(a_saved_value_changes);
    rc = run();
    CHECK(ended(rc) && told == 1 && confirms == 2 && !ps2_ours(), "again: a removal, agreed again");
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    change_once(a_saved_value_changes);
    agree_again = 0;
    rc = run();
    agree_again = 1;
    CHECK(rc == 1 && told == 1 && confirms == 2 && ps2_ours(), "again: a removal, cancelled");

    /* The removal an empty choice asks for. */
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = 0;
    opt.sw.seen_drop = opt.sw.drop_all = 1;
    change_once(a_saved_value_changes);
    rc = run();
    CHECK(ended(rc) && told == 1 && confirms == 2 && !ps2_ours() &&
              strstr(confirm_plan, "No items are selected. This removes RDC WinHID."),
          "again: the removal of an empty choice, agreed again");

    /* The same when the page's own ticks were cleared: still the removal. */
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = 0;
    tick_found = 0;
    conn_name = ROW_PS2;
    conn_tick = 0;
    click_shown = 0;
    change_once(a_saved_value_changes);
    rc = run();
    conn_name = 0;
    tick_found = 1;
    CHECK(ended(rc) && told == 1 && confirms == 2 && click_shown == 1 && !ps2_ours() &&
              strstr(confirm_plan, "No items are selected. This removes RDC WinHID."),
          "again: rows cleared on the page stay a removal");

    /* /vxdonly with a choice of kinds is refused over an installation, also
       over one that came while the Summary was shown. */
    base(0);
    reset_opt();
    opt.yes = -1;
    opt.vxdonly = 1;
    add_kinds(RK_BIT(RK_K_MOUSE));
    change_once(other_setup_installs);
    rc = run();
    CHECK(rc == 1 && told == 0 && confirms == 1 && strstr(out, "The system changed"),
          "again: an installation that came ends a /vxdonly run with a choice");

    /* /yes: only the plan that was written is applied. */
    base(0);
    reset_opt();
    rc = run_written(another_model_of_the_inf);
    CHECK(rc == 3 && ps2_ours() && strstr(fk.logtext, "the plan is the one written; going on"),
          "again: /yes goes on with the same plan");
    usb_base();
    reset_opt();
    rc = run_written(the_usb_device_goes);
    CHECK(rc == 1 && !rec_present() && strstr(out, "The system changed"),
          "again: /yes ends on another plan");

    /* A removal restores the saved lines: one changed under the same plan
       text is not the removal that was shown. */
    base(0);
    run();
    start_again();
    reset_opt();
    opt.uninstall = 1;
    rc = run_written(a_saved_value_changes);
    CHECK(rc == 1 && ps2_ours() && strstr(out, "The system changed"),
          "again: /uninstall /yes ends when a saved mouse line changed under the same plan");

    /* So does /DROP that takes the pointing parts back. */
    usb_base();
    add_kinds(UKIND);
    run();
    start_again();
    reset_opt();
    opt.sw.seen_drop = 1;
    opt.sw.drop = RK_BIT(RK_K_MOUSE) | RK_BIT(RK_K_TOUCHPAD);
    rc = run_written(a_saved_value_changes);
    CHECK(rc == 1 && ps2_ours() && strstr(out, "The system changed"),
          "again: /drop /yes ends when a saved mouse line changed under the same plan");
    agree_again = 0;
}

static void t_consent_noise(void)
{
    int rc;
    base(0);
    opt.yes = -1;
    confirm_hook = a_node_arrives;
    rc = run();
    CHECK(rc == 3 && !strstr(out, "The system changed") && ps2_ours(), "consent: an unrelated node that appears");
    base(0);
    fake_device(&fk, "Root\\*PNP0C08\\0000", "*PNP0C08", 1);
    opt.yes = -1;
    confirm_hook = a_node_settles;
    rc = run();
    CHECK(rc == 3 && !strstr(out, "The system changed") && ps2_ours(),
          "consent: an unrelated node that changes its problem code");
    base(0);
    opt.yes = -1;
    confirm_hook = another_ini_writer;
    rc = run();
    CHECK(rc == 3 && !strstr(out, "The system changed") &&
              file_has(WIN "\\SYSTEM.INI", "[OtherProgram]\r\nLine=1") &&
              file_has(WIN "\\SYSTEM.INI", "mouse.drv=rdcmou.drv"),
          "consent: another program's INI line written meanwhile is kept");
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = a_saved_value_changes;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed"), "consent: a saved mouse value changed meanwhile is refused");
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = the_mouse_line_changes;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed"), "consent: a mouse line changed meanwhile is refused");
    base(0);
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = windows_moves_the_mouse;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed"),
          "consent: a mouse moved during a removal is refused");
    base(0);
    opt.yes = -1;
    confirm_hook = a_vendor_takes_the_mouse;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && !rec_present() &&
              reg_is(CLASS "Mouse\\0000", "InfPath", "OEM7.INF") && reg_is(CLASS "Mouse\\0000", "DevLoader", "*vmouse"),
          "consent: a vendor's mouse INF installed meanwhile is refused");
    base(0);
    opt.yes = -1;
    confirm_hook = another_model_of_the_inf;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") &&
              reg_is(CLASS "Mouse\\0000", "InfSection", "PS2_Other_Inst"),
          "consent: another model picked from the same INF meanwhile is refused");
    base(0);
    opt.yes = -1;
    confirm_hook = windows_moves_the_mouse;
    rc = run();
    confirm_hook = 0;
    CHECK(rc == 3 && reg_is(CLASS "Mouse\\0001", "DevLoader", "RDCHID.VXD"),
          "consent: a mouse Windows moved meanwhile is bound where it is");
    start_again();
    reset_opt();
    opt.uninstall = 1;
    rc = run();
    CHECK(ended(rc) && reg_is(ENUM_PS2, "Driver", "Mouse\\0001") &&
              reg_is(CLASS "Mouse\\0001", "DevLoader", "*vmouse") &&
              reg_is(CLASS "Mouse\\0001", "DriverDesc", "Moved PS/2 Port Mouse"),
          "consent: the removal then puts back what was there at the write");
    usb_base();
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = the_usb_device_goes;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && usb_ours(),
          "consent: a bound device unplugged during a removal is refused");
    usb_base();
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = a_second_usb_device_arrives;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && usb_ours(),
          "consent: a device of an installed item that arrives during a removal is refused");
    usb_base();
    run();
    start_again();
    reset_opt();
    opt.yes = -1;
    confirm_hook = the_usb_device_fails;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && usb_ours(),
          "consent: a bound device that fails meanwhile is refused");
#ifdef S9X_FAMILY_98ME
    for (rc = 0; rc < 2; rc++) {
        /* A first install, then a run over it. */
        if (!rc) {
            base(0);
            kit_app();
            touch_screen("000D_U:0004");
        } else
            start_again();
        reset_opt();
        opt.yes = -1;
        confirm_hook = usb_settles;
        CHECK(ended(run()) && !strstr(out, "The system changed") &&
                  reg_is(CLASS "HIDClass\\0000", "NTMPDriver", "RDCTOUCH.SYS"),
              "consent: a composite touch screen's collections and other USB devices settle");
        confirm_hook = 0;
    }
    start_again();
    reset_opt();
    opt.yes = -1;
    opt.uninstall = 1;
    confirm_hook = a_collection_goes;
    CHECK(run() == 1 && strstr(out, "The system changed"),
          "consent: a collection gone during a removal is refused");
    confirm_hook = 0;
#endif
    base(0);
    opt.yes = -1;
    confirm_hook = the_pointer_is_disabled;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && !rec_present(),
          "consent: the pointer device disabled meanwhile is refused");
    base(0);
    opt.yes = -1;
    confirm_hook = the_pointer_goes;
    rc = run();
    CHECK(rc == 1 && strstr(out, "The system changed") && !rec_present(),
          "consent: the pointer device gone meanwhile is refused");
    confirm_hook = 0;
}

static int argc_log; /* print the logs, for a sample */

/* What a run logs: the steps of an install and of its removal, with no
   instance id of a device and no profile name. */
static void t_log(void)
{
    static struct s9x_sys wrapped;
    char clean[200];
    int rc;

    s9x_log_clean("HKLM\\Enum\\USB\\VID_1&PID_2\\SERIAL99 [Driver] C:\\WINDOWS\\Profiles\\Ann\\Start", clean,
                  sizeof(clean));
    CHECK(!strcmp(clean, "HKLM\\Enum\\USB\\VID_1&PID_2 [Driver] C:\\WINDOWS\\Profiles\\*\\Start"),
          "log: no instance id and no profile name");
    s9x_log_clean("C:/WINDOWS/Profiles/Ann/Start", clean, sizeof(clean));
    CHECK(!strstr(clean, "Ann"), "log: no profile name between forward slashes");
    base(0);
    s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
    wrapped.log(wrapped.ctx, "  at C:\\WINDOWS\\Profiles\\Ann\\Start Menu\\A.LNK");
    CHECK(strstr(fk.logtext, "Profiles\\*\\Start Menu") && !strstr(fk.logtext, "Ann\\"),
          "log: an older message is cleaned too");
    s9x_log_end();
    /* A line too long to show whole is one line in the log. */
    {
        static char ini[700];
        const char *at;
        strcpy(ini, "[x]\r\nlong=");
        memset(ini + strlen(ini), 'a', 600);
        base(0);
        fake_text(&fk, WIN "\\WIN.INI", ini);
        s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
        s9x_log_snapshot();
        wrapped.file_write(wrapped.ctx, WIN "\\WIN.INI", "[x]\r\n", 5);
        s9x_log_end();
        at = strstr(fk.logtext, "INI: WIN.INI removed: ");
        CHECK(at && !strstr(at + 1, "INI: WIN.INI removed: "), "log: a long line once");
    }
    base(0);
    strcpy(env.kitroot, "D:\\Alice\\KIT");
    s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
    s9x_log_clean("run from D:\\Alice\\KIT\\98-ME", clean, sizeof(clean));
    CHECK(!strcmp(clean, "run from D:\\...\\98-ME"), "log: the package's folder keeps only its drive");
    s9x_log_end();
    /* The programs of a load line written with spaces are not shown. */
    base(0);
    fake_text(&fk, WIN "\\WIN.INI", "[windows]\r\nload = C:\\Private\\MYAPP.EXE\r\n");
    s9x_log_wrap(&sys, &wrapped, WIN, env.kitroot);
    s9x_log_snapshot();
    wrapped.file_write(wrapped.ctx, WIN "\\WIN.INI", "[windows]\r\n", 11);
    s9x_log_end();
    CHECK(strstr(fk.logtext, "INI: WIN.INI removed: load= (programs not shown)") && !strstr(fk.logtext, "MYAPP"),
          "log: a load line with spaces");
    base(0);
    rc = run();
    CHECK(rc == 3 && strstr(fk.logtext, "---- RDC WinHID Setup run ----") &&
              strstr(fk.logtext, "Start: no earlier installation") && strstr(fk.logtext, "Found: PS/2 touch pad or mouse") &&
              strstr(fk.logtext, "Chosen: PS/2 touch pad or mouse (by Setup)") && strstr(fk.logtext, "Plan: ") &&
              strstr(fk.logtext, "Copy: ") && strstr(fk.logtext, "Registry: set HKLM\\") &&
              strstr(fk.logtext, "INI: SYSTEM.INI added: mouse.drv=rdcmou.drv") &&
              strstr(fk.logtext, "Again: ") && strstr(fk.logtext, "End: result 3, restart needed"),
          "log: an install");
    CHECK(!strstr(fk.logtext, "RDCMOU.INF: BIOS\\*PNP0F13\\00"), "log: the plan carries no instance id");
    CHECK(strstr(fk.logtext, "Start: run from D:\\KIT") || strstr(fk.logtext, "Start: run from D:\\..."),
          "log: the folder Setup runs from");
    CHECK(!strstr(fk.logtext, "Shortcut: C:") && strstr(fk.logtext, "Shortcut: RDC WinHID Settings.LNK"),
          "log: a shortcut by its name alone");
    if (argc_log) fputs(fk.logtext, stdout);
    start_again();
    reset_opt();
    fk.logtext[0] = 0;
    fk.loglen = 0;
    opt.uninstall = 1;
    rc = run();
    CHECK(ended(rc) && strstr(fk.logtext, "Delete: ") && strstr(fk.logtext, "Registry: delete") &&
              strstr(fk.logtext, "End: result 3"), "log: a removal");
    if (argc_log) fputs(fk.logtext, stdout);
}

int main(int argc, char **argv)
{
    int ran = 0;
    char dir[600];
    if (argc < 3) {
        fprintf(stderr, "usage: t_s9x <repository root> <platform checkout> [test]\n");
        return 2;
    }
    repo = argv[1];
    argc_log = getenv("S9X_SAMPLE_LOG") != 0;
    platdir = argv[2];
    sprintf(dir, "%s/src/vxd/inf", repo);
    rdcmou = load(dir, "RDCMOU.INF");
    rdcsmbd = load(dir, "RDCSMBD.INF");
    sprintf(dir, "%s/src/wdm", repo);
    rdctoucw = load(dir, "rdctoucw.inf");
    rdctch9x = load(dir, "rdctch9x.inf");
    rdctch9u = untried_inf(rdctch9x);
    sprintf(dir, "%s/src/wdm/pad", repo);
    rdcupad9 = load(dir, "rdcupad9.inf");
    rdcupadw = load(dir, "rdcupadw.inf");
    sprintf(dir, "%s/src/wdm/usbpad", repo);
    rdcutp9x = load(dir, "rdcutp9x.inf");
    rdcutap9 = load(dir, "rdcutap9.inf");
    rdcutpw = load(dir, "rdcutpw.inf");
    sprintf(dir, "%s/src/host/9x/inf", platdir);
    platdev_pin = load(dir, "PLATDEV.INF");
    platdev_win4g = with_win4g(platdev_pin);
    sprintf(dir, "%s/src/vxd/installer/test/s9x", repo);
    platdev_free = load(dir, "platdev-client-free.inf");
    hiddev = load(dir, "hiddev.inf");
    smbvend = load(dir, "smbvend.inf");

    RUN(t_full_round_trip);
    RUN(t_arp_update);
    RUN(t_folder_chosen);
    RUN(t_folder_refused);
    RUN(t_folder_stopped);
    RUN(t_pages_first);
    RUN(t_pages_second);
    RUN(t_pages_old_registry);
    RUN(t_asked_missing);
    RUN(t_pages_new_device);
    RUN(t_pages_changed);
    RUN(t_pages_cut);
    RUN(t_pages_lines);
    RUN(t_smbus_removal_stopped);
    RUN_LAZY(t_smbus_removal_stopped);
    RUN(t_usb_refusal_value);
#ifdef S9X_FAMILY_95
    RUN(t_touchpads_95);
    RUN(t_screens_95);
    RUN(t_screens_95_other_mouse);
    RUN(t_screens_95_off);
    RUN(t_pads_95_needs);
    RUN(t_pads_95_hid);
#ifdef S9X_FAMILY_95
    RUN(t_conn_rows);
#endif
    RUN(t_pads_95_new_device);
    RUN(t_pads_95_game_port);
    RUN(t_pads_95_record);
    RUN(t_pads_95_not_whole);
    RUN(t_pads_95_interrupted);
    RUN_LAZY(t_pads_95_interrupted);
    RUN_UNDEAD(t_pads_95_interrupted);
#endif
    RUN(t_vxd_only_foreign_mouse);
    RUN(t_foreign_mouse_rows);
#ifdef S9X_FAMILY_95
    RUN(t_inf_folder_first_95);
    RUN_LAZY(t_inf_folder_first_95);
    RUN(t_inf_numbered_95);
    RUN(t_inf_numbered_class_95);
#endif
    RUN(t_pad_ids);
    RUN_LAZY(t_pad_ids);
    RUN_UNDEAD(t_pad_ids);
    RUN(t_retry_after_part_failure);
    RUN(t_upgrade_keeps_first_originals);
    RUN(t_pinned_bus);
    RUN(t_whose_file_bus);
    RUN(t_newer_pointing_file);
    RUN(t_install_restart_asked);
    RUN(t_platform_setup_record);
    RUN(t_kit_checks);
    RUN(t_wrong_folder_and_lock);
    RUN(t_in_use_deferred);
    RUN(t_verify_mismatches);
    RUN(t_have_disk);
    RUN(t_old_platform_refused);
    RUN(t_list_writes_nothing);
    RUN(t_first_console);
    RUN(t_console_wired);
#ifdef S9X_FAMILY_95
    RUN(t_touch_row_serial_95);
    RUN(t_touch_row_value_95);
    RUN(t_touch_row_i2c_95);
    RUN(t_touch_row_usb_95);
    RUN(t_touch_row_lost_95);
#endif
    RUN(t_late_pads);
    RUN(t_late_failed_start);
    RUN(t_verify_runonce);
    RUN(t_back_at_restart);
    RUN(t_verify_back_and_failed);
    RUN(t_verify_failed_and_owed);
    RUN(t_verify_helper_pending);
    RUN(t_inf_copies);
    RUN(t_shared_class_and_descendants);
    RUN(t_settings_kept);
    RUN(t_changed_file_kept);
    RUN(t_ini_edits);
    RUN(t_job_contract);
    RUN(t_removal_rollback);
    RUN(t_rdchps_screening);
    RUN(t_smbus_bound_original);
    RUN(t_smbus_inf_only_original);
    RUN(t_input_takes_over_at_restart);
    RUN(t_partial_removal_asks_restart);
    RUN(t_partial_ps2_removal_asks_restart);
    RUN(t_stuck_undo_keeps_the_restart);
    RUN(t_guard_rollback_keeps_the_restart);
    RUN(t_pending_job_log);
#ifndef S9X_FAMILY_95
    RUN(t_nocm_owes_a_restart);
#endif
    RUN(t_failed_removal_asks_no_restart);
    RUN(t_status_program);
    RUN(t_app_start_menu);
    RUN(t_applet);
    RUN(t_applet_interrupted);
    RUN_LAZY(t_applet_interrupted);
    RUN_UNDEAD(t_applet_interrupted);
    RUN(t_restart_need);
    RUN(t_restart_need_devices);
    RUN(t_restart_need_items);
    RUN(t_restart_need_late);
    RUN(t_check_once_a_start);
    RUN(t_restart_need_earlier);
    RUN(t_restart_need_unfinished);
    RUN(t_restart_need_overflow);
    RUN(t_i2c_row);
    RUN(t_i2c_row_waiting_away);
    RUN(t_kinds_waiting_for);
#ifdef S9X_FAMILY_98ME
    RUN(t_kinds_waiting_mice_away);
    RUN(t_kinds_waiting_declined);
#endif
    RUN(t_serial_switch);
    RUN(t_app_touch_gone_serial);
    RUN(t_app_touch_i2c_kept);
    RUN(t_serial_hand);
    RUN(t_serial_ports);
    RUN(t_serial_window);
    RUN(t_serial_interrupted);
    RUN_LAZY(t_serial_interrupted);
    RUN(t_no_pointer);
    RUN(t_handed_back);
    RUN(t_no_pointer_and_owed);
    RUN(t_record_publication);
    RUN(t_undo_entry_alloc);
    RUN(t_job_short_paths);
    RUN(t_staging_unique);
    RUN(t_deferred_upgrade_removed);
    RUN_LAZY(t_deferred_upgrade_removed);
    RUN_UNDEAD(t_deferred_upgrade_removed);
    RUN(t_helper_outstanding);
    RUN(t_install_interrupted);
    RUN_LAZY(t_install_interrupted);
    RUN_UNDEAD(t_install_interrupted);
#ifdef S9X_FAMILY_95
    RUN(t_components_95);
    RUN(t_usb_changed_binding_and_retry);
    RUN(t_usb_touch_rdcuhdu_95);
    RUN(t_app_usb_touch_95);
#else
    RUN(t_usb_98me);
    RUN(t_mouse_line);
    RUN(t_mouse_line_cut);
    RUN(t_untried_98me);
    RUN(t_untried_left_clear);
    RUN(t_apple_98me);
    RUN(t_untried_pen_98me);
    RUN_LAZY(t_untried_98me);
    RUN_LAZY(t_apple_98me);
    RUN(t_components_98);
    RUN(t_pads_round_trip);
    RUN(t_touchpads);
    RUN(t_screens_me);
    RUN(t_screens);
    RUN(t_pads_hid_missing);
#endif
    RUN(t_own_usb_foreign);
    RUN(t_page_labels);
    RUN(t_own_failed_job_side_effects);
    RUN(t_own_post_consent);
    RUN(t_own_class_in_use_live);
    RUN(t_own_smbus_helper_absent);
    RUN(t_own_inf_other_preexisting);
    RUN(t_own_i2c_deselect);
    RUN(t_own_manifest_paths);
    RUN(t_own_vxdonly_retry);
    RUN(t_own_handback_identity);
    RUN(t_own_placement);
    RUN(t_own_failed_restore_row);
    RUN(t_own_verify_pending);
    RUN(t_rec_applied_keys);
    RUN(t_helper_pending_stops);
    RUN(t_verify_clears_live_sha);
    RUN(t_broken_file);
    RUN(t_file_since_a_stop);
    RUN(t_first_original_removal_interrupted);
    RUN(t_sets_interrupted);
    RUN(t_legacy_rewrite);
    RUN_UNDEAD(t_legacy_rewrite);
    RUN(t_planner_vxd_only_no_app);
    RUN(t_verify_record_write_fails);
    RUN(t_device_job_interrupted);
    RUN_LAZY(t_device_job_interrupted);
    RUN_UNDEAD(t_device_job_interrupted);
    RUN(t_wininit_interrupted);
    RUN_UNDEAD(t_wininit_interrupted);
    RUN(t_wininit_whole_copy);
    RUN_UNDEAD(t_wininit_whole_copy);
    RUN(t_wininit_never_missing);
    RUN_UNDEAD(t_wininit_never_missing);
    RUN(t_reinstall_before_restart);
    RUN(t_torn_before_restart);
    RUN(t_other_inf_meanwhile);
    RUN(t_manual_other_vendor);
    RUN(t_handback_device_gone);
    RUN(t_rollback_stuck);
    RUN(t_wininit_gone);
    RUN(t_empty_files);
    RUN(t_registry_restored);
    RUN(t_rollback_interrupted);
    RUN(t_long_queue_refused);
    RUN(t_class_key_given);
    RUN(t_binding_changed_late);
    RUN(t_binding_changed_at_job);
    RUN(t_class_key_taken_over);
    RUN(t_claim_replaced);
    RUN(t_handback_install_fails);
    RUN(t_handback_prior_gone);
    RUN(t_queued_move_away);
    RUN(t_save_folder);
    RUN(t_handback_not_recorded);
    RUN(t_usb_without_client);
    RUN(t_usb_without_settings_program);
    RUN(t_removal_interrupted);
    RUN_LAZY(t_removal_interrupted);
    RUN_UNDEAD(t_removal_interrupted);
    RUN(t_cut_when_done);
    RUN(t_flush_fails);
    RUN(t_disk_cache);
    RUN(t_originals_lost);
    RUN(t_originals_lost_name);
    RUN(t_folder_goes);
    RUN(t_empty_stages);
    RUN(t_smbus_absent_at_removal);
    RUN(t_smbus_again);
    RUN(t_smbus_bind_cut);
    RUN(t_smbus_bind_cut_twice);
    RUN(t_prior_inf_unreadable);
    RUN(t_smbus_shared_at_removal);
    RUN(t_verify_unresolved);
    RUN(t_deselection_held);
    RUN(t_unresolved_past_vxdonly);
    RUN(t_bus_after_client);
    RUN(t_removal_other_version);
    RUN(t_verify_unqueued_stage);
    RUN(t_upgrade_interrupted);
    RUN_LAZY(t_upgrade_interrupted);
    RUN_UNDEAD(t_upgrade_interrupted);
    RUN(t_kinds_first_run);
    RUN(t_kinds_changes);
    RUN(t_kinds_notp);
    RUN(t_kinds_touch_enable);
    RUN(t_kinds_locked);
#ifdef S9X_FAMILY_95
    RUN(t_kinds_waiting);
    RUN(t_kinds_waiting_away);
    RUN(t_kinds_cut_unticked);
    RUN(t_kinds_serial);
#endif
    RUN(t_kinds_serial_later);
    RUN(t_kinds_cut_last_touch);
    RUN(t_kinds_cut_choice);
    RUN_LAZY(t_kinds_cut_choice);
    RUN_UNDEAD(t_kinds_cut_choice);
    RUN(t_kinds_cut_ticked_again);
    RUN(t_choice_outlives);
    RUN(t_choice_outlives_blind);
    RUN(t_first_run_stopped);
#ifdef S9X_FAMILY_98ME
    RUN(t_kinds_waiting_row);
    RUN(t_kinds_waiting_mouse);
#endif
    RUN(t_kinds_only_pointer);
    RUN_LAZY(t_kinds_only_pointer);
    RUN(t_kinds_i2c_asked);
    RUN(t_kinds_dialog);
    RUN(t_conn_start);
    RUN(t_again);
    RUN(t_smbus_handback_checks);
    RUN(t_originals_lost_changed);
    RUN(t_consent_noise);
    RUN(t_log);
    RUN(t_inf_name_shown);
    RUN(t_removal_names);
#ifndef S9X_FAMILY_95
    RUN(t_unmouse_orders);
#endif
    RUN(t_result_page);
    RUN(t_kinds_all_off);
    RUN(t_kinds_purge);
    RUN(t_kinds_old_platform);
    RUN(t_kinds_smbus);
    RUN(t_kinds_record);
    RUN(t_kinds_interrupted);
    RUN_LAZY(t_kinds_interrupted);
    RUN_UNDEAD(t_kinds_interrupted);
    fake_free(&fk);
    if (argc > 3 && !strcmp(argv[3], "--list")) return 0;
    printf("t_s9x (" S9X_FOLDER "): %u passed, %u failed\n", passed, failed);
    if (!ran) fprintf(stderr, "no such test\n");
    return failed || !ran ? 1 : 0;
}
