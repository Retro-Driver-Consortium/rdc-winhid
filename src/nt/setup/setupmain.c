/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "realsys.h"
#include "infsetup.h"
#include "setupargs.h"
#include "setupreal.h"
#include "setupui.h"
#include "setuplog.h"
#include "setupx64.h"
#include "../../include/rdchver.h"
#ifndef SETUP_INF_ENGINE
#include "calkeep.h"
#endif

#ifndef FAMILY
#error Define FAMILY as SETUP_NT34, SETUP_NT_X86, or SETUP_NT_X64
#endif

#ifndef SETUP_CONSOLE
#define SETUP_CONSOLE 0
#endif

/* Set for RDCH64.EXE, the native worker of the nt-x64 entry. The worker is
 * this same entry with its arguments and its result carried by the session
 * in setupx64.h, so it shows the plan, every question, the result and all
 * console text exactly as the other families do. */
#ifndef SETUP_NATIVE_WORKER
#define SETUP_NATIVE_WORKER 0
#endif

#define TEXT_CAPACITY (512UL * 1024)
#define LOG_NAME "RDCHINST.LOG"
#define LOG_NUMBERED "RDCH0000.LOG"
#define LOG_TITLE "RDC WinHID Setup\r\n"
#define SETUP_ENTRY_VERSION 1
#define LOG_REPARSE_ATTRIBUTE 0x400UL
#define LOG_DEVICE_ATTRIBUTE 0x40UL
#define LOG_PARENT_MUTATE (GENERIC_ALL | GENERIC_WRITE | DELETE | WRITE_DAC | \
                           WRITE_OWNER | FILE_DELETE_CHILD | FILE_WRITE_ATTRIBUTES | \
                           FILE_WRITE_EA)

struct output {
    char *text;
    DWORD length;
    HANDLE in, out, log;
    int console, overflow, log_failed, log_fallback, facts_read, log_root_open;
    int planned;
    struct setup_event plan;
    unsigned backup_status;
};

static struct real_system system_adapter;
static struct setup_ports ports;
static struct setup_apply_port apply_port;
static struct setup_system facts;
static struct setup_args args;
static struct output display;
/* Why the 32-bit entry has no result of the 64-bit program's. */
static const char *worker_notice;
/* Why the folder cannot be used (portdir.c). */
static char folder_notice[SETUP_FOLDER + 160];
static const char *host_left = ""; /* What the end of a removal could not undo. */
static int purge_taken;                /* /purge, while the check box holds it back */
static const struct setup_provider_entry *provider_entry;
static OSVERSIONINFOW diagnostic_version;
static DWORD run_began;
static int run_logged;                  /* what was found is in the log */
static const char newer_notice[] =
    "RDC WinHID is not tested much on this version of Windows. "
    "If a device stops working, remove RDC WinHID.\r\n";

static int valid_handle(HANDLE handle)
{
    return handle && handle != INVALID_HANDLE_VALUE;
}

static void console_open(void)
{
    display.out = GetStdHandle(STD_OUTPUT_HANDLE);
    display.in = GetStdHandle(STD_INPUT_HANDLE);
}

static int version_at_least(const struct real_system *s, unsigned major, unsigned minor)
{
    return s->os_major > major || (s->os_major == major && s->os_minor >= minor);
}

static int matches(const struct real_system *s, enum setup_family family)
{
    if (s->family != family)
        return 0;
    switch (family) {
    case SETUP_NT34:
        return s->arch == ARCH_X86 && s->os >= OS_NT31 && s->os <= OS_NT40;
    case SETUP_NT_X86:
        return s->arch == ARCH_X86 && version_at_least(s, 5, 0);
    case SETUP_NT_X64:
        return s->arch == ARCH_AMD64 && version_at_least(s, 5, 2);
    }
    return 0;
}

static void clear_text(void)
{
    display.length = 0;
    display.overflow = 0;
    display.text[0] = 0;
}

static void append(const char *s)
{
    while (*s && display.length < TEXT_CAPACITY - 1)
        display.text[display.length++] = *s++;
    display.text[display.length] = 0;
    if (*s)
        display.overflow = 1;
}

static void number(unsigned n)
{
    char digits[11];
    unsigned i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10U);
        n /= 10U;
    } while (n);
    append(digits + i);
}

static void field(const char *label, unsigned value)
{
    append(label);
    number(value);
}

static int write_bytes(HANDLE handle, const char *text, DWORD total)
{
    DWORD written, length, offset = 0;

    if (!valid_handle(handle) || display.overflow)
        return 0;
    while (offset < total) {
        length = total - offset;
        if (length > 4096)
            length = 4096;
        if (!WriteFile(handle, text + offset, length, &written, NULL) ||
            !written || written > length)
            return 0;
        offset += written;
    }
    return 1;
}

static int write_text(HANDLE handle)
{
    return write_bytes(handle, display.text, display.length);
}

static int read_console(char *buffer, DWORD capacity, DWORD *read, DWORD required_mode)
{
    DWORD mode, quiet;
    BOOL ok;

    if (!valid_handle(display.in) || !GetConsoleMode(display.in, &mode) ||
        (mode & required_mode) != required_mode)
        return 0;
    /* The console must not copy the user's input to the screen. */
    quiet = mode & ~ENABLE_ECHO_INPUT;
    if (quiet != mode && !SetConsoleMode(display.in, quiet))
        return 0;
    ok = ReadFile(display.in, buffer, capacity, read, NULL);
    if (quiet != mode && !SetConsoleMode(display.in, mode))
        return 0;
    return ok != FALSE;
}

static enum setup_display show_choice(int question, struct setup_choice *choice)
{
    char answer[8];
    DWORD read;

    if (display.overflow)
        return DISPLAY_ERROR;
    if (!display.console)
        return setup_ui(display.text, question, choice);
    if (question)
        append("Enter Y to accept.\r\n");
    if (!write_text(display.out))
        return DISPLAY_ERROR;
    if (!question)
        return DISPLAY_OK;
    if (!read_console(answer, sizeof(answer), &read, ENABLE_LINE_INPUT))
        return DISPLAY_ERROR;
    return read == 3 && (answer[0] == 'Y' || answer[0] == 'y') &&
           answer[1] == '\r' && answer[2] == '\n' ? DISPLAY_OK : DISPLAY_CANCEL;
}

static enum setup_display show(int question)
{
    return show_choice(question, NULL);
}

static void render_old_platform_input(void)
{
    append("Remove the older platform input drivers first.\r\n");
}

#define AGENT_RUNNING_TEXT "The RDCHMON status program is still running. Close it in every session, then run Setup again.\r\n"

/* Draft */
static void render_ps2_refusal(void)
{
    static const char *const text[] = {
        "",
        "PS/2 driver not installed: the list of keyboard and pointer ports could not be read.",
        "PS/2 driver not installed: Windows' own driver i8042prt does not serve the keyboard of this computer.",
        "PS/2 driver not installed: the settings of the keyboard and mouse class drivers could not be read.",
        "PS/2 driver not installed: Services\\RDCPS2\\Parameters or the settings kept from an earlier installation switch the driver, its keyboard or its mouse off (Ps2, DisableKeyboard, DisableMouse). Remove those values, then run Setup again.",
        "PS/2 driver not installed: a file of Windows' own keyboard and mouse drivers is missing, so Setup could not give the ports back later."
    };
    if (facts.ps2_refusal > PS2_ADMITTED && facts.ps2_refusal <= PS2_STOCK_FILES) {
        append(text[facts.ps2_refusal]);
        append("\r\n");
    }
}

static const char *reason_text(enum setup_reason, unsigned);

/* Draft. The devices this computer lacks, and one found since the install. */
static void render_devices(unsigned selected)
{
    /* The plan window asks with its check box instead. */
    if ((facts.device_missing & ~selected & CMP_HIDI) && facts.platform_setup && !facts.i2c_bus_ready) {
        /* The bus driver there is the platform's. */
        append(reason_text(REASON_PLATFORM_BUS, CMP_HIDI));
        append("\r\n");
    } else if ((facts.device_missing & ~selected & CMP_HIDI) &&
               (display.console || !facts.i2c_bus_offer))
        append(facts.i2c_bus_offer ?
               "I2C touch pad or touch screen: Setup cannot look for one on this Windows. To install the I2C drivers, run SETUP /I2C.\r\n" :
               "I2C touch pad or touch screen: not found. This computer has no I2C bus driver.\r\n");
    if ((selected & CMP_HOSTED) && !(facts.hosted_found & CMP_HOSTED) &&
        setup_hosted_reason(&facts) == REASON_NONE)
        append("No USB touch screen found. Plug it in, then run Setup again. If it is plugged in, update rdc-usb-windows.\r\n");
    if (facts.device_missing & ~selected & CMP_SMB)
        append(facts.smbus_asked ? "SMBus touch pad: not found.\r\n" :
               "SMBus touch pad: Setup looks for it once the PS/2 driver runs.\r\n");
    if (facts.device_found & ~selected & CMP_SMB)
        append("This touch pad can also use the SMBus. Run Setup again to install that driver.\r\n");
}

static void render_blocked(const struct setup_blocked_event *b)
{
    field("Blocked ", b->id);
    field(", component ", b->component);
    field(", kind ", b->kind);
    field(", reason ", b->reason);
    field(", pending ", (unsigned)b->pending);
    append("\r\n");
    if (b->reason == REASON_OLD_PLATFORM_INPUT)
        render_old_platform_input();
}

static int newer_system(void)
{
    return version_at_least(&system_adapter, 6, 2);
}

static void read_diagnostic_version(void)
{
    typedef LONG (WINAPI *version_query)(OSVERSIONINFOW *);
    OSVERSIONINFOW version;
    version_query query;

    diagnostic_version.dwMajorVersion = system_adapter.os_major;
    diagnostic_version.dwMinorVersion = system_adapter.os_minor;
    diagnostic_version.dwBuildNumber = system_adapter.os_build;
    if (!newer_system())
        return;
    real_zero(&version, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
    query = (version_query)real_resolve("ntdll.dll", "RtlGetVersion", OS_OTHER);
    if (query && query(&version) == 0)
        diagnostic_version = version;
}

static void render_version(void)
{
    field("Windows NT ", diagnostic_version.dwMajorVersion);
    field(".", diagnostic_version.dwMinorVersion);
    field(", build ", diagnostic_version.dwBuildNumber);
}

static void render_plan_notice(void)
{
    if (newer_system()) {
        append(newer_notice);
        render_version();
        append("\r\n");
    }
}

/* What the user can do about a part that is left out. */
static void render_plan_advice(const struct setup_plan *p, const struct setup_event *e)
{
    unsigned i;

    if (display.facts_read && (e->blocked & CMP_PS2))
        render_ps2_refusal();
    if (display.facts_read && p->request.operation == SETUP_INSTALL)
        render_devices(p->request.selected);
    if (display.facts_read && facts.host_fix && (e->selected & SETUP_HOSTED_COMPONENTS)) {
        /* Draft */
        append("Setup will also prepare rdc-winwdm for these USB drivers:\r\n");
        if (facts.host_fix & HOST_REGISTER)
            append("    HOSTCTL host register (sets up its driver host)\r\n");
        if (facts.host_fix & HOST_EARLY)
            append("    HOSTCTL early on (starts the driver host before Windows' keyboard and mouse drivers)\r\n");
    }
    if (display.facts_read && facts.host_note && p->request.operation == SETUP_UNINSTALL)
        append("Setup will also undo what it changed in rdc-winwdm, unless other drivers use it.\r\n");
    /* Draft */
    switch (display.facts_read ? setup_host_order_notice(&facts, p) : HOST_NOTICE_NONE) {
    case HOST_NOTICE_KIT:
        append("USB touch screens, touch pads and game pads need rdc-winwdm. Install "
               "it, restart Windows, then run Setup again.\r\n");
        break;
    case HOST_NOTICE_REGISTER:
        append("rdc-winwdm is installed, but its driver host is not set up, and Setup cannot do that "
               "with this version. Open the folder nt3-4\\host of the rdc-winwdm package, run "
               "HOSTCTL host register there, then run Setup again.\r\n");
        break;
    case HOST_NOTICE_USB:
        append("USB touch screens, touch pads and game pads need the USB drivers of rdc-usb-windows. "
               "Install them, restart Windows, then run Setup again.\r\n");
        break;
    default:
        break;
    }
    /* The installed status program keeps its image in use. Anything held for
     * its own reason does not wait for the program. */
    if (display.facts_read && facts.agent_held)
        for (i = 0; i < p->blocked_count; ++i)
            if (p->blocked_targets[i].object.kind == OBJ_FILE &&
                !lstrcmpiA(p->blocked_targets[i].object.name, "RDCHID\\RDCHMON.EXE")) {
                append(AGENT_RUNNING_TEXT);
                break;
            }
}

static void render_plan(const struct setup_plan *p)
{
    struct setup_event e;
    struct setup_step_event step;
    struct setup_blocked_event blocked;
    unsigned i;

    clear_text();
    setup_event(p, &e);
    display.plan = e;
    display.planned = 1;
    /* The window says no file name; the log names the first one. */
    if (facts.missing_file[0] && e.reason == REASON_SOURCE) {
        append("Missing or changed file: ");
        append(facts.missing_file);
        append("\r\n");
    }
    field("Plan: result ", setup_exit_code(e.result));
    field(", reason ", e.reason);
    field(", selected mask ", e.selected);
    field(", blocked mask ", e.blocked);
    field(", steps ", e.steps);
    append("\r\n");
    if (display.facts_read) {
        field("Owners stock PS/2 ", (unsigned)facts.stock_ports);
        field(", platform PS/2 ", (unsigned)facts.platform_ports);
        field(", competing mask ", facts.competing);
        append("\r\n");
    }
    if (e.restart)
        append("Restart needed.\r\n");
    if (e.physical_access)
        append("Protect the system drive from physical access.\r\n");

    for (i = 0; setup_step_event(p, i, &step); ++i) {
        field("Step ", step.id);
        field(", component ", step.component);
        field(", action ", step.action);
        field(", subject ", step.subject);
        field(", owner ", (unsigned)step.ownership);
        field(", retire ", (unsigned)step.retirement);
        append("\r\n");
        field("Verify ", step.verify);
        field(", I2C ", step.i2c_verify);
        field(", SMBus ", step.smb_verify);
        field(", timed ", (unsigned)step.i2c_timed);
        field(", handback mask ", step.handback);
        append("\r\n");
        field("Undo action ", step.inverse_action);
        field(", after ", step.inverse_after);
        field(", verify ", step.inverse_verify);
        field(", I2C ", step.inverse_i2c_verify);
        field(", SMBus ", step.inverse_smb_verify);
        append("\r\n");
    }
    for (i = 0; setup_blocked_event(p, i, &blocked); ++i)
        render_blocked(&blocked);
    render_plan_advice(p, &e);
}

/* The product's drivers, as the plan names them. */
static void component_name(unsigned bit)
{
    append(bit == CMP_PS2 ? "Driver for PS/2 keyboards, mice and touch pads" :
           bit == CMP_SMB ? "Driver for SMBus touch pads" :
           bit == CMP_HIDI ? "Driver for I2C touch pads and touch screens" :
           bit == CMP_SERIAL ? "Driver for serial touch screens" :
           bit == CMP_HOSTED ? "Driver for USB touch screens" :
           bit == CMP_PAD ? "Driver for USB game pads" :
           bit == CMP_TOUCHPAD ? "Driver for USB touch pads" :
                               "Settings and status programs");
}

/* The I2C controller driver has a row of its own beside CMP_HIDI. */
#define LIST_BUS 256U
#define LIST_LAST CMP_TOUCHPAD

static void component_list(const char *heading, unsigned components)
{
    unsigned bit;

    if (!components)
        return;
    append(heading);
    append("\r\n");
    for (bit = CMP_PS2; bit <= LIST_LAST; bit <<= 1) {
        if (components & bit) {
            append("    ");
            component_name(bit);
            append("\r\n");
        }
        if (bit == CMP_HIDI && (components & LIST_BUS))
            append("    Driver for the I2C controller\r\n");
    }
}

/* The switch that only RDCHCMD.EXE takes, where SETUP.EXE got it. */
static const char *console_switch;
static struct setup_args console_args;

static const char *console_only(const char *line)
{
    static const char *const names[] = { "/unattended", "/yes", "/nopause", "/log" };
    char word[16];
    unsigned i, n;

    while (*line) {
        while (*line == ' ' || *line == '\t')
            ++line;
        for (n = 0; *line && *line != ' ' && *line != '\t'; ++line)
            if (n < sizeof(word))
                word[n++] = *line;
        if (n && n < sizeof(word)) {
            word[n] = 0;
            for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
                if (!lstrcmpiA(word, names[i]))
                    return names[i];
        }
    }
    return NULL;
}

static const char *request_text(void)
{
    static char text[128];

    if (!console_switch)
        return "These options do not fit this computer or the present installation.";
    /* Draft */
    wsprintfA(text, "SETUP.EXE does not take %s. To install or remove without questions, run RDCHCMD.EXE.",
              console_switch);
    return text;
}

/* NULL when nothing useful can be said beyond the reason number. */
static const char *reason_text(enum setup_reason reason, unsigned component)
{
    switch (reason) {
    case REASON_REQUEST: return request_text();
    case REASON_FAMILY: return "This Setup is not for this version of Windows.";
    case REASON_ACCESS: return "Windows refused access. Log on as an administrator, then run Setup again.";
    case REASON_SOURCE: return "The Setup files are not complete. Copy them again.";
    case REASON_PENDING: return "Earlier work is not finished. Restart Windows, then run Setup again.";
    case REASON_LOADED:
        return args.request.operation == SETUP_UNINSTALL || component == CMP_COMMON ?
               "A file is in use. Close the RDC WinHID programs or restart Windows, then run Setup again." :
               "Windows still uses the present driver. Restart Windows, then run Setup again. If this comes back, remove RDC WinHID first.";
    case REASON_OWNER:
    case REASON_PLATFORM_PORT:
    case REASON_STAND_DOWN: return "Another driver or program owns this device or setting.";
    case REASON_PLATFORM_BUS: return "The I2C controller driver on this computer cannot be used.";
    case REASON_CLASS: return "Another keyboard or mouse driver is in the way.";
    case REASON_SERIAL: return "No touch screen can be used on this serial port.";
    case REASON_HOST_TOOL: return "rdc-winwdm's HOSTCTL did not finish its work. No driver was installed. See the Setup log.";
    case REASON_NO_TOUCHPAD: return "No USB touch pad found. Plug it in, then run Setup again. If it is plugged in, update rdc-usb-windows.";
    case REASON_HOSTED: return "The USB host driver on this computer cannot be used for this.";
    case REASON_UNQUALIFIED:
    case REASON_EVIDENCE: return "Setup left a file or setting as it is, because it does not know it or may not replace it.";
    case REASON_STALE: return "Something changed while Setup was running. Run Setup again.";
    case REASON_CONSENT:
        return args.request.mode == SETUP_INTERACTIVE ? "You did not agree to a change that is needed." :
               "This change needs your agreement. Run Setup without /yes and /unattended.";
    default: return NULL;
    }
}

/* The internal numbers go to the log. The preview writes none, so the console
 * keeps them there; so do the Setups of other products built from this core. */
static int internal_shown(void)
{
    return provider_entry || (display.console && args.request.mode == SETUP_PREVIEW);
}

/* Replaces render_plan's text once that is in the log. */
static void render_plain_plan(const struct setup_plan *p, int undo)
{
    const unsigned all = CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL | SETUP_HOSTED_COMPONENTS |
                         CMP_COMMON;
    struct setup_event e;
    struct setup_blocked_event b, seen;
    unsigned recorded, changed = 0, kept, i, j;
    const char *text;

    if (internal_shown())
        return;
    clear_text();
    if (undo)
        return;
    setup_event(p, &e);
    recorded = display.facts_read ? facts.recorded_components & all : 0;
    /* A step that only notes a further owner changes no driver. */
    for (i = 0; i < p->count; ++i) {
        const struct setup_step *s = &p->steps[i];
        if (s->action == STEP_INVENTORY)
            continue;
        changed |= s->component & all;
        if ((s->object.kind == OBJ_SERVICE && !lstrcmpiA(s->object.name, SETUP_BUS_NAME)) ||
            (s->object.kind == OBJ_FILE && !lstrcmpiA(s->object.name, SETUP_BUS_IMAGE)))
            changed |= LIST_BUS;
    }
    /* A driver whose file waits for the restart is requested but not yet
     * selected. The programs go with the last driver. */
    kept = (e.selected | p->request.selected) & all & ~CMP_COMMON;
    kept |= (kept ? CMP_COMMON : 0) | (kept & CMP_HIDI ? LIST_BUS : 0);
    if (p->request.operation == SETUP_UNINSTALL) {
        component_list("RDC WinHID Setup will remove:", changed);
        if (changed && p->request.purge)
            append("    Saved settings and calibration\r\n");
        if (!p->count && !e.blocked && e.reason == REASON_NONE)
            append("RDC WinHID is not installed.\r\n");
    } else if (!p->count) {
        if (!e.blocked && e.reason == REASON_NONE)
            append("RDC WinHID is already installed. Nothing needs to be changed.\r\n");
    } else {
        component_list(recorded ? "RDC WinHID Setup will install or update:" :
                                  "RDC WinHID Setup will install:",
                       changed & kept);
        component_list("RDC WinHID Setup will remove:",
                       (recorded | LIST_BUS | CMP_COMMON) & changed & ~kept);
        if (!provider_entry)
            append(real_folder_line(&system_adapter));
    }
    if (e.restart)
        append("Windows must be restarted afterwards.\r\n");
    for (i = 0; setup_blocked_event(p, i, &b); ++i) {
        for (j = 0; j < i; ++j)
            if (setup_blocked_event(p, j, &seen) && seen.component == b.component &&
                seen.reason == b.reason)
                break;
        if (j < i)
            continue;
        append("Not possible now: ");
        for (j = CMP_PS2; j < LIST_LAST && !(b.component & j); j <<= 1)
            ;
        component_name(j);
        append(". ");
        text = reason_text(b.reason, b.component);
        if (text)
            append(text);
        append("\r\n");
        /* The files that are in use, by name. */
        for (j = i; b.reason == REASON_LOADED && setup_blocked_event(p, j, &seen); ++j)
            if (seen.component == b.component && seen.reason == b.reason && seen.kind == OBJ_FILE) {
                append("    ");
                append(p->blocked_targets[j].object.name);
                append("\r\n");
            }
        if (b.reason == REASON_OLD_PLATFORM_INPUT)
            render_old_platform_input();
    }
    if (!e.blocked && e.reason != REASON_NONE && e.reason != REASON_PENDING) {
        append("Setup cannot make this change. ");
        text = reason_text(e.reason, 0);
        if (text)
            append(text);
        append("\r\n");
    }
    render_plan_advice(p, &e);
}

/* Draft. The run after the restart goes on with the undo by itself. */
#define UNDOING_TEXT "Setup could not complete the change and is undoing it. Restart Windows, then run Setup again to finish.\r\n"
#define UNDONE_TEXT "Setup could not complete the change and has undone it. The drivers used before are back. Run Setup again to retry.\r\n"

/* Draft. */
#define KEPT_TEXT "Setup could not put back an earlier driver file. The newer file stays, so Setup removes that driver and Windows uses its own. Run Setup again to install it.\r\n"

static void render_agent(int held)
{
    if (held == 1)
        append(AGENT_RUNNING_TEXT);
    else if (held == 2)
        append("RDCHMON did not confirm that it released its keys. Restart Windows, then run Setup again.\r\n");
}

/* What the user can do about the outcome. */
/* A removal that no logon run finishes: it waits for the next run of Setup. */
static int rerun_finishes;

static void render_result_advice(enum setup_reason reason, const struct setup_result *applied)
{
    if (applied->prompt_interrupted)
        append("Windows installation was cancelled. Use the installed recovery command.\r\n");
    if (applied->undone)
        append(applied->kept_components ? KEPT_TEXT : UNDONE_TEXT);
    else if (reason == REASON_RECOVERY && applied->restart)
        append(UNDOING_TEXT);
    else if (reason == REASON_RECORD || reason == REASON_RECOVERY)
        append("Preserve the Setup record. Follow the uninstall guide's manual recovery steps with the recovery media and saved hive data.\r\n");
    if (reason == REASON_CONCURRENT)
        append("Close the other Setup or Settings session and retry.\r\n");
    render_agent(applied->agent_held);
    if (applied->retained && applied->retained->kind == OBJ_KEY) {
        append("Retained object: ");
        append(applied->retained->name);
        /* Draft */
        append("\r\nAnother program stored values or subkeys there. Remove them, then run Setup again.\r\n");
    }
    if (system_adapter.serial_refused[0]) {
        /* Draft */
        append("The touch screen's serial port could not be opened or read: ");
        append(system_adapter.serial_refused);
        append(". Another driver or program may be using it.\r\n");
    }
}

static void render_shell_target(const char *label, const struct setup_target_result *target)
{
    if (!target->shell_item || target->status == PORT_OK || target->status == PORT_NO_CHANGE)
        return;
    /* A finished change can have let go of the name. */
    if (!target->shell_item->name[0])
        return;
    append(label);
    append(target->shell_item->name);
    append("\\");
    append(target->shell_item->value);
    append("\r\n");
}

static void render_result(enum setup_exit code, enum setup_reason reason,
                          const struct setup_result *applied)
{
    unsigned i;
    const struct setup_target_result *target;

    clear_text();
    field("Result ", setup_exit_code(code));
    field(", reason ", reason);
    if (applied) {
        field(", verified ", applied->verified);
        field(", unresolved ", applied->unresolved);
    }
    append("\r\n");
    if (worker_notice)
        append(worker_notice);
    if (reason == REASON_OLD_PLATFORM_INPUT)
        render_old_platform_input();
    if (reason == REASON_CALIBRATION_CAPACITY)
        append("Too many calibration steps are pending. Complete a pending step before installing another producer.\r\n");
    if (!applied)
        return;
    if (system_adapter.shell_work_kind) {
        /* Draft */
        field("Shell work ", system_adapter.shell_work_kind);
        field(", status ", system_adapter.shell_result);
        append("\r\n");
        for (i = 0; i < SETUP_SHELL_ITEMS; ++i)
            if (system_adapter.shell_seen & (1U << i)) {
                /* Draft */
                field("Shell item ", i);
                field(", status ", system_adapter.shell_status[i]);
                append("\r\n");
            }
    }
    field("Backup status ", display.backup_status);
    append("\r\n");
#ifdef SETUP_SAVE_RETRY
    if (system_adapter.record_call) {
        field("Record save refused, call ", system_adapter.record_call);
        field(", error ", system_adapter.record_error);
        field(", tries ", system_adapter.record_tries);
        append("\r\n");
    }
#endif
    render_result_advice(reason, applied);
    if (code == EXIT_PENDING)
        append("Work pending, including another owner's pending work, an offline action, verification or an accepted deferral.\r\n");
    if (applied->restart)
        append("Restart needed.\r\n");
    else if (!provider_entry && !args.shellitems && code == EXIT_PENDING &&
             reason == REASON_PENDING && !applied->other_owner[0] && !applied->agent_held)
        append("Rerun the same operation interactively to complete any pending input check.\r\n");

    for (i = 0; i < applied->target_count; ++i) {
        target = &applied->targets[i];
        field("Step ", target->step_id);
        field(", blocked ", target->blocked_id);
        field(", member ", target->member_id);
        field(", component ", target->component);
        field(", status ", target->status);
        field(", reason ", target->reason);
        append("\r\n");
        /* A resumed or later summary cannot name the item from the step alone. */
        render_shell_target("Shell item: ", target);
    }
}

/* Replaces render_result's text once that is in the log. */
/* The report already says why Setup stopped: the package's files were not
 * used, or no device was found. */
static int source_explained, keep_test_mode;

static void render_plain_result(enum setup_exit code, enum setup_reason reason,
                                const struct setup_result *applied)
{
    const char *text;
    unsigned i;

    if (internal_shown())
        return;
    clear_text();
    if (code == EXIT_DONE)
        append("RDC WinHID Setup has finished.\r\n");
    else if (code == EXIT_RESTART)
        append("RDC WinHID Setup is almost finished.\r\n");
    else if (reason == REASON_CANCELLED)
        append("Setup was cancelled. This run changed nothing.\r\n");
    else {
        append(code == EXIT_PENDING ? "Part of the work is left.\r\n" :
               code == EXIT_FAILED ? "Setup could not finish.\r\n" :
                                     "Setup did not make the change.\r\n");
        if (worker_notice)
            append(worker_notice);
        text = worker_notice || (code == EXIT_PENDING && reason == REASON_PENDING) ||
               (source_explained && (reason == REASON_SOURCE || reason == REASON_EVIDENCE)) ? NULL : reason_text(reason, 0);
        if (text) {
            append(text);
            append("\r\n");
        }
        if (reason == REASON_OLD_PLATFORM_INPUT)
            render_old_platform_input();
        if (reason == REASON_CALIBRATION_CAPACITY)
            append("Too many calibration steps are pending. Complete a pending step before installing another producer.\r\n");
    }
    if (keep_test_mode)
        append(SETUP_TEST_MODE_KEEP "\r\n");
    if (applied) {
        render_result_advice(reason, applied);
        for (i = 0; i < applied->target_count; ++i)
            /* An item that only waits for the restart is not a failure. */
            if (!(code == EXIT_RESTART && applied->restart &&
                  applied->targets[i].status == PORT_PENDING))
                render_shell_target("Not done: ", &applied->targets[i]);
        /* A failed run keeps the devices it did set up, and their restart is
         * said too. A failed recovery has said its own above. */
        if (applied->restart && (code != EXIT_FAILED || reason != REASON_RECOVERY))
            append(rerun_finishes ? "Restart Windows, then run Setup again to finish.\r\n" :
                                    "Restart Windows to finish.\r\n");
        else if (code == EXIT_PENDING && reason == REASON_PENDING && !applied->other_owner[0] &&
                 !applied->agent_held)
            append("Run Setup again, without /yes and /unattended, and follow its questions.\r\n");
    }
    /* What a report about a failure should name. */
    if (code != EXIT_DONE && code != EXIT_RESTART && reason != REASON_CANCELLED) {
        field("Result ", setup_exit_code(code));
        field(", reason ", reason);
        append("\r\n");
    }
}
static struct setup_result outcome(enum setup_exit code, enum setup_reason reason)
{
    struct setup_result r;
    r.other_owner[0] = 0;
    r.recover_own = 0;
    r.prompt_interrupted = 0;
    r.code = code;
    r.reason = reason;
    r.verified = r.unresolved = r.target_count = 0;
    r.targets = NULL;
    r.retained = NULL;
    r.removal_command.presence = STATE_ABSENT;
    r.removal_command.type = r.removal_command.length = 0;
    r.cleanup_notices = NULL;
    r.cleanup_count = 0;
    r.restart = 0;
    r.agent_held = 0;
    r.undone = 0;
    r.kept_components = 0;
    return r;
}

static int log_text(void)
{
    const char *text = setup_log_copy(display.text);
    return write_bytes(display.log, text, (DWORD)lstrlenA(text)) && FlushFileBuffers(display.log);
}

static int log_prefix(const char *text, const char *prefix)
{
    while (*prefix && *prefix == *text) {
        ++prefix;
        ++text;
    }
    return !*prefix;
}

static const char *log_digits(const char *p)
{
    if (*p < '0' || *p > '9')
        return NULL;
    do {
        ++p;
    } while (*p >= '0' && *p <= '9');
    return p;
}

static int local_log_drive(const char *root)
{
    char drive[3], device[SETUP_ROOT];
    const char *p;

    drive[0] = root[0];
    drive[1] = ':';
    drive[2] = 0;
    if (GetDriveTypeA(root) != DRIVE_FIXED ||
        !QueryDosDeviceA(drive, device, sizeof(device)))
        return 0;
    /* A directory alias or a mapped network drive is not a volume root. */
    if (log_prefix(device, "\\Device\\HarddiskVolume")) {
        p = log_digits(device + sizeof("\\Device\\HarddiskVolume") - 1);
        return p && !*p;
    }
    if (!log_prefix(device, "\\Device\\Harddisk"))
        return 0;
    p = log_digits(device + sizeof("\\Device\\Harddisk") - 1);
    if (!p || !log_prefix(p, "\\Partition"))
        return 0;
    p = log_digits(p + sizeof("\\Partition") - 1);
    return p && !*p;
}

static int log_path_valid(const char *path)
{
    const char *p, *component;

    if (!((path[0] >= 'A' && path[0] <= 'Z') ||
          (path[0] >= 'a' && path[0] <= 'z')) ||
        path[1] != ':' || path[2] != '\\')
        return 0;
    component = path + 3;
    for (p = component; ; ++p) {
        if (*p == '\\' || !*p) {
            if (p == component || p[-1] == '.' || p[-1] == ' ')
                return 0;
            if (!*p)
                return 1;
            component = p + 1;
        } else if (*p < ' ' || *p > '~' || *p == ':' || *p == '/' ||
                   *p == '"' || *p == '<' || *p == '>' || *p == '|' ||
                   *p == '?' || *p == '*')
            return 0;
    }
}

struct log_security {
    PSID administrators, system;
    SECURITY_DESCRIPTOR descriptor;
    SECURITY_ATTRIBUTES attributes;
    union {
        DWORD align;
        BYTE bytes[128];
    } acl;
};

static int init_log_security(struct log_security *s)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PACL acl = (PACL)s->acl.bytes;

    s->administrators = s->system = NULL;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                  &s->administrators) ||
        !AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID,
                                  0, 0, 0, 0, 0, 0, 0, &s->system) ||
        !InitializeAcl(acl, sizeof(s->acl.bytes), ACL_REVISION) ||
        !AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, s->administrators) ||
        !AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, s->system) ||
        !InitializeSecurityDescriptor(&s->descriptor, SECURITY_DESCRIPTOR_REVISION) ||
        !SetSecurityDescriptorOwner(&s->descriptor, s->administrators, FALSE) ||
        !SetSecurityDescriptorDacl(&s->descriptor, TRUE, acl, FALSE))
        return 0;
    /* NT 5 introduced automatic DACL inheritance. The kit's absolute
     * descriptor exposes Control, so no newer function import is needed. */
    if (system_adapter.os_major >= 5)
        s->descriptor.Control |= SE_DACL_PROTECTED;
    s->attributes.nLength = sizeof(s->attributes);
    s->attributes.lpSecurityDescriptor = &s->descriptor;
    s->attributes.bInheritHandle = FALSE;
    return 1;
}

static int trusted_log_sid(const struct log_security *s, PSID sid)
{
    return sid && IsValidSid(sid) &&
           (EqualSid(sid, s->administrators) || EqualSid(sid, s->system));
}

static int protected_log_handle(HANDLE file, const struct log_security *s, int directory)
{
    union {
        DWORD align;
        BYTE bytes[4096];
    } descriptor;
    DWORD needed;
    BOOL present, defaulted;
    PACL acl;
    PSID owner;
    unsigned i;
    ACCESS_ALLOWED_ACE *ace;

    if (!GetKernelObjectSecurity(file, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                 descriptor.bytes, sizeof(descriptor.bytes), &needed) ||
        !GetSecurityDescriptorOwner(descriptor.bytes, &owner, &defaulted) ||
        !trusted_log_sid(s, owner) ||
        !GetSecurityDescriptorDacl(descriptor.bytes, &present, &acl, &defaulted) ||
        !present || !acl || !IsValidAcl(acl))
        return 0;
    for (i = 0; i < acl->AceCount; ++i) {
        if (!GetAce(acl, i, (void **)&ace))
            return 0;
        if (ace->Header.AceFlags & INHERIT_ONLY_ACE)
            continue;
        if (ace->Header.AceType == ACCESS_DENIED_ACE_TYPE)
            continue;
        if (ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE)
            return 0;
        if (!trusted_log_sid(s, &ace->SidStart) &&
            (!directory || (ace->Mask & LOG_PARENT_MUTATE)))
            return 0;
    }
    return 1;
}

static int log_object(HANDLE handle, DWORD serial, int directory)
{
    BY_HANDLE_FILE_INFORMATION info;
    return GetFileType(handle) == FILE_TYPE_DISK &&
           GetFileInformationByHandle(handle, &info) &&
           info.dwVolumeSerialNumber == serial &&
           !(info.dwFileAttributes & (LOG_REPARSE_ATTRIBUTE | LOG_DEVICE_ATTRIBUTE)) &&
           !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory &&
           (directory || info.nNumberOfLinks == 1);
}

static int log_header(HANDLE file, int empty_too)
{
    char title[sizeof(LOG_TITLE) - 1];
    DWORD count;
    unsigned i;

    if (!ReadFile(file, title, sizeof(title), &count, NULL))
        return 0;
    /* An empty file is a log that a stopped Setup made and never wrote: it
     * would otherwise refuse every later run. The caller has checked what
     * kind of file it is and who may write it. */
    if (!count)
        return empty_too;
    if (count != sizeof(title))
        return 0;
    for (i = 0; i < sizeof(title); ++i)
        if (title[i] != LOG_TITLE[i])
            return 0;
    return 1;
}

static int open_log_path(char *path, int append_existing, int *try_numbered)
{
    char root[4], *p;
    struct log_security security;
    HANDLE parents[SETUP_ROOT / 2];
    DWORD flags, serial, options, disposition, access;
    DWORD error;
    unsigned count = 0;
    int acl, append_log, existing = 0, ok = 0, rolled = 0;
    LONG high = 0;

    if (try_numbered)
        *try_numbered = 0;
    if (!log_path_valid(path))
        return 0;
    root[0] = path[0];
    lstrcpyA(root + 1, ":\\");
    if (!local_log_drive(root) ||
        !GetVolumeInformationA(root, NULL, 0, &serial, NULL, &flags, NULL, 0))
        return 0;
    acl = !!(flags & FILE_PERSISTENT_ACLS);
    append_log = acl && append_existing;
    if (!init_log_security(&security))
        goto done;
    options = system_adapter.os_major >= 5 ? FILE_FLAG_OPEN_REPARSE_POINT : 0;
    /* Open each prefix to check its type and volume. Attribute and ACL
     * access alone does not make these handles prevent renames. */
    p = path + 3;
    do {
        char separator = *p;
        HANDLE parent;

        *p = 0;
        parent = CreateFileA(path, FILE_READ_ATTRIBUTES | (append_log ? READ_CONTROL : 0),
                             FILE_SHARE_READ, NULL, OPEN_EXISTING,
                             options | FILE_FLAG_BACKUP_SEMANTICS, NULL);
        *p = separator;
        if (!valid_handle(parent))
            goto done;
        parents[count++] = parent;
        if (!log_object(parent, serial, 1))
            goto done;
        if (append_log && !protected_log_handle(parent, &security, 1)) {
            if (count == 1)
                display.log_root_open = 1;
            if (try_numbered)
                *try_numbered = 1;
            goto done;
        }
        if (p != path + 3)
            ++p;
        while (*p && *p != '\\')
            ++p;
    } while (*p);

    access = GENERIC_READ | GENERIC_WRITE;
    disposition = append_log ? OPEN_ALWAYS : CREATE_NEW;
again:
    SetLastError(NO_ERROR);
    display.log = CreateFileA(path, access, FILE_SHARE_READ, &security.attributes,
                              disposition, options | FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    error = GetLastError();
    if (!valid_handle(display.log)) {
        if (try_numbered && disposition == CREATE_NEW &&
            (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS))
            *try_numbered = 1;
        goto done;
    }
    existing = disposition == OPEN_ALWAYS && error == ERROR_ALREADY_EXISTS;
    if (!log_object(display.log, serial, 0) ||
        (acl && !protected_log_handle(display.log, &security, 0)) ||
        (existing && !log_header(display.log, 1)))
        goto done;
    /* Setup's own log, once it has passed the checks above, is kept to two
     * files. A log /log names is new. */
    if (existing && !rolled && setup_log_full(path)) {
        rolled = 1;
        CloseHandle(display.log);
        display.log = NULL;
        setup_log_roll(path);
        goto again;
    }
    SetLastError(NO_ERROR);
    if (existing && SetFilePointer(display.log, 0, &high, FILE_END) == (DWORD)-1 &&
        GetLastError() != NO_ERROR)
        goto done;
    ok = log_text();

done:
    while (count)
        CloseHandle(parents[--count]);
    if (security.administrators)
        FreeSid(security.administrators);
    if (security.system)
        FreeSid(security.system);
    if (!ok && valid_handle(display.log))
        CloseHandle(display.log);
    if (!ok)
        display.log = NULL;
    return ok;
}

static void log_heading(void)
{
    clear_text();
    append(LOG_TITLE);
    field("Setup version ", SETUP_ENTRY_VERSION);
    append("\r\n");
    render_version();
    field(", architecture ", system_adapter.arch);
    append("\r\n");
    if (newer_system()) {
        append("Newer system: ");
        append(newer_notice);
    }
    if (display.log_fallback)
        append("The default Setup log failed. Using the fallback Setup log.\r\n");
}

/* NT 3.x and 4.0 can be without a Temp directory under Windows. Make it for
 * Administrators and SYSTEM alone; an existing one stays as it is. path names
 * a file in it, and end is the length of the directory's name. */
static void make_log_directory(char *path, unsigned end)
{
    struct log_security security;

    if (init_log_security(&security)) {
        path[end] = 0;
        CreateDirectoryA(path, &security.attributes);
        path[end] = '\\';
    }
    if (security.administrators)
        FreeSid(security.administrators);
    if (security.system)
        FreeSid(security.system);
}

/* Whether the file of this name is a log Setup made. Without an access list
 * only its first line says so: an empty file says nothing. */
static int our_log(const char *path)
{
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    int ours;

    if (!valid_handle(file))
        return 0;
    ours = log_header(file, 0);
    CloseHandle(file);
    return ours;
}

static int start_log(void)
{
    char *part;
    char *path = system_adapter.log_path;
    DWORD length;
    unsigned slot;
    int try_numbered, root_open, taken, expected;

    if (args.request.mode == SETUP_PREVIEW)
        return 1;

    log_heading();
    if (args.request.log_requested) {
        length = GetFullPathNameA(args.log_path, SETUP_ROOT, path, &part);
        return length && length < SETUP_ROOT && part && open_log_path(path, 0, NULL);
    }
    path[0] = system_adapter.system_root[0];
    lstrcpyA(path + 1, ":\\" LOG_NAME);
    display.log_root_open = 0;
    if (open_log_path(path, 1, &taken))
        return 1;
    root_open = display.log_root_open;
    /* A stock NT root on NTFS lets others write. Where files have no access
     * list Setup only makes new logs, so after the first run its own earlier
     * log holds the name. The Temp log is then the ordinary one in both
     * cases, not a failed default's stand-in. */
    expected = root_open || (taken && our_log(path));

    /* The environment may name any directory. Use Windows' own Temp. */
    length = lstrlenA(system_adapter.system_root);
    if (length <= SETUP_ROOT - sizeof("\\Temp\\" LOG_NAME)) {
        lstrcpyA(path, system_adapter.system_root);
        lstrcpyA(path + length, "\\Temp\\" LOG_NAME);
        display.log_fallback = !expected;
        log_heading();
        make_log_directory(path, length + sizeof("\\Temp") - 1);
        if (open_log_path(path, 1, &try_numbered))
            return 1;
        /* Use a fresh 8.3 name when ancestor ACLs rule out append or a
         * fresh-only name collides. CREATE_NEW arbitrates each slot. */
        part = path + length + sizeof("\\Temp\\") - 1;
        lstrcpyA(part, LOG_NUMBERED);
        for (slot = 1; try_numbered && slot <= 99; ++slot) {
            part[6] = (char)('0' + slot / 10);
            part[7] = (char)('0' + slot % 10);
            if (open_log_path(path, 0, &try_numbered))
                return 1;
        }
    }
    display.log_fallback = -1;
    return 0;
}

/* The switches this run was given, by name. They are taken from what was
 * parsed: the 64-bit program gets them from its entry, not on a command
 * line, and no operand is copied. */
static void switch_names(int parsed, char *out)
{
    const struct {
        const char *name;
        int given;
    } names[] = {
        { " /upgrade", args.request.operation == SETUP_UPGRADE },
        { " /uninstall", args.request.operation == SETUP_UNINSTALL },
        { " /purge", args.request.purge }, { " /list", args.request.mode == SETUP_PREVIEW },
        { " /yes", args.request.yes_requested },
        { " /unattended", args.request.mode == SETUP_UNATTENDED && !args.request.yes_requested },
        { " /nopause", args.nopause && args.request.mode == SETUP_INTERACTIVE },
        { " /log", args.request.log_requested }, { " /usb", args.usb > 0 }, { " /nousb", args.usb < 0 },
        { " /serial=", args.serial > 0 }, { " /noserial", args.serial < 0 }, { " /i2c", args.i2c > 0 },
        { " /noi2c", args.i2c < 0 }, { " /gamepad", args.pad > 0 }, { " /nogamepad", args.pad < 0 },
        { " /touchpad", args.touchpad > 0 }, { " /notouchpad", args.touchpad < 0 },
        { " /panels", args.untried_touch > 0 }, { " /apple", args.untried_apple > 0 },
        { " /elan", args.untried_elan > 0 }, { " /recover", args.recover },
        { " /resume", args.resume }, { " /verify", args.verify }, { " /shellitems", args.shellitems },
        { " /restore", args.restore }
    };
    unsigned i;
    out[0] = 0;
    if (!parsed) {
        lstrcpyA(out, " not accepted");
        return;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (names[i].given) {
            lstrcatA(out, names[i].name);
            if (names[i].given && !lstrcmpA(names[i].name, " /serial="))
                lstrcatA(out, args.request.serial);
        }
}

/* The detail lines follow the heading the log was opened with. */
static int open_run_log(int parsed)
{
    static char switches[320];
    if (!start_log())
        return 0;
    if (valid_handle(display.log) && setup_log_room(system_adapter.log_path)) {
        switch_names(parsed, switches);
        setup_log_to(display.log);
        setup_log_package(system_adapter.package_dir);
        setup_log_start(RDCH_PRODUCT_VERSION, switches, system_adapter.package_dir);
    }
    return 1;
}

static int record_plan(void)
{
    if (!valid_handle(display.log) || log_text())
        return 1;
    display.log_failed = 1;
    return 0;
}

static enum setup_display agree(const char *question)
{
    if (args.request.mode != SETUP_INTERACTIVE)
        return DISPLAY_CANCEL;
    clear_text();
    append(question);
    append("\r\n");
    return show(1);
}

static enum setup_display agree_ownership(const struct setup_plan *plan, const char *other)
{
    unsigned i;
    for (i = 0; i < plan->count; ++i) {
        const struct setup_step *step = &plan->steps[i];
        if (step->action == STEP_WRITE && step->ownership && step->component == CMP_HIDI &&
            step->object.kind == OBJ_START && !lstrcmpiA(step->object.name, "plathidi") &&
            step->intended.presence == STATE_PRESENT && step->intended.type == SETUP_DWORD &&
            step->intended.length == 4 && step->intended.bytes[0] == 4 &&
            !step->intended.bytes[1] && !step->intended.bytes[2] && !step->intended.bytes[3]) {
            if (plan->consent & ~CMP_HIDI) {
                enum setup_display shown = agree(other);
                if (shown != DISPLAY_OK)
                    return shown;
            }
            return agree("The I2C touch pad, touch screen and keyboard will stop working until the restarts finish. Do another pointer and keyboard work?");
        }
    }
    return agree(other);
}

/* The window's last page says it as well; the console, and a preview, say it
 * here. */
static enum setup_display tell(void)
{
    return display.console || provider_entry || args.request.mode == SETUP_PREVIEW ? show(0) : DISPLAY_OK;
}

static struct setup_result display_outcome(enum setup_display status, enum setup_reason reason)
{
    return status == DISPLAY_ERROR ? outcome(EXIT_FAILED, REASON_ACCESS) :
                                    outcome(EXIT_REFUSED, reason);
}

static void pending_command(const char *directory, const char *option)
{
    append("Run ");
    if (display.console)
        append("\"SETUP.EXE\" ");
    else {
        append("\"");
        append(directory);
        append("\\SETUP.EXE\" ");
    }
    append(option);
    append("\r\n");
}

#ifndef SETUP_INF_ENGINE
/* The window's progress: a step is announced before it is written, in the order
 * of the page only. */
static struct {
    enum setup_status (*save)(void *, const struct setup_step *);
    enum setup_status (*guard)(void *, const struct setup_step *, int);
    int remove, undo, now;
} watched;

static void show_step(const struct setup_step *s, int inverse)
{
    int step = setup_early_step(s, watched.remove);
    if (inverse && !watched.undo)
        step = WZ_UNDO;
    if (watched.now == WZ_UNDO || step < watched.now)
        step = watched.now;
    watched.now = step;
    setup_ui_step(step, s->component == CMP_COMMON ? -1 : setup_view_component(s->component));
}

static enum setup_status seen_save(void *context, const struct setup_step *s)
{
    show_step(s, 0);
    return watched.save(context, s);
}

static enum setup_status seen_guard(void *context, const struct setup_step *s, int inverse)
{
    if (inverse)
        show_step(s, 1);
    return watched.guard(context, s, inverse);
}

static void watch_steps(void)
{
    if (display.console || provider_entry)
        return;
    watched.undo = setup_view.task == WT_UNDO;
    watched.remove = watched.undo || setup_view.task == WT_REMOVE;
    watched.now = watched.remove ? WZ_BACK : WZ_KEEP;
    if (!watched.save) {
        watched.save = apply_port.save;
        watched.guard = apply_port.guard;
        apply_port.save = seen_save;
        apply_port.guard = seen_guard;
    }
    setup_ui_work(watched.remove ? 1U << WZ_BACK | 1U << WZ_FILES :
                  1U << WZ_KEEP | 1U << WZ_COPY | 1U << WZ_DRIVERS | 1U << WZ_PROGRAMS);
    setup_ui_step(watched.now, -1);
}

/* Saved touch screen calibrations are not in the record (calkeep.h). Those
 * of a driver that goes, or that an undo takes away again, are moved aside
 * first, or the keys below its service stop the removal. Afterwards the
 * drivers from before get a copy back; those the change adds get one too
 * unless it was undone, so that they read it at their next start. The moved
 * copy goes once nothing can be undone. */
static struct setup_result fits_apply(struct setup_workspace *work, const struct setup_plan *p,
                                      const struct setup_decision *d,
                                      const struct setup_resume *r)
{
    /* The engine loads the record over the plan. */
    unsigned previous = p->request.previous, selected = p->selected;
    int purge = p->request.purge, cancel = r && r->cancel, kept, finished;
    /* The setup lock is a mutex of this thread's: held here as well, over
     * the engine's own hold, so that no other Setup or calibration comes
     * between a move and the change. */
    static struct real_system hold;
    struct setup_result done;
    enum setup_status locked;
    hold.os_major = system_adapter.os_major;
    locked = real_lock(&hold);
    if (locked == PORT_CONFLICT)
        return outcome(EXIT_REFUSED, REASON_CONCURRENT);
    if (locked != PORT_OK && locked != PORT_PENDING)
        return outcome(EXIT_FAILED, REASON_ACCESS);
    setup_view.nothing_changed = 0;
    watch_steps();
    if (d && p->request.operation != SETUP_UNINSTALL && !real_folder_prepare(&system_adapter)) {
        real_unlock(&hold);
        worker_notice = REAL_FOLDER_NOT_MADE;
        setup_view.nothing_changed = 1;
        return outcome(EXIT_FAILED, REASON_ACCESS);
    }
    if (previous ^ selected)
        setup_log_line("Registry: saved touch calibrations of drivers that change are set aside");
    if (!calkeep_set_aside(HKEY_LOCAL_MACHINE, previous ^ selected)) {
        calkeep_put_back(HKEY_LOCAL_MACHINE, previous | selected, 0);
        done = outcome(EXIT_FAILED, REASON_ACCESS);
    } else {
        done = r ? setup_continue(&apply_port, work, r) : setup_apply(&apply_port, work, p, d);
        /* Whatever the result, a driver that stays has its fit at the next
         * boot; only an undo takes the added ones away. A refused run
         * changed nothing. */
        setup_view.nothing_changed = done.code == EXIT_REFUSED || (done.undone && !done.kept_components);
        kept = done.code == EXIT_REFUSED || (!cancel && !done.undone);
        finished = kept && done.code == EXIT_DONE;
        calkeep_put_back(HKEY_LOCAL_MACHINE, kept ? previous | selected : previous, finished);
        if (previous ^ selected)
            setup_log_line("Registry: saved touch calibrations are put back");
        if (purge && finished) {
            calkeep_purge(HKEY_LOCAL_MACHINE, ~selected);
            setup_log_line("Registry: saved touch calibrations of removed drivers are deleted");
        }
    }
    real_unlock(&hold);
    return done;
}
#endif

/* Setup finishes a change it started before the restart by itself: the
 * drivers answer the check of the boot, so nobody has to run it again for
 * that. An undo, and an apply that was cut off, wait for the user. The record was loaded into
 * work and r names it. */
#ifndef SETUP_INF_ENGINE
/* The setup lock from before the folder is made until the run has applied its
 * plan or given up: no other Setup comes between and names another folder. */
static struct real_system folder_hold;
static int folder_held;

/* again: the run starts over, so the folder is made and named anew: another
 * Setup may name its own before that. 0 when its name cannot be read, so that
 * the run must not start over. */
static int folder_release(int again)
{
    int known = 1;
    if (!folder_held)
        return 1;
    /* The default folder has no name in the registry. */
    if (again && !system_adapter.folder_due) {
        known = real_folder_named(&system_adapter, system_adapter.folder_was);
        system_adapter.folder_due = known != 0;
    }
    real_unlock(&folder_hold);
    folder_held = 0;
    return known;
}

/* What a plan finds and does, without how it is taken back: that is what the
 * folder and its entry change. Never 0. */
static unsigned long plan_work(const struct setup_plan *p)
{
    unsigned long digest = 2166136261UL;
    unsigned i, n;
    for (i = 0; i < p->count; ++i) {
        const struct setup_step *s = &p->steps[i];
        const unsigned char *object = (const unsigned char *)&s->object;
        const unsigned char *expected = (const unsigned char *)&s->expected;
        const unsigned char *intended = (const unsigned char *)&s->intended;
        digest = (digest ^ (unsigned long)s->action) * 16777619UL;
        digest = (digest ^ s->component) * 16777619UL;
        for (n = 0; n < sizeof(s->object); ++n)
            digest = (digest ^ object[n]) * 16777619UL;
        for (n = 0; n < sizeof(s->expected); ++n)
            digest = (digest ^ expected[n]) * 16777619UL;
        for (n = 0; n < sizeof(s->intended); ++n)
            digest = (digest ^ intended[n]) * 16777619UL;
    }
    return digest ? digest : 1;
}
#endif

static struct setup_result finish_recorded(struct setup_workspace *work, struct setup_resume *r)
{
    const struct setup_plan *p = &work->saved.plan;
    /* Another Setup must not take the driver host back meanwhile. */
    if (((p->selected | p->request.previous) & SETUP_HOSTED_COMPONENTS) &&
        !real_host_claim(&system_adapter))
        return outcome(EXIT_REFUSED, REASON_CONCURRENT);
    r->operation = p->request.operation;
    r->mode = SETUP_UNATTENDED;
    r->recovery_consent = 0;
    r->accepted = 1;
    r->cancel = 0;
#ifndef SETUP_INF_ENGINE
    return fits_apply(work, p, 0, r);
#else
    return setup_continue(&apply_port, work, r);
#endif
}

static int finished_earlier;           /* run_setup is to plan again */
static int finish_tried;               /* once in a run */
static int finished_now;               /* the next page is the first after it */
static int has_ticks;                  /* a box was clicked: see ticked below */
static int finished_at_logon = 1;
/* The retry lets the RunOnce run of the same logon do the work first. */
#define RETRY_WAIT 60000
/* A removal that is complete: nothing but the folder can be left. */
static int removal_done;

#if !SETUP_NATIVE_WORKER
/* The folder goes when it is empty. Where a removal from the installed copy on
 * NT 3.1 could not move SETUP.EXE aside, it stays with no record: a later removal from the
 * package, where that file does not run, deletes it if it is the package's
 * own. One that is still there is named. */
static void clear_folder(struct setup_result *result)
{
    static const struct setup_object left = { OBJ_FILE, "RDCHID\\SETUP.EXE", "" };
    char path[SETUP_ROOT + sizeof("\\SETUP.EXE")];
    char package[SETUP_ROOT + sizeof("\\SETUP.EXE")];

    lstrcpyA(path, system_adapter.install_dir);
    lstrcatA(path, "\\SETUP.EXE");
    /* Only NT 3.1 leaves one behind: elsewhere a SETUP.EXE that stays is
     * one the removal kept or put back. While the items are still to be
     * cleared away, "Uninstall RDC WinHID" starts the installed one. */
    if (system_adapter.os == OS_NT31 && GetFileAttributesA(path) != (DWORD)-1 &&
        !(result->unresolved & CMP_COMMON) &&
        lstrcmpiA(system_adapter.package_dir, system_adapter.install_dir)) {
        lstrcpyA(package, system_adapter.package_dir);
        lstrcatA(package, "\\SETUP.EXE");
        real_delete_same(path, package);
    }
    if (GetFileAttributesA(path) != (DWORD)-1) {
        if (!result->retained)
            result->retained = &left;
        return;
    }
    /* The Startup item runs in the folder, which would hold it. */
    SetCurrentDirectoryA(system_adapter.system_root);
    RemoveDirectoryA(system_adapter.install_dir);
    /* The folder over the record goes with it where another was chosen. */
    if (system_adapter.folder_named) {
        lstrcpyA(path, system_adapter.system_root);
        lstrcatA(path, "\\RDCHID");
        RemoveDirectoryA(path);
        real_folder_forget(&system_adapter);
    }
}
#endif
#if !SETUP_NATIVE_WORKER
/* The status program is to be started when Setup ends. Windows reads the
 * Startup group only at logon, so the item alone starts it at the next one,
 * and until then two fingers do not scroll. */
static int monitor_due;

/* One that runs already ends the new one itself. */
static void start_monitor(void)
{
    char image[SETUP_ROOT + 16];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    if (lstrlenA(system_adapter.install_dir) >= SETUP_ROOT)
        return;
    wsprintfA(image, "%s\\RDCHMON.EXE", system_adapter.install_dir);
    real_zero(&si, sizeof(si));
    si.cb = sizeof(si);
    if (CreateProcessA(image, NULL, NULL, NULL, FALSE, 0, NULL, system_adapter.install_dir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}
#endif

#if !SETUP_NATIVE_WORKER
/* "Try again" on the last page: this program once more, as it was started. */
static void run_again(void)
{
    char image[SETUP_ROOT];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD n = GetModuleFileNameA(NULL, image, sizeof(image));
    if (!n || n >= sizeof(image))
        return;
    real_zero(&si, sizeof(si));
    si.cb = sizeof(si);
    if (CreateProcessA(image, GetCommandLineA(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

#endif

static unsigned take_out;              /* drivers on a newer file than their settings */

/* Record 0011 section 7.6.2: an undo that had to keep a newer driver file
 * goes on in this run to the removal of that driver. A later run finds the
 * same from the record. */
static struct setup_result undo_done(struct setup_result done)
{
    if (done.undone && done.kept_components && !take_out &&
        args.request.operation != SETUP_UNINSTALL)
        finished_earlier = 1;
    return done;
}

static const char *installed_version(void);

static struct setup_result resume_setup(struct setup_workspace *work, struct setup_plan *p)
{
    struct setup_resume r;
    struct setup_result inspected;
    unsigned inverse;
    int interactive = args.request.mode == SETUP_INTERACTIVE, undo, recover = args.recover;
    /* A window that was started without a task asks what is to be done. */
    int window = interactive && !display.console && !provider_entry;
    int asks = window && !args.recover && !args.resume && !args.verify;
    static struct setup_devices rows;
    enum setup_display shown;

    inspected = setup_inspect(&apply_port, work, &r.displayed);
    if (!r.displayed.sequence) {
        render_plan(p);
        if (!record_plan())
            return outcome(EXIT_FAILED, REASON_ACCESS);
        render_plain_plan(p, 0);
        render_plan_notice();
        if (tell() != DISPLAY_OK)
            return outcome(EXIT_FAILED, REASON_ACCESS);
        if (inspected.code == EXIT_DONE && inspected.reason == REASON_PENDING) {
            if (!p->preview)
                inspected.code = EXIT_PENDING;
            return inspected;
        }
        return inspected.code == EXIT_DONE ? outcome(EXIT_REFUSED, REASON_STALE) : inspected;
    }

    *p = work->saved.plan;
    p->steps = work->saved.steps;
    inverse = setup_inverse_consent(work);
    if (window) {
        setup_device_rows(&facts, facts.recorded_components, &rows);
        setup_early_state(&facts, p, &rows, &system_adapter, installed_version(),
                          setup_reversing(work) ? CUT_UNDO : CUT_CHANGE);
        setup_view.start = asks;
        setup_view.task = args.recover ? WT_UNDO : setup_view.state.task;
    }
show:
    render_plan(p);
    append("Recorded transaction pending.\r\n");
    if (!record_plan())
        return outcome(EXIT_FAILED, REASON_ACCESS);
    /* A run that goes on with an undo asks for that, not for the change. */
    undo = setup_reversing(work);
    if (!internal_shown()) {
        render_plain_plan(p, undo || args.recover);
        append(undo ? "Setup is undoing a change that it could not complete.\r\n" :
                      "This change was started earlier.\r\n");
    }
    render_plan_notice();
    if (provider_entry) {
        int verify = setup_pending_verification(work);
        field("Pending phase ", work->progress[work->active].phase);
        append("\r\n");
        if (work->prepared_bootstrap)
            append("Continue or recover through the entry that owns this record.\r\n");
        else
            pending_command(system_adapter.record_dir, verify ? "/VERIFY" : "/RESUME");
        if (args.request.mode != SETUP_PREVIEW && !args.recover && !args.resume && !args.verify)
            return show(0) == DISPLAY_OK ? outcome(EXIT_PENDING, REASON_PENDING) :
                                          outcome(EXIT_FAILED, REASON_ACCESS);
        if (args.verify && !verify)
            return show(0) == DISPLAY_OK ? outcome(EXIT_PENDING, REASON_PENDING) :
                                          outcome(EXIT_FAILED, REASON_ACCESS);
    }
    if (args.request.mode == SETUP_PREVIEW)
        return show(0) == DISPLAY_OK ? outcome(EXIT_DONE, REASON_PENDING) :
                                      outcome(EXIT_FAILED, REASON_ACCESS);
    /* One that waits for a start of Windows is finished without a question. */
    if (!provider_entry && !args.recover && !(asks && !setup_finishable(work)) && (asks ||
        args.request.operation != p->request.operation ||
        (args.request.purge && !p->request.purge) ||
        (args.usb && ((args.usb > 0) != ((p->request.selected & CMP_HOSTED) != 0))) ||
        (args.serial && ((args.serial > 0) != ((p->request.selected & CMP_SERIAL) != 0))) ||
        (args.i2c && ((args.i2c > 0) != ((p->request.selected & CMP_HIDI) != 0))) ||
        (args.pad && ((args.pad > 0) != ((p->request.selected & CMP_PAD) != 0))) ||
        (args.touchpad && ((args.touchpad > 0) != ((p->request.selected & CMP_TOUCHPAD) != 0))) ||
        (args.serial > 0 && lstrcmpA(args.request.serial, p->request.serial)))) {
        /* Another change is asked for: the recorded one is finished first. */
        if (FAMILY == SETUP_NT34 && !finish_tried && setup_finishable(work)) {
            struct setup_result done;
            if (window)
                setup_early_plan(&facts, p, &system_adapter, p->request.serial, 0);
            /* It takes minutes on a slow PC: the window shows it. */
            if (window && p->request.operation == SETUP_UNINSTALL)
                (void)setup_ui_window();
            done = finish_recorded(work, &r);
            finish_tried = finished_now = 1;
            /* A closed record leaves a blocked part for the next plan. */
            finished_earlier = done.code == EXIT_DONE || setup_closed(work);
            /* A person who runs Setup again after a removal, asking for
             * nothing else, is told its result, and the run ends as that
             * removal. A box ticked meanwhile is asking. */
            if (finished_earlier && interactive && !done.undone &&
                p->request.operation == SETUP_UNINSTALL &&
                args.request.operation == SETUP_INSTALL && !args.usb && !args.serial &&
                !args.i2c && !args.pad && !args.touchpad && !has_ticks) {
                args.request.operation = SETUP_UNINSTALL;
                finished_earlier = 0;
            }
            return undo_done(done);
        }
        if (!asks) {
            if (tell() != DISPLAY_OK)
                return outcome(EXIT_FAILED, REASON_ACCESS);
            return outcome(EXIT_REFUSED, REASON_REQUEST);
        }
    }

    if (interactive)
        append(args.recover || undo ? "Reverse the recorded transaction?\r\n" :
                              "Continue the recorded transaction?\r\n");
    if (window)
        setup_early_plan(&facts, p, &system_adapter, p->request.serial, inverse != 0);
    shown = show(interactive);
    if (window && (shown == DISPLAY_TASK || shown == DISPLAY_BACK)) {
        /* To install again after a removal that was cut, the removal is taken
         * back first. */
        args.recover = recover || (shown == DISPLAY_TASK && !undo &&
                                   (setup_view.task == WT_UNDO || setup_view.task == WT_CHANGE));
        if (args.recover)
            setup_view.task = WT_UNDO;
        goto show;
    }
    if (shown != DISPLAY_OK)
        return display_outcome(shown, REASON_CANCELLED);
    if (asks && !args.recover && !undo)
        args.request.operation = p->request.operation;
    if (!args.recover && !undo && p->consent && !interactive)
        return outcome(EXIT_PENDING, REASON_CONSENT);
    /* The window's page has asked it. */
    window = window && setup_ui_window();
    if (!args.recover && !undo && p->consent && !window) {
        shown = agree_ownership(p, "Allow the recorded ownership changes?");
        if (shown != DISPLAY_OK)
            return display_outcome(shown, REASON_CONSENT);
    }
    if (interactive && inverse && !window) {
        shown = agree("Allow recovery to take over platform input?");
        if (shown != DISPLAY_OK)
            return display_outcome(shown, REASON_CONSENT);
    }
    /* Another Setup must not take the driver host back meanwhile. */
    if (!provider_entry && ((p->selected | p->request.previous) & SETUP_HOSTED_COMPONENTS) &&
        !real_host_claim(&system_adapter))
        return outcome(EXIT_REFUSED, REASON_CONCURRENT);
    r.operation = p->request.operation;
    r.mode = args.request.mode;
    r.recovery_consent = interactive ? inverse : 0;
    r.accepted = 1;
    r.cancel = args.recover;
#ifndef SETUP_INF_ENGINE
    return undo_done(fits_apply(work, p, 0, &r));
#else
    return undo_done(setup_continue(&apply_port, work, &r));
#endif
}

static struct setup_result fact_outcome(enum setup_status status)
{
    if (status == PORT_PENDING)
        return outcome(EXIT_PENDING, REASON_EVIDENCE);
    if (status == PORT_NO_CHANGE)
        return outcome(EXIT_REFUSED, REASON_UNQUALIFIED);
    return outcome(EXIT_REFUSED, REASON_EVIDENCE);
}

static enum setup_status gather_diagnostics(void)
{
    enum setup_status status;

    if (!provider_entry)
        status = real_gather_facts(&system_adapter, &ports, &facts);
    else {
        status = apply_port.facts ? apply_port.facts(apply_port.context, &facts) : PORT_FAILURE;
        if (status == PORT_OK &&
            (facts.provider != provider_entry->manifest || facts.family != FAMILY ||
             facts.arch != system_adapter.arch || !facts.native_view))
            return PORT_FAILURE;
        if (status == PORT_OK && apply_port.peer_record) {
            enum setup_status peer = apply_port.peer_record(apply_port.context, &facts,
                                                            facts.pending_owner);
            facts.peer_invalid = peer != PORT_OK && peer != PORT_PENDING;
        }
    }

    display.facts_read = status == PORT_OK && facts.control_set && facts.inventory_complete;
    display.backup_status = status != PORT_OK ? 0 :
                            facts.pending ? 1 :
                            facts.record_valid ? 2 :
                            facts.record_present ? 3 :
                            display.facts_read ? 4 : 0;
    return status;
}

static int provider_select(void)
{
    args.request.previous = facts.recorded_components;
    if (args.request.operation == SETUP_UNINSTALL) {
        args.request.selected = 0;
        return facts.record_present;
    }
    args.request.selected = facts.record_present ? facts.recorded_components :
                                                   provider_entry->selected;
    return facts.record_present || args.request.operation != SETUP_UPGRADE;
}

/* The lists write a controller's name out; the request holds a long choice as
 * /serial= does. */
static int serial_from_lists(const struct setup_serial_pick *pick)
{
    char value[sizeof(pick->choice)];
    unsigned i;
    setup_ui_copy(value, pick->choice, sizeof(value));
    for (i = 0; value[i]; ++i)
        if (value[i] == ' ')
            value[i] = ',';
    return setup_serial_choice(value, args.request.serial);
}

/* What the serial lists start at: the port and controller of /serial=, else
 * those of the installed driver, else the first port with any controller. */
static void serial_choice_now(struct setup_serial_pick *pick)
{
    struct setup_object value = { OBJ_VALUE, "Services\\RDCTSER\\Parameters", "SerialTouch" };
    static struct setup_snapshot now;
    unsigned n;
    lstrcpyA(pick->choice, "COM1 auto");
    if (args.request.serial[0])
        setup_ui_copy(pick->choice, args.request.serial, sizeof(pick->choice));
    else if (ports.registry.read && ports.registry.read(ports.context, &value, &now) == PORT_OK &&
             now.presence == STATE_PRESENT && now.length > 1 && now.length <= sizeof(pick->choice)) {
        for (n = 0; n < now.length - 1; ++n)
            pick->choice[n] = (char)now.bytes[n];
        pick->choice[n] = 0;
    }
}

/* What rdc-winwdm's HOSTCTL was asked in this session, and the plan it was for. */
static struct { unsigned asked, selected, blocked, consent; int code; const char *command; } host;

/* After the user has agreed. HOSTCTL host register turns the early start on
 * by itself unless the user had it off. */
static int host_commands(void)
{
    static const struct { unsigned bit; const char *command; } commands[] = {
        { HOST_REGISTER, "host register" }, { HOST_EARLY, "early on" }
    };
    unsigned fix = facts.host_fix, done = facts.host_note, i;
    /* The note stands before the commands: a power cut must not lose them.
     * An earlier run's answer about the user's own setting stays. */
    if (done)
        fix &= ~HOST_WAS_OFF;
    host.command = "";
    host.code = -1;
    if (!real_host_note(done | fix))
        return 0;
    for (i = 0; i < 2; ++i) {
        if (!(fix & commands[i].bit))
            continue;
        host.command = commands[i].command;
        host.code = real_host_run(&system_adapter, host.command);
        setup_log("Ran: HOSTCTL ", host.command, host.code ? ": failed" : ": OK");
        /* A failed command may have changed something, so it is taken back
         * too. Not host register's 1: another program made that service. */
        if (host.code != 1 || commands[i].bit != HOST_REGISTER)
            done |= commands[i].bit;
        if (host.code)
            break;
    }
    if (done & (HOST_REGISTER | HOST_EARLY))
        done |= fix & HOST_WAS_OFF;
    return real_host_note(done) && i == 2;
}

/* What the user last ticked on the Devices page: a retry of a stale plan
 * starts from it. Where the installed parts changed since, it means
 * something else, and the run ends. */
static unsigned ticked, ticked_over;

static void log_chosen(const struct setup_plan *p)
{
    const unsigned given = (args.usb ? SETUP_HOSTED_COMPONENTS : 0U) | (args.i2c ? CMP_HIDI : 0U) |
                           (args.serial ? CMP_SERIAL : 0U) | (args.pad ? CMP_PAD : 0U) |
                           (args.touchpad ? CMP_TOUCHPAD : 0U);
    unsigned bit, chosen = p->request.selected & ~CMP_COMMON;

    if (p->request.operation == SETUP_UNINSTALL)
        return;
    if (!chosen)
        setup_log_line("Chosen: no driver");
    for (bit = CMP_PS2; bit <= CMP_TOUCHPAD; bit <<= 1)
        if (chosen & bit)
            setup_log("Chosen: ", setup_log_component(bit),
                      (p->blocked & bit) && !(p->selected & bit) ? " (asked for, not possible now)" :
                      (facts.recorded_components & bit) ? " (installed)" :
                      has_ticks ? " (by the user)" : (given & bit) ? " (by a switch)" : " (by Setup)");
}

static int viewed;                      /* the window has had its first page */

/* The version of the installed Setup, from the title in its file. Empty when
 * there is none, or it cannot be read. */
static const char *installed_version(void)
{
    static const char title[] = "RDC WinHID Setup ";
    static char version[16], block[4096 + sizeof(title) + sizeof(version)];
    char path[SETUP_ROOT + sizeof("\\SETUP.EXE")];
    DWORD kept = 0, got, i, n;
    HANDLE file;
    version[0] = 0;
    lstrcpyA(path, system_adapter.install_dir);
    lstrcatA(path, "\\SETUP.EXE");
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return version;
    while (!version[0] && ReadFile(file, block + kept, 4096, &got, NULL) && got) {
        got += kept;
        for (i = 0; !version[0] && i + sizeof(title) + sizeof(version) <= got; ++i) {
            for (n = 0; n < sizeof(title) - 1 && block[i + n] == title[n]; ++n)
                ;
            if (n < sizeof(title) - 1 || block[i + n] < '0' || block[i + n] > '9')
                continue;
            for (n = 0; n < sizeof(version) - 1 && ((block[i + sizeof(title) - 1 + n] >= '0' &&
                 block[i + sizeof(title) - 1 + n] <= '9') || block[i + sizeof(title) - 1 + n] == '.'); ++n)
                version[n] = block[i + sizeof(title) - 1 + n];
            version[n] = 0;
        }
        kept = i < got ? got - i : 0;
        for (n = 0; n < kept; ++n)
            block[n] = block[i + n];
    }
    CloseHandle(file);
    return version;
}

static struct setup_result run_setup(struct setup_workspace *work, struct setup_plan *p)
{
    struct setup_decision d;
    enum setup_reason gate;
    int interactive = args.request.mode == SETUP_INTERACTIVE;
    int can_apply;
    unsigned selected = args.request.selected, prior = args.request.previous, previous;
    int recorded;
    enum setup_display shown;
    enum setup_status gathered;
    int changed = 0, purge = args.request.purge || purge_taken, asked = 0;
#ifndef SETUP_INF_ENGINE
    unsigned long agreed_work = 0;
#endif
    struct setup_choice boxes;
    struct setup_serial_pick pick;
    static struct setup_devices rows;
    int picked = 0;
    unsigned offered;
    int choice = FAMILY == SETUP_NT34 && interactive && !display.console && !provider_entry &&
                 args.request.operation != SETUP_UNINSTALL;
    int window = FAMILY == SETUP_NT34 && interactive && !display.console && !provider_entry, settled = 0;

    gathered = gather_diagnostics();
    if (gathered != PORT_OK)
        return fact_outcome(gathered);
    if (!run_logged && !provider_entry) {
        run_logged = 1;
        setup_log("Start: ", facts.record_present ? "an installation is recorded" : "no earlier installation",
                  NULL);
        if (args.request.operation != SETUP_UNINSTALL) {
            setup_device_rows(&facts, facts.recorded_components, &rows);
            setup_log_rows(&rows);
        }
    } else if (!provider_entry)
        setup_log_line("Again: the system is read once more");
    if (args.recover || args.resume || args.verify) {
        setup_plan(&facts, &args.request, p);
        return resume_setup(work, p);
    }
    /* Whether /purge still has a removal to go with is asked again below,
     * of what is left installed. */
    if (choice && finished_now)
        args.request.purge = 0;
    if (!(provider_entry ? provider_select() :
          setup_select(&args, facts.recorded_components, facts.record_present)) &&
        !facts.pending && !facts.pending_owner[0] && !facts.peer_invalid)
    {
        /* While another Setup works nothing is read, so a removal finds
         * nothing to remove: that is not told as options that do not fit. */
        if (window && !facts.concurrent && args.request.operation == SETUP_UNINSTALL)
            setup_view.stop = WX_NOT_INSTALLED + 1;
        return outcome(EXIT_REFUSED, facts.concurrent && interactive && !provider_entry ?
                                     REASON_CONCURRENT : REASON_REQUEST);
    }
    if (!provider_entry)
        /* No early NT tells of an I2C device, so a first install has it only
         * when the user asks. */
        setup_offer(&args, facts.record_present,
                    facts.device_missing | (FAMILY == SETUP_NT34 ? CMP_HIDI : 0),
                    facts.device_found);
    /* A part whose box can be ticked stays so when it starts unticked. */
    offered = args.request.selected;
    if (choice) {
        if (has_ticks && ticked_over != facts.recorded_components) {
            if (!finished_now)
                return outcome(EXIT_REFUSED, REASON_STALE);
            /* This run finished the removal that changed them: the page
             * opens afresh and is answered again. */
            has_ticks = 0;
        }
        if (has_ticks)
            args.request.selected = ticked;
        else
            setup_window_ticks(&args, facts.record_present);
        if (finished_now) {
            viewed = 0;
            setup_view.afresh = 1;
            args.request.purge =
                purge && (facts.recorded_components & ~args.request.selected);
            purge_taken = purge && !args.request.purge;
        }
        finished_now = 0;
    }
    /* A change still recorded is gone on with first, as it was asked for. */
    take_out = !provider_entry && !facts.pending && args.request.operation != SETUP_UNINSTALL ?
               facts.kept_components : 0;
    if (take_out) {
        args.request.selected &= ~take_out;
        if (!args.request.selected) {
            args.request.operation = SETUP_UNINSTALL;
            choice = 0;                 /* an uninstall has no boxes */
        }
    }
    boxes.clicked = 0;
    boxes.screens = 0;
plan:
    if ((changed || selected != args.request.selected || prior != args.request.previous) && !facts.pending) {
        previous = facts.recorded_components;
        recorded = facts.record_present;
        gathered = gather_diagnostics();
        if (gathered != PORT_OK)
            return fact_outcome(gathered);
        if (previous != facts.recorded_components || recorded != facts.record_present)
            return outcome(EXIT_REFUSED, REASON_STALE);
    }
    setup_plan(&facts, &args.request, p);
    /* Another Setup is at work, the one at logon among them. A page here
     * would let Next read again in the middle of it: this run says so and
     * ends. A lock of a run that has ended is taken over, not met. */
    if (FAMILY == SETUP_NT34 && interactive && !display.console && !provider_entry &&
        p->reason == REASON_CONCURRENT)
        return outcome(p->result, p->reason);
    if (p->recovery_required)
        return resume_setup(work, p);
#ifndef SETUP_INF_ENGINE
    /* A different plan after the folder was made is someone else's doing. */
    if (agreed_work && (plan_work(p) != agreed_work || p->selected != host.selected ||
                        p->blocked != host.blocked || p->consent != host.consent))
        return outcome(EXIT_REFUSED, REASON_STALE);
    agreed_work = 0;
#endif
    /* The host was made usable for a plan the user has agreed to. */
    if (asked && p->selected == host.selected && p->blocked == host.blocked &&
        p->consent == host.consent && p->count)
        goto agreed;
    asked = 0;

    can_apply = !p->preview && p->count && p->result != EXIT_REFUSED && p->result != EXIT_OWNER;
    /* A tick the plan cannot serve must not leave a removal alone: that goes
     * through the uninstall. */
    if (choice && p->blocked_count && !p->selected && p->request.selected &&
        (p->request.previous & ~p->request.selected)) {
        can_apply = 0;
        p->result = EXIT_REFUSED;
    }
    d.plan_digest = setup_plan_digest(p);
    render_plan(p);
    if (!record_plan())
        return outcome(EXIT_FAILED, REASON_ACCESS);
    render_plain_plan(p, 0);
    render_plan_notice();
    /* What keeps Setup from any change is not a matter of the devices: the
     * last page says it. */
    if (window && !can_apply && p->result == EXIT_REFUSED && !p->blocked_count) {
        log_chosen(p);
        setup_log_plan(p);
        return outcome(p->result, p->reason);
    }
    if (take_out)
        append(KEPT_TEXT);
    if (can_apply && interactive)
        append("Continue?\r\n");
    boxes.selected = args.request.selected;
    /* The PS/2 and SMBus rows can be left out like the others. */
    boxes.usable = CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL |
                   (setup_hosted_reason(&facts) == REASON_NONE ? SETUP_HOSTED_COMPONENTS :
                    (offered | args.request.selected) & SETUP_HOSTED_COMPONENTS);
    boxes.absent = setup_hosted_reason(&facts) == REASON_NONE ?
                   SETUP_HOSTED_COMPONENTS & ~facts.hosted_found : 0;
    /* The box cannot take back a removal that the kept file asks for. */
    boxes.usable &= ~take_out;
    if (choice && !picked) {
        serial_choice_now(&pick);
        picked = 1;
    }
    boxes.serial = choice ? &pick : NULL;
    if (window)
        setup_device_rows(&facts, args.request.selected, &rows);
    boxes.devices = choice ? &rows : NULL;
    boxes.untried = NULL;
    boxes.untried_count = 0;
    boxes.recorded = facts.recorded_components;
    if (window) {
        int task = setup_view.task;
        setup_early_state(&facts, p, &rows, &system_adapter, installed_version(), CUT_NOT);
        if (!viewed)
            task = args.request.operation == SETUP_UNINSTALL ? WT_REMOVE :
                   args.request.operation == SETUP_UPGRADE ? WT_UPDATE : setup_view.state.task;
        setup_view.task = setup_view.state.task = (BYTE)task;
        if (!viewed)
            setup_view.start = args.request.operation == SETUP_INSTALL;
        viewed = 1;
        setup_view.system = &system_adapter;
        setup_view.first = !facts.record_present && !system_adapter.folder_bound;
        setup_view.serial_bad = (p->blocked & CMP_SERIAL) != 0;
        setup_early_plan(&facts, p, &system_adapter,
                         p->request.selected & CMP_SERIAL ? pick.choice : NULL, 0);
    }
    shown = settled ? DISPLAY_OK : show_choice((can_apply || window) && interactive, choice ? &boxes : NULL);
    if (window && (shown == DISPLAY_TASK || shown == DISPLAY_BACK)) {
        /* Planned again for the task the user chose, or for the first page. */
        args.request.operation = shown == DISPLAY_BACK ? SETUP_INSTALL :
                                 setup_view.task == WT_REMOVE ? SETUP_UNINSTALL : SETUP_UPGRADE;
        args.request.purge = 0;
        has_ticks = 0;
        finished_earlier = 1;
        return outcome(EXIT_REFUSED, REASON_CANCELLED);
    }
    if (window && !settled && shown == DISPLAY_OK && args.request.operation == SETUP_UNINSTALL &&
        (setup_view.plan.purge != 0) != (args.request.purge != 0)) {
        /* The tick beside the question belongs to the plan. */
        args.request.purge = setup_view.plan.purge != 0;
        settled = 1;
        goto plan;
    }
    if (window && setup_view.told) {
        log_chosen(p);
        setup_log_plan(p);
        return outcome(p->result, p->reason);
    }
    if (shown == DISPLAY_CHANGED) {
        args.request.selected = boxes.selected;
        ticked = boxes.selected;
        ticked_over = facts.recorded_components;
        has_ticks = 1;
        /* A retry of a stale plan keeps this choice. */
        if (boxes.clicked & CMP_SERIAL) {
            /* The serial check box or one of its lists. */
            args.serial = (boxes.selected & CMP_SERIAL) ? 1 : -1;
            if (args.serial > 0) {
                if (!serial_from_lists(&pick))
                    return outcome(EXIT_REFUSED, REASON_REQUEST);
            } else
                args.request.serial[0] = 0;
        }
        if (boxes.clicked & CMP_HIDI)
            args.i2c = (boxes.selected & CMP_HIDI) ? 1 : -1;
        if (boxes.clicked & CMP_HOSTED)
            args.usb = (boxes.selected & CMP_HOSTED) ? 1 : -1;
        if (boxes.clicked & CMP_TOUCHPAD)
            args.touchpad = (boxes.selected & CMP_TOUCHPAD) ? 1 : -1;
        if (boxes.clicked & CMP_PAD)
            args.pad = (boxes.selected & CMP_PAD) ? 1 : -1;
        /* /purge belongs to a removal, as on the command line. */
        args.request.purge = purge && (facts.recorded_components & ~args.request.selected);
        purge_taken = purge && !args.request.purge;
        changed = 1;
        goto plan;
    }
    /* Once, for the answer that stands. */
    log_chosen(p);
    setup_log_plan(p);
    if (shown != DISPLAY_OK)
        return display_outcome(shown, REASON_CANCELLED);
    if (!can_apply) {
        struct setup_result r = outcome(p->result, p->reason);
        lstrcpyA(r.other_owner, p->other_owner);
        return r;
    }
    if (p->consent && !(window && setup_ui_window())) {
        shown = agree_ownership(p, "Allow the displayed ownership changes?");
        if (shown != DISPLAY_OK)
            return display_outcome(shown, REASON_CONSENT);
    }
    if ((p->selected & SETUP_HOSTED_COMPONENTS) && !real_host_claim(&system_adapter))
        return outcome(EXIT_REFUSED, REASON_CONCURRENT);
    if (facts.host_fix && (p->selected & SETUP_HOSTED_COMPONENTS)) {
        /* Another Setup may have come first while the user read the plan. */
        unsigned fix = facts.host_fix, note = facts.host_note;
        gathered = gather_diagnostics();
        if (gathered != PORT_OK)
            return fact_outcome(gathered);
        if (fix != facts.host_fix || note != facts.host_note || facts.pending || facts.concurrent)
            return outcome(EXIT_REFUSED, REASON_STALE);
        host.asked = 1;
        if (!host_commands())
            return outcome(EXIT_FAILED, REASON_HOST_TOOL);
        host.selected = p->selected;
        host.blocked = p->blocked;
        host.consent = p->consent;
        asked = changed = 1;
        goto plan;
    }
#ifndef SETUP_INF_ENGINE
    if (system_adapter.folder_due && p->request.operation != SETUP_UNINSTALL) {
        /* The folder and its entry in the registry change what a plan is made
         * from. Where nothing else has changed since the user saw the plan,
         * they are made first, and the plan again after them. */
        unsigned long observed = facts.observation, generation = facts.generation;
        enum setup_status locked;
        folder_hold.os_major = system_adapter.os_major;
        locked = real_lock(&folder_hold);
        if (locked == PORT_CONFLICT)
            return outcome(EXIT_REFUSED, REASON_CONCURRENT);
        if (locked != PORT_OK && locked != PORT_PENDING)
            return outcome(EXIT_FAILED, REASON_ACCESS);
        folder_held = 1;
        gathered = gather_diagnostics();
        if (gathered != PORT_OK)
            return fact_outcome(gathered);
        if (facts.observation != observed || facts.generation != generation)
            return outcome(EXIT_REFUSED, REASON_STALE);
        if (!real_folder_prepare(&system_adapter)) {
            worker_notice = REAL_FOLDER_NOT_MADE;
            return outcome(EXIT_FAILED, REASON_ACCESS);
        }
        system_adapter.folder_due = 0;
        host.selected = p->selected;
        host.blocked = p->blocked;
        host.consent = p->consent;
        agreed_work = plan_work(p);
        asked = changed = 1;
        goto plan;
    }
#endif
agreed:
    d.plan_digest = setup_plan_digest(p);
    d.displayed = p;
    d.observation = facts.observation;
    d.generation = facts.generation;
    d.request = p->request;
    d.selected = p->selected;
    d.consent = p->consent;
    d.accepted = 1;
    gate = setup_authorize(p, &d, facts.observation, facts.generation);
    if (gate != REASON_NONE)
        return outcome(EXIT_REFUSED, gate);
    /* A removal deletes the program the NT 4.0 retry would start. */
    if (FAMILY == SETUP_NT34 && system_adapter.os == OS_NT40 &&
        p->request.operation == SETUP_UNINSTALL)
        real_shell_retry(&system_adapter, 0);
    /* A change can also be undone before it ever waits for a restart. */
#ifndef SETUP_INF_ENGINE
    return undo_done(fits_apply(work, p, &d, 0));
#else
    return undo_done(setup_apply(&apply_port, work, p, &d));
#endif
}

unsigned long setup_provider_preview_digest(const struct setup_provider_preview *r)
{
    const unsigned long fields[] = {
        r->caller, r->session, r->operation, r->observation, r->generation,
        r->plan_digest, r->manifest, r->source, r->family, r->event.result,
        r->event.reason, r->event.selected, r->event.blocked, r->event.steps,
        r->event.restart, r->event.physical_access, r->continuation, r->blocked_count
    };
    unsigned long digest = 2166136261UL;
    unsigned i, j;
    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i)
        for (j = 0; j < 32; j += 8)
            digest = (digest ^ ((fields[i] >> j) & 255UL)) * 16777619UL;
    for (i = 0; i < sizeof(r->owner); ++i) {
        digest = (digest ^ (unsigned char)r->owner[i]) * 16777619UL;
        digest = (digest ^ (unsigned char)r->record_owner[i]) * 16777619UL;
    }
    for (i = 0; i < r->blocked_count && i < SETUP_LIMIT; ++i) {
        const struct setup_blocked_event *b = &r->blocked[i];
        const unsigned long target[] = { b->id, b->component, b->kind, b->reason, b->pending };
        unsigned k;
        for (k = 0; k < sizeof(target) / sizeof(target[0]); ++k)
            for (j = 0; j < 32; j += 8)
                digest = (digest ^ ((target[k] >> j) & 255UL)) * 16777619UL;
    }
    return digest;
}

static int preview_blocked_valid(const struct setup_provider_preview *reply)
{
    unsigned i, mask = 0;
    if (reply->blocked_count > SETUP_LIMIT)
        return 0;
    for (i = 0; i < reply->blocked_count; ++i) {
        const struct setup_blocked_event *b = &reply->blocked[i];
        if (b->id != i + 1 || !b->component || (b->component & ~CMP_PROVIDER_MASK) ||
            b->kind < OBJ_VALUE || b->kind > OBJ_KEY ||
            b->reason <= REASON_NONE ||
            (b->reason > REASON_LOADED && b->reason != REASON_OLD_PLATFORM_INPUT &&
             b->reason != REASON_HOST_ORDER) ||
            (b->pending != 0 && b->pending != 1))
            return 0;
        mask |= b->component;
    }
    return mask == reply->event.blocked;
}

static int preview_record_valid(const struct setup_provider_preview *reply)
{
    char path[SETUP_NAME];
    enum setup_preview_continuation expected = PREVIEW_NO_CONTINUATION;
    if (reply->event.reason == REASON_PENDING && reply->event.result == EXIT_DONE)
        expected = PREVIEW_OWNER_CONTINUATION;
    if (reply->event.reason == REASON_RECORD && reply->event.result == EXIT_REFUSED)
        expected = PREVIEW_INVALID_RECORD;
    if (reply->continuation != expected || reply->record_owner[sizeof(reply->record_owner)-1])
        return 0;
    if (expected == PREVIEW_NO_CONTINUATION)
        return !reply->record_owner[0];
    if (expected == PREVIEW_INVALID_RECORD && !reply->record_owner[0])
        return 1;
    return !lstrcmpiA(reply->record_owner, "WINHID") ||
           setup_provider_directory(system_adapter.system_root, reply->record_owner, path);
}

static struct setup_result media_list(void)
{
    static const char suffix[] = "\\AMD64\\SETUP.EXE";
    char image[SETUP_ROOT];
    static struct setup_provider_preview reply;
    unsigned i;
    const struct setup_event *event = &reply.event;
    static unsigned long next_session;
    unsigned long caller, session;
    enum setup_reason reason;
    struct setup_result result;
    unsigned length = lstrlenA(system_adapter.package_dir);

    if (args.request.mode != SETUP_PREVIEW || args.request.operation != SETUP_INSTALL)
        return outcome(EXIT_REFUSED, REASON_REQUEST);
    if (!provider_entry->manifest || !provider_entry->launch_list ||
        !length || length > sizeof(image) - sizeof(suffix))
        return outcome(EXIT_REFUSED, REASON_UNQUALIFIED);
    lstrcpyA(image, system_adapter.package_dir);
    lstrcpyA(image + length, suffix);
    real_zero(&reply, sizeof(reply));
    if (!next_session)
        next_session = GetTickCount();
    caller = reply.caller = GetCurrentProcessId();
    session = reply.session = ++next_session;
    reply.operation = args.request.operation;
    /* Native worker/session qualification is owed by S6. */
    reason = provider_entry->launch_list(&system_adapter, image, "/LIST", &reply);
    if (reason != REASON_NONE)
        return outcome(EXIT_REFUSED, reason);
    if (reply.version != SETUP_PROVIDER_PREVIEW_VERSION || reply.length != sizeof(reply) ||
        reply.family != SETUP_NT_X64 || reply.owner[sizeof(reply.owner) - 1] ||
        lstrcmpiA(reply.owner, provider_entry->manifest->id) ||
        reply.manifest != provider_entry->manifest->identity ||
        reply.source != provider_entry->manifest->source ||
        reply.caller != caller || reply.session != session ||
        reply.operation != args.request.operation || !reply.observation || !reply.plan_digest ||
        reply.reply_digest != setup_provider_preview_digest(&reply) ||
        (event->result != EXIT_DONE && event->result != EXIT_REFUSED &&
         event->result != EXIT_FAILED && event->result != EXIT_OWNER) ||
        event->reason < REASON_NONE ||
        (event->reason > REASON_LOADED && event->reason != REASON_OLD_PLATFORM_INPUT &&
         event->reason != REASON_HOST_ORDER) ||
        (event->selected & ~CMP_PROVIDER_MASK) || !preview_blocked_valid(&reply) ||
        event->steps > SETUP_LIMIT ||
        event->restart || event->physical_access || !preview_record_valid(&reply))
        return outcome(EXIT_REFUSED, REASON_REQUEST);
    clear_text();
    field("Plan: result ", setup_exit_code(event->result));
    field(", reason ", event->reason);
    field(", selected mask ", event->selected);
    field(", blocked mask ", event->blocked);
    field(", steps ", event->steps);
    append("\r\n");
    for (i = 0; i < reply.blocked_count; ++i)
        render_blocked(&reply.blocked[i]);
    render_plan_notice();
    if (show(0) != DISPLAY_OK)
        return outcome(EXIT_FAILED, REASON_ACCESS);
    result = outcome(event->result, event->reason);
    result.unresolved = event->blocked;
    lstrcpyA(result.other_owner, reply.record_owner);
    return result;
}

static int local_guidance_name(const char *name, unsigned size)
{
    unsigned i;
    for (i = 0; i < size; ++i) {
        if (!name[i])
            return i != 0;
        if (name[i] < ' ' || name[i] > '~')
            return 0;
    }
    return 0;
}

static void show_removal_command(const struct setup_snapshot *command)
{
    static const char suffix[] = "\\SETUP.EXE\" /UNINSTALL";
    struct setup_snapshot expected;
    char owner[SETUP_PROVIDER_ID];
    const char *bytes = (const char *)command->bytes;
    unsigned begin, end, i;
    if (command->type != SETUP_COMMAND || command->presence != STATE_PRESENT ||
        command->length <= sizeof(suffix) || command->length > sizeof(command->bytes) ||
        !local_guidance_name(bytes, command->length) ||
        (unsigned)lstrlenA(bytes) + 1 != command->length)
        return;
    end = command->length - sizeof(suffix);
    begin = end;
    while (begin && bytes[begin - 1] != '\\')
        --begin;
    if (end - begin >= sizeof(owner))
        return;
    for (i = 0; i < end - begin; ++i)
        owner[i] = bytes[begin + i];
    owner[i] = 0;
    if (!setup_provider_removal_command(system_adapter.system_root, owner, &expected) ||
        expected.length != command->length ||
        lstrcmpA(bytes, (const char *)expected.bytes))
        return;
    if (display.console) {
        append("Record owner: ");
        append(owner);
        append("\r\n");
    }
    append("Run later: ");
    append(display.console ? "\"SETUP.EXE\" /UNINSTALL" : bytes);
    append("\r\n");
}

static struct inf_setup_result modern;

/* What Setup changed in rdc-winwdm goes back with the last driver. Work that
 * is left for after a restart, or a record that cannot be read, may still
 * need the host. The claim comes before the reading. */
static void give_host_back(void)
{
    if ((host.asked || facts.host_note) &&
        real_host_claim(&system_adapter) && gather_diagnostics() == PORT_OK &&
        facts.inventory_complete && !facts.pending && !facts.concurrent &&
        (!facts.record_present || facts.record_valid) &&
        !real_host_give_back(&system_adapter))
        /* Draft */
        host_left = "rdc-winwdm's driver host still starts early. To change that, run HOSTCTL early off.\r\n";
}

#if !SETUP_NATIVE_WORKER
/* NT 4.0 starts nothing else of a logon until its RunOnce program has ended:
 * the program starts itself again to do the work and ends at once. 0 where no
 * second process runs, and this one does the work. */
static int hand_over(void)
{
    char image[SETUP_ROOT], line[SETUP_ROOT + 32];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HANDLE held;
    BOOL started;
    DWORD n = GetModuleFileNameA(NULL, image, sizeof(image));
    if (!n || n >= sizeof(image))
        return 0;
    wsprintfA(line, "\"%s\" /shellitems /nopause", image);
    real_zero(&si, sizeof(si));
    si.cb = sizeof(si);
    /* Held without write or delete sharing, so that the second process starts
     * from the file the first one is, also where files have no access list. */
    held = CreateFileA(image, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (held == INVALID_HANDLE_VALUE)
        return 0;
    started = CreateProcessA(image, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    CloseHandle(held);
    if (!started)
        return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}
#endif

/* SETUP /shellitems runs at the next logon, from the Startup group on NT 3.x
 * and from RunOnce on NT 4.0: a change that waits for that start is finished
 * there. 0 while it is not, with *result saying why; 2 when this run
 * finished one. */
static int finish_at_logon(struct setup_result *result)
{
    /* The result's rows lie in it: it lives until the program ends. */
    static struct setup_workspace *work;
    struct setup_resume r;
    int done = 1;
    enum setup_exit looked;

    if (FAMILY != SETUP_NT34)
        return 1;
    work = VirtualAlloc(NULL, sizeof(*work), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    system_adapter.request = &args.request;
    system_adapter.calibration_lock = real_setup_calibration_lock;
    system_adapter.calibration_store_lock = real_setup_calibration_store_lock;
    if (!work || real_ports(&system_adapter, &ports, &apply_port) != REASON_NONE)
        return system_adapter.os == OS_NT40 ? 3 : 1;
    apply_port.invalidate_calibration = real_setup_invalidate_calibration;
    apply_port.reserve_calibration = real_setup_calibration_reserve;
    setup_log_ports(&ports, system_adapter.system_root);
    /* The first Setup process of a boot learns which boot it is in here. */
    if (gather_diagnostics() != PORT_OK)
        return system_adapter.os == OS_NT40 ? 3 : 1;
#ifndef SETUP_INF_ENGINE
    /* Another Setup has the lock: the one that made this start, still at
     * work. Its record is not read, as that would refuse its next save. Not on
     * NT 4.0, where the value that brought this run is used up. */
    if (facts.concurrent && system_adapter.os < OS_NT40) {
        clear_text();
        append("Another Setup is running: this start leaves its work to the next logon.\r\n");
        (void)log_text();
        return 3;
    }
    if (system_adapter.os < OS_NT40) {
        /* The record is read with the lock held: a Setup that started
         * since the facts were read is not met in the middle of a save. */
        enum setup_status held = real_lock(&system_adapter);
        if (held != PORT_OK && held != PORT_PENDING)
            return 3;
        looked = setup_inspect(&apply_port, work, &r.displayed).code;
        real_unlock(&system_adapter);
    } else
#endif
    looked = setup_inspect(&apply_port, work, &r.displayed).code;
    if (r.displayed.sequence && setup_finishable(work)) {
        /* What the person asked for: the finishing run itself is silent. */
        int asked = work->saved.plan.request.mode == SETUP_INTERACTIVE;

        /* A removal takes minutes on a slow PC, and a click in Program Manager
         * meanwhile disturbs it: the window shows that Setup is at work. */
        if (work->saved.plan.request.operation == SETUP_UNINSTALL) {
            /* The last page tells of a removal. */
            setup_view.task = WT_REMOVE;
            if (system_adapter.os < OS_NT40 && asked)
                (void)setup_ui_window();
        }

        *result = finish_recorded(work, &r);
        /* The end of an installation: it also records that calibration is
         * still to be offered. A part that was blocked does not take the
         * offer from the touch screen that was installed. */
        if ((result->code == EXIT_DONE || setup_closed(work)) &&
            r.operation != SETUP_UNINSTALL &&
            real_setup_finish(&system_adapter, work, r.operation, asked)) {
            result->code = EXIT_RESTART;
            result->restart = 1;
        }
        /* A part that was blocked leaves the change closed as well: its shell
         * items are still to be made. */
        done = result->code == EXIT_DONE || setup_closed(work) ? 2 : 0;
        removal_done = result->code == EXIT_DONE && r.operation == SETUP_UNINSTALL;
        if (done)
            give_host_back();
    } else if (r.displayed.sequence) {
        /* This logon used RunOnce up before the restart of an undo: Setup
         * only makes it again then, and undoes nothing yet. */
        if (setup_undo_waits(work))
            (void)finish_recorded(work, &r);
        /* The shell items wait for the record, so that an open undo or a
         * cut-off removal does not get them back. */
        *result = outcome(EXIT_PENDING, REASON_PENDING);
        done = 0;
    } else if (system_adapter.os == OS_NT40) {
        /* Nothing to do here: nothing is shown, and the value that brought
         * this run stays only while the record could not be read. */
        if (looked == EXIT_DONE)
            real_shell_retry(&system_adapter, 0);
        done = 3;
    }
    if (done == 2)
        real_shell_retry(&system_adapter, 0);
    return done;
}

/* Set where the installed Setup runs: it moves itself aside when its turn
 * comes, so it can be the helper of its own removal. */
static int from_installed;

/* A change that asks for a restart cannot count on the user to run Setup
 * again. NT 4.0 has its RunOnce value; NT 3.x gets the Startup helper back.
 * The helper is the installed SETUP.EXE, so not for a removal that deletes it:
 * a running program cannot delete itself. A removal run from the installed
 * copy leaves that file in place (no write), and gets the helper. */
static void finish_later(const struct setup_result *result, const struct setup_plan *p)
{
    unsigned i;
    rerun_finishes = 0;
    if (FAMILY == SETUP_NT34 && system_adapter.os == OS_NT40 &&
        args.request.mode != SETUP_PREVIEW) {
        /* A removal deletes the program the value would name, and so does the
         * undo of a first installation. An undo that is done has nothing left
         * to finish, even where it asks for a restart. */
        if (p->request.operation == SETUP_UNINSTALL || result->undone)
            real_shell_retry(&system_adapter, 0);
        else if (result->restart) {
            real_shell_retry(&system_adapter, 1);
            setup_log_line("Registry: the RunOnce value that finishes after the restart was asked for");
        }
    }
    if (result->undone)
        return;
    for (i = 0; p->request.operation == SETUP_UNINSTALL && i < p->count; ++i)
        if (!from_installed && p->steps[i].action == STEP_WRITE &&
            p->steps[i].object.kind == OBJ_FILE &&
            !lstrcmpiA(p->steps[i].object.name, "RDCHID\\SETUP.EXE")) {
            rerun_finishes = FAMILY == SETUP_NT34 && system_adapter.os < OS_NT40 &&
                             result->restart;
            return;
        }
    if (FAMILY == SETUP_NT34 && system_adapter.os < OS_NT40 &&
        args.request.mode != SETUP_PREVIEW &&
        result->restart) {
        real_shell_finish_later(&system_adapter);
        setup_log_line("Shortcut: the Startup item that finishes after the restart was asked for");
#ifndef SETUP_INF_ENGINE
        /* No helper could be made: the result says to run Setup again. */
        if (real_shell_unreachable())
            rerun_finishes = 1;
#endif
    }
}

static int modern_log(void)
{
    if (valid_handle(display.log) && !log_text())
        return 0;
    /* The log heading has already named the system. */
    render_plan_notice();
    return 1;
}

static int modern_show(int question)
{
    enum setup_display shown = show(question);
    return shown == DISPLAY_OK ? 1 : shown == DISPLAY_CANCEL ? 0 : shown == DISPLAY_BACK ? 4 : -1;
}

static int modern_choose(int question, struct inf_setup_choice *c)
{
    struct setup_choice box;
    struct setup_serial_pick pick;
    enum setup_display shown;
    box.usable = CMP_SERIAL;
    box.selected = c->serial ? CMP_SERIAL : 0U;
    box.clicked = 0;
    box.absent = 0;
    box.recorded = c->serial_recorded ? CMP_SERIAL : 0U;
    box.screens = 1;
    box.devices = c->devices;
    box.untried = c->untried;
    box.untried_count = c->untried_count;
    setup_ui_copy(pick.choice, c->serial_choice, sizeof(pick.choice));
    box.serial = &pick;
    shown = show_choice(question, &box);
    if (shown != DISPLAY_CHANGED)
        return shown == DISPLAY_OK ? 1 : shown == DISPLAY_CANCEL ? 0 : shown == DISPLAY_TASK ? 3 : -1;
    c->serial = (box.selected & CMP_SERIAL) != 0;
    setup_ui_copy(c->serial_choice, pick.choice, sizeof(c->serial_choice));
    return 2;
}

/* Windows 2000 to 7: its own engine, which does not use PLAN and APPLY. */
static struct setup_result modern_setup(void)
{
    static struct inf_setup_ui ui = { clear_text, append, modern_log, modern_show, modern_choose,
                                      NULL, setup_log_describe, &setup_view, setup_ui_work,
                                      setup_ui_step, setup_ui_asks };
    struct setup_result result;
    if (display.console) {
        ui.choose = NULL;
        ui.view = NULL;
        ui.work = NULL;
        ui.step = NULL;
        ui.windows_asks = NULL;
    }
    /* Without a log nothing is read for it. */
    ui.detail = valid_handle(display.log) ? setup_log_line : NULL;
    inf_setup_run(&system_adapter, &args, &ui, &modern);
    ports.context = &system_adapter;
    /* The restart port asks what was requested. Set only now, so that the
     * engine runs as it did. */
    system_adapter.request = &args.request;
    real_fill_restart(&system_adapter, &ports.restart);
    result = outcome(modern.code, modern.reason);
    result.restart = modern.restart;
    source_explained = modern.explained;
    keep_test_mode = modern.keep_test_mode && args.request.mode != SETUP_PREVIEW;
    return result;
}

/* What the window says, which is what is left to do, and how the run ended. */
static void log_end(const struct setup_result *result, enum setup_exit exit_code)
{
    if (!internal_shown()) {
        render_plain_result(result->code, result->reason, result);
        append(modern.report);
        append(host_left);
        setup_log_lines("End: ", display.text);
    }
    setup_log_end(result->code, result->reason, setup_exit_code(exit_code), result->restart,
                  (GetTickCount() - run_began) / 1000UL);
}

/* The folder of this run (record 0050): the installed one, that of /DIR=, or
 * the default. 0 with the notice set when Setup cannot go on. */
static int folder_ready(void)
{
    int removal = args.request.operation == SETUP_UNINSTALL, going_on = args.recover || args.resume ||
                  args.verify || args.restore || args.shellitems;
    enum setup_folder_code why = real_folder_find(&system_adapter, removal || going_on);
    const char *named = args.folder[0] ? args.folder : system_adapter.install_dir;
    if (why == FOLDER_TAKEN && !removal && !going_on)
        why = real_folder_take(&system_adapter, args.folder[0] ? args.folder : NULL, 1);
    if (why == FOLDER_TAKEN)
        return 1;
    setup_view.folder_code = why;
    setup_ui_copy(setup_view.state.folder, named, sizeof(setup_view.state.folder));
    lstrcpyA(folder_notice, setup_folder_sentence(why));
    lstrcatA(folder_notice, "\r\n");
    if (lstrlenA(named) <= SETUP_FOLDER_LONGEST) {
        lstrcatA(folder_notice, "Folder: ");
        lstrcatA(folder_notice, named);
        lstrcatA(folder_notice, "\r\n");
    }
    worker_notice = folder_notice;
    return 0;
}

static void setup_entry(const struct setup_provider_entry *entry)
{
    struct setup_workspace *work = NULL;
    struct setup_plan *p = NULL;
    struct setup_step *steps = NULL;
    struct setup_result result;
    enum setup_exit exit_code;
    int opened = 0;
    int parsed, attempt = 0;
    int other_launch_image = 0, again = 0, items_left = 0;
    enum setup_reason admitted = REASON_NONE;

    provider_entry = entry;
    purge_taken = 0;
    has_ticks = finish_tried = finished_now = viewed = 0;
    setup_view.nothing_changed = 1;
    run_logged = 0;
    run_began = GetTickCount();
#if SETUP_NATIVE_WORKER
    /* Nothing is read or shown for a caller that is not a Setup session. */
    if (entry || !x64_worker_open(GetCommandLineA(), &args, &other_launch_image))
        ExitProcess(setup_exit_code(EXIT_REFUSED));
    parsed = 1;
#else
    if (entry)
        parsed = setup_parse_provider_args(GetCommandLineA(), FAMILY,
                    SETUP_CONSOLE || entry->role == PROVIDER_LIST_CHILD,
                    entry->role == PROVIDER_LIST_CHILD, &args);
    else
        parsed = setup_parse_args(GetCommandLineA(), FAMILY, SETUP_CONSOLE, &args);
    /* The console program is named only for a line it would take. */
    console_switch = !parsed && !entry && !SETUP_CONSOLE &&
                     setup_parse_args(GetCommandLineA(), FAMILY, 1, &console_args) ?
                     console_only(GetCommandLineA()) : NULL;
#endif
    if (entry && entry->role == PROVIDER_LIST_CHILD)
        args.nopause = 1;
    display.console = args.console;
    display.text = VirtualAlloc(NULL, TEXT_CAPACITY, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!display.text)
        ExitProcess(setup_exit_code(EXIT_FAILED));
    if (parsed) {
        if (!entry)
            setup_select(&args, 0, 0);
        opened = real_open(&system_adapter, FAMILY) == 0;
        /* The entry the user started, not the worker, decides this. */
        if (SETUP_NATIVE_WORKER)
            system_adapter.other_launch_image = other_launch_image;
    }
    if (opened && matches(&system_adapter, FAMILY))
        read_diagnostic_version();
    if (display.console)
        console_open();

    if (parsed && opened && matches(&system_adapter, FAMILY) && entry &&
        entry->role != PROVIDER_MEDIA_LAUNCHER) {
        system_adapter.request = &args.request;
        if (!entry->manifest || !entry->open ||
            !real_provider_record(&system_adapter, entry->manifest->id))
            admitted = REASON_UNQUALIFIED;
        else
            admitted = entry->open(&system_adapter, &ports, &apply_port,
                                   entry->role == PROVIDER_LIST_CHILD);
    }

#if !SETUP_NATIVE_WORKER
    monitor_due = 0;
    if (parsed && opened && !entry && args.shellitems && !args.detached &&
        system_adapter.os == OS_NT40 && matches(&system_adapter, FAMILY) && hand_over()) {
        real_close(&system_adapter);
        VirtualFree(display.text, 0, MEM_RELEASE);
        ExitProcess(setup_exit_code(EXIT_DONE));
    }
#endif
    if (!parsed)
        result = outcome(EXIT_REFUSED, REASON_REQUEST);
    else if (!opened || !matches(&system_adapter, FAMILY))
        result = outcome(EXIT_REFUSED, REASON_FAMILY);
    else if (admitted != REASON_NONE)
        result = outcome(EXIT_REFUSED, admitted);
    else if (entry && entry->role == PROVIDER_MEDIA_LAUNCHER)
        result = FAMILY == SETUP_NT_X64 ? media_list() : outcome(EXIT_REFUSED, REASON_FAMILY);
    else if (!entry && !folder_ready())
        result = outcome(EXIT_REFUSED, REASON_REQUEST);
    else if (!entry && FAMILY == SETUP_NT_X64 && !SETUP_NATIVE_WORKER) {
        /* The native worker does the work and has shown its result. Only a
         * session without a valid reply is reported below. */
        if (x64_launch(&system_adapter, &args, &result)) {
            real_close(&system_adapter);
            VirtualFree(display.text, 0, MEM_RELEASE);
            ExitProcess(setup_exit_code(result.code));
        }
        if (result.reason == REASON_SOURCE)
            worker_notice = "The 64-bit Setup program RDCH64.EXE is missing or does not match "
                            "SHA256.TXT. Extract the whole package again.\r\n";
        else if (result.reason == REASON_EVIDENCE || result.reason == REASON_REQUEST)
            worker_notice = "The 64-bit Setup program ended without a result. Run Setup again "
                            "to check the recorded state.\r\n";
    }
#ifndef SETUP_INF_ENGINE
    else if (args.shellitems && FAMILY == SETUP_NT34 && !real_shell_wait(&system_adapter)) {
        /* Nothing was read or changed: the next logon does it, without a
         * window now. */
        real_close(&system_adapter);
        VirtualFree(display.text, 0, MEM_RELEASE);
        ExitProcess(setup_exit_code(EXIT_DONE));
    }
#endif
    else if (!open_run_log(parsed)) {
        display.log_failed = 1;
        result = outcome(EXIT_FAILED, REASON_ACCESS);
    }
    else if (args.shellitems && (args.retry && (Sleep(RETRY_WAIT), 1),
             !(finished_at_logon = finish_at_logon(&result)))) {
        /* The item stays and the next logon tries again. */
    }
    else if (args.shellitems && finished_at_logon == 3) {
        /* At a logon with nothing for this run: no window. */
        real_close(&system_adapter);
        VirtualFree(display.text, 0, MEM_RELEASE);
        ExitProcess(setup_exit_code(EXIT_DONE));
    }
    else if (args.shellitems && finished_at_logon == 2 && system_adapter.os == OS_NT40) {
        /* Its Start menu needs no helper: RunOnce started this to finish. */
    }
    else if (args.shellitems) {
        enum setup_status status = real_shell_helper(&system_adapter);
        setup_log("Shortcut: the Start menu items", status == PORT_OK || status == PORT_NO_CHANGE ? ": OK" :
                  status == PORT_PENDING || status == PORT_DEFERRED ? ": left for later" : ": failed", NULL);
#ifndef SETUP_INF_ENGINE
        if (status == PORT_DEFERRED) {
            /* Not finished, and nothing to tell yet: the next logon goes on
             * and says so only with every item read back. */
            real_close(&system_adapter);
            VirtualFree(display.text, 0, MEM_RELEASE);
            ExitProcess(setup_exit_code(EXIT_DONE));
        }
#endif
        result = outcome(status == PORT_OK || status == PORT_NO_CHANGE ? EXIT_DONE :
                         status == PORT_PENDING ? EXIT_PENDING : EXIT_FAILED,
                         status == PORT_OK || status == PORT_NO_CHANGE ? REASON_NONE :
                         status == PORT_PENDING ? REASON_PENDING : REASON_UNQUALIFIED);
        result.unresolved = status == PORT_OK || status == PORT_NO_CHANGE ? 0 : CMP_COMMON;
    }
    else if (!entry && FAMILY != SETUP_NT34)
        result = modern_setup();
    else {
        system_adapter.request = &args.request;
        if (!entry) {
            system_adapter.calibration_lock = real_setup_calibration_lock;
            system_adapter.calibration_store_lock = real_setup_calibration_store_lock;
        }
        work = VirtualAlloc(NULL, sizeof(*work), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        p = VirtualAlloc(NULL, sizeof(*p), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (p)
            steps = VirtualAlloc(NULL, SETUP_LIMIT * sizeof(*steps),
                                    MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!work || !p || !steps)
            result = outcome(EXIT_FAILED, REASON_CAPACITY);
        else if (!entry && (admitted = real_ports(&system_adapter, &ports, &apply_port))
                 != REASON_NONE)
            result = outcome(EXIT_REFUSED, admitted);
        else {
            if (!entry) {
                apply_port.invalidate_calibration = real_setup_invalidate_calibration;
                apply_port.reserve_calibration = real_setup_calibration_reserve;
                setup_log_ports(&ports, system_adapter.system_root);
            }
            do {
                p->steps = steps;
                p->capacity = SETUP_LIMIT;
                result = run_setup(work, p);
#ifndef SETUP_INF_ENGINE
                if (!folder_release(result.code == EXIT_REFUSED && result.reason == REASON_STALE))
                    result = outcome(EXIT_FAILED, REASON_ACCESS);
#endif
                ++attempt;
                if (finished_earlier) {
                    finished_earlier = 0;
                    args.recover = args.resume = args.verify = 0;
                    attempt = 0;
                    continue;
                }
                if (!(attempt < 2 && args.request.mode == SETUP_INTERACTIVE &&
                      result.code == EXIT_REFUSED && result.reason == REASON_STALE))
                    break;
            } while (1);
        }
        if (!entry && args.request.mode != SETUP_PREVIEW)
            give_host_back();
        if (!entry && FAMILY == SETUP_NT34 && args.request.mode != SETUP_PREVIEW &&
            args.request.operation != SETUP_UNINSTALL &&
            (result.code == EXIT_DONE || result.code == EXIT_RESTART) &&
            apply_port.lock) {
            /* Under the lock, so that no other Setup removes the entry
             * between the look and the write. */
            enum setup_status lock = apply_port.lock(apply_port.context);
            if (lock == PORT_OK)
                real_uninstall_repair(&system_adapter);
            if (lock == PORT_OK || lock == PORT_PENDING)
                apply_port.unlock(apply_port.context);
        }
#ifndef SETUP_INF_ENGINE
        if (!entry && FAMILY == SETUP_NT34 && result.code == EXIT_DONE &&
            args.request.mode != SETUP_PREVIEW && args.request.operation != SETUP_UNINSTALL) {
            enum setup_status items = real_shell_repair(&system_adapter);
            if (items != PORT_NO_CHANGE)
                setup_log("Shortcut: the menu items that were missing", items == PORT_OK ? ": OK" : ": failed", NULL);
            if (items != PORT_NO_CHANGE && items != PORT_OK) {
                items_left = 1;
                setup_view.told = 0;
                worker_notice = "Not every menu item could be made. Close other programs, then run Setup again.\r\n";
            }
        }
#endif
        if (!entry && result.code == EXIT_DONE && args.request.mode != SETUP_PREVIEW &&
            args.request.operation != SETUP_UNINSTALL &&
            real_setup_finish(&system_adapter, work, args.request.operation,
                              args.request.mode == SETUP_INTERACTIVE)) {
            result.code = EXIT_RESTART;
            result.restart = 1;
        }
        if (items_left && result.code == EXIT_DONE) {
            result.code = EXIT_PENDING;
            result.unresolved |= CMP_COMMON;
        }
        if (!entry && FAMILY == SETUP_NT34 && result.code == EXIT_DONE &&
            args.request.mode != SETUP_PREVIEW && args.request.operation == SETUP_UNINSTALL)
            removal_done = 1;
        if (!entry) {
            from_installed = work && work->facts.launched_installed_setup;
            finish_later(&result, p);
        }
    }

#if !SETUP_NATIVE_WORKER
    if (removal_done)
        clear_folder(&result);
#endif
    /* A retry that finished nothing shows nothing; the next logon tries again. */
    if (args.retry && result.code != EXIT_DONE && result.code != EXIT_RESTART) {
        real_close(&system_adapter);
        VirtualFree(display.text, 0, MEM_RELEASE);
        ExitProcess(setup_exit_code(result.code));
    }
    exit_code = result.code;
    render_result(result.code, result.reason, &result);
    append(modern.report);
    if (result.reason == REASON_HOST_TOOL && host.command[0]) {
        append("HOSTCTL ");
        append(host.command);
        append(host.code < 0 ? " did not run to its end.\r\n" : " ended with exit code ");
        if (host.code >= 0) {
            number((unsigned)host.code);
            append(".\r\n");
        }
    }
    append(host_left);
    if (valid_handle(display.log)) {
        if (!log_text())
            display.log_failed = 1;
        log_end(&result, exit_code);
        setup_log_to(NULL);
        if (!CloseHandle(display.log))
            display.log_failed = 1;
    }
    if (!internal_shown()) {
        render_plain_result(result.code, result.reason, &result);
        append(modern.report);
    }
    append(host_left);
    if (valid_handle(display.log)) {
        if (!display.console) {
            append("Details are in ");
            append(system_adapter.log_path);
            append(".\r\n");
        }
    }
    if (result.retained && result.retained->kind == OBJ_FILE &&
        !lstrcmpiA(result.retained->name, "RDCHID\\SETUP.EXE")) {
        append("Retained object: ");
        append(result.retained->name);
        append("\r\n");
    } else if (!display.console && result.retained && setup_provider_retained_name(result.retained)) {
        append("Retained object: ");
        append(result.retained->name);
        append("\r\n");
    }
    show_removal_command(&result.removal_command);
    if (result.cleanup_notices && result.cleanup_count <= SETUP_LIMIT) {
        unsigned i;
        for (i = 1; i < result.cleanup_count; ++i) {
            const struct setup_cleanup_notice *notice = &result.cleanup_notices[i];
            if (!display.console && notice->object && setup_provider_retained_name(notice->object)) {
                append("Retained object: ");
                append(notice->object->name);
                append("\r\n");
            }
            show_removal_command(&notice->command);
        }
    }
    if (display.log_fallback > 0) {
        if (display.console)
            append("The default Setup log failed. Using the fallback Setup log in the Windows Temp directory.\r\n");
        else
            append("The default Setup log failed. Using the fallback Setup log.\r\n");
    } else if (display.log_fallback < 0) {
        append("The fallback Setup log could not be used.\r\n");
        append("Run RDCHCMD /log with a new file path to choose a Setup log.\r\n");
    }
    if (local_guidance_name(result.other_owner, sizeof(result.other_owner))) {
        char path[SETUP_NAME];
        int winhid = !lstrcmpiA(result.other_owner, "WINHID");
        int provider = setup_provider_directory(system_adapter.system_root, result.other_owner, path);
        if (winhid || provider) {
            append(result.reason == REASON_OWNER ? "Required owner: " : "Record owner: ");
            append(result.other_owner);
            append("\r\n");
            if (result.reason == REASON_OWNER && !result.recover_own) {
                append("Run this owner's removal first.\r\n");
            } else if (result.reason == REASON_PENDING || result.reason == REASON_RECORD) {
                if (!display.console && winhid) {
                    unsigned n = lstrlenA(system_adapter.system_root);
                    append(system_adapter.system_root);
                    if (n && system_adapter.system_root[n - 1] != '\\')
                        append("\\");
                    append("RDCHID\\Record\r\n");
                } else if (!display.console) {
                    append(path);
                    append("\r\n");
                }
                if (result.reason == REASON_PENDING)
                    append("Continue or recover through the entry that owns this record.\r\n");
            }
        }
    }
    if (result.reason == REASON_RECORD && !result.other_owner[0] &&
        (provider_entry || facts.peer_invalid)) {
        unsigned n = lstrlenA(system_adapter.system_root);
        append("Check the provider record locations.\r\n");
        if (!display.console) {
            append("HKLM\\" SETUP_PROVIDER_KEY "\r\n");
            append(system_adapter.system_root);
            if (n && system_adapter.system_root[n - 1] != '\\')
                append("\\");
            append(SETUP_PROVIDER_DIR "\r\n");
        }
    }
    if (result.recover_own && work) {
        char path[SETUP_NAME];
        if (work->saved.plan.provider.owner[0] &&
            setup_provider_directory(system_adapter.system_root, work->saved.plan.provider.owner, path))
            pending_command(path, "/RECOVER");
        else
            pending_command(system_adapter.install_dir, "/RECOVER");
    }
    if (display.log_failed) {
        append("The Setup log could not be completed.\r\n");
        if (result.code != EXIT_FAILED) {
            field("Result ", setup_exit_code(EXIT_FAILED));
            field(", reason ", REASON_ACCESS);
            append("\r\n");
        }
        exit_code = EXIT_FAILED;
    }
    if (!display.console) {
        /* The window's Finish page holds the result and, with it, the restart
         * question. */
        int offer = !entry && result.restart && result.code != EXIT_REFUSED &&
                    args.request.mode == SETUP_INTERACTIVE && ports.restart.request;
        int answered;
        unsigned t;
        /* The 64-bit worker cannot start its own run again. */
        setup_view.can_retry = !entry && !SETUP_NATIVE_WORKER;
        setup_view.rerun = !entry && result.code == EXIT_RESTART && result.restart && rerun_finishes;
        /* The engine reports every undo as a run that failed; one the user
         * chose did what it should. What stayed of it is told. */
        setup_view.undone = !entry && setup_view.task == WT_UNDO && result.code == EXIT_FAILED &&
                            result.reason == REASON_RECOVERY && result.undone && !result.kept_components;
        /* Nothing of that run was on the computer: no part is named. */
        if (setup_view.undone && result.undone == 2)
            setup_view.plan.items = 0;
        for (t = 0; setup_view.undone && result.targets && t < result.target_count; ++t)
            if (!result.targets[t].blocked_id && result.targets[t].reason != REASON_NONE)
                setup_view.undone = 2;
        if (setup_view.undone && display.log_failed)
            setup_view.undone = 2;
        if (!entry && FAMILY == SETUP_NT34 && setup_view.undone != 1)
            setup_early_result(&result);
        answered = display.overflow ? -1 : setup_ui_finish(display.text, exit_code, result.reason, offer,
                                                           valid_handle(display.log) ? system_adapter.log_path : NULL);
        again = answered == 2;
        if (answered < 0) {
            exit_code = EXIT_FAILED;
            render_result(EXIT_FAILED, REASON_ACCESS, NULL);
            render_plain_result(EXIT_FAILED, REASON_ACCESS, NULL);
            show(0);
        } else if (answered == 1 && ports.restart.request(ports.context) != PORT_OK) {
            clear_text();
            append("Restart Windows manually.\r\n");
            if (show(0) == DISPLAY_ERROR)
                exit_code = EXIT_FAILED;
        }
    } else if (show(0) == DISPLAY_ERROR) {
        exit_code = EXIT_FAILED;
        render_result(EXIT_FAILED, REASON_ACCESS, NULL);
        render_plain_result(EXIT_FAILED, REASON_ACCESS, NULL);
        show(0);
    } else if (!entry && result.restart && result.code != EXIT_REFUSED &&
        args.request.mode == SETUP_INTERACTIVE && ports.restart.request) {
        enum setup_display shown;

        clear_text();
        append("Restart Windows now?\r\n");
        shown = show(1);
        if (shown == DISPLAY_ERROR)
            exit_code = EXIT_FAILED;
        if (shown == DISPLAY_OK && ports.restart.request(ports.context) != PORT_OK) {
            clear_text();
            append("Restart Windows manually.\r\n");
            if (show(0) == DISPLAY_ERROR)
                exit_code = EXIT_FAILED;
        }
    } else if (display.console && !args.nopause) {
        clear_text();
        append("Press Enter to close Setup.\r\n");
        if (write_text(display.out)) {
            char input[8];
            DWORD read;
            read_console(input, sizeof(input), &read, 0);
        } else
            exit_code = EXIT_FAILED;
    }

#if SETUP_NATIVE_WORKER
    /* The exit status is the same result. A launcher that has gone away
     * changes nothing here. */
    x64_worker_reply(exit_code, &result, display.planned ? &display.plan : NULL);
#endif
#if !SETUP_NATIVE_WORKER
    /* Whatever this run did: the run at logon that finishes an installation
     * may only make its shell items. Not after a removal, which leaves no
     * item, not before a restart and not silently. */
    monitor_due = FAMILY == SETUP_NT34 && opened && !entry && exit_code == EXIT_DONE &&
                  !result.restart && args.request.mode == SETUP_INTERACTIVE &&
                  /* The retry finishes after the Startup group was read; NT 4.0 alone
                   * has it. */
                  !(args.retry && system_adapter.os != OS_NT40) &&
                  args.request.operation != SETUP_UNINSTALL && !removal_done &&
                  real_shell_monitor(&system_adapter);
#endif
    if (p)
        VirtualFree(p, 0, MEM_RELEASE);
    if (steps)
        VirtualFree(steps, 0, MEM_RELEASE);
    if (work)
        VirtualFree(work, 0, MEM_RELEASE);
    if (opened)
        real_close(&system_adapter);
#if !SETUP_NATIVE_WORKER
    /* After Setup's lock is gone, which the program takes for work in hand. */
    if (monitor_due)
        start_monitor();
#endif
    if (!display.console)
        setup_ui_close();
#if !SETUP_NATIVE_WORKER
    if (again)
        run_again();
#endif
    VirtualFree(display.text, 0, MEM_RELEASE);
    ExitProcess(setup_exit_code(exit_code));
}

void WINAPI RdcSetupEntry(void)
{
#ifdef SETUP_PROVIDER_ENTRY
    extern const struct setup_provider_entry SETUP_PROVIDER_ENTRY;
    setup_entry(&SETUP_PROVIDER_ENTRY);
#else
    setup_entry(NULL);
#endif
}
