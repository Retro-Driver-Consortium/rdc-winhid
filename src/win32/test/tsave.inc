/* SPDX-License-Identifier: GPL-2.0-or-later */

static char quick_folder[CF_PATH];
static int quick_docs_available;
static unsigned quick_docs_calls;
static const char quick_docs_root[] = "A:\\Docs\\RDC WinHID Reports";
static unsigned quick_writes, quick_removals, quick_zip_opens, quick_unfinished;
static int quick_real_report, mixed_save, mixed_text, mixed_raw;
static char quick_report_text[sizeof(output)];
static unsigned quick_report_size, quick_report_position;
static const char quick_report_token;
static int quick_report_result, quick_settings_written, capture_settings;
static const char snapshot_path[] = "A:\\RDC\\A010000A.SET";
static int snapshot_test, snapshot_present, snapshot_open, snapshot_deleted;
static unsigned snapshot_writes;
static int pair_test, short_test, pair_touch_opens;
static unsigned short_calls[2], short_open;
static char short_text[256];
static unsigned pair_text_opens, pair_raw_opens, pair_raw_writes, pair_canaries, pair_counter_canaries;
enum { SNAPSHOT_WRITE_FAIL = 1, SNAPSHOT_FLUSH_FAIL, SNAPSHOT_COLLISION, SNAPSHOT_INCOMPLETE };

#include <setjmp.h>
static jmp_buf quick_cut;
static unsigned cut_tracking, cut_boundary, cut_at, final_folders, final_zips;
static const char quick_lock_token;
static int quick_fs;
static char quick_stale_lock[CF_PATH];
/* Real-disk publication: plant a foreign final item before rename 1 or 2,
 * fail the staged archive, cut between the renames, and keep the lock. */
enum { PUBLISH_FOLDER_TAKEN = 1, PUBLISH_ZIP_TAKEN };
static int publish_taken, publish_zip_fails, publish_cut, publish_settings_fail;
static HANDLE publish_lock = INVALID_HANDLE_VALUE;
/* A reader holding the published README with read sharing only, released
 * at the given pause (0 keeps it), and a note write cut short once. */
static HANDLE publish_reader = INVALID_HANDLE_VALUE;
static unsigned publish_hold, publish_release_at, publish_pauses;
static int publish_short, publish_truncate_fails;
static const char publish_note[] = "\r\nSome parts could not be saved.\r\n";

/* Classify a path by its trailing name only: a parent may contain ".zip". */
static int publish_suffix(const char *path, const char *suffix)
{
    size_t n = strlen(path), k = strlen(suffix);
    return n >= k && !strcmp(path + n - k, suffix);
}

/* The suite's client helpers collect text in memory; real-disk saves write files. */
static HANDLE publish_open(const char *path, DWORD creation)
{
    return CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, creation,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

static int publish_write(void *file, const void *data, unsigned n)
{
    DWORD done;
    if (publish_short && n == sizeof publish_note - 1 && !memcmp(data, publish_note, n)) {
        publish_short = 0;
        WriteFile(file, data, 5, &done, NULL);
        return 0;
    }
    return WriteFile(file, data, n, &done, NULL) && done == n;
}

/* The cut-back after a failed note write can fail too. */
static BOOL WINAPI quick_truncate(HANDLE file)
{
    return !publish_truncate_fails && SetEndOfFile(file);
}

static void WINAPI quick_sleep(DWORD ms)
{
    check(ms == 100, "the note retry pauses 100 ms");
    if (++publish_pauses == publish_release_at && publish_reader != INVALID_HANDLE_VALUE) {
        CloseHandle(publish_reader);
        publish_reader = INVALID_HANDLE_VALUE;
    }
}

static int publish_finish(HANDLE file, int result)
{
    if (result != CF_FAILED && !FlushFileBuffers(file)) result = CF_FAILED;
    if (!CloseHandle(file)) result = CF_FAILED;
    return result;
}

static void publish_plant(const char *target, int zip)
{
    char path[CF_PATH];
    HANDLE file;
    DWORD done;

    lstrcpyA(path, target);
    if (!zip) {
        check(CreateDirectoryA(target, NULL), "plant a foreign final folder");
        lstrcatA(path, "\\OTHER.TXT");
    }
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    check(file != INVALID_HANDLE_VALUE && WriteFile(file, "other", 5, &done, NULL) && done == 5,
          "plant a foreign final item");
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
}

static void save_boundary(void)
{
    if (cut_tracking && ++cut_boundary == cut_at) longjmp(quick_cut, 1);
}

static BOOL WINAPI quick_move(LPCSTR source, LPCSTR target)
{
    char staged[CF_PATH];
    if (quick_fs) {
        int zip = publish_suffix(target, ".zip");
        if (zip && publish_cut) longjmp(quick_cut, 1);
        if (publish_taken == (zip ? PUBLISH_ZIP_TAKEN : PUBLISH_FOLDER_TAKEN))
            publish_plant(target, zip);
        if (zip && publish_hold) {
            char readme[CF_PATH];
            lstrcpyA(readme, target);
            lstrcpyA(readme + lstrlenA(readme) - 4, "\\README.TXT");
            publish_reader = CreateFileA(readme, GENERIC_READ, FILE_SHARE_READ, NULL,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            check(publish_reader != INVALID_HANDLE_VALUE, "hold the published README");
        }
        return MoveFileA(source, target);
    }
    if (!final_folders) save_boundary();
    strcpy(staged, target);
    if (publish_suffix(target, ".zip")) {
        strcat(staged, ".tmp");
        check(!strcmp(source, staged) && final_folders, "zip publishes from staging after folder");
        ++final_zips;
    } else {
        strcat(staged, ".TMP");
        check(!strcmp(source, staged) && !strcmp(source, quick_folder),
              "folder publishes from staging");
        strcpy(quick_folder, target);
        ++final_folders;
    }
    return TRUE;
}

static BOOL WINAPI quick_mkdir(LPCSTR path, LPSECURITY_ATTRIBUTES security)
{
    if (quick_fs) return CreateDirectoryA(path, security);
    if (strcmp(path, "A:\\RDC\\Reports") && strcmp(path, quick_docs_root))
        strcpy(quick_folder, path);
    return TRUE;
}

BOOL WINAPI quick_rmdir(LPCSTR path)
{
    if (quick_fs) return RemoveDirectoryA(path);
    if (strcmp(path, quick_folder) || quick_unfinished) return FALSE;
    ++quick_removals;
    return TRUE;
}

static BOOL WINAPI quick_delete(LPCSTR path)
{
    if (quick_fs) return DeleteFileA(path);
    if (pair_test) return TRUE;
    if (snapshot_test) {
        if (strcmp(path, snapshot_path) || !snapshot_present || snapshot_open) return FALSE;
        ++snapshot_deleted;
        snapshot_present = 0;
        return TRUE;
    }
    if ((strncmp(path, quick_folder, strlen(quick_folder)) &&
         !publish_suffix(path, ".zip.tmp")) || !quick_unfinished)
        return FALSE;
    --quick_unfinished;
    return TRUE;
}

static HANDLE WINAPI quick_find(LPCSTR path, LPWIN32_FIND_DATAA data)
{
    if (quick_fs) return FindFirstFileA(path, data);
    memset(data, 0, sizeof *data);
    if (quick_real_report && strstr(path, "\\*.*")) {
        data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        data->nFileSizeLow = quick_report_size;
        data->nFileSizeHigh = 0;
        strcpy(data->cFileName, "REPORT.TXT");
    } else {
        data->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    }
    return (HANDLE)1;
}

static BOOL WINAPI quick_next(HANDLE search, LPWIN32_FIND_DATAA data)
{
    return quick_fs && FindNextFileA(search, data);
}

static BOOL WINAPI quick_find_close(HANDLE search)
{
    return !quick_fs || FindClose(search);
}

static DWORD WINAPI quick_error(void)
{
    if (quick_fs) return GetLastError();
    if (short_test || (mixed_save && !cut_tracking)) return ERROR_FILE_NOT_FOUND;
    return snapshot_test == SNAPSHOT_COLLISION ? ERROR_FILE_EXISTS : ERROR_NO_MORE_FILES;
}

static int quick_report(const char *path, const char *origin, DWORD creation,
                        cf_detail_fn visit, void *context, enum cf_export_mode mode)
{
    if (quick_fs) {
        HANDLE file = publish_open(path, creation);
        if (file == INVALID_HANDLE_VALUE) return CF_FAILED;
        return publish_finish(file, publish_write(file, "Report.\r\n", 9) ? CF_DONE : CF_FAILED);
    }
    if (mixed_save) {
        int result;
        save_boundary();
        result = cf_export_report(path, origin, creation, visit, context, mode);
        save_boundary();
        return result;
    }
    if (quick_real_report && strstr(path, "\\REPORT.TXT")) {
        int result = cf_save_report(path, origin, creation);
        quick_report_size = used;
        memcpy(quick_report_text, output, used + 1);
        return result;
    }
    if (quick_docs_available && !strncmp(path, quick_docs_root, strlen(quick_docs_root)))
        return CF_INCOMPLETE;
    return quick_report_result;
}

static HANDLE WINAPI quick_create_file(LPCSTR path, DWORD access, DWORD share,
                                       LPSECURITY_ATTRIBUTES security, DWORD creation,
                                       DWORD flags, HANDLE template_file)
{
    if (!quick_fs && flags == FILE_FLAG_DELETE_ON_CLOSE)
        return (HANDLE)&quick_lock_token;
    if (quick_fs && flags == FILE_FLAG_DELETE_ON_CLOSE && publish_cut) {
        publish_lock = CreateFileA(path, access, share, security, creation, flags, template_file);
        return publish_lock;
    }
    if (quick_real_report && strstr(path, "\\REPORT.TXT") &&
        access == GENERIC_READ && creation == OPEN_EXISTING) {
        quick_report_position = 0;
        return (HANDLE)&quick_report_token;
    }
    if (quick_fs && flags == FILE_FLAG_DELETE_ON_CLOSE && !strcmp(path, quick_stale_lock))
        flags = FILE_ATTRIBUTE_NORMAL;
    return CreateFileA(path, access, share, security, creation, flags, template_file);
}

static DWORD WINAPI quick_file_size(HANDLE file, LPDWORD high)
{
    if (file != (HANDLE)&quick_report_token) return GetFileSize(file, high);
    *high = 0;
    return quick_report_size;
}

static DWORD WINAPI quick_seek(HANDLE file, LONG offset, PLONG high, DWORD method)
{
    if (file != (HANDLE)&quick_report_token) return SetFilePointer(file, offset, high, method);
    if (offset || high || method != FILE_BEGIN) return 0xffffffffUL;
    quick_report_position = 0;
    return 0;
}

static BOOL WINAPI quick_read(HANDLE file, LPVOID data, DWORD count, LPDWORD got,
                              LPOVERLAPPED overlapped)
{
    if (file != (HANDLE)&quick_report_token) return ReadFile(file, data, count, got, overlapped);
    if (count > quick_report_size - quick_report_position) return FALSE;
    memcpy(data, quick_report_text + quick_report_position, count);
    quick_report_position += count;
    *got = count;
    return TRUE;
}

static BOOL WINAPI quick_close(HANDLE file)
{
    if (quick_fs) return CloseHandle(file);
    if (file == (HANDLE)&quick_lock_token) return TRUE;
    save_boundary();
    return file == (HANDLE)&quick_report_token || CloseHandle(file);
}

static int save_ioctl(DWORD code, const DWORD *in, void *outbuf, DWORD size, DWORD *got)
{
    if (short_test && code == RDCHCTL_LIST_DEVICES) {
        struct rdch_evidence ev = {0};
        BYTE *p = outbuf;
        if (size < 2 * RDCH_EV_SIZE) return 0;
        ev.index = 9;
        ev.function = RDCH_FN_PS2;
        rdch_evidence_write(p, &ev);
        ev.index = 17;
        ev.function = RDCH_FN_SMBUS;
        rdch_evidence_write(p + RDCH_EV_SIZE, &ev);
        *got = 2 * RDCH_EV_SIZE;
        return 1;
    }
    if (short_test && code == RDCHCTL_GET_SNAPSHOT) {
        struct rdch_snapshot snap = {RDCH_DRV_VXD,0,RDCH_FN_PS2,0,1};
        rdch_u8 ident[4] = {0};
        struct rdch_snapshot_block block = {RDCH_SN_PS2_ID,sizeof ident,NULL};
        unsigned slot = *in == 17;
        block.data = ident;
        snap.index = *in;
        if (slot) snap.function = RDCH_FN_SMBUS;
        if (++short_calls[slot] == 1 || slot) {
            *got = rdch_snapshot_write(outbuf, RDCH_SN_SIZE, &snap, &block, 1);
            if (slot) rdch_put32((BYTE *)outbuf + 8, 100);
        } else *got = rdch_snapshot_write(outbuf, size, &snap, &block, 1);
        return *got != 0;
    }
    return cf_ioctl(code, in, outbuf, size, got);
}

static void WINAPI save_local_time(LPSYSTEMTIME time)
{
    memset(time, 0, sizeof *time);
    time->wMonth = 10;
    time->wDay = 1;
}

static DWORD WINAPI save_attributes(LPCSTR path)
{
    return short_test || mixed_save ? 0xffffffffUL : GetFileAttributesA(path);
}

static HANDLE quick_open(const char *path, DWORD creation)
{
    size_t n = strlen(path);
    save_boundary();
    if (n >= 8 && !strcmp(path + n - 8, ".zip.tmp")) ++quick_zip_opens;
    if (quick_fs) {
        if (publish_zip_fails && n >= 8 && !strcmp(path + n - 8, ".zip.tmp"))
            return INVALID_HANDLE_VALUE;
        if (publish_settings_fail && publish_suffix(path, "\\RDCHSET.TXT")) {
            SetLastError(ERROR_ACCESS_DENIED);
            return INVALID_HANDLE_VALUE;
        }
        return publish_open(path, creation);
    }
    if (mixed_save) {
        if (n >= 3 && !strncmp(path + n - 3, ".S", 2)) ++mixed_text;
        if (n >= 3 && !strncmp(path + n - 3, ".R", 2)) ++mixed_raw;
        return (HANDLE)1;
    }
    if (quick_real_report) {
        if (n >= 8 && !strcmp(path + n - 8, ".zip.tmp")) {
            reset();
            return (HANDLE)3;
        }
        return (HANDLE)1;
    }
    if (short_test) {
        if (full_fixture && strstr(path, ".SET")) return (HANDLE)5;
        if (full_fixture && strstr(path, ".S") && strcmp(path, "A:\\RDC\\A010000A.S0") &&
            strcmp(path, "A:\\RDC\\A010000A.S1")) {
            ++pair_touch_opens;
            return (HANDLE)1;
        }
        if (full_fixture && strstr(path, ".R") && strcmp(path, "A:\\RDC\\A010000A.R0"))
            return (HANDLE)2;
        if (!strcmp(path, "A:\\RDC\\A010000A.S1")) {
            ++short_open;
            return (HANDLE)4;
        }
        if (!strcmp(path, "A:\\RDC\\A010000A.LCK") ||
            !strcmp(path, "A:\\RDC\\RDCHSET.TXT")) return (HANDLE)5;
    }
    if (pair_test) {
        check(creation == CREATE_NEW, "snapshot pair creates files exclusively");
        if (!strcmp(path, "A:\\RDC\\A010000A.R0")) {
            ++pair_raw_opens;
            return (HANDLE)2;
        }
        check(!strcmp(path, "A:\\RDC\\A010000A.S0"), "snapshot pair opens its decoded file");
        ++pair_text_opens;
        return (HANDLE)1;
    }
    if (snapshot_test) {
        check(!strcmp(path, snapshot_path) && creation == CREATE_NEW,
              "snapshot settings create the sidecar exclusively");
        if (snapshot_present) return INVALID_HANDLE_VALUE;
        snapshot_present = snapshot_open = 1;
        return (HANDLE)1;
    }
    if (capture_settings || (quick_settings_written && strstr(path, "\\RDCHSET.TXT")))
        return (HANDLE)1;
    ++quick_unfinished;
    return (HANDLE)2;
}

static int quick_write(void *file, const void *data, unsigned n)
{
    if (quick_fs) return publish_write(file, data, n);
    if (mixed_save) return 1;
    if (quick_real_report) return file != (HANDLE)3 || collect(NULL, data, n);
    if (short_test && file == (HANDLE)4) {
        size_t used = strlen(short_text);
        if (n >= sizeof short_text - used) return 0;
        memcpy(short_text + used, data, n);
        short_text[used + n] = 0;
        return 1;
    }
    if (pair_test) {
        if (file == (HANDLE)2) {
            unsigned i;
            const char *bytes = data;
            ++pair_raw_writes;
            for (i = 0; i + 4 <= n; ++i)
                if (!memcmp(bytes + i, "KEYS", 4)) ++pair_canaries;
                else if (!memcmp(bytes + i, "TYPE", 4)) ++pair_counter_canaries;
        }
        else if (capture_settings) return collect(NULL, data, n);
        return 1;
    }
    if (snapshot_test) {
        ++snapshot_writes;
        return snapshot_test != SNAPSHOT_WRITE_FAIL || snapshot_writes == 1;
    }
    if (capture_settings) return collect(NULL, data, n);
    ++quick_writes;
    return file == (HANDLE)1;
}

static int quick_finish(HANDLE file, int result)
{
    if (quick_fs) return publish_finish(file, result);
    save_boundary();
    if (quick_real_report || pair_test || mixed_save) return result;
    if (!snapshot_test) return cf_finish(file, result);
    check(snapshot_open && file == (HANDLE)1, "snapshot settings finish the open sidecar");
    snapshot_open = 0;
    return snapshot_test == SNAPSHOT_FLUSH_FAIL ? CF_FAILED : result;
}

#define CreateDirectoryA quick_mkdir
#define MoveFileA quick_move
#define DeleteFileA quick_delete
#define RemoveDirectoryA quick_rmdir
#define FindFirstFileA quick_find
#define FindNextFileA quick_next
#define FindClose quick_find_close
#define GetLastError quick_error
#define cf_export_report(path, origin, creation, visit, context, mode) \
    quick_report(path, origin, creation, visit, context, mode)
#define cf_output_file quick_open
#define cf_file_write quick_write
#define cf_finish quick_finish
#define CreateFileA quick_create_file
#define GetFileSize quick_file_size
#define SetFilePointer quick_seek
#define ReadFile quick_read
#define CloseHandle quick_close
#define GetLocalTime save_local_time
#define Sleep quick_sleep
#define SetEndOfFile quick_truncate
#define GetFileAttributesA save_attributes
#define GlobalAlloc inventory_alloc
#define GlobalFree inventory_free
#ifdef RDCH_SAVE_MUTANT
#include "save-mutant.c"
#else
#include "../save.c"
#endif
#undef GlobalAlloc
#undef GlobalFree
#undef GetFileAttributesA
#undef SetEndOfFile
#undef Sleep
#undef GetLocalTime
#undef CloseHandle
#undef ReadFile
#undef SetFilePointer
#undef GetFileSize
#undef CreateFileA
#undef cf_finish
#undef cf_file_write
#undef cf_output_file
#undef cf_export_report
#undef GetLastError
#undef FindClose
#undef FindNextFileA
#undef FindFirstFileA
#undef RemoveDirectoryA
#undef DeleteFileA
#undef MoveFileA
#undef CreateDirectoryA

static void prepare_quicksave(void)
{
    strcpy(app.program, "A:\\RDC");
    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    app.os.dwMinorVersion = 1;
    app.caps = 0;
    quick_writes = quick_removals = quick_zip_opens = quick_unfinished = 0;
    quick_report_result = CF_FAILED;
    quick_docs_calls = 0;
    quick_docs_available = 0;
    quick_settings_written = 0;
    final_folders = final_zips = cut_boundary = 0;
    quick_folder[0] = 0;
}

static void test_quicksave_results(void)
{
    char folder[CF_PATH];
    int result, ok;

    prepare_quicksave();
    strcpy(quick_folder, "A:\\RDC\\Reports\\fixture.TMP");
    inventory_allocations = inventory_live = 0;
    inventory_fail_at = 1;
    {
        SYSTEMTIME time;
        memset(&time, 0, sizeof time);
        result = save_quick_folder(quick_folder, "A:\\RDC\\Reports\\fixture", &time,
                                   CF_EXPORT_ORDINARY);
    }
    inventory_fail_at = 0;
    check(result == CF_FAILED && quick_removals == 1 && !quick_writes &&
          !quick_zip_opens && !final_folders && !final_zips &&
          inventory_allocations == 1 && !inventory_live,
          "Quick save archive allocation failure removes the empty staging folder");

    prepare_quicksave();
    result = cf_quicksave(folder);
    ok = result == CF_FAILED && quick_folder[0] && !folder[0] && quick_writes &&
         quick_removals == 1 && !quick_zip_opens && !quick_unfinished;
    check(ok, "Quick save returns 2 when every write fails");
    if (ok) puts("PASS Quick save returns 2 when every write fails");

    prepare_quicksave();
    quick_docs_available = 1;
    result = cf_quicksave(folder);
    ok = result == CF_INCOMPLETE && !strcmp(folder, quick_folder) &&
         !strncmp(folder, quick_docs_root, strlen(quick_docs_root)) &&
         quick_removals == 1 && quick_docs_calls == 1 && !quick_unfinished;
    check(ok, "Quick save removes the failed local folder and retries in Documents");
    if (ok) puts("PASS Quick save removes the failed local folder and retries in Documents");

    prepare_quicksave();
    quick_report_result = CF_INCOMPLETE;
    result = cf_quicksave(folder);
    ok = result == CF_INCOMPLETE && !strcmp(folder, quick_folder) && !quick_removals &&
         !quick_docs_calls;
    check(ok, "Quick save counts a finished report with incomplete sections");
    if (ok) puts("PASS Quick save counts a finished report with incomplete sections");

    prepare_quicksave();
    quick_settings_written = 1;
    result = cf_quicksave(folder);
    ok = result == CF_INCOMPLETE && !strcmp(folder, quick_folder) && !quick_removals;
    check(ok, "Quick save counts settings when the report fails");
    if (ok) puts("PASS Quick save counts settings when the report fails");
}

static void test_quicksave_cuts(void)
{
    char folder[CF_PATH];
    unsigned last;

    prepare_quicksave();
    app.vxd = 0;
    app.caps = RDCHCAP_SNAPSHOT_DETAIL;
    review_fixture = 8;
    full_fixture = mixed_save = fixture_report_output = quick_real_report = cut_tracking = 1;
    cut_at = 0;
    reset();
    cf_quicksave(folder);
    last = cut_boundary;
    check(last > 8 && quick_zip_opens == 1 && final_folders == 1 && final_zips == 1,
          "baseline quick save reaches snapshot, README and zip boundaries");
    for (cut_at = 1; cut_at <= last; ++cut_at) {
        cut_boundary = final_folders = final_zips = 0;
        reset();
        if (!setjmp(quick_cut)) {
            cf_quicksave(folder);
            check(0, "quick save reaches requested cut");
        }
        check(!final_folders && !final_zips && strstr(quick_folder, ".TMP"),
              "interrupted save exposes only staging names");
    }
    cut_tracking = 0;
    mixed_save = review_fixture = full_fixture = fixture_report_output = quick_real_report = 0;
}

static void test_stale_quicksave_parent(const char *name)
{
    static const struct {
        const char *name;
        int directory, remains;
    } items[] = {
        {"2000-10-01_000000.TMP", 1, 0},
        {"2000-10-01_000000.zip.tmp", 0, 0},
        {"2000-10-01_000000", 1, 1},
        {"2000-10-01_000000.zip", 0, 1},
        {"unrelated.zip.tmp", 0, 1},
        {"2000-02-30_000000.TMP", 1, 1},
        {"2000-10-01_000001_B.zip.tmp", 0, 1},
        {"2000-10-01_000001_C.TMP", 1, 1},
        {"2000-10-01_000001_C.zip.tmp", 0, 1},
        {"2000-10-01_000001_D.TMP", 1, 0},
        {"2000-10-01_000000_B.zip.tmp", 1, 1},
        {"2000-10-01_000000.LCK", 0, 0},
        {"2000-10-01_000001_E.LCK", 0, 0}
    };
    char parent[CF_PATH], root[CF_PATH], path[CF_PATH], out[CF_PATH], staging[CF_PATH];
    HANDLE file, blocked = INVALID_HANDLE_VALUE, live, next;
    unsigned i;

    if (!GetTempFileNameA(".", "qsv", 0, parent) || !DeleteFileA(parent) ||
        !CreateDirectoryA(parent, NULL) || !cf_join(root, parent, name) ||
        !CreateDirectoryA(root, NULL)) {
        check(0, "create quick-save fixture parent");
        return;
    }
    for (i = 0; i < sizeof items / sizeof items[0]; ++i) {
        cf_join(path, root, items[i].name);
        if (items[i].directory) {
            check(CreateDirectoryA(path, NULL), "create quick-save fixture directory");
            cf_join(path, path, "REPORT.TXT");
        }
        file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        check(file != INVALID_HANDLE_VALUE, "create quick-save fixture file");
        if (i == 6) blocked = file;
        else if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        if (i == 0) {
            cf_join(path, root, items[i].name);
            cf_join(path, path, "README.TXT");
            file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            check(file != INVALID_HANDLE_VALUE, "create second stale staging member");
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        }
    }
    cf_join(path, root, "2000-10-01_000001_C");
    quick_fs = 1;
    live = lock_quick_base(path);
    check(live != INVALID_HANDLE_VALUE, "hold another save's lock");
    cf_join(quick_stale_lock, root, "2000-10-01_000001_E.LCK");
    next = create_quick_folder(parent, name, "2000-10-01_000000", out, staging);
    quick_stale_lock[0] = 0;
    quick_fs = 0;
    check(next != INVALID_HANDLE_VALUE && !strcmp(cf_basename(out), "2000-10-01_000000_A"),
          "cleanup permits a new staging directory beside a final folder");
    if (next != INVALID_HANDLE_VALUE) {
        CloseHandle(next);
        check(RemoveDirectoryA(staging), "remove new fixture staging directory");
    }
    cf_join(path, root, "2000-10-01_000001_C.LCK");
    check(GetFileAttributesA(path) != 0xffffffffUL, "quick-save cleanup preserves live lock");
    if (live != INVALID_HANDLE_VALUE) CloseHandle(live);
    if (blocked != INVALID_HANDLE_VALUE) CloseHandle(blocked);
    for (i = 0; i < sizeof items / sizeof items[0]; ++i) {
        cf_join(path, root, items[i].name);
        check((GetFileAttributesA(path) != 0xffffffffUL) == items[i].remains,
              items[i].remains ? "quick-save cleanup preserves protected item" :
              strstr(items[i].name, ".LCK") ? "quick-save cleanup removes stale lock" :
                                              "quick-save cleanup removes stale item");
        if (items[i].directory) {
            if (items[i].remains) {
                cf_join(path, path, "REPORT.TXT");
                check(DeleteFileA(path), "protected staging member survived cleanup");
                cf_join(path, root, items[i].name);
            }
            quick_fs = 1;
            remove_quick_staging(path);
            quick_fs = 0;
        } else DeleteFileA(path);
    }
    check(RemoveDirectoryA(root) && RemoveDirectoryA(parent), "remove quick-save fixture parent");
}

static void test_stale_quicksave(void)
{
    test_stale_quicksave_parent("Reports");
    test_stale_quicksave_parent("RDC WinHID Reports");
}

static int publish_exists(const char *root, const char *name)
{
    char path[CF_PATH];
    return cf_join(path, root, name) && GetFileAttributesA(path) != 0xffffffffUL;
}

static int publish_text(const char *root, const char *name, const char *text)
{
    char path[CF_PATH], data[512];
    HANDLE file;
    DWORD got = 0;
    size_t n = strlen(text);
    int ok;

    if (!cf_join(path, root, name)) return 0;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = ReadFile(file, data, sizeof data - 1, &got, NULL);
    CloseHandle(file);
    data[ok ? got : 0] = 0;
    return ok && got >= n && !strcmp(data + got - n, text);
}

/* The archive stores its members, so a member's text is a byte run in it. */
static int publish_zip_text(const char *root, const char *name, const char *text)
{
    static char data[65536];
    char path[CF_PATH];
    HANDLE file;
    DWORD got = 0, i;
    size_t n = strlen(text);
    int ok;

    if (!cf_join(path, root, name)) return 0;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = ReadFile(file, data, sizeof data, &got, NULL);
    CloseHandle(file);
    if (!ok || got < n) return 0;
    for (i = 0; i + n <= got; ++i)
        if (!memcmp(data + i, text, n)) return 1;
    return 0;
}

/* Nothing else holds the file: an exclusive open succeeds. */
static int publish_closed(const char *root, const char *name)
{
    char path[CF_PATH];
    HANDLE file;

    if (!cf_join(path, root, name)) return 0;
    file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(file);
    return 1;
}

static int publish_run(const char *parent, const char *stamp, char *folder)
{
    SYSTEMTIME time;
    int result;

    memset(&time, 0, sizeof time);
    time.wYear = 2000;
    time.wMonth = 10;
    time.wDay = 1;
    quick_fs = 1;
    result = quicksave_in(parent, "Reports", stamp, folder, &time);
    quick_fs = 0;
    return result;
}

/* Every staging, lock and final name of one stamp, as left in Reports. */
static int publish_left(const char *root, const char *stamp, int folder, int zip)
{
    char name[40];
    int ok;

    lstrcpyA(name, stamp);
    ok = publish_exists(root, name) == folder;
    lstrcatA(name, ".zip");
    ok = ok && publish_exists(root, name) == zip;
    lstrcatA(name, ".tmp");
    ok = ok && !publish_exists(root, name);
    lstrcpyA(name, stamp);
    lstrcatA(name, ".TMP");
    ok = ok && !publish_exists(root, name);
    lstrcpyA(name, stamp);
    lstrcatA(name, ".LCK");
    return ok && !publish_exists(root, name);
}

static void test_quicksave_publication(void)
{
    static const char incomplete[] = "\r\nSome parts could not be saved.\r\n";
    char parent[CF_PATH], root[CF_PATH], folder[CF_PATH], path[CF_PATH];
    WIN32_FIND_DATAA data;
    HANDLE search;
    int result;

    prepare_quicksave();
    if (!GetTempFileNameA(".", "qsp", 0, parent) || !DeleteFileA(parent) ||
        !CreateDirectoryA(parent, NULL) || !cf_join(root, parent, "Reports")) {
        check(0, "create quick-save publication parent");
        return;
    }
    setting_name = NULL;

    inventory_allocations = inventory_live = 0;
    inventory_fail_at = 0xffffffffU;
    result = publish_run(parent, "2000-10-01_000000", folder);
    inventory_fail_at = 0;
    check(result == CF_DONE && inventory_allocations && !inventory_live,
          "Quick save frees what it allocates after a successful save");
    check(publish_left(root, "2000-10-01_000000", 1, 1) &&
          publish_exists(folder, "REPORT.TXT") && publish_exists(folder, "RDCHSET.TXT") &&
          publish_text(folder, "README.TXT", "README.TXT - this list\r\n"),
          "Quick save publishes the complete folder and archive");

    publish_taken = PUBLISH_FOLDER_TAKEN;
    result = publish_run(parent, "2000-10-01_000001", folder);
    publish_taken = 0;
    check(result == CF_FAILED && publish_left(root, "2000-10-01_000001", 1, 0) &&
          publish_text(folder, "OTHER.TXT", "other") && !publish_exists(folder, "README.TXT"),
          "Quick save removes its staging folder and staged archive after a failed folder rename");

    publish_taken = PUBLISH_ZIP_TAKEN;
    result = publish_run(parent, "2000-10-01_000002", folder);
    publish_taken = 0;
    lstrcpyA(path, cf_basename(folder));
    lstrcatA(path, ".zip");
    check(result == CF_INCOMPLETE && publish_left(root, "2000-10-01_000002", 1, 1) &&
          publish_text(root, path, "other") && publish_text(folder, "README.TXT", incomplete),
          "Quick save notes a missing archive in the published README and removes the staged archive");
    check(publish_text(folder, "REPORT.TXT", "Report.\r\n" "\r\nSome parts could not be saved.\r\n"),
          "Quick save ends the published report with the note for a missing archive");

    publish_zip_fails = 1;
    result = publish_run(parent, "2000-10-01_000003", folder);
    publish_zip_fails = 0;
    check(result == CF_INCOMPLETE && publish_left(root, "2000-10-01_000003", 1, 0) &&
          publish_text(folder, "README.TXT", incomplete) && publish_text(folder, "REPORT.TXT", incomplete),
          "Quick save notes an archive that could not be written in the README");

    publish_settings_fail = 1;
    result = publish_run(parent, "2000-10-01_000006", folder);
    publish_settings_fail = 0;
    check(result == CF_INCOMPLETE && publish_left(root, "2000-10-01_000006", 1, 1) &&
          !publish_exists(folder, "RDCHSET.TXT") && publish_text(folder, "README.TXT", incomplete) &&
          publish_text(folder, "REPORT.TXT", "Report.\r\n" "\r\nSome parts could not be saved.\r\n"),
          "Quick save ends a complete report with the note when another part is missing");
    check(publish_zip_text(root, "2000-10-01_000006.zip", "Report.\r\n" "\r\nSome parts could not be saved.\r\n"),
          "Quick save archives the report with the note when another part is missing");

    publish_taken = PUBLISH_ZIP_TAKEN;
    publish_hold = 1;
    publish_pauses = publish_release_at = 0;
    result = publish_run(parent, "2000-10-01_000007", folder);
    check(result == CF_INCOMPLETE && publish_pauses == 9 &&
          publish_text(folder, "README.TXT", "README.TXT - this list\r\n") &&
          publish_text(folder, "REPORT.TXT", incomplete),
          "Quick save leaves a README held by a reader unchanged and still notes the report");
    if (publish_reader != INVALID_HANDLE_VALUE) CloseHandle(publish_reader);
    publish_reader = INVALID_HANDLE_VALUE;
    publish_pauses = 0;
    publish_release_at = 3;
    result = publish_run(parent, "2000-10-01_000008", folder);
    publish_hold = publish_release_at = 0;
    publish_taken = 0;
    check(result == CF_INCOMPLETE && publish_pauses == 3 && publish_reader == INVALID_HANDLE_VALUE &&
          publish_text(folder, "README.TXT", incomplete),
          "Quick save notes the README after a reader lets it go");
    if (publish_reader != INVALID_HANDLE_VALUE) CloseHandle(publish_reader);
    publish_reader = INVALID_HANDLE_VALUE;

    publish_taken = PUBLISH_ZIP_TAKEN;
    publish_short = 1;
    result = publish_run(parent, "2000-10-01_000009", folder);
    publish_short = publish_taken = 0;
    check(result == CF_INCOMPLETE &&
          publish_text(folder, "README.TXT", "README.TXT - this list\r\n") &&
          publish_text(folder, "REPORT.TXT", incomplete),
          "Quick save cuts a short note back so the README reads as before");

    publish_taken = PUBLISH_ZIP_TAKEN;
    publish_short = publish_truncate_fails = 1;
    result = publish_run(parent, "2000-10-01_000012", folder);
    publish_short = publish_truncate_fails = publish_taken = 0;
    check(result == CF_INCOMPLETE &&
          publish_text(folder, "README.TXT", "README.TXT - this list\r\n\r\nSom") &&
          publish_closed(folder, "README.TXT") && publish_text(folder, "REPORT.TXT", incomplete),
          "Quick save closes a README whose cut-back failed and keeps the result incomplete");

    app.os.dwMajorVersion = 4;
    result = publish_run(parent, "2000-10-01_000010", folder);
    check(result == CF_DONE && publish_left(root, "2000-10-01_000010", 1, 0) &&
          publish_text(folder, "README.TXT", "README.TXT - this list\r\n"),
          "Quick save publishes the folder alone before XP");
    publish_taken = PUBLISH_FOLDER_TAKEN;
    result = publish_run(parent, "2000-10-01_000011", folder);
    publish_taken = 0;
    app.os.dwMajorVersion = 5;
    check(result == CF_FAILED && publish_left(root, "2000-10-01_000011", 1, 0) &&
          publish_text(folder, "OTHER.TXT", "other") && !publish_exists(folder, "README.TXT"),
          "Quick save before XP removes its staging folder after a failed folder rename");

    publish_cut = 1;
    if (!setjmp(quick_cut)) {
        publish_run(parent, "2000-10-01_000004", folder);
        check(0, "quick save reaches the cut between the publication renames");
    }
    quick_fs = publish_cut = 0;
    /* The process exit that the cut stands for closes the lock. */
    if (publish_lock != INVALID_HANDLE_VALUE) CloseHandle(publish_lock);
    publish_lock = INVALID_HANDLE_VALUE;
    check(publish_exists(root, "2000-10-01_000004") &&
          publish_exists(root, "2000-10-01_000004.zip.tmp") &&
          !publish_exists(root, "2000-10-01_000004.zip") &&
          !publish_exists(root, "2000-10-01_000004.TMP"),
          "A cut between the publication renames leaves the final folder beside the staged archive");
    result = publish_run(parent, "2000-10-01_000005", folder);
    check(result == CF_DONE && publish_left(root, "2000-10-01_000004", 1, 0) &&
          publish_left(root, "2000-10-01_000005", 1, 1) && cf_join(path, root, "2000-10-01_000004") &&
          publish_text(path, "README.TXT", "README.TXT - this list\r\n"),
          "The next save sweeps the staged archive and keeps the published folder");

    if (cf_join(path, root, "*.*") &&
        (search = FindFirstFileA(path, &data)) != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(data.cFileName, ".") || !strcmp(data.cFileName, "..") ||
                !cf_join(path, root, data.cFileName)) continue;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                quick_fs = 1;
                remove_quick_staging(path);
                quick_fs = 0;
            } else DeleteFileA(path);
        } while (FindNextFileA(search, &data));
        FindClose(search);
    }
    check(RemoveDirectoryA(root) && RemoveDirectoryA(parent), "remove quick-save publication parent");
}

static void test_snapshot_setting_types(void)
{
    int ok;

    app.vxd = 1;
    setting_name = "Ps2Poll";
    setting_data = "1";
    setting_type = REG_SZ;
    setting_size = 2;
    capture_settings = 1;
    reset();
    snapshot_settings("A:\\RDC", "A010000A", 1, 0, NULL);
    ok = !out.failed && strstr(output, "Ps2Poll = <unsupported value type>\r\n");
    check(ok, "snapshot sidecar marks wrong-type Ps2Poll");
    if (ok) puts("PASS snapshot sidecar marks wrong-type Ps2Poll");
    capture_settings = 0;
    setting_name = NULL;
}

static void test_snapshot_settings_failures(void)
{
    static const struct {
        int test, status, present;
        const char *name;
    } cases[] = {
        { SNAPSHOT_WRITE_FAIL, CF_FAILED, 0, "Save Snapshot deletes settings after a write failure" },
        { SNAPSHOT_FLUSH_FAIL, CF_FAILED, 0, "Save Snapshot deletes settings after a flush failure" },
        { SNAPSHOT_COLLISION, CF_INCOMPLETE, 1, "Save Snapshot preserves an existing sidecar" },
        { SNAPSHOT_INCOMPLETE, CF_INCOMPLETE, 1, "Save Snapshot keeps completed but incomplete settings" }
    };
    unsigned i;
    int result, ok;

    app.vxd = 1;
    setting_name = "Ps2Poll";
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        snapshot_test = cases[i].test;
        setting_type = snapshot_test == SNAPSHOT_INCOMPLETE ? REG_SZ : REG_BINARY;
        setting_size = snapshot_test == SNAPSHOT_INCOMPLETE ? 2 : 4;
        setting_data = snapshot_test == SNAPSHOT_INCOMPLETE ? "1" : "\1\0\0";
        snapshot_present = snapshot_test == SNAPSHOT_COLLISION;
        snapshot_open = snapshot_deleted = 0;
        snapshot_writes = 0;
        result = snapshot_settings("A:\\RDC", "A010000A", 1, 0, NULL);
        ok = result == cases[i].status && snapshot_present == cases[i].present &&
             !snapshot_open && snapshot_deleted == !cases[i].present &&
             (snapshot_test == SNAPSHOT_COLLISION ? !snapshot_writes : snapshot_writes > 1);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
    snapshot_test = 0;
    setting_name = NULL;
}

static void test_snapshot_short_retry(void)
{
    unsigned finished = 0;
    int result;
    prepare_quicksave();
    app.vxd = 1;
    app.caps = RDCHCAP_LIST_DEVICES | RDCHCAP_GET_SNAPSHOT;
    short_test = pair_test = 1;
    short_calls[0] = short_calls[1] = 0;
    check(cf_snapshot_present() && !short_calls[0] && !short_calls[1],
          "Save Snapshot is offered for a listed device without asking for its snapshot");
    app.caps = 0;
    check(!cf_snapshot_present(), "Save Snapshot is not offered when no driver lists a device");
    app.caps = RDCHCAP_LIST_DEVICES | RDCHCAP_GET_SNAPSHOT;
    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    result = export_snapshots("A:\\RDC", &finished, NULL, 0, CF_EXPORT_ORDINARY);
    check(short_calls[0] == 2 && short_calls[1] == 2 && pair_raw_writes == 1,
          "Save Snapshot retries each short reply once and saves the successful retry");
    check(result == CF_INCOMPLETE && finished == 4 && short_open == 1 &&
          strstr(short_text, " index 17,") &&
          strstr(short_text, cf_driver(RDCH_DRV_VXD)) &&
          strstr(short_text, "Function: 2") && strstr(short_text, "100 bytes"),
          "Save Snapshot keeps persistent short evidence alongside the successful retry");
    full_fixture = 1;
    pair_touch_opens = 0;
    cf_snapshots("A:\\RDC", NULL, 0);
    check(pair_touch_opens == 3, "standalone 9x save includes touch beside legacy VxD");
    short_test = pair_test = 0;
    app.caps = RDCHCAP_SNAPSHOT_DETAIL;
    review_fixture = 8;
    mixed_save = fixture_report_output = 1;
    reset();
    mixed_text = mixed_raw = 0;
    check(cf_snapshots("A:\\RDC", NULL, 0) == CF_INCOMPLETE && mixed_text == 3 && mixed_raw == 1,
          "Save Snapshot retains only text for a mixed-function USB answer");
    mixed_text = mixed_raw = 0;
    {
        char folder[CF_PATH];
        check(cf_quicksave(folder) == CF_INCOMPLETE && mixed_text == 3 && mixed_raw == 1,
              "Quick save retains only text for a mixed-function USB answer");
    }
    mixed_save = review_fixture = full_fixture = fixture_report_output = 0;
}

static int export_snapshot_pair(const char *folder, const char *base, unsigned number,
                                DWORD function, DWORD index, BYTE *bytes, DWORD n,
                                const struct rdch_evidence *evidence, enum cf_export_mode mode)
{
    struct rdch_sn_export work;
    BYTE clean[RDCH_SN_MAX];
    struct rdch_evidence item = {0};
    struct reservation r;
    struct detail_set set = {0};
    if (!cf_snapshot(NULL, bytes, n, RDCH_DRV_VXD, function, index)) return 0;
    n = rdch_sn_reserialize_level(&work, clean, sizeof clean, bytes, n, cf_export_level(mode));
    if (n <= RDCH_SN_SIZE) return 0;
    item.function = function;
    item.route = function == RDCH_FN_PS2 ? RDCH_ROUTE_PS2 : RDCH_ROUTE_SMBUS;
    item.index = index;
    r.folder = folder;
    r.handle = (HANDLE)5;
    set.reservation = &r;
    set.base = (char *)base;
    return write_detail_files(&set, number, RDCH_DRV_VXD, app.version,
                              evidence ? evidence : &item, clean, n, 0, NULL);
}

static void test_snapshot_pair_validation(void)
{
    struct rdch_snapshot snap = {0};
    struct rdch_snapshot_block block;
    static const struct {
        rdch_u32 type, length;
        rdch_u8 first, count;
        const char *name;
    } invalid[] = {
        { RDCH_SN_PS2_ID, 1, 0, 0, "one-byte PS/2 Identify" },
        { RDCH_SN_PS2_8042, 11, 0, 0, "short 8042 state" },
        { RDCH_SN_PS2_STATE, 41, 0, 0, "long PS/2 protocol state" },
        { RDCH_SN_SMB_HOST, 13, 0, 0, "long SMBus host state" },
        { RDCH_SN_PS2_QUERY, 3, 1, 0, "partial PS/2 query header" },
        { RDCH_SN_SMB_RMI, 5, 1, 2, "short SMBus RMI4 query data" },
        { RDCH_SN_SMB_ELAN, 7, 1, 2, "trailing SMBus ELAN query byte" },
        { RDCH_SN_PS2_PACKETS, 3, 3, 0, "short PS/2 packet" },
        { RDCH_SN_SMB_REPORTS, 3, 3, 0, "short SMBus report" },
        { RDCH_SN_SMB_REPORTS, 0, 0, 0, "empty SMBus reports block" },
        { RDCH_SN_PS2_PACKETS, 98, 97, 0, "oversized PS/2 packet" },
        { RDCH_SN_SMB_REPORTS, 17, 0, 0, "too many SMBus reports" },
        { RDCH_SN_PS2_QUERY, 2052, 0, 0, "oversized PS/2 query block" }
    };
    rdch_u8 reply[RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + 2052];
    rdch_u8 packet[] = { 3, 8, 1, 0 }, malformed[2052] = { 0 };
    unsigned i, n;
    char name[100];
    int ok;
    const char *folder = "A:\\RDC", *base = "A010000A";

    snap.driver = RDCH_DRV_VXD;
    snap.function = RDCH_FN_PS2;
    snap.index = 9;
    snap.level = RDCH_LEVEL_DIAG;
    block.type = RDCH_SN_PS2_PACKETS;
    block.length = sizeof(packet);
    block.data = packet;
    n = rdch_snapshot_write(reply, sizeof(reply), &snap, &block, 1);
    pair_test = 1;
    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && export_snapshot_pair(folder, base, 0, RDCH_FN_PS2, snap.index, reply, n, NULL, CF_EXPORT_LEVEL2) &&
         pair_text_opens == 1 && pair_raw_opens == 1 && pair_raw_writes == 1;
    check(ok, "Save Snapshot writes both files for an accepted answer");
    if (ok) puts("PASS Save Snapshot writes both files for an accepted answer");

    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && !export_snapshot_pair(folder, base, 0, RDCH_FN_PS2, snap.index, reply, n - 1, NULL, CF_EXPORT_ORDINARY) &&
         !pair_raw_opens && !pair_raw_writes;
    check(ok, "Save Snapshot creates no raw file for a truncated answer");
    if (ok) puts("PASS Save Snapshot creates no raw file for a truncated answer");

    rdch_put32(reply + 28, 1);
    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && !export_snapshot_pair(folder, base, 0, RDCH_FN_PS2, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
         !pair_raw_opens && !pair_raw_writes;
    check(ok, "Save Snapshot creates no raw file for a packet block below level 2");
    if (ok) puts("PASS Save Snapshot creates no raw file for a packet block below level 2");

    block.data = malformed;
    block.type = RDCH_SN_SMB_HOST;
    block.length = 12;
    n = rdch_snapshot_write(reply, sizeof(reply), &snap, &block, 1);
    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && !export_snapshot_pair(folder, base, 0, RDCH_FN_PS2, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
         !pair_text_opens && !pair_raw_opens && !pair_raw_writes;
    check(ok, "Save Snapshot creates no files for a PS/2 answer with an SMBus block");
    if (ok) puts("PASS Save Snapshot creates no files for a PS/2 answer with an SMBus block");

    snap.function = RDCH_FN_SMBUS;
    n = rdch_snapshot_write(reply, sizeof(reply), &snap, &block, 1);
    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && !export_snapshot_pair(folder, base, 0, RDCH_FN_PS2, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
         !pair_text_opens && !pair_raw_opens && !pair_raw_writes;
    check(ok, "Save Snapshot creates no files when the answer function differs from the device");
    if (ok) puts("PASS Save Snapshot creates no files when the answer function differs from the device");

    pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
    ok = n && export_snapshot_pair(folder, base, 0, RDCH_FN_SMBUS, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
         pair_text_opens == 1 && pair_raw_opens == 1 && pair_raw_writes == 1;
    check(ok, "Save Snapshot writes both files for a matching SMBus answer");
    if (ok) puts("PASS Save Snapshot writes both files for a matching SMBus answer");

    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        block.type = invalid[i].type;
        snap.function = block.type >= RDCH_SN_SMB_RMI ? RDCH_FN_SMBUS : RDCH_FN_PS2;
        block.length = invalid[i].length;
        malformed[0] = invalid[i].first;
        malformed[1] = invalid[i].count;
        n = rdch_snapshot_write(reply, sizeof(reply), &snap, &block, 1);
        pair_text_opens = pair_raw_opens = pair_raw_writes = 0;
        ok = n && !export_snapshot_pair(folder, base, 0, snap.function, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
             !pair_text_opens && !pair_raw_opens && !pair_raw_writes;
        sprintf(name, "Save Snapshot creates no files for %s", invalid[i].name);
        check(ok, name);
        if (ok) printf("PASS %s\n", name);
    }
    {
        rdch_u8 binding[RDCH_SN_BINDING_SIZE] = {0};
        rdch_u8 keys[] = {4,'K','E','Y','S'};
        struct rdch_snapshot_block blocks[] = {
            {RDCH_SN_BINDING,sizeof binding,NULL},
            {RDCH_SN_PS2_PACKETS,sizeof keys,NULL}
        };
        blocks[0].data = binding;
        blocks[1].data = keys;
        for (i = RDCH_FN_PS2; i <= RDCH_FN_SMBUS; ++i) {
            snap.function = i;
            blocks[1].type = i == RDCH_FN_PS2 ? RDCH_SN_PS2_PACKETS : RDCH_SN_SMB_REPORTS;
            rdch_put32(binding + RDCH_SN_BIND_FLAGS, 0);
            n = rdch_snapshot_write(reply, sizeof reply, &snap, blocks, 2);
            pair_canaries = 0;
            reset();
            capture_settings = 1;
            ok = n && export_snapshot_pair(folder, base, 0, snap.function, snap.index, reply, n, NULL, CF_EXPORT_LEVEL2) &&
                 pair_canaries == 1 && strstr(output, "4B 45 59 53") != NULL;
            capture_settings = 0;
            check(ok, "Save Snapshot keeps packets on their own pointing transport");
            rdch_put32(binding + RDCH_SN_BIND_FLAGS, RDCH_SN_BIND_KEYBOARD);
            n = rdch_snapshot_write(reply, sizeof reply, &snap, blocks, 2);
            pair_canaries = 0;
            reset();
            capture_settings = 1;
            ok = n && export_snapshot_pair(folder, base, 0, snap.function, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
                 !pair_canaries && !strstr(output, "4B 45 59 53");
            capture_settings = 0;
            check(ok, "Save Snapshot withholds keyboard-marked legacy packets from both files");
        }
    }
    {
        rdch_u8 binding[RDCH_SN_BINDING_SIZE] = {0};
        rdch_u8 transfer[RDCH_SN_TRANSFER_SIZE] = "TYPE";
        rdch_u8 report[] = {5,0,0,0,1,'K','E','Y','S'};
        rdch_u8 desc[] = {
            32,0,0,0, 0,0,0,0, 0,0,0,0,
            5,1,9,2,0xa1,1,0x85,1,0x75,8,0x95,4,9,0x30,0x81,2,0xc0,
            5,1,9,6,0xa1,1,0x85,1,5,7,9,4,0x91,2,0xc0
        };
        struct rdch_snapshot_block blocks[] = {
            {RDCH_SN_BINDING,sizeof binding,NULL},
            {RDCH_SN_TRANSFER,sizeof transfer,NULL},
            {RDCH_SN_HID_REPORTS,sizeof report,NULL},
            {RDCH_SN_REPORT_DESC,sizeof desc,NULL}
        };
        blocks[0].data = binding;
        blocks[1].data = transfer;
        blocks[2].data = report;
        blocks[3].data = desc;
        snap.function = RDCH_FN_USB_TOUCH;
        rdch_put32(binding + RDCH_SN_BIND_PAGE, 1);
        rdch_put32(binding + RDCH_SN_BIND_USAGE, 2);
        rdch_put32(binding + RDCH_SN_BIND_ID, 1);
        n = rdch_snapshot_write(reply, sizeof reply, &snap, blocks, 4);
        pair_raw_writes = pair_canaries = pair_counter_canaries = 0;
        ok = n && export_snapshot_pair(folder, base, 0, snap.function, snap.index, reply, n, NULL, CF_EXPORT_ORDINARY) &&
             pair_raw_writes == 1;
        check(ok && !pair_canaries, "Save Snapshot omits reports sharing a keyboard ID");
        check(ok && !pair_counter_canaries, "Save Snapshot omits unmarked typing counters");
        desc[RDCH_SN_DESC_DATA + 20] = 4;
        desc[RDCH_SN_DESC_DATA + 26] = 1;
        n = rdch_snapshot_write(reply, sizeof reply, &snap, blocks, 4);
        pair_raw_writes = pair_canaries = pair_counter_canaries = 0;
        check(n && export_snapshot_pair(folder, base, 0, snap.function, snap.index, reply, n, NULL, CF_EXPORT_LEVEL2) &&
              pair_raw_writes == 1 && pair_canaries == 1 && pair_counter_canaries == 1,
              "Save Snapshot keeps the same record and counters after removing keyboard usages");
    }
    pair_test = 0;
}


static void test_sidecar_limits(void)
{
    struct reservation reservation;
    struct detail_set set;
    struct rdch_snapshot header = {RDCH_DRV_VXD, 0, RDCH_FN_PS2, 0, 1};
    struct rdch_evidence device = {0};
    BYTE desc[RDCH_SN_DESC_DATA + 200] = {0}, reply[1024];
    struct rdch_snapshot_block blocks[2];
    char base[] = "A010000A";
    unsigned n, count;

    reservation.folder = "A:\\RDC";
    reservation.handle = (HANDLE)5;
    memset(&set, 0, sizeof set);
    set.reservation = &reservation;
    set.base = base;
    device.function = RDCH_FN_PS2;
    device.route = RDCH_ROUTE_USB;
    rdch_put32(desc, 200);
    memset(desc + RDCH_SN_DESC_DATA, 0xfc, 200);
    blocks[0].type = RDCH_SN_REPORT_DESC;
    blocks[0].length = sizeof desc;
    blocks[0].data = desc;
    blocks[1] = blocks[0];
    blocks[1].type = RDCH_SN_PRESENTED_DESC;
    pair_test = capture_settings = 1;
    for (count = 1; count <= 2; ++count) {
        const char *cut;
        int result;
        reset();
        n = rdch_snapshot_write(reply, sizeof reply, &header, blocks, count);
        result = write_detail_files(&set, 0, RDCH_DRV_VXD, 1, &device, reply, n, 0, NULL);
        cut = strstr(output, "Cut at the size limit.");
        check(!result && cut && set.files == count * 2 && used <= RDCH_OUT_DEVICE_CAP,
              "cut sidecar keeps both files and returns incomplete");
        if (count == 1)
            check(cut && used > RDCH_OUT_DESCRIPTOR_CAP && strstr(cut, "Features read at start"),
                  "descriptor cap retains the following subsection");
        else
            check(cut && strstr(cut + 1, "Cut at the size limit.") &&
                  !strstr(output, "Features read at start"), "device cap cuts after the descriptor cap");
    }
    pair_test = capture_settings = 0;
    full_fixture = fixture_report_output = 1;
    reset();
    {
        const char *footer;
        const char *cut;
        int result = cf_save_report("ignored", "Save Report", CREATE_NEW);
        footer = strstr(output, "End of the report.");
        cut = strstr(output, "Cut at the size limit.");
        check(result == CF_INCOMPLETE && cut && strstr(cut, "Refusal records\r\n") &&
              footer && strstr(footer, "Device detail"), "report names cut device detail and keeps later sections");
    }
    full_fixture = fixture_report_output = 0;
}
