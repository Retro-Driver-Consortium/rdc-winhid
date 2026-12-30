/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
/* The NT 3.x Setup build sets this in setupreal.h from its FAMILY. */
#ifndef SETUP_INF_ENGINE
#define SETUP_SAVE_RETRY
#endif
#include "setupreal.h"
#include "infsetup.h"
#include "setupx64.h"

static jmp_buf finished;
static const char *command;
static unsigned code, creates, opens, seeked, flushes, writes, dialogs, seen;
static int fail_root, fail_initial, fail_final, fail_output, fail_dialog, preview_plan;
static unsigned shell_reads, desktop_reads, port_calls, link_count, next_previous;
static unsigned kept_fake;              /* components with a kept newer file */
static unsigned kept_shown;             /* a dialog told of it */
static int is_modern, reparse_log, deny_security, fact_pending, record_refused;
static int fact_concurrent;
static int existing_file, redirect_drive, reparse_parent, bad_header, ntfs;
static int empty_log;
static unsigned parent_opens, protected_creates;
static unsigned fresh_logs, log_slots;
static int remember_logs, missing_temp, check_ancestors, fail_regather;
static int temp_refused, temp_made, temp_private;
static unsigned parent_live, parent_mismatch, admission_checks;
static DWORD destination_flags, ancestor_rights, log_rights;
static unsigned numbered_attempts, occupied_numbered;
static int stock_acls, stock_windows_acl, foreign_owner, everyone_log, inherit_creator;
static int different_volume, stop_numbered, protected_dacl, legacy_dacl;
static unsigned continued;
static int transaction_pending, recovery_refused, missing_control, missing_inventory;
static int followed_parent, followed_log;
static enum setup_family entry_family;
static int route_offered, missing_export, denied_token, unknown_arch;
static unsigned inf_opens;
static DWORD version_override;
static int host_mode_on(void);
static unsigned host_races;
static void note_host_apply(void);
static int host_ready(void);
static unsigned launches, native_opens, native_reads, decisions, writer_locks, decision_questions;
static int takeover_prompt;
static unsigned worker_sessions;
static int worker_answer, worker_asked;
static char ownership_prompt[256];
static const char takeover_warning[] =
    "The I2C touch pad, touch screen and keyboard will stop working until the restarts finish. Do another pointer and keyboard work?";
static int bad_view, allow_child, bad_worker, peer_pending, accepted, bad_guidance;
static int shell_summary, shell_restart, nothing_recorded, retained_launch, launched_installed;
/* A change over an installed record, and how often it was applied. */
static int upgrade_plan, upgrades;
static int removal_clears;             /* finishing it leaves nothing installed */
static int items_left;                 /* the removal left items to clear away */
/* The record between two runs, as setupapply.c keeps it on NT 3.x: the first
 * run leaves it open until the restart, with the observation that the shell
 * items waited. Whoever goes on with it closes it and gets that observation
 * once more, although the helper may have made the items since. A part that
 * was blocked closes it with EXIT_PENDING. */
static struct { int on, open, blocked, removal, undo; unsigned selected, note, items; } between;
static enum setup_operation launched_operation;
/* The gathering that reads another recorded choice, as a second Setup. */
static unsigned changed_record;
static unsigned alone_until;            /* only CMP_PS2 is recorded so far */
static unsigned alone_from;             /* and from this look on, not 0 */
static const struct setup_object summary_item = {
    OBJ_SHELL, "Program Manager\\RDC WinHID", "Read Me"
};
static const struct setup_object unsafe_retained = { OBJ_FILE, "Keep\r\nprivate", "" };
static const struct setup_object private_retained = { OBJ_FILE, "C:\\private\\SETUP.EXE", "" };
static char worker_image[SETUP_ROOT], worker_switch[SETUP_ROOT], displayed_plan[1024];
static char last_path[SETUP_ROOT], output[4096], logged[4096], preview_output[1024], resumed[1024];

#define LOG_HANDLE ((HANDLE)1)
#define OUT_HANDLE ((HANDLE)2)
#define DIR_HANDLE ((HANDLE)4)
#define WINDOWS_HANDLE ((HANDLE)5)
#define TEMP_HANDLE ((HANDLE)6)
#define CHECK(x) do { if (!(x)) { ++failures; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static LPSTR WINAPI fake_command(void) { return (LPSTR)command; }
static void WINAPI fake_exit(UINT value) { code = value; longjmp(finished, 1); }
static HANDLE WINAPI fake_std(DWORD which)
{
    return which == STD_OUTPUT_HANDLE ? OUT_HANDLE : accepted ? (HANDLE)7 : INVALID_HANDLE_VALUE;
}

/* Owned by Administrators, and full access for them and SYSTEM alone. */
static int admins_only(const SECURITY_ATTRIBUTES *security)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = NULL, system = NULL, owner = NULL;
    PACL acl = NULL;
    BOOL present = FALSE, defaulted;
    ACCESS_ALLOWED_ACE *ace;
    unsigned i, seen_sids = 0;
    int ok = security && security->lpSecurityDescriptor && !security->bInheritHandle &&
        AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                 0, 0, 0, 0, 0, 0, &admins) &&
        AllocateAndInitializeSid(&nt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &system) &&
        GetSecurityDescriptorOwner(security->lpSecurityDescriptor, &owner, &defaulted) &&
        owner && EqualSid(owner, admins) &&
        GetSecurityDescriptorDacl(security->lpSecurityDescriptor, &present, &acl, &defaulted) &&
        present && acl && acl->AceCount == 2;
    for (i = 0; ok && i < 2; ++i) {
        ok = GetAce(acl, i, (LPVOID *)&ace) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
             ace->Mask == FILE_ALL_ACCESS;
        if (ok)
            seen_sids |= EqualSid(&ace->SidStart, admins) ? 1 : EqualSid(&ace->SidStart, system) ? 2 : 4;
    }
    if (admins)
        FreeSid(admins);
    if (system)
        FreeSid(system);
    return ok && seen_sids == 3;
}

static BOOL WINAPI fake_create_directory(LPCSTR path, LPSECURITY_ATTRIBUTES security)
{
    if (!missing_temp || temp_refused || strcmp(path, "C:\\WINNT\\Temp")) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    missing_temp = 0;
    ++temp_made;
    temp_private = admins_only(security);
    return TRUE;
}

/* The running program, as the hand-over holds it. */
#define IMAGE_HANDLE ((HANDLE)(unsigned long)0x5E70)
static int image_held;

static HANDLE WINAPI fake_create(LPCSTR path, DWORD access, DWORD share,
                                 LPSECURITY_ATTRIBUTES security, DWORD disposition,
                                 DWORD attr, HANDLE template_file)
{
    unsigned bit;
    (void)template_file;
    if (disposition == OPEN_EXISTING && !strcmp(path, "C:\\WINNT\\RDCHID\\SETUP.EXE")) {
        image_held = access == GENERIC_READ && share == FILE_SHARE_READ;
        return IMAGE_HANDLE;
    }
    (void)share;
    /* Setup reads the log that holds the name in the root. */
    if (disposition == OPEN_EXISTING && access == GENERIC_READ &&
        !strcmp(path, "C:\\RDCHINST.LOG"))
        return LOG_HANDLE;
    if (disposition == OPEN_EXISTING) {
        ++parent_opens;
        if (missing_temp && !strcmp(path, "C:\\WINNT\\Temp"))
            return INVALID_HANDLE_VALUE;
        bit = !strcmp(path, "C:\\") ? 1 :
              !strcmp(path, "C:\\WINNT") ? 2 :
              !strcmp(path, "C:\\WINNT\\Temp") ? 4 : 0;
        if (check_ancestors) {
            if (!bit || (parent_live & bit) || parent_live != bit - 1 ||
                attr != (FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT))
                ++parent_mismatch;
            parent_live |= bit;
        }
        if (bit == 2)
            followed_parent = !(attr & FILE_FLAG_OPEN_REPARSE_POINT);
        return bit == 4 ? TEMP_HANDLE : bit == 2 ? WINDOWS_HANDLE : DIR_HANDLE;
    }
    if (check_ancestors) {
        bit = !strcmp(path, "C:\\RDCHINST.LOG") ? 1 : 7;
        if (parent_live != bit)
            ++parent_mismatch;
        destination_flags = attr;
        followed_log = !(attr & FILE_FLAG_OPEN_REPARSE_POINT);
    }
    if (security && security->lpSecurityDescriptor && !security->bInheritHandle) {
        const SECURITY_DESCRIPTOR *sd = security->lpSecurityDescriptor;
        ++protected_creates;
        if (disposition == CREATE_NEW && (sd->Control & 0x1000))
            ++protected_dacl;
        if (disposition == CREATE_NEW && !(sd->Control & 0x1000))
            ++legacy_dacl;
    }
    ++opens;
    creates = disposition;
    strcpy(last_path, path);
    if (fail_root && !strcmp(path, "C:\\RDCHINST.LOG")) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    if (!strncmp(path, "C:\\WINNT\\Temp\\RDCH00", sizeof("C:\\WINNT\\Temp\\RDCH00") - 1)) {
        ++numbered_attempts;
        if (stop_numbered || numbered_attempts <= occupied_numbered) {
            SetLastError(stop_numbered ? ERROR_ACCESS_DENIED : ERROR_FILE_EXISTS);
            return INVALID_HANDLE_VALUE;
        }
    }
    if (remember_logs && disposition == CREATE_NEW) {
        bit = !strcmp(path, "C:\\RDCHINST.LOG") ? 1 :
              !strcmp(path, "C:\\WINNT\\Temp\\RDCHINST.LOG") ? 2 :
              !strcmp(path, "C:\\WINNT\\Temp\\RDCH0001.LOG") ? 4 :
              !strcmp(path, "C:\\WINNT\\Temp\\RDCH0002.LOG") ? 8 : 0;
        if (!bit || (log_slots & bit)) {
            SetLastError(bit ? ERROR_FILE_EXISTS : ERROR_PATH_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
        log_slots |= bit;
        ++fresh_logs;
    }
    if (existing_file && disposition == CREATE_NEW) {
        SetLastError(ERROR_FILE_EXISTS);
        return INVALID_HANDLE_VALUE;
    }
    SetLastError(existing_file ? ERROR_ALREADY_EXISTS : NO_ERROR);
    return LOG_HANDLE;
}

static DWORD WINAPI fake_full(LPCSTR path, DWORD size, LPSTR full, LPSTR *part)
{
    if (strlen(path) >= size)
        return 0;
    strcpy(full, path);
    *part = strrchr(full, '\\');
    if (*part)
        ++*part;
    return (DWORD)strlen(full);
}

static BOOL WINAPI fake_info(HANDLE file, LPBY_HANDLE_FILE_INFORMATION info)
{
    memset(info, 0, sizeof(*info));
    if (check_ancestors && file == LOG_HANDLE) {
        ++admission_checks;
        if (parent_live != 7)
            ++parent_mismatch;
    }
    info->dwFileAttributes = file == LOG_HANDLE ?
        (reparse_log && !followed_log ? 0x400UL : FILE_ATTRIBUTE_NORMAL) :
        FILE_ATTRIBUTE_DIRECTORY |
        (reparse_parent && (!check_ancestors ||
         (file == WINDOWS_HANDLE && !followed_parent)) ? 0x400UL : 0);
    info->dwVolumeSerialNumber = different_volume && file == LOG_HANDLE ? 8 : 7;
    info->nNumberOfLinks = file == LOG_HANDLE ? link_count : 1;
    return TRUE;
}

static DWORD WINAPI fake_temp(DWORD size, LPSTR path)
{
    (void)size;
    lstrcpyA(path, "C:\\Redirected\\");
    return lstrlenA(path);
}

static UINT WINAPI fake_drive(LPCSTR path)
{
    (void)path;
    return DRIVE_FIXED;
}

static DWORD WINAPI fake_device(LPCSTR drive, LPSTR path, DWORD size)
{
    (void)drive; (void)size;
    lstrcpyA(path, redirect_drive ? "\\??\\C:\\Elsewhere" : "\\Device\\HarddiskVolume1");
    return lstrlenA(path) + 1;
}

static BOOL WINAPI fake_read(HANDLE file, LPVOID buffer, DWORD size, LPDWORD count,
                              LPOVERLAPPED overlap)
{
    static const char title[] = "RDC WinHID Setup\r\n";
    (void)overlap;
    if (file == (HANDLE)7 && accepted && size >= 3) {
        static const char prompt[] = "Enter Y to accept.\r\n";
        size_t length = strlen(output);
        if (length >= sizeof(prompt) - 1 &&
            !strcmp(output + length - (sizeof(prompt) - 1), prompt))
            ++decision_questions;
        memcpy(buffer, takeover_prompt && decision_questions > 1 ? "N\r\n" : "Y\r\n", 3);
        *count = 3;
        return TRUE;
    }
    if (file != LOG_HANDLE || size != sizeof(title) - 1)
        return FALSE;
    if (empty_log) {
        *count = 0;
        return TRUE;
    }
    memcpy(buffer, title, size);
    if (bad_header)
        ((char *)buffer)[0] = '?';
    *count = size;
    return TRUE;
}

static BOOL WINAPI fake_security(HANDLE, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR,
                                 DWORD, LPDWORD);

static DWORD WINAPI fake_type(HANDLE file)
{
    return file == LOG_HANDLE || file == DIR_HANDLE || file == WINDOWS_HANDLE ||
           file == TEMP_HANDLE ? FILE_TYPE_DISK : FILE_TYPE_UNKNOWN;
}

static BOOL WINAPI fake_close(HANDLE file)
{
    unsigned bit = file == DIR_HANDLE ? 1 :
                   file == WINDOWS_HANDLE ? 2 : file == TEMP_HANDLE ? 4 : 0;
    if (file == IMAGE_HANDLE) {
        image_held = 0;
        return TRUE;
    }
    if (check_ancestors && bit) {
        if (!(parent_live & bit))
            ++parent_mismatch;
        parent_live &= ~bit;
    }
    return bit || file == LOG_HANDLE;
}
static DWORD WINAPI fake_seek(HANDLE file, LONG distance, PLONG high, DWORD origin)
{
    if (file == LOG_HANDLE && !distance && high && origin == FILE_END)
        ++seeked;
    return 0;
}

static BOOL WINAPI fake_flush(HANDLE file)
{
    if (check_ancestors && !flushes && parent_live != 7)
        ++parent_mismatch;
    ++flushes;
    return file == LOG_HANDLE && !fail_initial && (!fail_final || flushes == 1);
}

static BOOL WINAPI fake_write(HANDLE file, LPCVOID data, DWORD length,
                              LPDWORD written, LPOVERLAPPED overlap)
{
    char *dest = file == LOG_HANDLE ? logged : output;
    size_t end = strlen(dest);
    (void)overlap;
    if (file == OUT_HANDLE && ++writes == (unsigned)fail_output)
        return FALSE;
    if (end + length >= sizeof(output))
        return FALSE;
    memcpy(dest + end, data, length);
    dest[end + length] = 0;
    *written = length;
    return TRUE;
}

static int WINAPI fake_dialog(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);

static int newer_reported, native_version_mode;
static unsigned native_version_reads, native_build;

static LONG WINAPI fake_native_version(OSVERSIONINFOW *v)
{
    ++native_version_reads;
    if (native_version_mode < 0 || v->dwOSVersionInfoSize != sizeof(*v))
        return -1;
    v->dwMajorVersion = 10;
    v->dwMinorVersion = 0;
    v->dwBuildNumber = native_build;
    return 0;
}

static BOOL WINAPI fake_wow64(HANDLE process, BOOL *wow)
{
    (void)process;
    *wow = FALSE;
    return TRUE;
}

static FARPROC WINAPI fake_resolve_export(HMODULE module, LPCSTR name)
{
    if (!strcmp(name, "RtlGetVersion"))
        return native_version_mode ? (FARPROC)fake_native_version : NULL;
    if (!strcmp(name, "IsWow64Process"))
        return (FARPROC)fake_wow64;
    return GetProcAddress(module, name);
}

static DWORD WINAPI fake_version(void)
{
    if (version_override)
        return version_override;
    if (newer_reported)
        return (9200UL << 16) | (2UL << 8) | 6;
    if (entry_family == SETUP_NT_X64)
        return (3790UL << 16) | (2UL << 8) | 5;
    return is_modern ? (2195UL << 16) | 5 : (1381UL << 16) | 4;
}

static void WINAPI fake_system_info(LPSYSTEM_INFO info)
{
    memset(info, 0, sizeof(*info));
    info->wProcessorArchitecture = unknown_arch ? 99 : entry_family == SETUP_NT_X64 ? 9 :
                                   PROCESSOR_ARCHITECTURE_INTEL;
}

static UINT WINAPI fake_windows(LPWSTR path, UINT cap)
{
    (void)cap;
    lstrcpyW(path, L"C:\\WINNT");
    return 8;
}

static DWORD WINAPI fake_module(HMODULE module, LPWSTR path, DWORD cap)
{
    (void)module; (void)cap;
    if (retained_launch) {
        /* Program Manager runs the retained item from the install folder. */
        lstrcpyW(path, L"C:\\WINNT\\RDCHID\\SETUP.EXE");
        return 24;
    }
    lstrcpyW(path, L"C:\\Media\\SETUP.EXE");
    return 18;
}

static BOOL WINAPI fake_volume(LPCSTR root, LPSTR label, DWORD label_size,
                               LPDWORD serial, LPDWORD max_name, LPDWORD flags,
                               LPSTR fs, DWORD fs_size)
{
    (void)root; (void)label; (void)label_size; (void)max_name; (void)fs_size;
    if (flags)
        *flags = ntfs ? FILE_PERSISTENT_ACLS : 0;
    if (serial)
        *serial = 7;
    if (fs)
        lstrcpyA(fs, ntfs ? "NTFS" : "FAT");
    return TRUE;
}

static LONG WINAPI fake_registry(HKEY base, LPCWSTR name, DWORD options,
                                 REGSAM access, PHKEY key)
{
    (void)base; (void)name; (void)options; (void)access;
    ++shell_reads;
    *key = (HKEY)3;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_query(HKEY key, LPCWSTR name, LPDWORD reserved,
                              LPDWORD type, LPBYTE data, LPDWORD bytes)
{
    (void)key; (void)name; (void)reserved; (void)bytes;
    *type = REG_SZ;
    lstrcpyW((LPWSTR)data, route_offered ? L"explorer.exe" : L"progman.exe");
    *bytes = (lstrlenW((LPCWSTR)data) + 1) * sizeof(WCHAR);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_key_close(HKEY key) { (void)key; return ERROR_SUCCESS; }
static HWND WINAPI fake_window(LPCSTR cls, LPCSTR title)
{
    (void)cls; (void)title;
    ++desktop_reads;
    return route_offered && !strcmp(cls, "Shell_TrayWnd") ? (HWND)1 : NULL;
}

#pragma comment(lib, "advapi32.lib")
#define GetVersion fake_version
#define GetProcAddress fake_resolve_export
#define GetSystemInfo fake_system_info
#define GetWindowsDirectoryW fake_windows
#define GetModuleFileNameW fake_module
#define GetVolumeInformationA fake_volume
#define RegOpenKeyExW fake_registry
#define RegQueryValueExW fake_query
#define RegCloseKey fake_key_close
#define FindWindowA fake_window
#define append append_path
#include "../realsys.c"
#undef append

#define FILL_STUB(name, type) \
    void name(struct real_system *s, type *p) { (void)s; (void)p; ++port_calls; }
FILL_STUB(real_fill_registry, struct setup_registry_port)
FILL_STUB(real_fill_services, struct setup_services_port)
FILL_STUB(real_fill_files, struct setup_files_port)
FILL_STUB(real_fill_stores, struct setup_apply_port)
FILL_STUB(real_fill_shell, struct setup_shell_port)
FILL_STUB(real_fill_trigger, struct setup_apply_port)
FILL_STUB(real_fill_agent, struct setup_ports)
FILL_STUB(real_registry_backups, const struct real_registry_backups)
#undef FILL_STUB

/* A restart port only for the cases that ask for one. It refuses as
 * portrestart.c's does, when the adapter does not say what was requested. */
static int restart_wanted, restarts, restarts_refused;
static int keep_wanted;                 /* the engine's plan needs Test Mode kept on */
static char finished_page[4096];
static enum setup_status fixture_restart(void *context)
{
    const struct real_system *s = context;
    if (!s->request || s->request->mode != SETUP_INTERACTIVE) {
        ++restarts_refused;
        return PORT_FAILURE;
    }
    ++restarts;
    return PORT_OK;
}
void real_fill_restart(struct real_system *s, struct setup_restart_port *p)
{
    (void)s;
    ++port_calls;
    if (restart_wanted)
        p->request = fixture_restart;
}

void real_fill_apply_core(struct real_system *s, struct setup_apply_port *a,
                          const struct setup_ports *p)
{
    (void)s; (void)a; (void)p;
    ++port_calls;
}

/* The engine of Windows 2000 to 7: one plan page, one answer. */
void inf_setup_run(struct real_system *s, const struct setup_args *a,
                   const struct inf_setup_ui *ui, struct inf_setup_result *r)
{
    (void)s; (void)a;
    memset(r, 0, sizeof(*r));
    ++inf_opens;
    r->code = EXIT_REFUSED;
    r->reason = denied_token ? REASON_ACCESS : missing_export ? REASON_UNQUALIFIED : REASON_NONE;
    if (r->reason)
        return;
    ui->clear();
    ui->text("Modern plan\r\n");
    if (!ui->log()) {
        r->code = EXIT_FAILED;
        return;
    }
    if (ui->show(0) < 0) {
        r->code = EXIT_FAILED;
        return;
    }
    r->code = restart_wanted ? EXIT_RESTART : EXIT_DONE;
    r->restart = restart_wanted;
    r->keep_test_mode = keep_wanted;
    strcpy(r->report, "Modern report\r\n");
}

int real_setup_access(const struct real_system *s, struct setup_system *f)
{
    (void)s; (void)f;
    return !denied_token;
}

static int fixture_open(struct real_system *s, enum setup_family family)
{
    return real_open(s, family);
}

/* The real lock makes a mutex owned by Administrators, which a test run
 * without that right cannot: it would not take the lock at all. */
static enum setup_status fixture_lock(void *ctx)
{
    (void)ctx;
    return PORT_OK;
}

static void fixture_unlock(void *ctx)
{
    (void)ctx;
}

#define real_lock fixture_lock
#define real_unlock fixture_unlock
#include "../setupreal.c"
#undef real_lock
#undef real_unlock

/* The record is read only through the table the facts are gathered with. */
static const struct setup_ports *gathered_through;
static unsigned tables_apart;

enum setup_status real_gather_facts(struct real_system *s, const struct setup_ports *p,
                                    struct setup_system *f)
{
    gathered_through = p;
    ++seen;
    if (retained_launch) {
        launched_installed = !s->other_launch_image && !lstrcmpiA(s->package_dir, s->install_dir);
        launched_operation = s->request->operation;
    }
    if (fact_pending)
        return PORT_PENDING;
    if (fail_regather && seen == 2)
        return PORT_FAILURE;
    if (preview_plan) {
        f->control_set = !missing_control;
        f->inventory_complete = !missing_inventory;
        f->pending = transaction_pending;
    }
    if (fact_concurrent)
        f->concurrent = 1;
    if (between.on) {
        f->pending = between.open;
        f->host_note = between.note;
    }
    if (host_mode_on()) {
        f->control_set = f->inventory_complete = 1;
        f->touch_route = f->hosted_claims_known = f->host_class = 1;
        f->hosted_early = f->hosted_ready = f->host_present = host_ready();
        f->host_fix = host_ready() || (host_races && seen > 2) ? 0 : HOST_REGISTER | HOST_EARLY;
        return PORT_OK;
    }
    if (record_refused) {
        f->record_present = 1;
        f->inventory_complete = 1;
        f->control_set = 1;
        f->root = "C:\\Private";
    }
    if (next_previous) {
        f->record_present = f->record_valid = 1;
        f->recorded_components = seen == (int)changed_record || seen <= (int)alone_until ||
                                 (alone_from && seen >= (int)alone_from) ? CMP_PS2 : next_previous;
        f->exact_routes = s->request->previous == next_previous ? 0 : 1;
        f->kept_components = kept_fake;
    }
    if (removal_clears && !next_previous) {
        f->record_present = f->record_valid = 0;
        f->recorded_components = f->kept_components = 0;
    }
    return preview_plan ? PORT_OK : PORT_FAILURE;
}

static struct setup_result fake_apply(const struct setup_apply_port *p,
                                     struct setup_workspace *w, const struct setup_plan *plan,
                                     const struct setup_decision *d)
{
    struct setup_result r = { 0 };
    tables_apart += p->targets != gathered_through;
    if (host_mode_on()) {
        note_host_apply();
        r.code = EXIT_RESTART;
        return r;
    }
    if (upgrade_plan) {
        ++upgrades;
        r.code = EXIT_DONE;
        r.unresolved = items_left ? CMP_COMMON : 0;
        return r;
    }
    if (!plan->provider.owner[0])
        return setup_apply(p, w, plan, d);
    ++writer_locks;
    ++decisions;
    r.code = EXIT_FAILED;
    if (d->request.operation == SETUP_UNINSTALL &&
        setup_authorize(plan, d, plan->observation, plan->generation) == REASON_NONE)
        r.code = EXIT_DONE;
    if (bad_guidance == 3) {
        static struct setup_cleanup_notice notices[2];
        static const struct setup_object device = { OBJ_DEVICE, "PCI\\VEN_1234&DEV_4321\\PRIVATEINSTANCE", "" };
        r.retained = &device;
        setup_provider_removal_command("C:\\WINNT", "FIXTURE", &r.removal_command);
        notices[0].object = &device;
        notices[0].command = r.removal_command;
        setup_provider_removal_command("C:\\WINNT", "OTHER", &notices[1].command);
        r.cleanup_notices = notices;
        r.cleanup_count = 2;
    } else if (bad_guidance) {
        r.retained = bad_guidance == 1 ? &unsafe_retained : &private_retained;
        r.removal_command.presence = STATE_PRESENT;
        r.removal_command.type = SETUP_COMMAND;
        r.removal_command.length = sizeof("C:\\private");
        strcpy((char *)r.removal_command.bytes, "C:\\private");
    }
    if (bad_guidance == 4) {
        r.code = EXIT_FAILED;
        r.reason = REASON_RECOVERY;
        r.recover_own = r.prompt_interrupted = 1;
    }
    return r;
}

static int summary_phase;
static int recorded_quiet;             /* the recorded change was unattended */
static struct setup_result fake_inspect(const struct setup_apply_port *p,
                                        struct setup_workspace *w, struct setup_stamp *stamp)
{
    struct setup_result r = { 0 };
    if (between.on) {
        stamp->sequence = stamp->checksum = between.open;
        if (!between.open)
            return r;
        memset(&w->saved.plan, 0, sizeof(w->saved.plan));
        w->saved.plan.request.operation = between.removal ? SETUP_UNINSTALL : SETUP_INSTALL;
        w->saved.plan.selected = w->saved.plan.request.selected = between.selected;
        w->active = 0;
        /* undo 1: its restart is still to come, 2: it has happened. */
        w->facts.boot = 7;
        w->progress[0].boot = between.undo == 1 ? 7 : 6;
        for (w->progress[0].phase = 1; between.undo ? !setup_reversing(w) : !setup_finishable(w); ++w->progress[0].phase)
            ;
        /* The second undo phase is the one that waits for a restart. */
        w->progress[0].phase += between.undo != 0;
        r.code = EXIT_PENDING;
        r.reason = REASON_PENDING;
        return r;
    }
    if (nothing_recorded) {
        stamp->sequence = stamp->checksum = 0;
        r.code = EXIT_DONE;
        r.reason = REASON_NONE;
        return r;
    }
    if (shell_summary) {
        /* A recorded transaction left by an earlier run. */
        memset(&w->saved.plan, 0, sizeof(w->saved.plan));
        w->saved.plan.request.operation = SETUP_INSTALL;
        w->saved.plan.request.mode = recorded_quiet ? SETUP_UNATTENDED : SETUP_INTERACTIVE;
        w->saved.plan.request.selected = CMP_HIDI;
        w->active = 0;
        w->progress[0].phase = summary_phase;
        stamp->sequence = stamp->checksum = 1;
        r.code = EXIT_DONE;
        return r;
    }
    if (!peer_pending)
        return setup_inspect(p, w, stamp);
    stamp->sequence = stamp->checksum = 0;
    r.reason = REASON_PENDING;
    strcpy(r.other_owner, peer_pending == 2 ? "WINHID" : "OTHER");
    return r;
}

static struct setup_result fake_continue(const struct setup_apply_port *p,
                                         struct setup_workspace *w, const struct setup_resume *d)
{
    static struct setup_target_result rows[2];
    struct setup_result r = { 0 };
    ++continued;
    if (!shell_summary && !between.on)
        return setup_continue(p, w, d);
    memset(rows, 0, sizeof(rows));
    rows[0].step_id = 1;
    rows[0].status = PORT_PENDING;
    rows[0].reason = REASON_UNQUALIFIED;
    rows[0].shell_item = &summary_item;
    rows[1].step_id = 2;
    rows[1].status = PORT_OK;
    rows[1].shell_item = &summary_item;
    r.code = EXIT_DONE;
    r.unresolved = CMP_COMMON;
    r.targets = rows;
    r.target_count = 2;
    if (shell_restart) {
        /* NT 3.x: the items are made at the logon after the restart. */
        r.code = EXIT_RESTART;
        r.unresolved = 0;
        r.restart = 1;
        return r;
    }
    if (between.undo) {
        /* As setupapply.c in the same boot: nothing changes. */
        r.code = EXIT_FAILED;
        r.reason = REASON_RECOVERY;
        r.restart = 1;
        return r;
    }
    if (between.on) {
        while (!setup_closed(w))
            ++w->progress[0].phase;
        between.open = 0;
        if (removal_clears)
            next_previous = 0;
        if (between.blocked) {
            r.code = EXIT_PENDING;
            r.reason = REASON_CLASS;
        }
    }
    return r;
}

/* The check box of the plan window: how often it was offered, whether it was
 * ticked then, the clicks still to come and what each plan was asked for. */
static unsigned serial_clicks, port_picks, box_last;
static int swap_blocked;
static unsigned box_purges, box_offers, box_clicks, box_ticks, box_plans[4], box_plan_count, box_bad;
#define CHECK_BOX(x) (box_bad |= !(x))
/* A click on the PS/2 row, during which another Setup writes a removal. */
#define FIXTURE_PS2 902
static int removal_click;

static char host_commands_run[80];
static unsigned host_mode, host_runs, host_fails, host_given_back, host_applied, host_note, host_busy;

static void fake_plan(const struct setup_system *f, const struct setup_request *r,
                      struct setup_plan *p)
{
    p->request = *r;
    if (r->purge)
        ++box_purges;
    if (box_plan_count < 4)
        box_plans[box_plan_count++] = r->selected;
    if (f->concurrent) {
        p->result = EXIT_REFUSED;
        p->reason = REASON_CONCURRENT;
        return;
    }
    if (f->provider) {
        p->preview = r->mode == SETUP_PREVIEW;
        p->result = peer_pending && !p->preview ? EXIT_PENDING : EXIT_DONE;
        p->reason = peer_pending ? REASON_PENDING : REASON_NONE;
        strcpy(p->other_owner, f->pending_owner);
        strcpy(p->provider.owner, f->provider->id);
        p->count = !p->preview && !peer_pending && r->operation == SETUP_UNINSTALL;
        return;
    }
    if (swap_blocked) {
        /* The installed part was cleared and the ticked one cannot go in. */
        p->request.previous = CMP_PS2;
        p->request.selected = CMP_HIDI;
        p->preview = 0;
        p->result = EXIT_PENDING;
        p->selected = 0;
        p->blocked_count = 1;
        p->count = 1;
        memset(p->steps, 0, sizeof(*p->steps));
        p->steps[0].action = STEP_WRITE;
        p->steps[0].component = CMP_PS2;
        return;
    }
    if (upgrade_plan) {
        p->preview = r->mode == SETUP_PREVIEW;
        p->result = EXIT_DONE;
        p->selected = CMP_HIDI;
        p->count = 1;
        memset(p->steps, 0, sizeof(*p->steps));
        p->steps[0].action = STEP_WRITE;
        p->steps[0].component = CMP_HIDI;
        return;
    }
    if (host_mode) {
        p->preview = r->mode == SETUP_PREVIEW;
        p->result = EXIT_RESTART;
        p->selected = r->selected & CMP_HOSTED;
        p->count = 1;
        memset(p->steps, 0, sizeof(*p->steps));
        p->steps[0].action = STEP_WRITE;
        p->steps[0].component = CMP_HOSTED;
        return;
    }
    if (takeover_prompt) {
        p->preview = 0;
        p->result = EXIT_DONE;
        p->selected = p->consent = CMP_HIDI;
        p->count = 1;
        memset(p->steps, 0, sizeof(*p->steps));
        p->steps[0].action = STEP_WRITE;
        p->steps[0].component = CMP_HIDI;
        p->steps[0].object.kind = OBJ_START;
        strcpy(p->steps[0].object.name, takeover_prompt == 1 ? "plathidi" : "Other");
        p->steps[0].ownership = 1;
        p->steps[0].intended.presence = STATE_PRESENT;
        p->steps[0].intended.type = SETUP_DWORD;
        p->steps[0].intended.length = 4;
        p->steps[0].intended.bytes[0] = 4;
        return;
    }
    if (between.on && !between.open) {
        p->preview = 0;
        p->result = EXIT_DONE;
        return;
    }
    if (shell_summary || between.on) {
        p->preview = 0;
        p->result = EXIT_PENDING;
        p->reason = REASON_PENDING;
        p->recovery_required = 1;
        return;
    }
    p->preview = 1;
    p->result = recovery_refused || record_refused || f->exact_routes ? EXIT_REFUSED : EXIT_DONE;
    p->reason = recovery_refused ? REASON_RECOVERY : record_refused ? REASON_RECORD :
                f->exact_routes ? REASON_EVIDENCE : REASON_NONE;
}

/* The second process of a logon run, and the programs it starts. */
static int second_runs;
static unsigned handed_over;
/* The status program's start. */
static unsigned monitor_starts;
static DWORD WINAPI fake_image(HMODULE module, LPSTR path, DWORD size)
{
    (void)module;
    lstrcpynA(path, "C:\\WINNT\\RDCHID\\SETUP.EXE", (int)size);
    return (DWORD)lstrlenA(path);
}
static BOOL WINAPI fake_start(LPCSTR image, LPSTR line, LPSECURITY_ATTRIBUTES a,
                              LPSECURITY_ATTRIBUTES b, BOOL inherit, DWORD flags, LPVOID env,
                              LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi)
{
    (void)a; (void)b; (void)inherit; (void)env; (void)dir; (void)si;
    ZeroMemory(pi, sizeof(*pi));
    if (image && !strcmp(image, "C:\\WINNT\\RDCHID\\RDCHMON.EXE")) {
        /* Not while Setup still holds its lock. */
        if (!line && !flags)
            ++monitor_starts;
        return TRUE;
    }
    /* A second process that does not run of itself does no work. */
    if (!image_held || flags || strcmp(image, "C:\\WINNT\\RDCHID\\SETUP.EXE") || !second_runs || !line || strcmp(line, "\"C:\\WINNT\\RDCHID\\SETUP.EXE\" /shellitems /nopause"))
        return FALSE;
    ++handed_over;
    return TRUE;
}

static unsigned slept;
static VOID WINAPI fake_sleep(DWORD ms)
{
    if (ms >= 1000)
        ++slept;
}
#define Sleep fake_sleep
#define GetModuleFileNameA fake_image
#define CreateProcessA fake_start
#define real_open fixture_open
#define FAMILY entry_family
#define GetFileInformationByHandle fake_info
#define GetCommandLineA fake_command
#define ExitProcess fake_exit
#define GetStdHandle fake_std
#define CreateFileA fake_create
#define CreateDirectoryA fake_create_directory
#define GetFullPathNameA fake_full
#define GetTempPathA fake_temp
#define GetDriveTypeA fake_drive
#define QueryDosDeviceA fake_device
#define GetKernelObjectSecurity fake_security
static BOOL WINAPI fake_console_mode(HANDLE h, LPDWORD mode)
{
    *mode = ENABLE_LINE_INPUT;
    return h == (HANDLE)7;
}

#define ReadFile fake_read
#define GetConsoleMode fake_console_mode
#define GetFileType fake_type
#define CloseHandle fake_close
#define SetFilePointer fake_seek
#define FlushFileBuffers fake_flush
#define WriteFile fake_write
#define DialogBoxParamA fake_dialog
#define display display_dialog
#define SendDlgItemMessageA fake_rows
/* The fixture's answer for a tick of the I2C row. */
#define FIXTURE_I2C 901
/* The wizard's window: its requests are answered as the dialogs were. */
#define setupwiz_show fake_wizard
#define setupwiz_close fake_wizard_close
#define setupwiz_window fake_wizard_window
#define setupwiz_icon fake_wizard_icon
/* The two serial lists: port first, then controller. */
static char combo_rows[2][12][16];
#include "../setupui.h"
static int combo_count[2], combo_at[2];
static LRESULT WINAPI fake_rows(HWND dialog, int item, UINT message, WPARAM w, LPARAM l)
{
    int list = item == IDC_SETUP_CONTROLLER;
    (void)dialog;
    if (item == IDC_SETUP_PORT || item == IDC_SETUP_CONTROLLER) {
        if (message == CB_ADDSTRING && combo_count[list] < 12)
            lstrcpynA(combo_rows[list][combo_count[list]++], (const char *)l, 16);
        if (message == CB_SETCURSEL)
            combo_at[list] = (int)w;
        if (message == CB_GETCURSEL)
            return combo_at[list];
        if (message == CB_GETLBTEXTLEN)
            return (int)strlen(combo_rows[list][w]);
        if (message == CB_GETLBTEXT)
            strcpy((char *)l, combo_rows[list][w]);
        return 0;
    }
    return 0;
}
static unsigned checked_boxes;  /* a bit for each control from IDC_SETUP_SERIAL */
static UINT WINAPI fake_checked(HWND dialog, int control)
{
    (void)dialog;
    return (checked_boxes >> (control - IDC_SETUP_SERIAL)) & 1;
}
#define IsDlgButtonChecked fake_checked
#include "../setupui.c"
#include "../../../win32/setupwiz/wizflow.c"
#undef IsDlgButtonChecked
#undef SendDlgItemMessageA
#undef display

/* The rows come from the facts, which this fixture fakes; the pages' own
 * reading of rows is checked on rows made here. */
void setup_device_rows(const struct setup_system *system, unsigned selected, struct setup_devices *out)
{
    (void)system; (void)selected;
    out->count = 0;
}

/* Two devices of one model read apart by their instances; a device alone,
 * and one of another model, show none. */
static int devices_twins(void)
{
    struct setup_choice choice;
    struct dialog view;
    static struct setupwiz_row rows[SETUPWIZ_ROWS];
    static struct setup_devices devs;
    unsigned i;

    memset(&choice, 0, sizeof(choice));
    memset(&view, 0, sizeof(view));
    memset(&devs, 0, sizeof(devs));
    view.choice = &choice;
    choice.devices = &devs;
    choice.screens = 1;
    devs.count = 3;
    for (i = 0; i < devs.count; ++i) {
        devs.row[i].kind = DEVICE_USB_SCREEN;
        devs.row[i].found = 1;
        strcpy(devs.row[i].name, "panel");
        /* The page leaves the revision out. */
        strcpy(devs.row[i].hardware_id, i == 2 ? "USB\\B" : i ? "USB\\A&REV_0200" : "USB\\A&REV_0100");
        sprintf(devs.row[i].instance, "USB\\X\\PORT%u", i);
    }
    return devices_rows(&view, rows, SETUPWIZ_ROWS) == 3 && strstr(rows[0].detail, "USB\\X\\PORT0") &&
           strstr(rows[1].detail, "USB\\X\\PORT1") && !strstr(rows[2].detail, "PORT2") &&
           strcmp(rows[0].detail, rows[1].detail);
}

/* The lists show a port given on the command line beside COM1 to COM4, start
 * at the choice, and write it back with its baud rate kept. */
static int serial_lists(void)
{
    struct setup_serial_pick pick = { "COM7 9600 elo" };
    combo_count[0] = combo_count[1] = 0;
    fill_lists(NULL, pick.choice);
    if (combo_count[0] != 5 || combo_count[1] != 10 || combo_at[0] != 4 || combo_at[1] != 1 ||
        strcmp(combo_rows[0][4], "COM7") || !read_lists(NULL, &pick) || strcmp(pick.choice, "COM7 9600 elo"))
        return 0;
    combo_at[0] = 2;
    combo_at[1] = 1;
    if (!read_lists(NULL, &pick) || strcmp(pick.choice, "COM3 9600 elo"))
        return 0;
    combo_at[0] = 1;
    combo_at[1] = 2;
    if (!read_lists(NULL, &pick) || strcmp(pick.choice, "COM2 mtouch"))
        return 0;
    combo_count[0] = combo_count[1] = 0;
    fill_lists(NULL, "COM3");
    strcpy(pick.choice, "COM3");
    return combo_count[0] == 4 && combo_at[0] == 2 && combo_at[1] == 0 && read_lists(NULL, &pick) &&
           !strcmp(pick.choice, "COM3 auto");
}

/* The page's rows and serial lists become a choice with the parts that
 * differ. */
static int devices_changes(void)
{
    struct setup_serial_pick pick = { "COM1 auto" };
    struct setup_choice choice;
    struct dialog view;
    static struct setupwiz_row rows[SETUPWIZ_ROWS];
    static struct setup_devices devs;
    static const enum setup_device_kind kinds[] = {
        DEVICE_PS2, DEVICE_I2C, DEVICE_USB_PAD, DEVICE_USB_SCREEN
    };
    unsigned i;

    memset(&choice, 0, sizeof(choice));
    memset(&view, 0, sizeof(view));
    memset(&devs, 0, sizeof(devs));
    view.choice = &choice;
    view.text = (char *)"";
    choice.serial = &pick;
    choice.devices = &devs;
    choice.usable = CMP_PS2 | CMP_HIDI | CMP_SERIAL | CMP_PAD;
    choice.selected = CMP_PS2;
    choice.absent = CMP_HOSTED;
    devs.count = 4;
    for (i = 0; i < devs.count; ++i) {
        devs.row[i].kind = kinds[i];
        strcpy(devs.row[i].name, "device");
    }
    devs.row[0].found = devs.row[0].selected = devs.row[0].can_leave = 1;
    devs.row[2].found = devs.row[2].can_leave = 1;
    strcpy(devs.row[0].hardware_id, "ACPI\\X&Rev_01");
    strcpy(devs.row[0].driver, "i8042prt");
    combo_count[0] = combo_count[1] = 0;
    fill_lists(NULL, pick.choice);
    checked_boxes = 0;
    for (i = 0; i < devs.count; ++i)
        planned[i] = devs.row[i].selected != 0;
    /* A found device is headed by its kind; the ID is written in capitals
     * without the revision. An I2C device cannot be detected here; a kind
     * Windows has none of is greyed. */
    if (devices_rows(&view, rows, SETUPWIZ_ROWS) != 4 || !rows[0].enabled || !rows[0].on ||
        strcmp(rows[0].name, "PS/2 touch pad or mouse") ||
        !strstr(rows[0].detail, "ACPI\\X  -  i8042prt") || !rows[1].enabled || rows[1].state[0] ||
        !rows[2].enabled || strcmp(rows[3].state, "Not found") || rows[3].enabled ||
        devices_changed(NULL, &view))
        return 0;
    devices_toggle(&view, 0, 0);
    devices_toggle(&view, 1, 1);
    devices_toggle(&view, 2, 1);
    if (devices_changed(NULL, &view) != 1 || choice.selected != (CMP_HIDI | CMP_PAD) ||
        choice.clicked != (CMP_PS2 | CMP_HIDI | CMP_PAD))
        return 0;
    for (i = 0; i < devs.count; ++i)
        planned[i] = devs.row[i].selected != 0;
    checked_boxes = 1u;
    combo_at[0] = 1;
    if (devices_changed(NULL, &view) != 1 || choice.clicked != CMP_SERIAL ||
        strcmp(pick.choice, "COM2 auto"))
        return 0;
    /* The same port and controller written another way is no change. */
    strcpy(pick.choice, "COM2");
    if (devices_changed(NULL, &view))
        return 0;
    /* Windows 2000 to 7: the engine's rows as they are; a tick changes its row
     * only, also that of a screen Windows serves. */
    choice.screens = 1;
    choice.usable = CMP_SERIAL;
    choice.selected = CMP_SERIAL;
    strcpy(pick.choice, "COM2 auto");
    devs.row[1].kind = devs.row[3].kind = DEVICE_USB_SCREEN;
    devs.row[1].found = devs.row[3].found = 1;
    devs.row[1].can_leave = devs.row[3].can_leave = 1;
    devs.row[1].selected = devs.row[3].selected = 0;
    devs.row[1].windows_screen = devs.row[3].windows_screen = 1;
    for (i = 0; i < devs.count; ++i)
        planned[i] = devs.row[i].selected != 0;
    checked_boxes = 1u;
    devices_toggle(&view, 1, 1);
    return devices_rows(&view, rows, SETUPWIZ_ROWS) == 4 && rows[1].on && !rows[3].on &&
           !strcmp(rows[1].state, "Found") && !strcmp(rows[1].name, "USB touch screen") &&
           devices_changed(NULL, &view) == 1 && choice.selected == CMP_SERIAL && !choice.clicked;
}

static int WINAPI fake_dialog(HINSTANCE module, LPCSTR resource, HWND owner,
                              DLGPROC proc, LPARAM param)
{
    const struct dialog *view = (const struct dialog *)param;
    (void)module; (void)resource; (void)owner; (void)proc;
    lstrcpynA(output, view->text, sizeof(output));
    ++dialogs;
    kept_shown |= strstr(view->text, "could not put back an earlier driver file") != NULL;
    if (view->choice) {
        CHECK_BOX(!view->choice->screens &&
                  view->choice->clicked == (box_offers ? box_last : 0U));
        box_ticks |= (unsigned)((view->choice->selected & CMP_HIDI) != 0) << box_offers++;
        if (port_picks) {
            /* COM2 in the list of ports, with everything else as it is. */
            --port_picks;
            combo_count[0] = combo_count[1] = 0;
            fill_lists(NULL, view->choice->serial->choice);
            combo_at[0] = 1;
            CHECK_BOX(read_lists(NULL, view->choice->serial));
            box_last = CMP_SERIAL;
            return IDC_SETUP_PORT;
        }
        if (serial_clicks) {
            --serial_clicks;
            box_last = CMP_SERIAL;
            return IDC_SETUP_SERIAL;
        }
        if (removal_click) {
            removal_click = 0;
            between.on = between.open = between.removal = 1;
            between.selected = CMP_HIDI;
            box_last = CMP_PS2;
            return FIXTURE_PS2;
        }
        box_last = CMP_HIDI;
        if (box_clicks) {
            --box_clicks;
            return FIXTURE_I2C;
        }
    }
    if (takeover_prompt && view->question && !strstr(view->text, "Continue?"))
        lstrcpynA(ownership_prompt, view->text, sizeof(ownership_prompt));
    if (strstr(view->text, "finished."))
        lstrcpynA(finished_page, view->text, sizeof(finished_page));
    if (strstr(view->text, "Plan: result ") || strstr(view->text, "Modern plan"))
        lstrcpynA(preview_output, view->text, sizeof(preview_output));
    if (strstr(view->text, "Continue?")) {
        lstrcpynA(displayed_plan, view->text, sizeof(displayed_plan));
        if (view->question)
            ++decision_questions;
        if (accepted && view->question)
            return IDOK;
    }
    if (view->question && strstr(view->text, " the recorded transaction?"))
        lstrcpynA(resumed, view->text, sizeof(resumed));
    if (shell_summary && view->question && strstr(view->text, " the recorded transaction?"))
        return IDOK;
    if (restart_wanted && view->question && strstr(view->text, "Restart Windows now?"))
        return IDOK;
    return fail_dialog == (int)dialogs ? -1 : IDCANCEL;
}

/* The user of the Devices page: Next, or Cancel where nothing is asked. */
static int cancel_page;
static int fake_wizard(const struct setupwiz_request *r)
{
    static const struct { int control; unsigned component; } parts[] = {
        { FIXTURE_I2C, CMP_HIDI }, { IDC_SETUP_SERIAL, CMP_SERIAL },
        { FIXTURE_PS2, CMP_PS2 }
    };
    struct dialog view;
    struct setup_choice *choice = NULL;
    unsigned i;
    int got;

    memset(&view, 0, sizeof(view));
    if (r->devices) {
        view = *(const struct dialog *)r->devices->context;
        choice = view.choice;
    } else {
        view.text = (char *)r->text;
        view.question = r->question;
    }
    got = fake_dialog(NULL, NULL, NULL, NULL, (LPARAM)&view);
    if (got == -1)
        return SETUPWIZ_ERROR;
    if (r->kind == SETUPWIZ_FINISH) {
        if (!r->restart)
            return SETUPWIZ_OK;
        view.text = (char *)"Restart Windows now?\r\n";
        view.question = 1;
        got = fake_dialog(NULL, NULL, NULL, NULL, (LPARAM)&view);
        return got == IDOK ? SETUPWIZ_RESTART : got == -1 ? SETUPWIZ_ERROR : SETUPWIZ_OK;
    }
    if (got == IDOK)
        return SETUPWIZ_OK;
    if (got == IDCANCEL)
        return choice && !view.question && !cancel_page ? SETUPWIZ_OK : SETUPWIZ_CANCEL;
    if (!choice)
        return SETUPWIZ_ERROR;
    if (got == IDC_SETUP_PORT) {
        choice->clicked = CMP_SERIAL;
        return SETUPWIZ_CHANGE;
    }
    for (i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i)
        if (got == parts[i].control) {
            choice->selected ^= parts[i].component;
            choice->clicked = parts[i].component;
            return SETUPWIZ_CHANGE;
        }
    return SETUPWIZ_ERROR;
}

static void fake_wizard_close(void) {}
static HWND fake_wizard_window(void) { return NULL; }
static void fake_wizard_icon(HWND dialog) { (void)dialog; }

#define setup_plan(f, r, p) fake_plan(f, r, p)
#define setup_apply fake_apply
#define setup_inspect fake_inspect
#define setup_continue fake_continue
int real_setup_calibration_reserve(struct setup_calibration *record, unsigned long generation)
{
    record->generation = generation;
    record->stage = 1;
    return 1;
}

enum setup_status real_setup_calibration_lock(struct real_system *r, int enter)
{
    (void)r;
    (void)enter;
    return PORT_OK;
}

enum setup_status real_setup_calibration_store_lock(int enter)
{
    (void)enter;
    return PORT_OK;
}

int real_setup_invalidate_calibration(void *context)
{
    (void)context;
    return 1;
}

static unsigned setup_finishes;
static int finish_interactive = -1;
static unsigned uninstall_repairs;
void real_uninstall_repair(struct real_system *r)
{
    (void)r;
    ++uninstall_repairs;
}

int real_setup_finish(struct real_system *r,
                      struct setup_workspace *w, enum setup_operation operation, int interactive)
{
    (void)r;
    (void)w;
    (void)operation;
    finish_interactive = interactive;
    ++setup_finishes;
    return 0;
}
static unsigned shell_helpers, shell_finishers;
static int shell_retry = -1;           /* the last order to the NT 4.0 retry */
void real_shell_retry(struct real_system *r, int on)
{
    (void)r;
    shell_retry = on;
}
enum setup_status real_shell_finish_later(struct real_system *r)
{
    (void)r;
    ++shell_finishers;
    return PORT_OK;
}
#ifndef SETUP_INF_ENGINE
static int later_unreachable;
int real_shell_unreachable(void)
{
    return later_unreachable;
}
#endif
static int monitor_made;               /* the installation has its Startup item */
int real_shell_monitor(struct real_system *r)
{
    (void)r;
    return monitor_made;
}
static int dialog_left; /* A Program Manager dialog that stays open. */
int real_shell_wait(struct real_system *r)
{
    (void)r;
    return !dialog_left;
}
static int items_deferred; /* The item run left work to the next logon. */
enum setup_status real_shell_helper(struct real_system *r)
{
    ++shell_helpers;
    if (items_deferred) {
        r->shell_work_kind = 2;
        r->shell_result = PORT_DEFERRED;
        return PORT_DEFERRED;
    }
    if (between.on) {
        ++between.items;
        r->shell_result = PORT_OK;
        return PORT_OK;
    }
    r->shell_work_kind = 2;
    r->shell_result = PORT_PENDING;
    return PORT_PENDING;
}
static int host_mode_on(void) { return host_mode != 0; }
static int host_ready(void) { return host_runs >= 2 && host_runs != host_fails; }

void real_fill_host(struct real_system *s)
{
    (void)s;
}

/* rdc-winwdm's HOSTCTL: the commands asked for, and the answer of one. */
int real_host_run(const struct real_system *s, const char *arguments)
{
    (void)s;
    lstrcatA(host_commands_run, arguments);
    lstrcatA(host_commands_run, ";");
    return ++host_runs == host_fails ? 2 : 0;
}

int real_host_claim(const struct real_system *s) { (void)s; return !host_busy; }

int real_host_note(unsigned note)
{
    host_note = note;
    lstrcatA(host_commands_run, "note;");
    return 1;
}

int real_host_give_back(struct real_system *s)
{
    (void)s;
    ++host_given_back;
    return 1;
}
/* The installed folder: what is left in it, and whether it was removed. */
static int setup_left;
static unsigned folder_removals;
/* Whether the file left is the package's own. */
static int left_is_ours;
void real_delete_same(const char *path, const char *same_as)
{
    (void)path; (void)same_as;
    if (left_is_ours)
        setup_left = 0;
}
static DWORD WINAPI fake_attributes(LPCSTR path)
{
    (void)path;
    return setup_left ? FILE_ATTRIBUTE_NORMAL : (DWORD)-1;
}
static BOOL WINAPI fake_remove_directory(LPCSTR path)
{
    (void)path;
    ++folder_removals;
    return TRUE;
}
static BOOL WINAPI fake_current_directory(LPCSTR path)
{
    (void)path;
    return TRUE;
}
#define GetFileAttributesA fake_attributes
#define RemoveDirectoryA fake_remove_directory
#define SetCurrentDirectoryA fake_current_directory
/* Saved calibrations are another test's (tcalkeep.c): nothing here touches
 * this PC's registry or takes the setup lock. */
int calkeep_set_aside(HKEY root, unsigned drivers) { (void)root; (void)drivers; return 1; }
void calkeep_put_back(HKEY root, unsigned drivers, int forget)
{
    (void)root; (void)drivers; (void)forget;
}
void calkeep_purge(HKEY root, unsigned drivers) { (void)root; (void)drivers; }
enum setup_status fixture_hold(void *ctx) { (void)ctx; return PORT_OK; }
void fixture_unhold(void *ctx) { (void)ctx; }
#define real_lock fixture_hold
#define real_unlock fixture_unhold
/* Most tests here are of a user who has ticked what Setup found; with
 * first_ticks the page opens as it does for a user. */
#include "../setupargs.h"
static int first_ticks;
static void fake_window_ticks(struct setup_args *a, int recorded)
{
    if (first_ticks)
        setup_window_ticks(a, recorded);
}
#define setup_window_ticks fake_window_ticks
/* The detail lines of the log have their own fixture (tsetuplog.c): here
 * only the heading and the report reach the log, as this one reads them. */
#include "../setuplog.h"
void setup_log_to(void *file) { (void)file; }
void setup_log_package(const char *folder) { (void)folder; }
const char *setup_log_copy(const char *text) { return text; }
void setup_log(const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; }
void setup_log_line(const char *text) { (void)text; }
void setup_log_number(const char *a, unsigned long n, const char *b) { (void)a; (void)n; (void)b; }
void setup_log_lines(const char *tag, const char *text) { (void)tag; (void)text; }
int setup_log_full(const char *path) { (void)path; return 0; }
void setup_log_roll(const char *path) { (void)path; }
void setup_log_start(const char *v, const char *c, const char *p) { (void)v; (void)c; (void)p; }
int setup_log_room(const char *path) { (void)path; return 0; }
void setup_log_rows(const struct setup_devices *devices) { (void)devices; }
void setup_log_plan(const struct setup_plan *p) { (void)p; }
void setup_log_end(unsigned a, unsigned b, unsigned c, int d, unsigned long e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
}
void setup_log_describe(const char *path, char *out, unsigned size) { (void)path; (void)out; (void)size; }
const char *setup_log_component(unsigned bit) { (void)bit; return ""; }
void setup_log_ports(struct setup_ports *ports, const char *root) { (void)ports; (void)root; }
#include "../setupmain.c"
#undef setup_window_ticks
#undef real_lock
#undef real_unlock
#undef GetFileAttributesA
#undef RemoveDirectoryA
#undef SetCurrentDirectoryA
static void note_host_apply(void) { host_applied = host_note; }

static BOOL WINAPI fake_security(HANDLE file, SECURITY_INFORMATION information,
                                 PSECURITY_DESCRIPTOR descriptor, DWORD size,
                                 LPDWORD needed)
{
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    SID_IDENTIFIER_AUTHORITY world = SECURITY_WORLD_SID_AUTHORITY;
    SID_IDENTIFIER_AUTHORITY creator = SECURITY_CREATOR_SID_AUTHORITY;
    PSID admin = NULL, other = NULL;
    SECURITY_DESCRIPTOR security;
    union {
        DWORD align;
        BYTE bytes[128];
    } storage;
    PACL acl = (PACL)storage.bytes;
    ACCESS_ALLOWED_ACE *ace;
    DWORD rights = file == LOG_HANDLE ? log_rights :
                   file == DIR_HANDLE ? ancestor_rights : 0;
    int everyone = (file == LOG_HANDLE && everyone_log) ||
                   (stock_acls && file == DIR_HANDLE) ||
                   (stock_windows_acl && file == WINDOWS_HANDLE);
    int inherit = inherit_creator && file == DIR_HANDLE;
    BOOL ok = FALSE;
    (void)information;
    *needed = size;
    if (stock_acls && file == DIR_HANDLE)
        rights = FILE_ALL_ACCESS;
    if (stock_windows_acl && file == WINDOWS_HANDLE)
        rights = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
    if (inherit)
        rights = FILE_ALL_ACCESS;
    if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                  &admin) ||
        !InitializeSecurityDescriptor(&security, SECURITY_DESCRIPTOR_REVISION) ||
        !InitializeAcl(acl, sizeof(storage.bytes), ACL_REVISION) ||
        !AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, admin))
        goto done;
    if (rights || (file == LOG_HANDLE && foreign_owner)) {
        if (inherit) {
            if (!AllocateAndInitializeSid(&creator, 1, SECURITY_CREATOR_OWNER_RID,
                                          0, 0, 0, 0, 0, 0, 0, &other))
                goto done;
        } else if (everyone) {
            if (!AllocateAndInitializeSid(&world, 1, SECURITY_WORLD_RID,
                                          0, 0, 0, 0, 0, 0, 0, &other))
                goto done;
        } else if (!AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                             DOMAIN_ALIAS_RID_USERS, 0, 0, 0, 0, 0, 0,
                                             &other))
            goto done;
        if (rights && !AddAccessAllowedAce(acl, ACL_REVISION, rights, other))
            goto done;
        if (inherit) {
            if (!GetAce(acl, 1, (void **)&ace))
                goto done;
            ace->Header.AceFlags = INHERIT_ONLY_ACE | CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE;
        }
    }
    if (SetSecurityDescriptorOwner(&security, file == LOG_HANDLE && foreign_owner ? other : admin,
                                   FALSE) &&
        SetSecurityDescriptorDacl(&security, TRUE,
                                  file == LOG_HANDLE && deny_security ? NULL : acl, FALSE))
        ok = MakeSelfRelativeSD(&security, descriptor, needed);
done:
    if (admin)
        FreeSid(admin);
    if (other)
        FreeSid(other);
    return ok;
}

static void run(const char *line)
{
    command = line;
    if (!setjmp(finished))
        RdcSetupEntry();
}

static void clear_fixture(void)
{
    memset(&display, 0, sizeof(display));
    opens = creates = seeked = flushes = writes = dialogs = seen = 0;
    fail_root = fail_initial = fail_final = fail_output = fail_dialog = preview_plan = 0;
    shell_reads = desktop_reads = port_calls = next_previous = kept_fake = 0;
    continued = 0;
    is_modern = reparse_log = deny_security = fact_pending = record_refused = 0;
    link_count = 1;
    ntfs = 1;
    existing_file = redirect_drive = reparse_parent = bad_header = 0;
    empty_log = 0;
    removal_done = setup_left = left_is_ours = 0;
    restart_wanted = restarts = restarts_refused = 0;
    folder_removals = 0;
    parent_opens = protected_creates = 0;
    remember_logs = missing_temp = check_ancestors = fail_regather = 0;
    temp_refused = temp_made = temp_private = 0;
    parent_live = parent_mismatch = admission_checks = 0;
    destination_flags = ancestor_rights = log_rights = 0;
    numbered_attempts = occupied_numbered = 0;
    stock_acls = stock_windows_acl = foreign_owner = everyone_log = inherit_creator = 0;
    different_volume = stop_numbered = protected_dacl = legacy_dacl = 0;
    transaction_pending = recovery_refused = missing_control = missing_inventory = 0;
    followed_parent = followed_log = 0;
    entry_family = SETUP_NT34;
    route_offered = missing_export = denied_token = unknown_arch = 0;
    inf_opens = version_override = 0;
    newer_reported = native_version_mode = 0;
    native_version_reads = 0;
    native_build = 26100;
    preview_output[0] = 0;
    memset(&facts, 0, sizeof(facts));
    memset(&system_adapter, 0, sizeof(system_adapter));
    last_path[0] = output[0] = logged[0] = 0;
}

static unsigned s5_entry_routes(void)
{
    unsigned failures = 0;
    struct real_system candidate;
    memset(&candidate, 0, sizeof(candidate));
    candidate.family = SETUP_NT_X86;
    candidate.arch = ARCH_X86;
    candidate.os_major = 5;
    for (candidate.os_minor = 0; candidate.os_minor <= 5; ++candidate.os_minor)
        CHECK(matches(&candidate, SETUP_NT_X86));
    {
        static const unsigned versions[][3] = {
            {6, 0, 0}, {6, 1, 0}, {6, 2, 0}, {6, 3, 0},
            {10, 0, 19045}, {10, 0, 26100}, {11, 0, 0}
        };
        unsigned i;
        for (i = 0; i < sizeof(versions) / sizeof(versions[0]); ++i) {
            candidate.os_major = versions[i][0];
            candidate.os_minor = versions[i][1];
            candidate.os_build = versions[i][2];
            candidate.family = SETUP_NT_X86;
            candidate.arch = ARCH_X86;
            CHECK(matches(&candidate, SETUP_NT_X86));
            candidate.family = SETUP_NT_X64;
            candidate.arch = ARCH_AMD64;
            CHECK(matches(&candidate, SETUP_NT_X64));
        }
    }
    clear_fixture();
    entry_family = SETUP_NT_X86;
    is_modern = route_offered = preview_plan = 1;
    run(SETUP_CONSOLE ? "rdchcmd /list /yes /log ignored.log" :
                        "setup /list /yes /log ignored.log");
    CHECK(code == 0 && inf_opens == 1 && !seen && !opens && !logged[0]);
    CHECK(strstr(output, "Modern report"));
    /* "Restart now" after an installation of Windows 2000 to 7. */
    clear_fixture();
    entry_family = SETUP_NT_X86;
    is_modern = route_offered = restart_wanted = accepted = 1;
    run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
    CHECK(restarts == 1 && !restarts_refused && !strstr(output, "Restart Windows manually."));
    accepted = 0;
    clear_fixture();
    entry_family = SETUP_NT_X86;
    is_modern = route_offered = missing_export = 1;
    run("setup /list /unattended");
    CHECK(code == 1 && inf_opens == 1 && !seen && !opens);
    clear_fixture();
    entry_family = SETUP_NT_X86;
    is_modern = route_offered = denied_token = 1;
    run("setup /list");
    CHECK(code == 1 && !seen && !opens);
    CHECK(strstr(output, "Result 1, reason 3"));
    clear_fixture();
    entry_family = SETUP_NT_X86;
    route_offered = unknown_arch = 1;
    version_override = (5UL << 8) | 5;
    run("setup /list");
    CHECK(code == 1 && !inf_opens && !port_calls && !seen && !opens);
    CHECK(strstr(output, "Result 1, reason 2"));
    clear_fixture();
    entry_family = SETUP_NT_X86;
    route_offered = 1;
    version_override = (1381UL << 16) | 4;
    run("setup /list");
    CHECK(code == 1 && !inf_opens && !port_calls && !seen && !opens);
    CHECK(strstr(output, "Result 1, reason 2"));
    clear_fixture();
    entry_family = SETUP_NT_X64;
    route_offered = 1;
    worker_answer = EXIT_REFUSED;
    run("setup /list");
    CHECK(code == 1 && !inf_opens && !port_calls && !seen && !opens);
    return failures;
}

/* The native worker session. worker_answer is its exit code, or -1 for a
 * session without a valid reply. */
int x64_launch(const struct real_system *s, const struct setup_args *a, struct setup_result *r)
{
    ++worker_sessions;
    worker_asked = s->family == SETUP_NT_X64 && a->request.family == SETUP_NT_X64 &&
                   a->request.selected == (CMP_PS2 | CMP_SMB | CMP_HIDI);
    memset(r, 0, sizeof(*r));
    r->code = worker_answer < 0 ? EXIT_REFUSED : (enum setup_exit)worker_answer;
    r->reason = worker_answer < 0 ? REASON_SOURCE : REASON_PENDING;
    if (worker_answer == -2) {          /* it ran and sent no valid reply */
        r->code = EXIT_FAILED;
        r->reason = REASON_EVIDENCE;
    }
    return worker_answer >= 0;
}

static const struct setup_provider_manifest provider_manifest = {
    SETUP_PROVIDER_SCHEMA, SETUP_PROVIDER_RULE_VERSION, "Fixture", 13, 12
};

int real_provider_record(struct real_system *s, const char *owner)
{
    if (!setup_provider_directory(s->system_root, owner, s->record_dir))
        return 0;
    strcpy(s->install_dir, s->record_dir);
    return 1;
}

static enum setup_status native_facts(void *ctx, struct setup_system *f)
{
    struct real_system *s = ctx;
    ++native_reads;
    f->provider = &provider_manifest;
    f->family = s->family;
    f->arch = s->arch;
    f->native_view = !bad_view;
    f->record_present = 1;
    f->recorded_components = 0x10000;
    if (peer_pending)
        lstrcpyA(f->pending_owner, peer_pending == 2 ? "WINHID" : "OTHER");
    return PORT_OK;
}

static enum setup_status native_lock(void *ctx)
{
    (void)ctx;
    ++writer_locks;
    return PORT_OK;
}

static enum setup_reason native_open(struct real_system *s, struct setup_ports *p,
                                    struct setup_apply_port *a, int child)
{
    (void)p;
    ++native_opens;
    if (child && !allow_child)
        return REASON_SOURCE;
    a->context = s;
    a->facts = native_facts;
    a->lock = native_lock;
    return REASON_NONE;
}

static enum setup_reason launch_list(const struct real_system *s, const char *image,
                                     const char *option, struct setup_provider_preview *reply)
{
    (void)s;
    ++launches;
    lstrcpyA(worker_image, image);
    lstrcpyA(worker_switch, option);
    reply->version = SETUP_PROVIDER_PREVIEW_VERSION;
    reply->length = sizeof(*reply) - (bad_worker == 3);
    reply->family = SETUP_NT_X64;
    reply->manifest = provider_manifest.identity;
    reply->source = provider_manifest.source;
    strcpy(reply->owner, bad_worker == 2 ? "OTHER" : provider_manifest.id);
    reply->event.result = bad_worker == 1 ? EXIT_RESTART : EXIT_DONE;
    reply->event.reason = REASON_PENDING;
    reply->continuation = PREVIEW_OWNER_CONTINUATION;
    strcpy(reply->record_owner, "OTHER");
    if (bad_worker == 1) {
        reply->event.reason = REASON_NONE;
        reply->continuation = PREVIEW_NO_CONTINUATION;
        reply->record_owner[0] = 0;
    }
    if (bad_worker == 10 || bad_worker == 12) {
        reply->event.result = EXIT_REFUSED;
        reply->event.reason = REASON_RECORD;
        reply->continuation = PREVIEW_INVALID_RECORD;
        if (bad_worker == 12)
            reply->record_owner[0] = 0;
    }
    if (bad_worker == 11)
        strcpy(reply->record_owner, "C:\\Bad");
    reply->observation = 17;
    reply->generation = 3;
    reply->plan_digest = 79;
    if (bad_worker >= 4 && bad_worker <= 6) {
        /* A stale or wrong-session response can still have a valid digest. */
        if (bad_worker == 4)
            ++reply->caller;
        if (bad_worker == 5)
            --reply->session;
        if (bad_worker == 6)
            reply->operation = SETUP_UNINSTALL;
    }
    if (bad_worker == 13 || bad_worker == 14) {
        reply->event.blocked = 0x10000;
        reply->blocked_count = 2;
        reply->blocked[0].id = 1;
        reply->blocked[0].component = 0x10000;
        reply->blocked[0].kind = OBJ_DEVICE;
        reply->blocked[0].reason = REASON_OWNER;
        reply->blocked[1] = reply->blocked[0];
        reply->blocked[1].id = 2;
        reply->blocked[1].kind = OBJ_PACKAGE;
        reply->blocked[1].reason = REASON_PENDING;
        reply->blocked[1].pending = bad_worker == 14 ? 2 : 1;
    }
    if (bad_worker >= 15 && bad_worker <= 18) {
        enum setup_reason reason = bad_worker <= 16 ? REASON_OLD_PLATFORM_INPUT :
                                   REASON_CALIBRATION_CAPACITY;
        reply->continuation = PREVIEW_NO_CONTINUATION;
        reply->record_owner[0] = 0;
        reply->event.reason = REASON_NONE;
        if (bad_worker == 15 || bad_worker == 17) {
            reply->event.blocked = 0x10000;
            reply->blocked_count = 1;
            reply->blocked[0].id = 1;
            reply->blocked[0].component = 0x10000;
            reply->blocked[0].kind = OBJ_DEVICE;
            reply->blocked[0].reason = reason;
        } else {
            reply->event.result = EXIT_REFUSED;
            reply->event.reason = reason;
        }
    }
    reply->reply_digest = setup_provider_preview_digest(reply);
    switch (bad_worker) {
    case 7: ++reply->observation; break;
    case 8: ++reply->generation; break;
    case 9: ++reply->plan_digest; break;
    }
    return REASON_NONE;
}

static const struct setup_provider_entry launcher = {
    PROVIDER_MEDIA_LAUNCHER, &provider_manifest, 0x10000, NULL, launch_list
};
static const struct setup_provider_entry child = {
    PROVIDER_LIST_CHILD, &provider_manifest, 0x10000, native_open, launch_list
};
static const struct setup_provider_entry installed = {
    PROVIDER_LOCAL_ENTRY, &provider_manifest, 0x10000, native_open, launch_list
};

static void run_provider_version(const struct setup_provider_entry *entry, const char *line,
                                 int newer)
{
    clear_fixture();
    entry_family = SETUP_NT_X64;
    newer_reported = native_version_mode = newer;
    launches = native_opens = native_reads = decisions = writer_locks = decision_questions = 0;
    worker_image[0] = worker_switch[0] = displayed_plan[0] = preview_output[0] = 0;
    command = line;
    if (!setjmp(finished))
        setup_entry(entry);
}

static void run_provider(const struct setup_provider_entry *entry, const char *line)
{
    run_provider_version(entry, line, 0);
}

static unsigned provider_native_handoff(void)
{
    static const char *const invalid[] = {
        "SETUP.EXE", "SETUP.EXE /LIST /DECISION", "SETUP.EXE /APPLY",
        "SETUP.EXE /LIST /UNINSTALL", "SETUP.EXE /RESUME",
        "SETUP.EXE /RECOVER", "SETUP.EXE /VERIFY", "SETUP.EXE /LIST /LOG C:\\private.log"
    };
    unsigned i, failures = 0;

    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 0 && launches == 1 && !native_opens && !opens && !writer_locks);
    CHECK(!strcmp(worker_image, "C:\\Media\\AMD64\\SETUP.EXE") && !strcmp(worker_switch, "/LIST"));
    CHECK(strstr(output, "Record owner: OTHER") && strstr(output, "owns this record"));
    bad_worker = 1;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && launches == 1 && !native_opens && !opens);
    bad_worker = 2;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && launches == 1 && !native_opens && !opens);
    bad_worker = 3;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && launches == 1 && !native_opens && !opens);
    for (i = 4; i <= 9; ++i) {
        bad_worker = i;
        run_provider(&launcher, "SETUP.EXE /LIST");
        CHECK(code == 1 && launches == 1 && !native_opens && !opens);
    }
    bad_worker = 10;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && strstr(output, "Record owner: OTHER"));
    bad_worker = 11;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && !strstr(output, "C:\\Bad"));
    bad_worker = 12;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && strstr(output, "Check the provider record locations.") &&
          (!!strstr(output, "HKLM\\Software\\RDC\\Platform\\Setup") == !SETUP_CONSOLE));
    bad_worker = 13;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 0 && strstr(SETUP_CONSOLE ? output : preview_output, "blocked mask 65536"));
    CHECK(strstr(output, "unresolved 65536"));
    CHECK(strstr(SETUP_CONSOLE ? output : preview_output, "Blocked 1") &&
          strstr(SETUP_CONSOLE ? output : preview_output, "Blocked 2"));
    bad_worker = 14;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && !strstr(output, "Blocked 2"));
    bad_worker = 15;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 0 && strstr(SETUP_CONSOLE ? output : preview_output, "Blocked 1") &&
          strstr(SETUP_CONSOLE ? output : preview_output,
                 "Remove the older platform input drivers first."));
    bad_worker = 16;
    run_provider(&launcher, "SETUP.EXE /LIST");
    CHECK(code == 1 && strstr(output, "Remove the older platform input drivers first."));
    for (i = 17; i <= 18; ++i) {
        bad_worker = i;
        run_provider(&launcher, "SETUP.EXE /LIST");
        CHECK(code == 1 && launches == 1 &&
              !strstr(SETUP_CONSOLE ? output : preview_output, "Plan: result "));
    }
    bad_worker = 0;

    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        run_provider(&child, invalid[i]);
        CHECK(code == 1 && !native_opens && !launches && !opens && !writer_locks);
    }
    run_provider(&child, "SETUP.EXE /LIST");
    CHECK(code == 1 && native_opens == 1 && !native_reads && !opens);
    allow_child = 1;
    run_provider(&child, "SETUP.EXE /LIST");
    CHECK(code == 0 && !launches && native_reads && !opens && !writer_locks && !decisions);
    allow_child = 0;

    bad_view = 1;
    run_provider(&installed, "SETUP.EXE /LIST");
    CHECK(code == 1 && !launches && native_reads && !opens);
    bad_view = 0;
    run_provider(&installed, "SETUP.EXE /LIST");
    CHECK(code == 0 && !launches && native_reads && !opens && !writer_locks && !decisions);

    accepted = 1;
    run_provider(&installed, "SETUP.EXE /UNINSTALL");
    CHECK(code == 0 && !launches && native_reads && opens && writer_locks == 1 && decisions == 1);
    CHECK(decision_questions == 1);
    CHECK(strstr(SETUP_CONSOLE ? output : displayed_plan, "Continue?"));
    accepted = 0;
    return failures;
}

static unsigned provider_entry_switches(void)
{
    static const char *const rejected[] = {
        "/RESUME /VERIFY", "/UNINSTALL /RECOVER", "/LIST /VERIFY",
        "/RESUME /YES", "/UNINSTALL /PURGE", "/USB", "/UNINSTALL /UNINSTALL"
    };
    struct setup_args parsed_args;
    unsigned i, failures = 0;
    char line[1024];

    CHECK(setup_parse_provider_args("setup /UnInStAlL", SETUP_NT_X64, 0, 0, &parsed_args) &&
          parsed_args.request.operation == SETUP_UNINSTALL);
    CHECK(setup_parse_provider_args("setup /rEsUmE", SETUP_NT_X64, 0, 0, &parsed_args) &&
          parsed_args.resume && !parsed_args.verify && !parsed_args.recover);
    CHECK(setup_parse_provider_args("setup /VERIFY", SETUP_NT_X64, 0, 0, &parsed_args) &&
          parsed_args.verify && !parsed_args.resume && !parsed_args.recover);
    CHECK(setup_parse_provider_args("setup /RECOVER", SETUP_NT_X64, 0, 0, &parsed_args) &&
          parsed_args.recover && !parsed_args.resume && !parsed_args.verify);
    for (i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        strcpy(line, "setup ");
        strcat(line, rejected[i]);
        run_provider(&installed, line);
        CHECK(code == 1 && !native_opens && !native_reads && !opens && !writer_locks);
    }

    peer_pending = 1;
    run_provider(&installed, "SETUP.EXE /RESUME");
    CHECK(code == 4 && native_reads && !writer_locks && strstr(output, "Work pending"));
    CHECK(strstr(output, "Record owner: OTHER"));
    CHECK(!strstr(output, "/RESUME"));
    run_provider(&installed, "SETUP.EXE /LIST");
    CHECK(code == 0 && native_reads && !opens && !writer_locks && strstr(output, "Record owner: OTHER"));
    peer_pending = 2;
    run_provider(&installed, "SETUP.EXE /LIST");
    CHECK(strstr(output, "Record owner: WINHID") &&
          (!!strstr(output, "\\RDCHID\\Record") == !SETUP_CONSOLE));
    peer_pending = 0;
    bad_guidance = accepted = 1;
    run_provider(&installed, "SETUP.EXE /UNINSTALL");
    CHECK(code == 0 && !strstr(output, "private"));
    bad_guidance = 2;
    run_provider(&installed, "SETUP.EXE /UNINSTALL");
    CHECK(code == 0 && !strstr(output, "private") && !strstr(logged, "private"));
    bad_guidance = 3;
    run_provider(&installed, "SETUP.EXE /UNINSTALL");
    CHECK(!SETUP_CONSOLE || (!strstr(output, "PRIVATEINSTANCE") &&
                            !strstr(output, "C:\\WINNT\\")));
    if (SETUP_CONSOLE) {
        const char first[] = "Record owner: FIXTURE\r\nRun later: \"SETUP.EXE\" /UNINSTALL\r\n";
        const char second[] = "Record owner: OTHER\r\nRun later: \"SETUP.EXE\" /UNINSTALL\r\n";
        CHECK(strstr(output, first) && strstr(output, second));
    } else {
        const char first[] = "Run later: \"C:\\WINNT\\RDCPLAT\\Setup\\FIXTURE\\SETUP.EXE\" /UNINSTALL";
        const char second[] = "Run later: \"C:\\WINNT\\RDCPLAT\\Setup\\OTHER\\SETUP.EXE\" /UNINSTALL";
        CHECK(strstr(output, first) && strstr(output, second));
    }
    bad_guidance = 4;
    run_provider(&installed, "SETUP.EXE /UNINSTALL");
    CHECK(code == 2 && strstr(output, "Windows installation was cancelled. Use the installed recovery command."));
    CHECK(strstr(output, "/RECOVER") && !strstr(output, "private") && !strstr(logged, "private"));
    bad_guidance = accepted = 0;
    return failures;
}

/* A status program Setup cannot stop is named, with what the user does. */
static unsigned agent_guidance(void)
{
    static struct setup_plan plan;
    struct setup_result r = outcome(EXIT_PENDING, REASON_PENDING);
    static char text[TEXT_CAPACITY];
    unsigned failures = 0;

    clear_fixture();
    /* The entry allocates its text buffer; these calls render without it. */
    display.text = text;
    r.agent_held = 1;
    render_result(r.code, r.reason, &r);
    CHECK(r.agent_held == 1 && strstr(display.text,
          "The RDCHMON status program is still running. Close it in every session, then run Setup again.\r\n") &&
          !strstr(display.text, "pending input check"));
    r.agent_held = 2;
    r.restart = 1;
    render_result(r.code, r.reason, &r);
    CHECK(r.agent_held == 2 && strstr(display.text,
          "RDCHMON did not confirm that it released its keys. Restart Windows, then run Setup again.\r\n") &&
          strstr(display.text, "Restart needed."));
    r.agent_held = r.restart = 0;
    render_result(r.code, r.reason, &r);
    CHECK(!r.agent_held && !strstr(display.text, "RDCHMON"));
    r.code = EXIT_FAILED;
    r.reason = REASON_RECOVERY;
    render_result(r.code, r.reason, &r);
    CHECK(strstr(display.text, "Preserve the Setup record.") && !strstr(display.text, "has undone it"));
    r.restart = 1;
    render_result(r.code, r.reason, &r);
    CHECK(!strstr(display.text, "Preserve the Setup record.") && strstr(display.text, "is undoing it"));
    r.restart = 0;
    r.undone = 1;
    render_result(r.code, r.reason, &r);
    CHECK(!strstr(display.text, "Preserve the Setup record.") && strstr(display.text, "has undone it"));
    r.kept_components = CMP_PS2;
    render_result(r.code, r.reason, &r);
    CHECK(strstr(display.text, "could not put back an earlier driver file") &&
          !strstr(display.text, "has undone it"));
    r.kept_components = 0;
    r.undone = 0;
    /* Foreign content that holds a removal is named with what the user does. */
    {
        static const struct setup_object key = { OBJ_KEY, SETUP_TSER_KEY, "" };
        r = outcome(EXIT_PENDING, REASON_OWNER);
        r.retained = &key;
        render_result(r.code, r.reason, &r);
        CHECK(r.retained == &key && strstr(display.text, "Retained object: Services\\RDCTSER\r\n"
              "Another program stored values or subkeys there. Remove them, then run Setup again.\r\n"));
    }
    /* A serial port the driver could not open is a notice beside success. */
    r = outcome(EXIT_DONE, REASON_NONE);
    render_result(r.code, r.reason, &r);
    CHECK(!system_adapter.serial_refused[0] && !strstr(display.text, "serial port"));
    strcpy(system_adapter.serial_refused, "COM2");
    render_result(r.code, r.reason, &r);
    CHECK(system_adapter.serial_refused[0] && strstr(display.text,
          "The touch screen's serial port could not be opened or read: COM2. Another driver or program may be using it.\r\n"));
    system_adapter.serial_refused[0] = 0;
    memset(&plan, 0, sizeof(plan));
    plan.result = EXIT_PENDING;
    plan.blocked = CMP_COMMON;
    plan.blocked_count = 1;
    plan.blocked_targets[0].component = CMP_COMMON;
    plan.blocked_targets[0].reason = REASON_UNQUALIFIED;
    plan.blocked_targets[0].object.kind = OBJ_FILE;
    strcpy(plan.blocked_targets[0].object.name, "RDCHID\\RDCHMON.EXE");
    display.facts_read = 1;
    facts.agent_held = 1;
    render_plan(&plan);
    CHECK(plan.blocked && facts.agent_held && strstr(display.text, "Close it in every session"));
    /* Another file or driver that is held does not name the program. */
    strcpy(plan.blocked_targets[0].object.name, "RDCHID\\SETUP.EXE");
    render_plan(&plan);
    CHECK(plan.blocked == CMP_COMMON && !strstr(display.text, "RDCHMON"));
    plan.blocked = CMP_SMB;
    plan.blocked_targets[0].component = CMP_SMB;
    plan.blocked_targets[0].object.kind = OBJ_SERVICE;
    strcpy(plan.blocked_targets[0].object.name, "RDCSMB");
    render_plan(&plan);
    CHECK(plan.blocked == CMP_SMB && !strstr(display.text, "RDCHMON"));
    plan.result = EXIT_REFUSED;
    plan.reason = REASON_UNQUALIFIED;
    render_plan(&plan);
    CHECK(plan.result == EXIT_REFUSED && !strstr(display.text, "RDCHMON"));
    /* The upgrade that stops at the program's file does. */
    plan.blocked = CMP_COMMON;
    plan.blocked_targets[0].component = CMP_COMMON;
    plan.blocked_targets[0].object.kind = OBJ_FILE;
    strcpy(plan.blocked_targets[0].object.name, "RDCHID\\RDCHMON.EXE");
    render_plan(&plan);
    CHECK(plan.result == EXIT_REFUSED && strstr(display.text, "Close it in every session"));
    plan.result = EXIT_PENDING;
    plan.reason = REASON_NONE;
    plan.blocked = CMP_COMMON;
    facts.agent_held = 0;
    render_plan(&plan);
    CHECK(plan.blocked && !facts.agent_held && !strstr(display.text, "RDCHMON"));
    clear_fixture();
    return failures;
}

/* The window and the console name what the user gets; the steps and their
 * numbers stay in the log, which render_plan and render_result fill. */

static unsigned plain_texts(void)
{
    static struct setup_plan plan;
    static struct setup_step steps[3];
    static char text[TEXT_CAPACITY];
    struct setup_result r = outcome(EXIT_RESTART, REASON_PENDING);
    unsigned failures = 0;

    clear_fixture();
    provider_entry = NULL;
    memset(&args, 0, sizeof(args));
    display.text = text;
    display.console = SETUP_CONSOLE;
    display.facts_read = 1;
    facts.i2c_bus_offer = 1;
    memset(&plan, 0, sizeof(plan));
    plan.steps = steps;
    plan.count = 3;
    steps[0].component = CMP_COMMON;
    steps[1].component = CMP_PS2;
    steps[2].component = CMP_HIDI;
    plan.selected = plan.request.selected = CMP_PS2 | CMP_HIDI;
    plan.restart = plan.physical_access = 1;
    render_plan(&plan);
    CHECK(strstr(text, "Step ") && strstr(text, "physical access"));
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "RDC WinHID Setup will install:\r\n"
                  "    Driver for PS/2 keyboards, mice and touch pads\r\n"
                  "    Driver for I2C touch pads and touch screens\r\n"
                  "    Settings and status programs\r\n"
                  "Windows must be restarted afterwards.\r\n"));
    /* A repeat that only adds the I2C drivers names those alone. */
    steps[0].component = CMP_PS2 | CMP_HIDI;
    steps[0].action = STEP_INVENTORY;
    steps[1].component = CMP_HIDI;
    steps[1].object.kind = OBJ_SERVICE;
    strcpy(steps[1].object.name, SETUP_BUS_NAME);
    facts.recorded_components = CMP_PS2;
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "install or update:\r\n    Driver for I2C touch pads and touch screens\r\n"
          "    Driver for the I2C controller\r\n") && !strstr(text, "PS/2"));
    /* A recovery reverses the plan, so the list of the plan does not show. */
    render_plain_plan(&plan, 1);
    CHECK(!text[0] && plan.count);
    memset(steps, 0, 2 * sizeof(steps[0]));
    steps[0].component = CMP_COMMON;
    steps[1].component = CMP_PS2;
    /* A driver whose new file waits for the restart is not one that goes. */
    facts.recorded_components = CMP_PS2 | CMP_HIDI;
    plan.selected = CMP_PS2;
    render_plain_plan(&plan, 0);
    CHECK(plan.selected == CMP_PS2 && !strstr(text, "will remove:") && strstr(text, "Driver for I2C touch pads"));
    /* An update that drops the I2C drivers, without a restart. */
    facts.recorded_components = CMP_PS2 | CMP_HIDI;
    plan.selected = plan.request.selected = CMP_PS2;
    plan.restart = 0;
    facts.device_missing = 0;
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "will install or update:\r\n    Driver for PS/2") &&
          strstr(text, "will remove:\r\n    Driver for I2C touch pads and touch screens\r\n") &&
          !strstr(text, "restarted"));
    /* The programs go with the last driver. */
    plan.selected = plan.request.selected = 0;
    render_plain_plan(&plan, 0);
    CHECK(!strstr(text, "will install") && strstr(text, "will remove:") && strstr(text, "status programs"));
    plan.request.operation = SETUP_UNINSTALL;
    plan.selected = 0;
    /* A controller driver that was changed since stays: Setup only forgets it. */
    steps[2].object.kind = OBJ_FILE;
    strcpy(steps[2].object.name, SETUP_BUS_IMAGE);
    steps[2].action = STEP_INVENTORY;
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "will remove:") && !strstr(text, "I2C controller"));
    steps[2].action = STEP_WRITE;
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "Driver for the I2C controller"));
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "RDC WinHID Setup will remove:\r\n    Driver for PS/2") && !strstr(text, "install"));
    /* Only /purge takes the settings as well. */
    CHECK(!strstr(text, "Saved settings"));
    plan.request.purge = 1;
    render_plain_plan(&plan, 0);
    CHECK(strstr(text, "    Settings and status programs\r\n    Saved settings and calibration\r\n"));
    plan.count = 0;
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "RDC WinHID is not installed.\r\n"));
    plan.request.purge = 0;
    plan.reason = REASON_ACCESS;
    render_plain_plan(&plan, 0);
    CHECK(!strstr(text, "not installed") && strstr(text, "administrator"));
    plan.reason = REASON_NONE;
    plan.request.operation = SETUP_INSTALL;
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "RDC WinHID is already installed. Nothing needs to be changed.\r\n"));
    /* A part that is left out is named once, with the reason. */
    plan.blocked_count = 2;
    plan.blocked = CMP_HIDI;
    plan.blocked_targets[0].component = plan.blocked_targets[1].component = CMP_HIDI;
    plan.blocked_targets[0].reason = plan.blocked_targets[1].reason = REASON_LOADED;
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "Not possible now: Driver for I2C touch pads and touch screens. Windows still uses the present driver. "
                  "Restart Windows, then run Setup again. If this comes back, remove RDC WinHID first.\r\n"));
    plan.blocked_targets[0].reason = plan.blocked_targets[1].reason = REASON_OWNER;
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "Not possible now: Driver for I2C touch pads and touch screens. "
                  "Another driver or program owns this device or setting.\r\n"));
    plan.blocked_targets[0].reason = plan.blocked_targets[1].reason = REASON_LOADED;
    /* Each file that is in use is named. */
    plan.blocked = CMP_COMMON;
    plan.blocked_targets[0].component = plan.blocked_targets[1].component = CMP_COMMON;
    plan.blocked_targets[0].object.kind = plan.blocked_targets[1].object.kind = OBJ_FILE;
    strcpy(plan.blocked_targets[0].object.name, "RDCHID\\RDCHCF32.EXE");
    strcpy(plan.blocked_targets[1].object.name, "System32\\RDCHID.CPL");
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "Not possible now: Settings and status programs. A file is in use. Close the RDC WinHID "
                  "programs or restart Windows, then run Setup again.\r\n"
                  "    RDCHID\\RDCHCF32.EXE\r\n    System32\\RDCHID.CPL\r\n"));
    /* The platform's Setup has a bus driver here that does not run. */
    facts.platform_setup = 1;
    facts.i2c_bus_offer = facts.i2c_bus_ready = 0;
    facts.device_missing = CMP_HIDI;
    render_plan(&plan);
    CHECK(strstr(text, "The I2C controller driver on this computer cannot be used.\r\n") &&
          !strstr(text, "has no I2C bus driver"));
    facts.platform_setup = 0;
    render_plan(&plan);
    CHECK(!facts.platform_setup && !facts.i2c_bus_offer && strstr(text, "has no I2C bus driver"));
    facts.device_missing = 0;
    plan.blocked_count = 0;
    plan.blocked = 0;
    plan.reason = REASON_SOURCE;
    render_plain_plan(&plan, 0);
    CHECK(!strcmp(text, "Setup cannot make this change. The Setup files are not complete. Copy them again.\r\n"));
    /* The console's preview writes no log, so it keeps the numbers. */
    args.request.mode = SETUP_PREVIEW;
    render_plan(&plan);
    render_plain_plan(&plan, 0);
    CHECK(!strstr(text, "Plan: result ") == !SETUP_CONSOLE);
    args.request.mode = SETUP_INTERACTIVE;

    r.restart = 1;
    render_result(r.code, r.reason, &r);
    render_plain_result(r.code, r.reason, &r);
    CHECK(!strcmp(text, "RDC WinHID Setup is almost finished.\r\nRestart Windows to finish.\r\n"));
    r = outcome(EXIT_DONE, REASON_NONE);
    render_plain_result(r.code, r.reason, &r);
    CHECK(!strcmp(text, "RDC WinHID Setup has finished.\r\n"));
    /* One device failed beside another that waits for the restart. */
    r = outcome(EXIT_FAILED, REASON_EVIDENCE);
    r.restart = 1;
    render_plain_result(r.code, r.reason, &r);
    CHECK(strstr(text, "Restart Windows to finish.\r\n") != NULL);
    r = outcome(EXIT_PENDING, REASON_PENDING);
    render_plain_result(r.code, r.reason, &r);
    CHECK(strstr(text, "Run Setup again, without /yes") && !strstr(text, "Restart Windows"));
    r = outcome(EXIT_REFUSED, REASON_CANCELLED);
    render_plain_result(r.code, r.reason, &r);
    CHECK(!strcmp(text, "Setup was cancelled. This run changed nothing.\r\n"));
    r = outcome(EXIT_FAILED, REASON_ACCESS);
    render_plain_result(r.code, r.reason, &r);
    CHECK(strstr(text, "Setup could not finish.\r\nWindows refused access.") &&
          strstr(text, "Result 2, reason 3\r\n"));
    memset(&args, 0, sizeof(args));
    clear_fixture();
    return failures;
}

#define NEWER_TEXT "RDC WinHID is not tested much on this version of Windows. " \
    "If a device stops working, remove RDC WinHID."

int main(void)
{
    unsigned failures = provider_native_handoff() + provider_entry_switches() + agent_guidance() + plain_texts();
    provider_entry = NULL;
    clear_fixture();
    decision_questions = 0;
    ownership_prompt[0] = 0;
    takeover_prompt = accepted = preview_plan = 1;
#if SETUP_CONSOLE
    run("rdchcmd /nopause");
    CHECK(strstr(output, takeover_warning) && code == EXIT_REFUSED && decision_questions == 2);
#else
    run("setup");
    CHECK(strstr(ownership_prompt, takeover_warning) && code == EXIT_REFUSED);
#endif
    clear_fixture();
    decision_questions = 0;
    ownership_prompt[0] = 0;
    takeover_prompt = 2;
    accepted = preview_plan = 1;
#if SETUP_CONSOLE
    run("rdchcmd /nopause");
    CHECK(strstr(output, "Allow the displayed ownership changes?") &&
          !strstr(output, takeover_warning) && code == EXIT_REFUSED && decision_questions == 2);
#else
    run("setup");
    CHECK(strstr(ownership_prompt, "Allow the displayed ownership changes?") &&
          !strstr(ownership_prompt, takeover_warning) && code == EXIT_REFUSED);
#endif
    takeover_prompt = accepted = 0;

    /* A driver host Setup has to prepare: both commands are in the plan the
     * user agrees to once, and run before anything is written. */
    clear_fixture();
    decision_questions = 0;
    host_mode = accepted = 1;
    host_runs = host_fails = host_applied = 0;
    host_commands_run[0] = displayed_plan[0] = 0;
    memset(&host, 0, sizeof(host));
    run(SETUP_CONSOLE ? "rdchcmd /usb /nopause" : "setup /usb");
    CHECK(!strcmp(host_commands_run, "note;host register;early on;note;"));
    CHECK(decision_questions == 1 && host_applied == (HOST_REGISTER | HOST_EARLY) && code == EXIT_RESTART);
#if SETUP_CONSOLE
    CHECK(strstr(output, "HOSTCTL host register") && strstr(output, "HOSTCTL early on"));
#else
    CHECK(strstr(displayed_plan, "HOSTCTL host register") && strstr(displayed_plan, "HOSTCTL early on"));
#endif
    /* One that fails leaves the PC as it was. */
    clear_fixture();
    host_mode = accepted = 1;
    host_runs = host_applied = host_given_back = 0;
    host_fails = 2;
    memset(&host, 0, sizeof(host));
    run(SETUP_CONSOLE ? "rdchcmd /usb /nopause" : "setup /usb");
    CHECK(code == EXIT_FAILED && !host_applied && strstr(output, "HOSTCTL did not finish its work"));
    CHECK(host_note == (HOST_REGISTER | HOST_EARLY) && host_given_back == 1);
    CHECK(strstr(logged, "HOSTCTL early on ended with exit code 2."));
    /* Another Setup is at the host. */
    clear_fixture();
    host_mode = accepted = host_busy = 1;
    host_runs = host_fails = host_applied = 0;
    memset(&host, 0, sizeof(host));
    run(SETUP_CONSOLE ? "rdchcmd /usb /nopause" : "setup /usb");
    CHECK(code == EXIT_REFUSED && !host_runs && !host_applied);
    host_busy = 0;
    /* It was, and has finished, while the user read the plan. */
    clear_fixture();
    host_mode = accepted = host_races = 1;
    host_runs = host_fails = host_applied = 0;
    host_commands_run[0] = 0;
    memset(&host, 0, sizeof(host));
    run(SETUP_CONSOLE ? "rdchcmd /usb /yes /nopause" : "setup /usb");
    CHECK(!host_runs && !host_commands_run[0]);
    host_races = 0;
    /* A preview and a refusal run nothing. */
    clear_fixture();
    host_mode = 1;
    host_runs = host_applied = 0;
    memset(&host, 0, sizeof(host));
    run(SETUP_CONSOLE ? "rdchcmd /usb /list" : "setup /usb /list");
    CHECK(!host_runs && code == EXIT_RESTART);
    clear_fixture();
    host_mode = 1;
    accepted = 0;
    run(SETUP_CONSOLE ? "rdchcmd /usb /nopause" : "setup /usb");
    CHECK(!host_runs && !host_applied && code != EXIT_RESTART);
    host_mode = 0;

#if !SETUP_CONSOLE
    /* A first install: not ticked, then ticked and cleared again. */
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    box_clicks = 2;
    run("setup");
    CHECK(box_offers == 3 && box_ticks == 2 && !box_bad);
    CHECK(serial_lists() && devices_changes() && devices_twins());
    /* The window names the switch only RDCHCMD.EXE takes. */
    clear_fixture();
    run("setup /unattended");
    CHECK(code == 1 && strstr(output, "SETUP.EXE does not take /unattended.") &&
          strstr(output, "run RDCHCMD.EXE."));
    /* A line the console program refuses too is not sent there. */
    clear_fixture();
    run("setup /unattended /bogus");
    CHECK(code == 1 && strstr(output, "These options do not fit") && !strstr(output, "RDCHCMD"));
    CHECK(box_plan_count == 3 && !(box_plans[0] & CMP_HIDI) && (box_plans[1] & CMP_HIDI) &&
          box_plans[2] == box_plans[0]);
    /* A first install starts with nothing ticked. */
    first_ticks = 1;
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    box_clicks = 1;
    run("setup");
    CHECK(box_plan_count == 2 && box_plans[0] == 0 && box_plans[1] == CMP_HIDI && !box_bad);
    /* A part a switch names is ticked. */
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    run("setup /serial=COM1");
    CHECK(box_plan_count == 1 && box_plans[0] == CMP_SERIAL);
    /* Installed parts stay ticked, and nothing else is. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    run("setup");
    CHECK(box_plan_count == 1 && box_plans[0] == CMP_PS2);
    /* Cancel on the Devices page is Cancel also before anything is asked. */
    clear_fixture();
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    cancel_page = preview_plan = 1;
    run("setup");
    CHECK(code == setup_exit_code(EXIT_REFUSED) && strstr(output, "Setup was cancelled."));
    cancel_page = 0;
    /* Another Setup installed a part while the page was open: the retry does
     * not take it for one the user cleared, and nothing is done. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_SMB | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    box_clicks = 1;
    alone_until = 2;
    run("setup");
    alone_until = 0;
    CHECK(box_plan_count == 1 && box_plans[0] == CMP_PS2 && code == setup_exit_code(EXIT_REFUSED) &&
          strstr(output, "Something changed while Setup was running."));
    first_ticks = 0;
    /* A replacement the plan cannot serve asks for no removal. */
    clear_fixture();
    preview_plan = accepted = swap_blocked = 1;
    next_previous = CMP_PS2;
    decision_questions = 0;
    run("setup");
    CHECK(code == setup_exit_code(EXIT_REFUSED) && !decision_questions);
    swap_blocked = accepted = 0;
    /* The serial box: ticked it asks for the driver on the first port with any
     * controller, cleared it leaves it out again. */
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    serial_clicks = 2;
    run("setup");
    CHECK(box_offers == 3 && box_plan_count == 3 && !(box_plans[0] & CMP_SERIAL) &&
          (box_plans[1] & CMP_SERIAL) && box_plans[2] == box_plans[0] && !box_bad);
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    serial_clicks = 1;
    run("setup");
    CHECK(box_offers == 2 && !strcmp(args.request.serial, "COM1 auto") && args.serial == 1);
    /* Another port keeps the baud rate and the long controller name of a
     * choice, which the request holds in its short form. */
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    port_picks = 1;
    run("setup /serial=COM1,115200,penmount6000");
    CHECK(box_offers == 2 && !box_bad && !strcmp(args.request.serial, "COM2 115200 pm6000"));
    /* The switch presets it, and an uninstall has none. */
    clear_fixture();
    preview_plan = 1;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    run("setup /i2c");
    CHECK(box_offers == 1 && box_ticks == 1 && !box_bad && (box_plans[0] & CMP_HIDI));
    /* Installed I2C drivers tick it, and one click takes them out. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    box_clicks = 1;
    run("setup");
    CHECK(box_offers == 2 && box_ticks == 1 && !box_bad && box_plans[1] == CMP_PS2);
    /* A driver on a newer file than its settings is planned out, and the
     * user is told why. An uninstall is left as it is. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    kept_fake = CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_bad = 0;
    box_clicks = 0;
    kept_shown = 0;
    run("setup");
    CHECK(box_plan_count == 1 && box_plans[0] == CMP_PS2 && kept_shown);
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    kept_fake = CMP_HIDI;
    box_plan_count = kept_shown = 0;
    run("setup /uninstall");
    CHECK(box_plan_count == 1 && !kept_shown);
    /* /purge goes with the removal that the box takes back. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_purges = 0;
    box_clicks = 1;
    run("setup /purge /noi2c");
    CHECK(box_plan_count == 2 && box_purges == 1 && args.i2c == 1);
    /* Taken back and removed again, it holds as typed. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_purges = 0;
    box_clicks = 2;
    run("setup /purge /noi2c");
    CHECK(box_plan_count == 3 && box_purges == 2);
    /* A box clicked while another Setup writes a removal: that is finished,
     * and Setup goes on with the click instead of ending as the removal. */
    clear_fixture();
    memset(&between, 0, sizeof(between));
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = 0;
    removal_click = 1;
    continued = 0;
    run("setup");
    CHECK(continued == 1 && box_offers == 2 && box_plan_count == 3 && box_plans[2] == CMP_HIDI);
    memset(&between, 0, sizeof(between));
    /* The same where the removal leaves nothing installed. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = 0;
    removal_click = removal_clears = 1;
    continued = 0;
    run("setup");
    CHECK(continued == 1 && box_offers == 2);
    removal_clears = 0;
    memset(&between, 0, sizeof(between));
    /* /purge does not keep the page of that removal from opening. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = 0;
    removal_click = removal_clears = 1;
    continued = 0;
    run("setup /purge /noi2c");
    CHECK(continued == 1 && box_offers == 2);
    removal_clears = 0;
    memset(&between, 0, sizeof(between));
    /* Only that page opens afresh: a later click met by another change ends
     * the run as stale, it is not dropped. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = 0;
    removal_click = box_clicks = 1;
    alone_from = 5;
    continued = 0;
    run("setup");
    CHECK(continued == 1 && box_offers == 2 && code == setup_exit_code(EXIT_REFUSED));
    alone_from = box_clicks = 0;
    memset(&between, 0, sizeof(between));
    /* The same with a plan that went stale between the two clicks: the
     * retry still knows that /purge was typed. */
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_ticks = box_plan_count = box_purges = 0;
    box_clicks = 2;
    changed_record = 3;
    run("setup /purge /noi2c");
    changed_record = 0;
    CHECK(seen > 3 && box_plan_count == 3 && box_purges == 2);
    clear_fixture();
    preview_plan = 1;
    next_previous = CMP_PS2 | CMP_HIDI;
    box_offers = box_plan_count = 0;
    uninstall_repairs = 0;
    run("setup /uninstall");
    CHECK(box_plan_count == 1);
    CHECK(!box_offers);
    /* A removal stores nothing again. */
    CHECK(!uninstall_repairs);
    clear_fixture();
    preview_plan = accepted = 1;
    run(SETUP_CONSOLE ? "rdchcmd /yes /nopause" : "setup");
    /* An installation that succeeds stores an earlier build's entry again. */
    CHECK((code == EXIT_DONE || code == setup_exit_code(EXIT_RESTART)) && uninstall_repairs == 1);
    accepted = 0;

    clear_fixture();
    existing_file = 1;
    run("setup");
    CHECK(code == 1 && opens == 1 && creates == OPEN_ALWAYS && seeked == 1);
    CHECK(parent_opens && protected_creates == 1);
    CHECK(!strcmp(last_path, "C:\\RDCHINST.LOG") && strstr(logged, "Result 1"));

    clear_fixture();
    fail_root = 1;
    run("setup");
    CHECK(code == 1 && opens == 2 && !strcmp(last_path, "C:\\WINNT\\Temp\\RDCHINST.LOG"));
    CHECK(strstr(logged, "Result 1") && !strstr(logged, last_path));
    CHECK(strstr(logged, "fallback"));
    CHECK(strstr(output, "Details are in ") && strstr(output, last_path));

    clear_fixture();
    fail_initial = 1;
    run("setup");
    CHECK(code == 2 && seen == 0);

    clear_fixture();
    fail_final = 1;
    run("setup");
    CHECK(code == 2 && seen == 1 && strstr(logged, "Result 1"));

    clear_fixture();
    preview_plan = 1;
    fail_dialog = 1;
    run("setup /list");
    CHECK(code == 2 && opens == 0 && dialogs == 2);

    clear_fixture();
    preview_plan = 1;
    fail_dialog = 2;
    run("setup /list");
    CHECK(code == 2 && opens == 0 && dialogs == 3);

    clear_fixture();
    preview_plan = 1;
    run("setup /list");
    CHECK(code == 0 && opens == 0 && dialogs == 2);
#else
    clear_fixture();
    run("rdchcmd /nopause /log C:\\private.log");
    CHECK(code == 1 && opens == 1 && creates == CREATE_NEW && !seeked);
    CHECK(!strcmp(last_path, "C:\\private.log") && strstr(logged, "Result 1"));
    CHECK(!strstr(logged, last_path) && !strstr(output, last_path));

    clear_fixture();
    fail_root = 1;
    run("rdchcmd /nopause");
    CHECK(code == 1 && strstr(logged, "fallback"));
    CHECK(strstr(output, "Windows Temp directory") && !strstr(output, last_path));

    clear_fixture();
    preview_plan = 1;
    fail_output = 2;
    run("rdchcmd /list");
    CHECK(code == 2 && opens == 0 && strstr(output, "Result 2"));
#endif
    clear_fixture();
    next_previous = CMP_PS2 | CMP_SMB | CMP_HIDI;
    preview_plan = 1;
    run("setup /list");
    CHECK(code == 0 && seen == 2);

    clear_fixture();
    fact_pending = 1;
    run("setup /list");
    CHECK(code == 4 && seen == 1);

    clear_fixture();
    preview_plan = record_refused = 1;
    run("setup");
    CHECK(strstr(logged, "Setup version "));
    CHECK(strstr(logged, "Windows NT 4.0"));
    CHECK(strstr(logged, "Backup status 3") && !strstr(logged, "Private"));
    CHECK(strstr(logged, "Owners stock PS/2 0, platform PS/2 0, competing mask 0"));
    CHECK(strstr(logged, "manual recovery") && strstr(logged, "saved hive data"));

    clear_fixture();
    preview_plan = fail_regather = 1;
    next_previous = CMP_PS2 | CMP_SMB | CMP_HIDI;
    run("setup");
    CHECK(code == 1 && seen == 2 && strstr(logged, "Backup status 0"));

    clear_fixture();
    link_count = 2;
    run("setup");
    CHECK(code == 2 && !logged[0] && !seen);
    clear_fixture();
    reparse_log = 1;
    run("setup");
    CHECK(code == 2 && !logged[0] && !seen);

    clear_fixture();
    is_modern = 1;
    entry_family = SETUP_NT_X86;
    run("setup /list");
    CHECK(code == 0 && !opens && !seen && inf_opens == 1);
    clear_fixture();
    is_modern = 1;
    entry_family = SETUP_NT_X64;
    /* The 32-bit entry opens no log, lock or port. A worker that answered
     * has shown its result, so the entry only returns the code. */
    worker_sessions = 0;
    worker_answer = EXIT_PENDING;
    run("setup");
    CHECK(code == 4 && worker_sessions == 1 && worker_asked && !output[0]);
    CHECK(!opens && !logged[0] && !seen && !shell_reads && !desktop_reads && !port_calls);
    clear_fixture();
    is_modern = 1;
    entry_family = SETUP_NT_X64;
    worker_answer = -1;
    run("setup");
    CHECK(code == 1 && worker_sessions == 2 && strstr(output, "Result 1, reason 4"));
    CHECK(strstr(output, "RDCH64.EXE is missing or does not match SHA256.TXT"));
    CHECK(!opens && !logged[0] && !seen && !port_calls);
    clear_fixture();
    is_modern = 1;
    entry_family = SETUP_NT_X64;
    worker_answer = -2;
    run("setup");
    CHECK(code == 2 && strstr(output, "ended without a result. Run Setup again"));
    clear_fixture();
    is_modern = 1;
    entry_family = SETUP_NT_X86;
    run("setup /list");
    CHECK(worker_sessions == 3);
    clear_fixture();
    redirect_drive = 1;
    run("setup");
    CHECK(code == 2 && !parent_opens && !opens && !logged[0] && !seen);
    clear_fixture();
    reparse_parent = 1;
    run("setup");
    CHECK(code == 2 && parent_opens && !opens && !logged[0] && !seen);
    clear_fixture();
    existing_file = deny_security = 1;
    run("setup");
    CHECK(code == 2 && opens && !logged[0] && !seen);
    clear_fixture();
    existing_file = bad_header = 1;
    run("setup");
    CHECK(code == 2 && opens && !logged[0] && !seen);
    /* Setup stopped between making its log and writing the first line: the
     * empty file is taken over. A file that is not ours, or that others may
     * write, is left alone. */
    clear_fixture();
    existing_file = empty_log = 1;
    run("setup");
    CHECK(code != 2 && opens == 1 && creates == OPEN_ALWAYS && logged[0] &&
          !strcmp(last_path, "C:\\RDCHINST.LOG"));
    clear_fixture();
    existing_file = empty_log = foreign_owner = 1;
    run("setup");
    CHECK(!logged[0]);
    clear_fixture();
    ntfs = 0;
    existing_file = 1;
    run("setup");
    CHECK(code == 2 && opens && creates == CREATE_NEW && !logged[0] && !seen);
    clear_fixture();
    log_slots = fresh_logs = 0;
    ntfs = 0;
    remember_logs = 1;
    run("setup");
    CHECK(code == 1 && fresh_logs == 1 && log_slots == 1 && !seeked);
    clear_fixture();
    ntfs = 0;
    remember_logs = 1;
    run("setup");
    CHECK(code == 1 && fresh_logs == 2 && log_slots == 3 && !seeked);
    clear_fixture();
    ntfs = 0;
    remember_logs = 1;
    run("setup");
    CHECK(code == 1 && fresh_logs == 3 && log_slots == 7 && !seeked);
    clear_fixture();
    ntfs = 0;
    remember_logs = 1;
    run("setup");
    CHECK(code == 1 && fresh_logs == 4 && log_slots == 15 && !seeked);
    clear_fixture();
    ntfs = 0;
    existing_file = missing_temp = temp_refused = 1;
#if SETUP_CONSOLE
    run("rdchcmd /nopause");
#else
    run("setup");
#endif
    CHECK(code == 2 && !seen && strstr(output, "RDCHCMD /log"));

    clear_fixture();
    is_modern = check_ancestors = fail_root = 1;
    entry_family = SETUP_NT_X86;
    run("setup");
    CHECK(code == 0 && !seen && inf_opens == 1 && admission_checks == 1 && flushes == 3);
    CHECK(!parent_live && !parent_mismatch && parent_opens == 4);
    CHECK(destination_flags & FILE_FLAG_OPEN_REPARSE_POINT);

    clear_fixture();
    is_modern = check_ancestors = fail_root = reparse_parent = 1;
    entry_family = SETUP_NT_X86;
    run("setup");
    CHECK(code == 2 && opens == 1 && !admission_checks && !logged[0]);
    CHECK(!parent_live && !parent_mismatch && parent_opens == 3);

    clear_fixture();
    is_modern = check_ancestors = fail_root = reparse_log = 1;
    entry_family = SETUP_NT_X86;
    run("setup");
    CHECK(code == 2 && admission_checks == 1 && !logged[0] && !flushes);
    CHECK(!parent_live && !parent_mismatch);
    clear_fixture();
    stock_acls = stock_windows_acl = 1;
    /* The standard NT 4 ACLs force a fresh fallback log. */
#if SETUP_CONSOLE
    run("rdchcmd /nopause");
#else
    run("setup");
#endif
    CHECK(code == 1 && seen == 1 && creates == CREATE_NEW && !seeked && legacy_dacl == 1);
    CHECK(!strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0001.LOG"));
    /* The stock root is no failed default. */
    CHECK(!strstr(logged, "fallback") && strstr(logged, "Result 1"));
#if SETUP_CONSOLE
    CHECK(!strstr(output, "default Setup log failed"));
#endif

    clear_fixture();
    /* NT 3.x as installed: the root is refused and there is no Temp. */
    stock_acls = stock_windows_acl = missing_temp = 1;
#if SETUP_CONSOLE
    run("rdchcmd /nopause");
#else
    run("setup");
#endif
    CHECK(temp_made == 1 && temp_private);
    CHECK(code == 1 && seen == 1 && !strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0001.LOG"));

    clear_fixture();
    fail_root = stock_windows_acl = 1;
    run("setup");
    CHECK(code == 1 && seen == 1 && creates == CREATE_NEW && !seeked);
    CHECK(numbered_attempts == 1 && !strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0001.LOG"));

    clear_fixture();
    stock_acls = stock_windows_acl = is_modern = 1;
    entry_family = SETUP_NT_X86;
    occupied_numbered = 4;
    run("setup");
    CHECK(code == 0 && !seen && inf_opens == 1 && creates == CREATE_NEW && !seeked);
    CHECK(numbered_attempts == 5 && !strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0005.LOG"));
    CHECK(protected_dacl == 5);

#if SETUP_CONSOLE
    clear_fixture();
    stock_acls = stock_windows_acl = 1;
    run("rdchcmd /nopause /log C:\\WINNT\\Temp\\chosen.log");
    CHECK(code == 1 && seen == 1 && opens == 1 && creates == CREATE_NEW && !seeked);
    CHECK(!strcmp(last_path, "C:\\WINNT\\Temp\\chosen.log") && strstr(logged, "Result 1"));
#endif

    clear_fixture();
    existing_file = foreign_owner = 1;
    run("setup");
    CHECK(code == 2 && opens && !seen && !logged[0]);

    clear_fixture();
    existing_file = everyone_log = 1;
    log_rights = FILE_READ_DATA;
    run("setup");
    CHECK(code == 2 && opens && !seen && !logged[0]);

    clear_fixture();
    existing_file = 1;
    log_rights = FILE_READ_DATA;
    run("setup");
    CHECK(code == 2 && opens && !seen && !logged[0]);

    clear_fixture();
    existing_file = 1;
    ancestor_rights = DELETE;
    run("setup");
    CHECK(!seeked && (!opens || creates == CREATE_NEW));

    clear_fixture();
    existing_file = 1;
    ancestor_rights = WRITE_DAC;
    run("setup");
    CHECK(!seeked && (!opens || creates == CREATE_NEW));

    clear_fixture();
    existing_file = 1;
    ancestor_rights = FILE_ADD_FILE;
    run("setup");
    CHECK(code == 1 && opens == 1 && creates == OPEN_ALWAYS && seeked == 1);

    clear_fixture();
    existing_file = inherit_creator = 1;
    run("setup");
    CHECK(code == 1 && opens == 1 && creates == OPEN_ALWAYS && seeked == 1);

    clear_fixture();
    is_modern = fail_root = 1;
    entry_family = SETUP_NT_X86;
    ntfs = 0;
    run("setup");
    CHECK(code == 0 && inf_opens == 1 && creates == CREATE_NEW && protected_dacl == 2);

    clear_fixture();
    existing_file = different_volume = 1;
    run("setup");
    CHECK(code == 2 && opens && !seen && !logged[0]);

    clear_fixture();
    preview_plan = recovery_refused = 1;
    run("setup");
    CHECK(code == 1 && strstr(logged, "manual recovery") && strstr(logged, "saved hive data"));

    clear_fixture();
    preview_plan = transaction_pending = 1;
    run("setup");
    CHECK(strstr(logged, "Backup status 1"));

#if !SETUP_CONSOLE
    /* The command a held shortcut retirement keeps is the retry route. */
    clear_fixture();
    retained_launch = preview_plan = 1;
    launched_installed = 0;
    launched_operation = SETUP_INSTALL;
    run("SETUP.EXE /uninstall");
    retained_launch = 0;
    CHECK(seen && launched_installed && launched_operation == SETUP_UNINSTALL);
#endif

    {
        const char *line;
        clear_fixture();
        preview_plan = transaction_pending = shell_summary = accepted = 1;
        run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
        accepted = 0;
        shell_summary = 0;
        line = strstr(logged, "Shell item: Program Manager\\RDC WinHID\\Read Me\r\n");
        CHECK(code == EXIT_DONE && strstr(logged, "Recorded transaction pending.") && line &&
              !strstr(line + 1, "Shell item: "));
        CHECK(strstr(SETUP_CONSOLE ? output : logged, SETUP_CONSOLE ? "Not done: Program Manager\\RDC WinHID\\Read Me" :
                     "Shell item: Program Manager\\RDC WinHID\\Read Me"));
    }

    /* An undo that goes on does not list what the change would install. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = accepted = 1;
    {
        /* The phase numbers are private to setupapply.c. */
        static struct setup_workspace probe;
        while (probe.progress[0].phase < 16 && !setup_reversing(&probe))
            ++probe.progress[0].phase;
        summary_phase = (int)probe.progress[0].phase;
        CHECK(setup_reversing(&probe));
        ++probe.progress[0].phase;
        CHECK(setup_reversing(&probe));
        ++probe.progress[0].phase;
        CHECK(setup_reversing(&probe));     /* the undo that waits for a file */
        ++probe.progress[0].phase;
        CHECK(!setup_reversing(&probe));
        /* What Setup may finish unasked: not a cut-off apply, not an undo. */
        for (probe.progress[0].phase = 1; probe.progress[0].phase < 11; ++probe.progress[0].phase) {
            unsigned at = probe.progress[0].phase;
            CHECK(setup_finishable(&probe) == (at >= 3 && at != 2 && !setup_reversing(&probe)));
            CHECK(setup_closed(&probe) == (at == 10));
        }
    }
    run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
    CHECK(summary_phase < 16 && strstr(SETUP_CONSOLE ? output : resumed, "Setup is undoing a change") &&
          !strstr(SETUP_CONSOLE ? output : resumed, "started earlier"));
    CHECK(strstr(SETUP_CONSOLE ? output : resumed, "Reverse the recorded transaction?"));
    summary_phase = 0;
    /* A continued change keeps its own choice of the I2C drivers. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = accepted = 1;
    run(SETUP_CONSOLE ? "rdchcmd /noi2c /nopause" : "setup /noi2c");
    CHECK(code == EXIT_REFUSED && shell_summary);
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = accepted = 1;
    run(SETUP_CONSOLE ? "rdchcmd /i2c /nopause" : "setup /i2c");
    CHECK(code == EXIT_DONE && shell_summary);
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = accepted = shell_restart = 1;
    run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
    /* The restart finishes them: nothing reads like a failure. */
    CHECK(code == EXIT_RESTART && !strstr(SETUP_CONSOLE ? output : logged, "Not done"));
    shell_summary = accepted = shell_restart = 0;

    clear_fixture();
    preview_plan = missing_control = 1;
    run("setup");
    CHECK(strstr(logged, "Backup status 0") && !strstr(logged, "Owners stock PS/2"));

    clear_fixture();
    preview_plan = missing_inventory = 1;
    run("setup");
    CHECK(strstr(logged, "Backup status 0") && !strstr(logged, "Owners stock PS/2"));

    clear_fixture();
    ntfs = 0;
    existing_file = stop_numbered = 1;
    run("setup");
    CHECK(code == 2 && !seen && numbered_attempts == 1);
    CHECK(!strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0001.LOG"));

    /* NT 3.x gets the helper back for a change that waits for its restart. */
    {
        struct setup_result waiting = { 0 };
        static struct setup_step removal;
        struct setup_plan none = { 0 };
        enum setup_os os = system_adapter.os;
        entry_family = SETUP_NT34;
        waiting.restart = 1;
        args.request.mode = SETUP_UNATTENDED;
        args.request.operation = SETUP_UNINSTALL;
        shell_finishers = 0;
        system_adapter.os = OS_NT31;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 1);
        /* Not where the plan deletes the program the helper would run. */
        removal.action = STEP_WRITE;
        removal.object.kind = OBJ_FILE;
        strcpy(removal.object.name, "RDCHID\\SETUP.EXE");
        none.steps = &removal;
        none.count = 1;
        none.request.operation = SETUP_UNINSTALL;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 1);
        /* No logon finishes that removal: the result says to run Setup again. */
        CHECK(rerun_finishes);
        system_adapter.os = OS_NT40;
        finish_later(&waiting, &none);
        CHECK(!rerun_finishes);
        system_adapter.os = OS_NT31;
        /* A removal from that program leaves it, and gets the helper. */
        removal.action = STEP_INVENTORY;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 2 && !rerun_finishes);
        removal.action = STEP_WRITE;
        shell_finishers = 1;
        /* An upgrade that replaces that program still gets the helper. */
        none.request.operation = SETUP_UPGRADE;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 2 && !rerun_finishes);
#ifndef SETUP_INF_ENGINE
        /* A Program Manager that could not be connected to got no helper. */
        later_unreachable = 1;
        shell_finishers = 1;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 2 && rerun_finishes);
        later_unreachable = 0;
#endif
        shell_finishers = 1;
        none.count = 0;
        system_adapter.os = OS_NT40;
        finish_later(&waiting, &none);
        system_adapter.os = OS_NT31;
        args.request.mode = SETUP_PREVIEW;
        finish_later(&waiting, &none);
        args.request.mode = SETUP_UNATTENDED;
        waiting.restart = 0;
        finish_later(&waiting, &none);
        CHECK(shell_finishers == 1);
        /* NT 4.0: a change that waits for the restart is tried at every
         * logon until it is done, a removal is not. */
        system_adapter.os = OS_NT40;
        args.request.mode = SETUP_UNATTENDED;
        waiting.restart = 1;
        none.request.operation = SETUP_INSTALL;
        shell_retry = -1;
        finish_later(&waiting, &none);
        CHECK(shell_retry == 1);
        none.request.operation = SETUP_UNINSTALL;
        finish_later(&waiting, &none);
        CHECK(shell_retry == 0);
        shell_retry = -1;
        system_adapter.os = OS_NT31;
        none.request.operation = SETUP_INSTALL;
        finish_later(&waiting, &none);
        CHECK(shell_retry == -1);
        system_adapter.os = os;
    }
    /* Where files have no access list, Setup's own earlier log holds the name
     * in the root: going to Temp then is no failure. A file of another kind,
     * or a root that refuses the log, still is one. */
    /* A removal finished at logon, an upgrade and a second run, each with an
     * earlier log in Temp as well: the next free name takes the writes. */
    {
        unsigned n;
        for (n = 0; n < 3; ++n) {
            clear_fixture();
            memset(&between, 0, sizeof(between));
            ntfs = 0;
            remember_logs = 1;
            log_slots = 1 | 2;
            continued = 0;
            if (n == 0) {
                preview_plan = 1;
                between.on = between.open = between.removal = 1;
                between.selected = CMP_HIDI;
                run("setup /shellitems /nopause");
                CHECK(continued == 1 && code == EXIT_DONE);
            } else if (n == 1) {
                preview_plan = accepted = upgrade_plan = 1;
                next_previous = CMP_PS2 | CMP_HIDI;
                upgrades = 0;
                run("setup");
                CHECK(upgrades == 1 && code == EXIT_DONE);
                upgrade_plan = 0;
            } else {
                run("setup");
            }
            CHECK(!strcmp(last_path, "C:\\WINNT\\Temp\\RDCH0001.LOG"));
            CHECK(logged[0] && !strstr(logged, "default Setup log failed") &&
                  !strstr(output, "default Setup log failed"));
#if !SETUP_CONSOLE
            CHECK(strstr(output, "Details are in C:\\WINNT\\Temp\\RDCH0001.LOG."));
#endif
        }
        memset(&between, 0, sizeof(between));
    }
    /* A finished removal takes the empty folder with it, and names a Setup
     * that is still there. */
    {
        int left;
        enum setup_family family = entry_family;
        for (left = 0; left < 5; ++left) {
            clear_fixture();
            preview_plan = accepted = upgrade_plan = 1;
            next_previous = CMP_PS2 | CMP_HIDI;
            /* none left; on NT 3.1 another's file and the package's own;
             * the same bytes on NT 3.51, where no removal leaves one; the
             * package's own on NT 3.1 with items still to clear away */
            setup_left = left != 0;
            left_is_ours = left >= 2;
            items_left = left == 4;
            /* NT 3.x goes through the plan itself. */
            entry_family = left == 4 ? SETUP_NT34 : family;
            version_override = left == 3 ? (1057UL << 16) | (51UL << 8) | 3 :
                                           (528UL << 16) | (10UL << 8) | 3;
            run("setup /uninstall");
            CHECK(code == EXIT_DONE && folder_removals == (unsigned)(left == 0 || left == 2));
            CHECK(!strstr(output, "Retained object: RDCHID\\SETUP.EXE") == (left == 0 || left == 2));
            upgrade_plan = 0;
        }
        items_left = 0;
        entry_family = family;
    }
    /* An empty file in the root may be anyone's. */
    clear_fixture();
    ntfs = 0;
    remember_logs = log_slots = empty_log = 1;
    run("setup");
    CHECK(strstr(logged, "default Setup log failed") != NULL);
    clear_fixture();
    ntfs = 0;
    remember_logs = log_slots = bad_header = 1;
    run("setup");
    CHECK(strstr(logged, "default Setup log failed") != NULL);
    clear_fixture();
    ntfs = 0;
    fail_root = 1;
    run("setup");
    CHECK(strstr(logged, "default Setup log failed") != NULL);
    clear_fixture();
    run("setup");
    CHECK(!strcmp(last_path, "C:\\RDCHINST.LOG") &&
          !strstr(logged, "default Setup log failed"));

    /* NT 4.0 waits for its RunOnce program: that one starts the second and
     * ends before it reads or changes anything. */
    clear_fixture();
    preview_plan = transaction_pending = 1;
    second_runs = 1;
    handed_over = 0;
    shell_helpers = setup_finishes = 0;
    run("setup /shellitems");
    CHECK(handed_over == 1 && code == EXIT_DONE && !continued && !shell_helpers);
    /* With a dialog left open the change stays as it is: nothing is taken
     * or read, and no window shows. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    dialog_left = 1;
    writer_locks = shell_helpers = 0;
    run("setup /shellitems /nopause");
    CHECK(code == EXIT_DONE && !continued && !shell_helpers && !writer_locks && !*output);
    dialog_left = 0;
    /* The second one finishes the change. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    run("setup /shellitems /nopause");
    CHECK(handed_over == 1 && continued == 1 && setup_finishes == 1);
    second_runs = 0;
#ifndef SETUP_INF_ENGINE
    /* The helper item starts while the Setup that made it still works:
     * nothing is read or changed, no window shows, and the log says why. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    fact_concurrent = 1;
    version_override = (1057UL << 16) | (51UL << 8) | 3;
    shell_helpers = setup_finishes = 0;
    run("setup /shellitems /nopause");
    CHECK(code == EXIT_DONE && !continued && !setup_finishes && !shell_helpers && !*output &&
          strstr(logged, "Another Setup is running"));
    /* NT 4.0 has used up the value that brought the run: it goes on. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    version_override = (1381UL << 16) | 4;
    run("setup /shellitems /nopause");
    CHECK(!strstr(logged, "Another Setup is running"));
    /* One started by hand meanwhile says so on its one page, the last: no
     * Devices page whose Next would read again and go on. */
    {
        static const DWORD versions[] = { (1057UL << 16) | (51UL << 8) | 3,
                                          (1381UL << 16) | 4 };
        unsigned i;
        for (i = 0; i < 4 && !SETUP_CONSOLE; ++i) {
            clear_fixture();
            preview_plan = accepted = 1;
            version_override = versions[i % 2];
            run(i < 2 ? "setup" : "setup /uninstall");
            CHECK(code == EXIT_REFUSED && dialogs == 1 &&
                  strstr(output, "Close the other Setup or Settings session and retry."));
        }
    }
    accepted = 0;
    fact_concurrent = 0;
#endif
    /* Items left to the next logon: no window, so nothing says that Setup
     * has finished. */
    clear_fixture();
    version_override = (1057UL << 16) | (51UL << 8) | 3;
    preview_plan = nothing_recorded = 1;
    shell_summary = transaction_pending = 0;
    items_deferred = 1;
    shell_helpers = dialogs = 0;
    run("setup /shellitems /nopause");
    CHECK(shell_helpers == 1 && code == EXIT_DONE && !dialogs && !*output);
    items_deferred = 0;
    nothing_recorded = 0;
    /* NT 4.0 with nothing recorded: no item helper, no window, and the
     * value that brought the run goes. */
    clear_fixture();
    shell_helpers = 0;
    shell_retry = -1;
    preview_plan = nothing_recorded = 1;
    shell_summary = transaction_pending = 0;
    run("setup /shellitems /nopause");
    CHECK(!shell_helpers && code == EXIT_DONE && shell_retry == 0);
    CHECK(!slept);
    nothing_recorded = 0;
    /* The retry waits, and shows nothing while the change still waits. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    between.on = between.open = 1;
    between.undo = 2;
    dialogs = 0;
    run("setup /shellitems /nopause /unattended");
    CHECK(slept == 1 && !dialogs && code != EXIT_DONE);
    memset(&between, 0, sizeof(between));
    shell_summary = transaction_pending = 0;
    clear_fixture();
    shell_helpers = 0;
    version_override = (1057UL << 16) | (51UL << 8) | 3;
    run("setup /shellitems");
    CHECK(shell_helpers == 1 && strstr(logged, "Shell work 2, status 2"));
    /* A change that waited for this start is finished before the items. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = 1;
    shell_helpers = 0;
    setup_finishes = 0;
    finish_interactive = -1;
    run("setup /shellitems");
    CHECK(setup_finishes == 1);
    /* Done: nothing is left to try again. */
    CHECK(shell_retry == 0);
    /* A person asked for that change: calibration is offered now. */
    CHECK(finish_interactive == 1);
    /* NT 4.0 needs no helper then. */
    CHECK(shell_helpers == 0 && continued == 1 && code == EXIT_DONE);
    /* An unattended change asks nothing at the logon either. */
    clear_fixture();
    preview_plan = transaction_pending = shell_summary = recorded_quiet = 1;
    finish_interactive = -1;
    run("setup /shellitems");
    CHECK(finish_interactive == 0);
    recorded_quiet = 0;
    /* Setup, the helper at the next logon, and Setup once more: the last run
     * finds the change finished and the items made, and names nothing. On
     * NT 3.1 the PS/2 driver is blocked beside another keyboard driver. */
    {
        static const DWORD versions[] = { (528UL << 16) | (10UL << 8) | 3, (807UL << 16) | (50UL << 8) | 3,
                                          (1057UL << 16) | (51UL << 8) | 3 };
        unsigned i;
        for (i = 0; i < 6; ++i) {
            memset(&between, 0, sizeof(between));
            between.on = between.open = 1;
            between.selected = CMP_TOUCHPAD;
            between.blocked = i > 2;
            clear_fixture();
            preview_plan = 1;
            version_override = versions[i % 3];
            shell_helpers = setup_finishes = 0;
            run("setup /shellitems");
            CHECK(!between.open && between.items == 1 && code == EXIT_DONE);
            /* Calibration is offered also where a part was blocked. */
            CHECK(setup_finishes == 1);
            clear_fixture();
            preview_plan = accepted = 1;
            version_override = versions[i % 3];
            run(SETUP_CONSOLE ? "rdchcmd /touchpad /yes /nopause" : "setup /touchpad");
            CHECK(code == EXIT_DONE && !continued && !strstr(output, "Not done") &&
                  !strstr(logged, "Shell item: "));
        }
        /* A run that ends done starts the status program once where this
         * installation has its Startup item, also a run that only did the
         * shell work; not without the item, at a removal or silently. */
        {
            static const char *const lines[] = { "setup /shellitems", "setup /shellitems",
                "setup /shellitems", "setup /uninstall", "setup /shellitems /unattended" };
            for (i = 0; i < 5; ++i) {
                memset(&between, 0, sizeof(between));
                between.on = 1;
                between.open = i == 1;
                between.selected = CMP_TOUCHPAD;
                monitor_made = i != 2;
                monitor_starts = 0;
                clear_fixture();
                preview_plan = 1;
                accepted = i == 3;
                version_override = versions[2];
                run(lines[i]);
                CHECK(monitor_starts == (i < 2 ? 1U : 0U));
            }
        }
        monitor_made = 0;
        /* Another Setup works with the driver host: the next logon tries again. */
        between.open = 1;
        between.items = 0;
        clear_fixture();
        preview_plan = host_busy = 1;
        version_override = versions[0];
        run("setup /shellitems");
        CHECK(between.open && !between.items && !continued);
        host_busy = 0;
        /* A removal that ends there gives rdc-winwdm's host back. */
        between.removal = 1;
        between.selected = 0;
        between.note = HOST_EARLY;
        clear_fixture();
        preview_plan = 1;
        version_override = versions[0];
        host_given_back = 0;
        run("setup /shellitems");
        CHECK(!between.open && host_given_back == 1);
        /* A person who runs Setup after a removal that waited for its
         * restart is told the result, and nothing is planned after it. A run
         * told what to install goes on to that. */
        {
            static const char *const lines[] = {
                SETUP_CONSOLE ? "rdchcmd /nopause" : "setup",
                SETUP_CONSOLE ? "rdchcmd /nopause" : "setup",
                SETUP_CONSOLE ? "rdchcmd /touchpad /nopause" : "setup /touchpad",
                "rdchcmd /touchpad /yes /nopause" };
            /* Only the console program can run without questions. */
            for (i = 0; i < (SETUP_CONSOLE ? 4U : 3U); ++i) {
                between.removal = between.open = 1;
                between.selected = 0;
                between.note = 0;
                between.blocked = i == 1;
                clear_fixture();
                preview_plan = 1;
                version_override = versions[2];
                box_plan_count = 0;
                uninstall_repairs = setup_finishes = 0;
                accepted = 1;
                finish_tried = 0;
                run(lines[i]);
                CHECK(!between.open && continued == 1);
                CHECK(box_plan_count == (i < 2 ? 1U : 2U));
                if (i < 2) {
                    CHECK(!uninstall_repairs && !setup_finishes);
                    CHECK(folder_removals == (unsigned)!i);
                    CHECK(code == (unsigned)(i ? EXIT_PENDING : EXIT_DONE));
                }
            }
            between.blocked = 0;
            /* An upgrade is not an installation: it does not go on. */
            between.removal = between.open = 1;
            clear_fixture();
            preview_plan = 1;
            version_override = versions[2];
            finish_tried = 0;
            run(SETUP_CONSOLE ? "rdchcmd /upgrade /nopause" : "setup /upgrade");
            CHECK(!between.open && continued == 1 && code == (unsigned)setup_exit_code(EXIT_REFUSED));
        }
        /* An undo that waits for its restart is gone through on NT 4.0, so
         * that RunOnce is made again; after the restart it waits for the
         * user. Neither makes shell items. */
        for (i = 1; i < 3; ++i) {
            between.removal = between.note = 0;
            between.open = 1;
            between.items = 0;
            between.undo = (int)i;
            clear_fixture();
            preview_plan = 1;
            run("setup /shellitems");
            CHECK(continued == (i == 1 ? 1U : 0U) && between.open && !between.items && code == EXIT_PENDING);
        }
        memset(&between, 0, sizeof(between));
        accepted = host_given_back = 0;
        clear_fixture();
    }

    failures += s5_entry_routes();
    {
        static const struct {
            DWORD reported;
            unsigned build;
            const char *version;
        } cases[] = {
            {(9200UL << 16) | (2UL << 8) | 6, 0, "Windows NT 6.2, build 9200"},
            {(9600UL << 16) | (3UL << 8) | 6, 0, "Windows NT 6.3, build 9600"},
            {(9200UL << 16) | (2UL << 8) | 6, 19045, "Windows NT 10.0, build 19045"},
            {(9200UL << 16) | (2UL << 8) | 6, 26100, "Windows NT 10.0, build 26100"}
        };
        unsigned i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            const char *page, *notice;
            clear_fixture();
            entry_family = SETUP_NT_X86;
            is_modern = route_offered = preview_plan = 1;
            version_override = cases[i].reported;
            native_build = cases[i].build;
            native_version_mode = native_build ? 1 : -1;
            run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
            page = SETUP_CONSOLE ? output : preview_output;
            notice = strstr(page, NEWER_TEXT);
            CHECK(code == EXIT_DONE && inf_opens == 1 && !seen && opens);
            CHECK(native_version_reads == 1 && strstr(logged, "Modern plan") &&
                  strstr(logged, cases[i].version) &&
                  strstr(logged, "Newer system: " NEWER_TEXT));
            CHECK(strstr(page, "Modern plan") && notice && strstr(notice, cases[i].version) &&
                  !strstr(notice + 1, NEWER_TEXT));
        }
    }

    for (keep_wanted = 1; keep_wanted >= 0; --keep_wanted) {
        const char *last;
        clear_fixture();
        finished_page[0] = 0;
        entry_family = SETUP_NT_X86;
        is_modern = route_offered = preview_plan = 1;
        run(SETUP_CONSOLE ? "rdchcmd /nopause" : "setup");
        last = SETUP_CONSOLE ? output : finished_page;
        CHECK(code == EXIT_DONE && strstr(last, "has finished."));
        CHECK(!strstr(last, "Keep Test Mode on as long as RDC WinHID is installed.") == !keep_wanted);
    }
    keep_wanted = 0;

    run_provider_version(&launcher, "SETUP.EXE /LIST", 1);
    {
        const char *page = SETUP_CONSOLE ? output : preview_output;
        const char *notice = strstr(page, NEWER_TEXT);
        CHECK(code == 0 && launches == 1 && !opens && native_version_reads == 1);
        CHECK(notice && !strstr(notice + 1, NEWER_TEXT) &&
              strstr(page, "Windows NT 10.0, build 26100"));
    }

    CHECK(!tables_apart);
    printf("Setup entry fixture: %u failures\n", failures);
    return failures != 0;
}
