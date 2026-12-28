/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "client.h"
#include "zip.h"
#include "../core/diag/snapexport.h"

static const char snapshot_unsupported[] =
    "The snapshot of this device is not read on this version of the driver.";
static const char readme_incomplete[] = "\r\nSome parts could not be saved.\r\n";
#define ZIP_FILES (2 * 6 * RDCH_EV_MAX + 3)

struct reservation {
    const char *folder;
    HANDLE handle;
    char lock[CF_PATH];
};

static int duplicate(DWORD error)
{
    return error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS;
}

static void release(struct reservation *r)
{
    if (r->handle != INVALID_HANDLE_VALUE) {
        CloseHandle(r->handle);
        DeleteFileA(r->lock);
        r->handle = INVALID_HANDLE_VALUE;
    }
}

static int snapshot_name_exists(void *context, const char *name)
{
    struct reservation *r = context;
    char path[CF_PATH];

    if (!cf_join(path, r->folder, name)) return -1;
    if (GetFileAttributesA(path) != 0xffffffffUL) return 1;
    return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : -1;
}

static int reserve_base(void *context, const char *base)
{
    struct reservation *r = context;
    char name[13];
    int available;

    lstrcpyA(name, base);
    lstrcatA(name, ".LCK");
    if (!cf_join(r->lock, r->folder, name)) return -1;
    r->handle = cf_output_file(r->lock, CREATE_NEW);
    if (r->handle == INVALID_HANDLE_VALUE) return duplicate(GetLastError()) ? 0 : -1;
    /* The lock reserves the prefix across concurrent clients, including sets
     * with no .S0 or with a different number of devices. */
    available = cf_snapshot_set_available(base, snapshot_name_exists, r);
    if (available != 1) release(r);
    return available;
}

static int snapshot_settings(const char *folder, const char *base,
                             int snapshot_available, int unsupported, unsigned *finished)
{
    char name[13], path[CF_PATH];
    struct cf_output o;
    HANDLE file;
    int result;
    cf_snapshot_settings_name(name, base);
    if (!cf_join(path, folder, name)) return CF_FAILED;
    file = cf_output_file(path, CREATE_NEW);
    if (file == INVALID_HANDLE_VALUE)
        return duplicate(GetLastError()) ? CF_INCOMPLETE : CF_FAILED;
    o.context = file;
    o.write = cf_file_write;
    o.failed = 0;
    if (!snapshot_available)
        cf_text(&o, app.vxd ? "There is nothing to take a snapshot of.\r\n" : CF_UNAVAILABLE);
    if (unsupported) {
        cf_text(&o, snapshot_unsupported);
        cf_text(&o, "\r\n");
    }
    result = cf_read_settings(&o) ? CF_DONE : CF_INCOMPLETE;
    result = cf_finish(file, o.failed ? CF_FAILED : result);
    if (result == CF_FAILED) DeleteFileA(path);
    else if (finished) ++*finished;
    return result;
}

struct detail_set {
    struct reservation *reservation;
    SYSTEMTIME time;
    char *base;
    unsigned files, seen, group;
    int complete, numbered_settings, unsupported;
};

static int write_detail_files(void *context, unsigned number, rdch_u32 driver, rdch_u32 version,
                       const struct rdch_evidence *item, const BYTE *bytes, unsigned size,
                       rdch_u32 needed, const struct cf_usb_route *route)
{
    struct detail_set *set = context;
    struct cf_output o;
    char name[13], path[CF_PATH];
    HANDLE text, raw;
    int ok, result;
    unsigned group = number / 36;
    if (group != set->group) {
        if (set->numbered_settings && set->reservation->handle != INVALID_HANDLE_VALUE &&
            snapshot_settings(set->reservation->folder, set->base, 1, set->unsupported, NULL) != CF_DONE)
            set->complete = 0;
        release(set->reservation);
        set->group = group;
    }
    if (set->reservation->handle == INVALID_HANDLE_VALUE &&
        !cf_snapshot_base(set->base, set->time.wMonth, set->time.wDay, set->time.wHour,
                          set->time.wMinute, reserve_base, set->reservation)) return 0;
    if (!cf_snapshot_name(name, set->base, number % 36, 0) ||
        !cf_join(path, set->reservation->folder, name)) return 0;
    text = cf_output_file(path, CREATE_NEW);
    if (text == INVALID_HANDLE_VALUE) return 0;
    o.context = text;
    o.write = cf_file_write;
    o.failed = 0;
    ok = cf_device_detail(&o, number, driver, version, item, bytes, size, needed, route);
    result = cf_finish(text, o.failed ? CF_FAILED : ok ? CF_DONE : CF_INCOMPLETE);
    if (result == CF_FAILED) {
        DeleteFileA(path);
        return 0;
    }
    ++set->files;
    if (!bytes || !cf_snapshot(NULL, bytes, size, driver, item->function, item->index)) return 0;
    if (!cf_snapshot_name(name, set->base, number % 36, 1) ||
        !cf_join(path, set->reservation->folder, name)) return 0;
    raw = cf_output_file(path, CREATE_NEW);
    if (raw == INVALID_HANDLE_VALUE) return 0;
    result = cf_finish(raw, cf_file_write(raw, bytes, size) ? CF_DONE : CF_FAILED);
    if (result == CF_FAILED) {
        DeleteFileA(path);
        return 0;
    }
    ++set->files;
    return ok;
}

static int save_detail(void *context, unsigned number, rdch_u32 driver, rdch_u32 version,
                       const struct rdch_evidence *item, const BYTE *bytes, unsigned size,
                       rdch_u32 needed, const struct cf_usb_route *route)
{
    struct detail_set *set = context;
    int result = write_detail_files(context, number, driver, version, item, bytes, size, needed, route);
    ++set->seen;
    if (driver == RDCH_DRV_VXD && item->function == RDCH_FN_I2CHID &&
        !(app.caps & RDCHCAP_SNAPSHOT_DETAIL)) set->unsupported = 1;
    if (!result) set->complete = 0;
    return result;
}

static int save_detail_set(struct reservation *r, char *base, unsigned *finished,
                           char *note, DWORD note_size, enum cf_export_mode mode)
{
    struct detail_set set;
    unsigned count;
    int settings, ok;
    set.reservation = r;
    set.base = base;
    set.files = set.seen = set.group = 0;
    set.complete = 1;
    set.unsupported = 0;
    set.numbered_settings = !finished;
    GetLocalTime(&set.time);
    ok = cf_visit_details(save_detail, &set, &count, mode);
    if (!count && !finished) {
        if (note && note_size) lstrcpynA(note, CF_UNAVAILABLE, note_size);
        return CF_REFUSED;
    }
    if (set.unsupported && note && note_size) lstrcpynA(note, snapshot_unsupported, note_size);
    if (finished) *finished += set.files;
    settings = snapshot_settings(r->folder, !finished && set.files ? base : NULL,
                                 count != 0, set.unsupported, finished);
    release(r);
    if (settings == CF_FAILED && !set.files) return CF_FAILED;
    return ok && set.complete && count && settings == CF_DONE ? CF_DONE : CF_INCOMPLETE;
}

static int export_snapshots(const char *folder, unsigned *finished, char *note, DWORD note_size,
                            enum cf_export_mode mode)
{
    struct reservation r;
    char base[9];
    if (note && note_size) note[0] = 0;
    r.folder = folder;
    r.handle = INVALID_HANDLE_VALUE;
    return save_detail_set(&r, base, finished, note, note_size, mode);
}

int cf_snapshots(const char *folder, char *note, DWORD note_size)
{
    char docs[CF_PATH];
    int result = CF_FAILED;
    if (folder) return export_snapshots(folder, 0, note, note_size, CF_EXPORT_ORDINARY);
    if (app.program[0]) result = export_snapshots(app.program, 0, note, note_size, CF_EXPORT_ORDINARY);
    if (result == CF_FAILED && cf_docs(docs) && lstrcmpiA(docs, app.program) != 0)
        result = export_snapshots(docs, 0, note, note_size, CF_EXPORT_ORDINARY);
    return result;
}

/* One lock covers both staging names, including the interval between
 * the two publication renames. The OS also closes it on process exit. */
static HANDLE lock_quick_base(const char *base)
{
    char path[CF_PATH];

    if (lstrlenA(base) + sizeof ".LCK" > CF_PATH) return INVALID_HANDLE_VALUE;
    lstrcpyA(path, base);
    lstrcatA(path, ".LCK");
    return CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
}

static unsigned quick_digits(const char *s, unsigned n)
{
    unsigned value = 0;

    while (n--) {
        if (*s < '0' || *s > '9') return 0xffffU;
        value = value * 10 + (*s++ - '0');
    }
    return value;
}

static int quick_stamp(const char *name, unsigned len)
{
    static const unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned year, month, day, limit;

    if (len != 17 && (len != 19 || name[17] != '_' ||
                      name[18] < 'A' || name[18] > 'Z')) return 0;
    if (name[4] != '-' || name[7] != '-' || name[10] != '_') return 0;
    year = quick_digits(name, 4);
    month = quick_digits(name + 5, 2);
    day = quick_digits(name + 8, 2);
    if (!year || year > 9999 || !month || month > 12 || !day) return 0;
    limit = days[month - 1];
    if (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ++limit;
    return day <= limit && quick_digits(name + 11, 2) <= 23 &&
           quick_digits(name + 13, 2) <= 59 && quick_digits(name + 15, 2) <= 59;
}

static void remove_quick_staging(const char *folder)
{
    WIN32_FIND_DATAA data;
    char path[CF_PATH];
    HANDLE search;

    if (!cf_join(path, folder, "*.*")) return;
    search = FindFirstFileA(path, &data);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if (!(data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                cf_join(path, folder, data.cFileName))
                DeleteFileA(path);
        } while (FindNextFileA(search, &data));
        FindClose(search);
    }
    RemoveDirectoryA(folder);
}

static void clear_quick_staging(const char *root)
{
    WIN32_FIND_DATAA data;
    char path[CF_PATH], base[CF_PATH];
    HANDLE search, lock;
    unsigned len, ext;
    const char *suffix;
    int directory;

    if (!cf_join(path, root, "*.*")) return;
    search = FindFirstFileA(path, &data);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        len = lstrlenA(data.cFileName);
        suffix = directory ? ".TMP" : ".zip.tmp";
        if (!directory && len > sizeof ".LCK" - 1 &&
            lstrcmpiA(data.cFileName + len - (sizeof ".LCK" - 1), ".LCK") == 0)
            suffix = ".LCK";
        ext = lstrlenA(suffix);
        if (len <= ext || !quick_stamp(data.cFileName, len - ext) ||
            lstrcmpiA(data.cFileName + len - ext, suffix) != 0 ||
            !cf_join(path, root, data.cFileName)) continue;
        lstrcpyA(base, path);
        base[lstrlenA(base) - ext] = 0;
        lock = lock_quick_base(base);
        if (lock == INVALID_HANDLE_VALUE) continue;
        if (directory) remove_quick_staging(path);
        else if (lstrcmpiA(suffix, ".LCK") != 0) DeleteFileA(path);
        CloseHandle(lock);
        /* 9x can leave the lock on disk despite delete-on-close. */
        if (lstrcmpiA(suffix, ".LCK") == 0) DeleteFileA(path);
    } while (FindNextFileA(search, &data));
    FindClose(search);
}

static HANDLE create_quick_folder(const char *parent, const char *name, const char *stamp,
                                  char *out, char *staging)
{
    char root[CF_PATH], folder[32];
    unsigned suffix, len;
    DWORD attrs, error;
    HANDLE lock;

    if (!cf_join(root, parent, name)) return INVALID_HANDLE_VALUE;
    if (!CreateDirectoryA(root, NULL)) {
        attrs = GetFileAttributesA(root);
        if (attrs == 0xffffffffUL || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            return INVALID_HANDLE_VALUE;
    }
    clear_quick_staging(root);
    lstrcpyA(folder, stamp);
    len = lstrlenA(folder);
    for (suffix = 0; suffix <= 26; ++suffix) {
        if (suffix) {
            folder[len] = '_';
            folder[len + 1] = (char)('A' + suffix - 1);
            folder[len + 2] = 0;
        }
        if (!cf_join(out, root, folder) || lstrlenA(out) + sizeof ".zip.tmp" > CF_PATH)
            break;
        lock = lock_quick_base(out);
        if (lock == INVALID_HANDLE_VALUE) continue;
        lstrcpyA(staging, out);
        lstrcatA(staging, ".zip");
        if (GetFileAttributesA(out) == 0xffffffffUL &&
            GetFileAttributesA(staging) == 0xffffffffUL) {
            lstrcatA(staging, ".tmp");
            if (GetFileAttributesA(staging) == 0xffffffffUL) {
                lstrcpyA(staging, out);
                lstrcatA(staging, ".TMP");
                if (CreateDirectoryA(staging, NULL)) return lock;
                error = GetLastError();
                CloseHandle(lock);
                if (!duplicate(error)) break;
                continue;
            }
        }
        CloseHandle(lock);
    }
    return INVALID_HANDLE_VALUE;
}

struct archive {
    const char *folder;
    char names[ZIP_FILES][13];
    struct cf_zip_entry entries[ZIP_FILES];
    HANDLE member;
    unsigned count, index;
};

static int snapshot_filename(const char *name)
{
    unsigned i;
    if (lstrlenA(name) != 11 || name[8] != '.' ||
        (name[9] != 'S' && name[9] != 'R')) return 0;
    for (i = 1; i <= 6; ++i)
        if (name[i] < '0' || name[i] > '9') return 0;
    return ((name[0] >= '1' && name[0] <= '9') ||
            (name[0] >= 'A' && name[0] <= 'C')) &&
           name[7] >= 'A' && name[7] <= 'Z' &&
           ((name[10] >= '0' && name[10] <= '9') ||
            (name[10] >= 'A' && name[10] <= 'Z'));
}

static int list_files(struct archive *a)
{
    char pattern[CF_PATH];
    WIN32_FIND_DATAA data;
    HANDLE search;
    DWORD error;
    if (!cf_join(pattern, a->folder, "*.*")) return 0;
    search = FindFirstFileA(pattern, &data);
    if (search == INVALID_HANDLE_VALUE) return 0;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!snapshot_filename(data.cFileName) &&
            lstrcmpiA(data.cFileName, "REPORT.TXT") != 0 &&
            lstrcmpiA(data.cFileName, "RDCHSET.TXT") != 0 &&
            lstrcmpiA(data.cFileName, "README.TXT") != 0) continue;
        if (a->count == ZIP_FILES || data.nFileSizeHigh || lstrlenA(data.cFileName) >= 13) {
            FindClose(search);
            return 0;
        }
        lstrcpyA(a->names[a->count], data.cFileName);
        a->entries[a->count].name = a->names[a->count];
        a->entries[a->count].size = data.nFileSizeLow;
        ++a->count;
    } while (FindNextFileA(search, &data));
    error = GetLastError();
    FindClose(search);
    return error == ERROR_NO_MORE_FILES;
}

static int zip_member(void *ctx, unsigned index, rdch_u32 offset, void *buf, unsigned n)
{
    struct archive *a = ctx;
    char path[CF_PATH];
    DWORD got, high;
    if (a->member == INVALID_HANDLE_VALUE || index != a->index) {
        if (a->member != INVALID_HANDLE_VALUE) CloseHandle(a->member);
        a->member = INVALID_HANDLE_VALUE;
        if (!cf_join(path, a->folder, a->names[index])) return 0;
        a->member = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (a->member == INVALID_HANDLE_VALUE) return 0;
        a->index = index;
        if (GetFileSize(a->member, &high) != a->entries[index].size || high) return 0;
    } else if (!offset && SetFilePointer(a->member, 0, NULL, FILE_BEGIN) != 0) {
        return 0;
    }
    return !n || (ReadFile(a->member, buf, n, &got, NULL) && got == n);
}

static int write_readme(const struct archive *a, const char *path, int status)
{
    struct cf_output o;
    unsigned i;
    const char *ext;
    HANDLE file = cf_output_file(path, CREATE_NEW);
    if (file == INVALID_HANDLE_VALUE) return 0;
    o.context = file;
    o.write = cf_file_write;
    o.failed = 0;
    cf_text(&o, "Read the report before you share it.\r\n\r\n");
    for (i = 0; i < a->count; ++i) {
        cf_text(&o, a->names[i]);
        if (lstrcmpiA(a->names[i], "REPORT.TXT") == 0) cf_text(&o, " - report");
        else if (lstrcmpiA(a->names[i], "RDCHSET.TXT") == 0) cf_text(&o, " - settings");
        else {
            for (ext = a->names[i]; *ext && *ext != '.'; ext = cf_path_next(ext)) {}
            if (*ext && ext[1] == 'S') cf_text(&o, " - decoded snapshot");
            if (*ext && ext[1] == 'R') cf_text(&o, " - raw snapshot");
        }
        cf_text(&o, "\r\n");
    }
    cf_text(&o, "README.TXT - this list\r\n");
    if (status != CF_DONE) cf_text(&o, readme_incomplete);
    if (cf_finish(file, o.failed ? CF_FAILED : CF_DONE) == CF_DONE) return 1;
    DeleteFileA(path);
    return 0;
}

/* Ends a file written as complete with the incomplete line, so it agrees
 * with the result. The file is opened without sharing, so no reader sees a
 * partial line; a failed write is cut back to the old end. A reader that
 * holds the file for a second leaves it unchanged. */
static void note_incomplete(const char *folder, const char *name)
{
    char path[CF_PATH];
    HANDLE file;
    DWORD end;
    unsigned tries = 0;

    if (!cf_join(path, folder, name)) return;
    for (;;) {
        file = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE || ++tries == 10 ||
            GetLastError() != ERROR_SHARING_VIOLATION) break;
        Sleep(100);
    }
    if (file == INVALID_HANDLE_VALUE) return;
    end = SetFilePointer(file, 0, NULL, FILE_END);
    if (end != 0xffffffffUL &&
        !(cf_file_write(file, readme_incomplete, sizeof readme_incomplete - 1) &&
          FlushFileBuffers(file)) &&
        SetFilePointer(file, (LONG)end, NULL, FILE_BEGIN) == end)
        SetEndOfFile(file);
    CloseHandle(file);
}

/* The tray points to the end of the report, and the README lists the files. */
static void note_folder(const char *folder, int readme, int report)
{
    if (readme) note_incomplete(folder, "README.TXT");
    if (report) note_incomplete(folder, "REPORT.TXT");
}

static int save_quick_folder(const char *folder, const char *final, const SYSTEMTIME *time,
                             enum cf_export_mode mode)
{
    struct archive *a;
    struct cf_output o;
    struct reservation reservation;
    struct detail_set set;
    char path[CF_PATH], final_zip[CF_PATH], base[9];
    HANDLE zip;
    DWORD dos;
    unsigned finished = 0;
    int result, snaps, zipped, report_done;

    a = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, sizeof *a);
    if (!a) {
        RemoveDirectoryA(folder);
        return CF_FAILED;
    }
    if (!cf_join(path, folder, "REPORT.TXT")) goto failed;
    reservation.folder = folder;
    reservation.handle = INVALID_HANDLE_VALUE;
    set.reservation = &reservation;
    set.base = base;
    set.time = *time;
    set.files = set.seen = set.group = 0;
    set.complete = 1;
    set.unsupported = 0;
    set.numbered_settings = 0;
    result = cf_export_report(path, "Quick save", CREATE_NEW, save_detail, &set, mode);
    report_done = result == CF_DONE;
    if (result != CF_FAILED) ++finished;
    if (set.seen) {
        finished += set.files;
        snaps = snapshot_settings(folder, NULL, 1, set.unsupported, &finished);
        if (!set.complete) snaps = CF_INCOMPLETE;
        release(&reservation);
    } else snaps = snapshot_settings(folder, NULL, 0, 0, &finished);
    if (result != CF_DONE || snaps != CF_DONE) result = CF_INCOMPLETE;
    a->folder = folder;
    a->member = INVALID_HANDLE_VALUE;
    if (!list_files(a) || !cf_join(path, folder, "README.TXT") ||
        !write_readme(a, path, result)) result = CF_INCOMPLETE;
    else ++finished;
    /* A complete report says nothing about a missing snapshot or README. */
    if (report_done && result != CF_DONE) note_folder(folder, 0, 1);
    if (!finished) goto failed;
    if (app.vxd || app.os.dwMajorVersion < 5 ||
        (app.os.dwMajorVersion == 5 && app.os.dwMinorVersion == 0)) goto publish;

    a->count = 0;
    if (!list_files(a)) goto no_zip;
    lstrcpyA(final_zip, final);
    lstrcatA(final_zip, ".zip");
    lstrcpyA(path, final_zip);
    lstrcatA(path, ".tmp");
    zip = cf_output_file(path, CREATE_NEW);
    if (zip == INVALID_HANDLE_VALUE) goto no_zip;
    dos = ((DWORD)(time->wYear < 1980 ? 0 : time->wYear - 1980) << 25) |
          ((DWORD)time->wMonth << 21) | ((DWORD)time->wDay << 16) |
          ((DWORD)time->wHour << 11) | ((DWORD)time->wMinute << 5) | (time->wSecond / 2);
    o.context = zip;
    o.write = cf_file_write;
    o.failed = 0;
    zipped = cf_zip(&o, a->entries, a->count, dos, zip_member, a);
    if (a->member != INVALID_HANDLE_VALUE) CloseHandle(a->member);
    if (cf_finish(zip, zipped ? CF_DONE : CF_FAILED) != CF_DONE) {
        DeleteFileA(path);
        goto no_zip;
    }
    if (!MoveFileA(folder, final)) {
        DeleteFileA(path);
        goto unpublished;
    }
    if (MoveFileA(path, final_zip)) goto done;
    /* The published folder is complete. Only the staged archive is ours to remove. */
    DeleteFileA(path);
    if (result == CF_DONE) note_folder(final, 1, 1);
    result = CF_INCOMPLETE;
    goto done;

no_zip:
    if (result == CF_DONE) note_folder(folder, 1, 1);
    result = CF_INCOMPLETE;
publish:
    if (MoveFileA(folder, final)) goto done;
unpublished:
    /* The staging folder and its files are this save's own, under its lock. */
    remove_quick_staging(folder);
    result = CF_FAILED;
    goto done;

failed:
    RemoveDirectoryA(folder);
    result = CF_FAILED;
done:
    GlobalFree(a);
    return result;
}

static int quicksave_in(const char *parent, const char *name, const char *stamp,
                        char *folder, const SYSTEMTIME *time)
{
    char staging[CF_PATH];
    HANDLE lock = create_quick_folder(parent, name, stamp, folder, staging);
    int result;

    if (lock == INVALID_HANDLE_VALUE) return CF_FAILED;
    result = save_quick_folder(staging, folder, time, CF_EXPORT_ORDINARY);
    CloseHandle(lock);
    return result;
}

int cf_quicksave(char *folder)
{
    SYSTEMTIME time;
    char stamp[32], docs[CF_PATH];
    int result = CF_FAILED;

    GetLocalTime(&time);
    wsprintfA(stamp, "%04u-%02u-%02u_%02u%02u%02u", (unsigned)time.wYear,
              (unsigned)time.wMonth, (unsigned)time.wDay, (unsigned)time.wHour,
              (unsigned)time.wMinute, (unsigned)time.wSecond);
    if (app.program[0])
        result = quicksave_in(app.program, "Reports", stamp, folder, &time);
    if (result == CF_FAILED && cf_docs(docs))
        result = quicksave_in(docs, "RDC WinHID Reports", stamp, folder, &time);
    if (result == CF_FAILED) folder[0] = 0;
    return result;
}
