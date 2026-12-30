/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>

static DWORD target_access, creation_mode;
static unsigned clock_step, flushed, secured, attributed, moved, changes, observed;
static int created_with_acl;
static const char *watched_stage;
static unsigned stage_readback, volume_flush, publication, stage_created;
static int route_fixture, stage_exists, source_reads_security, source_ntfs, ntfs_target;
static unsigned char package_byte = 37;
static unsigned char stage_byte, foreign_byte;
static int appear_during_stage;
static DWORD stage_attributes;
static FILETIME stage_created_time, stage_access_time, stage_write_time;
static const char *source_path = "D:\\PKG\\README.TXT";
static int queued, query_fails, use_ntfs, links = 1, reparse;
static unsigned char acl_record[128];
static DWORD acl_size;
static int security_probe_adjustment, security_zero_length;
static BYTE parent_acl[128];
static int parent_missing, record_missing, system_missing, parent_reparse;
static int mkdirs, parent_create_acl;
static const char *record_dir = "C:\\WIN\\RDCHID\\Record";
static const char *record_parent = "C:\\WIN\\RDCHID";

static const char *live_path = "C:\\WIN\\RDCHID\\README.TXT";
static const char *route_name = "RDCHID\\README.TXT";
static unsigned delayed_deletes;
static int route_os, queue_old;           /* 0: NT 4.0 */
static int delay_refused, driver_route, refuse_replace;
/* Session Manager's list on the modeled volume: what is written and what a
 * flush of the key has put on the disk. */
static WCHAR model_queue[2048], durable_queue[2048];
static unsigned queue_units, durable_units;
static int alternate_stream, unreadable_streams, short_seek, alias_name, live_reparse;
static int backup_eof, backup_size_delta, handle_reparse, privilege_missing;
static int deny_stage_delete, occupy_at_rename, unheld, hpfs_volume, deny_unlink;
/* Streams after the data stream: their kind, name size and count. */
static DWORD extra_stream, extra_name;
static unsigned extra_count;
static DWORD last_get_what, last_set_what;
static int sacl_omitted;
static unsigned security_reads;

/* The modeled volume. A handle names one open object; the name of a file
 * with a delete disposition stays until its last handle closes. Only a
 * volume flush makes the namespace and data durable. */
#define MODEL_FILES 48
#define MODEL_HANDLES 64
#define MODEL_HANDLE_BASE 0x1000
static int model, interrupted;
static unsigned cut, operations, temp_sequence;
static struct model_file {
    char name[MAX_PATH];
    DWORD size, used, attrs, security_size;
    BYTE security[256];
    FILETIME created, accessed, written;
    int pending;
} media[MODEL_FILES], durable_media[MODEL_FILES];
static struct model_bytes {
    BYTE *p;
    DWORD capacity;
} live_bytes[MODEL_FILES], durable_bytes[MODEL_FILES];
static struct model_handle {
    int used, dir;
    unsigned file;
    char path[MAX_PATH];
    DWORD access, share, pos;
} handles[MODEL_HANDLES];

static void effect(void)
{
    if (++operations == cut)
        interrupted = 1;
}

static int model_dir(const char *path)
{
    static const char *const dirs[] = {
        "C:\\WIN", "C:\\WIN\\RDCHID", "C:\\WIN\\RDCHID\\Record", "C:\\WIN\\System32",
        "C:\\WIN\\System32\\Drivers", "D:\\PKG", "D:\\PKG\\NT"
    };
    unsigned i;
    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i)
        if (!lstrcmpiA(path, dirs[i]))
            return 1;
    return 0;
}

static int model_reserve(struct model_bytes *b, DWORD n)
{
    BYTE *p;
    if (n <= b->capacity)
        return 1;
    n = n < 4096 ? 4096 : n + n / 2;
    p = b->p ? HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, b->p, n) :
               HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n);
    if (!p)
        return 0;
    b->p = p;
    b->capacity = n;
    return 1;
}

/* Bytes past the last stored nonzero byte read as zero, which keeps the
 * multi-megabyte saved plan cheap to copy at each volume flush. */
static int model_store(unsigned i, DWORD pos, const BYTE *buf, DWORD n)
{
    struct model_file *f = &media[i];
    DWORD k, last = n, keep;
    while (last && !buf[last - 1])
        --last;
    keep = last && pos + last > f->used ? pos + last : f->used;
    if (!model_reserve(&live_bytes[i], keep))
        return 0;
    if (pos > f->used && keep > f->used)
        ZeroMemory(live_bytes[i].p + f->used, pos - f->used);
    for (k = 0; k < n && pos + k < keep; ++k)
        live_bytes[i].p[pos + k] = buf[k];
    f->used = keep;
    if (pos + n > f->size)
        f->size = pos + n;
    return 1;
}

static void model_load(unsigned i, DWORD pos, BYTE *buf, DWORD n)
{
    DWORD stored = pos < media[i].used ? media[i].used - pos : 0;
    if (stored > n)
        stored = n;
    if (stored)
        CopyMemory(buf, live_bytes[i].p + pos, stored);
    if (n > stored)
        ZeroMemory(buf + stored, n - stored);
}

static int copy_files(struct model_file *to, struct model_bytes *to_bytes,
                      const struct model_file *from, const struct model_bytes *from_bytes)
{
    unsigned i;
    for (i = 0; i < MODEL_FILES; ++i) {
        to[i] = from[i];
        to[i].pending = 0;
        if (from[i].used) {
            if (!model_reserve(&to_bytes[i], from[i].used))
                return 0;
            CopyMemory(to_bytes[i].p, from_bytes[i].p, from[i].used);
        }
    }
    return 1;
}

static struct model_file *model_find(const char *path, int create)
{
    unsigned i;
    struct model_file *empty = NULL;
    for (i = 0; i < MODEL_FILES; ++i) {
        if (media[i].name[0] && !lstrcmpiA(media[i].name, path))
            return &media[i];
        if (!media[i].name[0] && !empty)
            empty = &media[i];
    }
    if (!create || !empty)
        return NULL;
    ZeroMemory(empty, sizeof(*empty));
    lstrcpyA(empty->name, path);
    empty->attrs = FILE_ATTRIBUTE_NORMAL;
    return empty;
}

static struct model_handle *model_handle(HANDLE h)
{
    DWORD v = (DWORD)h;
    if (!model || v < MODEL_HANDLE_BASE || v >= MODEL_HANDLE_BASE + MODEL_HANDLES ||
        !handles[v - MODEL_HANDLE_BASE].used)
        return NULL;
    return &handles[v - MODEL_HANDLE_BASE];
}

static struct model_file *model_file_of(HANDLE h)
{
    struct model_handle *m = model_handle(h);
    return m && !m->dir ? &media[m->file] : NULL;
}

static int model_opened(unsigned file)
{
    unsigned i;
    for (i = 0; i < MODEL_HANDLES; ++i)
        if (handles[i].used && !handles[i].dir && handles[i].file == file)
            return 1;
    return 0;
}

/* Read, write and delete access, in the bit order of the share flags. */
static DWORD access_kind(DWORD access)
{
    return ((access & (GENERIC_READ | FILE_READ_DATA | FILE_EXECUTE)) ? 1 : 0) |
           ((access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA)) ? 2 : 0) |
           ((access & DELETE) ? 4 : 0);
}

static int model_shared(unsigned file, int dir, const char *path, DWORD access, DWORD share)
{
    DWORD want = access_kind(access), has;
    unsigned i;
    if (!want)
        return 1;
    for (i = 0; i < MODEL_HANDLES; ++i) {
        const struct model_handle *e = &handles[i];
        if (!e->used || e->dir != dir || (dir ? lstrcmpiA(e->path, path) : e->file != file))
            continue;
        has = access_kind(e->access);
        if (has && ((want & ~e->share & 7) || (has & ~share & 7)))
            return 0;
    }
    return 1;
}

static HANDLE model_open(unsigned file, const char *path, DWORD access, DWORD share, int dir)
{
    unsigned i;
    for (i = 0; i < MODEL_HANDLES; ++i) {
        struct model_handle *m = &handles[i];
        if (m->used)
            continue;
        ZeroMemory(m, sizeof(*m));
        m->used = 1;
        m->dir = dir;
        m->file = file;
        lstrcpyA(m->path, path);
        m->access = access;
        m->share = share;
        return (HANDLE)(MODEL_HANDLE_BASE + i);
    }
    SetLastError(ERROR_TOO_MANY_OPEN_FILES);
    return INVALID_HANDLE_VALUE;
}

/* Every ancestor of a file being renamed or unlinked must be held open
 * with traverse access and without delete sharing. */
static void check_held(const char *path)
{
    char prefix[MAX_PATH];
    unsigned i, k;
    for (i = 3; path[i]; ++i) {
        int held = 0;
        if (path[i] != '\\')
            continue;
        lstrcpyA(prefix, path);
        prefix[i] = 0;
        for (k = 0; k < MODEL_HANDLES; ++k)
            if (handles[k].used && handles[k].dir && !lstrcmpiA(handles[k].path, prefix) &&
                (handles[k].access & FILE_TRAVERSE) && !(handles[k].share & FILE_SHARE_DELETE))
                held = 1;
        if (!held)
            unheld = 1;
    }
}

static void model_reset(void)
{
    unsigned i;
    for (i = 0; i < MODEL_FILES; ++i) {
        ZeroMemory(&media[i], sizeof(media[i]));
        ZeroMemory(&durable_media[i], sizeof(durable_media[i]));
    }
    ZeroMemory(handles, sizeof(handles));
    temp_sequence = 0;
    queue_units = durable_units = 0;
    model = 1;
    operations = cut = interrupted = 0;
    unheld = 0;
}

/* Power loss closes every handle. A lost cut also loses what the last
 * volume flush did not cover, including any pending deletion. */
static int model_power(int lost)
{
    unsigned i;
    ZeroMemory(handles, sizeof(handles));
    for (i = 0; i < MODEL_FILES; ++i)
        media[i].pending = 0;
    if (lost) {
        for (i = 0; i < durable_units; ++i)
            model_queue[i] = durable_queue[i];
        queue_units = durable_units;
    }
    return !lost || copy_files(media, live_bytes, durable_media, durable_bytes);
}

/* The next start: Session Manager works through its list and drops it. A
 * move fails where the name is taken. */
static void model_boot(void)
{
    unsigned at = 0, i;
    while (at < queue_units) {
        char part[2][MAX_PATH];
        struct model_file *f;
        for (i = 0; i < 2; ++i) {
            unsigned n = 0;
            while (at < queue_units && model_queue[at])
                part[i][n++] = (char)model_queue[at++];
            part[i][n] = 0;
            ++at;
        }
        f = model_find(part[0] + 4, 0);
        if (!f)
            continue;
        if (!part[1][0])
            f->name[0] = 0;
        else if (!model_find(part[1] + 4, 0))
            lstrcpyA(f->name, part[1] + 4);
    }
    queue_units = durable_units = 0;
}

static int model_durable(void)
{
    return copy_files(durable_media, durable_bytes, media, live_bytes);
}

static DWORD WINAPI fake_attrs(LPCSTR path)
{
    (void)path;
    return FILE_ATTRIBUTE_DIRECTORY | (reparse ? 0x400 : 0);
}

static BOOL WINAPI fake_volume(LPCSTR root, LPSTR name, DWORD names,
                               LPDWORD serial, LPDWORD component, LPDWORD flags,
                               LPSTR fs, DWORD length)
{
    (void)root; (void)name; (void)names; (void)serial; (void)component;
    if (route_fixture)
        *flags = (root[0] == 'D' ? source_ntfs : ntfs_target) ? FS_PERSISTENT_ACLS : 0;
    else
        *flags = use_ntfs ? FS_PERSISTENT_ACLS : 0;
    if (fs && length >= 5)
        lstrcpyA(fs, *flags ? "NTFS" : hpfs_volume ? "HPFS" : "FAT");
    return TRUE;
}

static DWORD WINAPI fixture_attrs(LPCSTR path)
{
    if (model) {
        struct model_file *f = model_find(path, 0);
        if (f)
            return f->attrs;
        if (!model_dir(path) && lstrcmpiA(path, source_path)) {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return (DWORD)-1;
        }
    } else if (path[0] && path[lstrlenA(path) - 1] == '$') {
        /* Off the modeled volume no temporary is left over. */
        SetLastError(ERROR_FILE_NOT_FOUND);
        return (DWORD)-1;
    } else if (route_fixture) {
        if (!lstrcmpA(path, "C:\\WIN\\RDCHID") || !lstrcmpA(path, "D:\\PKG"))
            return FILE_ATTRIBUTE_DIRECTORY;
        /* A foreign image that appeared during staging is visible. */
        if ((!lstrcmpA(path, "C:\\WIN\\RDCHID\\README.TXT") && !foreign_byte) ||
            (watched_stage && !lstrcmpA(path, watched_stage) && !stage_exists) ||
            lstrcmpiA(path + lstrlenA(path) - 4, ".BAK") == 0) {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return (DWORD)-1;
        }
    }
    if ((!lstrcmpA(path, "C:\\WIN") && system_missing) ||
        (!lstrcmpA(path, record_parent) && parent_missing) ||
        (!lstrcmpA(path, record_dir) && record_missing)) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return (DWORD)-1;
    }
    if (!lstrcmpA(path, "C:\\WIN"))
        return FILE_ATTRIBUTE_DIRECTORY;
    if (!lstrcmpA(path, record_parent))
        return FILE_ATTRIBUTE_DIRECTORY | (parent_reparse ? 0x400 : 0);
    if (!lstrcmpA(path, record_dir))
        return fake_attrs(path);
    if (model && model_dir(path))
        return FILE_ATTRIBUTE_DIRECTORY;
    return FILE_ATTRIBUTE_NORMAL;
}

static HANDLE WINAPI fake_find(LPCSTR path, LPWIN32_FIND_DATAA data)
{
    const char *p, *leaf = path;
    data->dwFileAttributes = fixture_attrs(path);
    if (data->dwFileAttributes == (DWORD)-1)
        return INVALID_HANDLE_VALUE;
    for (p = path; *p; ++p)
        if (*p == '\\')
            leaf = p + 1;
    lstrcpyA(data->cFileName, alias_name && !lstrcmpA(path, live_path) ?
             "Different README.TXT" : leaf);
    if (!lstrcmpA(path, live_path) && live_reparse)
        data->dwFileAttributes |= 0x400;
    return (HANDLE)9;
}

static DWORD unmodeled_size(HANDLE h)
{
    return h == (HANDLE)3 || h == (HANDLE)4;
}

static BOOL WINAPI fake_backup_read(HANDLE h, LPBYTE data, DWORD n, LPDWORD read,
                                     BOOL abort, BOOL security, LPVOID *context)
{
    WIN32_STREAM_ID *stream = (WIN32_STREAM_ID *)data;
    struct model_file *f = model_file_of(h);
    if (security || unreadable_streams)
        return FALSE;
    *read = 0;
    if (abort) {
        *context = NULL;
    } else if (!*context) {
        if (backup_eof)
            return TRUE;
        ZeroMemory(data, n);
        stream->dwStreamId = BACKUP_DATA;
        stream->Size.LowPart = (f ? f->size : unmodeled_size(h)) + backup_size_delta;
        *read = n;
        *context = (LPVOID)1;
    } else if (alternate_stream && h != (HANDLE)3) {
        ZeroMemory(data, n);
        stream->dwStreamId = BACKUP_ALTERNATE_DATA;
        *read = n;
    } else if (extra_stream && (UINT_PTR)*context <= extra_count) {
        ZeroMemory(data, n);
        stream->dwStreamId = extra_stream;
        stream->dwStreamNameSize = extra_name;
        stream->Size.LowPart = 64;
        *read = n;
        *context = (LPVOID)((UINT_PTR)*context + 1);
    }
    return TRUE;
}

static BOOL WINAPI fake_backup_seek(HANDLE h, DWORD low, DWORD high, LPDWORD moved_low,
                                   LPDWORD moved_high, LPVOID *context)
{
    struct model_file *f = model_file_of(h);
    if (!*context || high ||
        low != ((UINT_PTR)*context > 1 ? 64 : f ? f->size : unmodeled_size(h)))
        return FALSE;
    *moved_low = low - (short_seek != 0);
    *moved_high = 0;
    return TRUE;
}

static DWORD WINAPI fake_pointer(HANDLE h, LONG distance, PLONG high, DWORD from)
{
    struct model_handle *m = model_handle(h);
    (void)distance; (void)high; (void)from;
    if (m)
        m->pos = 0;
    return 0;
}

static int parent_exists(const char *path)
{
    char dir[MAX_PATH];
    int n = lstrlenA(path);
    lstrcpyA(dir, path);
    while (n > 0 && dir[n - 1] != '\\')
        --n;
    if (n < 1)
        return 0;
    dir[n - 1] = 0;
    return model_dir(dir) && fixture_attrs(dir) != (DWORD)-1;
}

static HANDLE WINAPI fake_create(LPCSTR path, DWORD access, DWORD share,
                                 LPSECURITY_ATTRIBUTES sa, DWORD mode, DWORD flags,
                                 HANDLE parent)
{
    (void)parent;
    if (mode == CREATE_NEW && sa) {
        const SECURITY_DESCRIPTOR *sd = sa->lpSecurityDescriptor;
        created_with_acl = sd->Owner && sd->Dacl && sd->Dacl->AceCount == 2;
    }
    if (path[0] != '\\')
        target_access = access;
    creation_mode = mode;
    if (!lstrcmpA(path, "\\\\.\\C:"))
        return (HANDLE)2;
    if (!lstrcmpA(path, source_path))
        return (HANDLE)3;
    if (model) {
        struct model_file *f;
        if (model_dir(path)) {
            if (!(flags & FILE_FLAG_BACKUP_SEMANTICS)) {
                SetLastError(ERROR_ACCESS_DENIED);
                return INVALID_HANDLE_VALUE;
            }
            if (fixture_attrs(path) == (DWORD)-1)
                return INVALID_HANDLE_VALUE;
            if (!model_shared(0, 1, path, access, share)) {
                SetLastError(ERROR_SHARING_VIOLATION);
                return INVALID_HANDLE_VALUE;
            }
            return model_open(0, path, access, share, 1);
        }
        f = model_find(path, 0);
        if (mode == CREATE_NEW && f) {
            SetLastError(ERROR_FILE_EXISTS);
            return INVALID_HANDLE_VALUE;
        }
        if (!f && (mode == CREATE_NEW || mode == OPEN_ALWAYS)) {
            if (interrupted || !parent_exists(path)) {
                SetLastError(interrupted ? ERROR_WRITE_FAULT : ERROR_PATH_NOT_FOUND);
                return INVALID_HANDLE_VALUE;
            }
            f = model_find(path, 1);
            if (!f)
                return INVALID_HANDLE_VALUE;
            if (sa) {
                f->security_size = sizeof(f->security);
                if (!MakeSelfRelativeSD(sa->lpSecurityDescriptor, f->security, &f->security_size))
                    return INVALID_HANDLE_VALUE;
                f->security_size = GetSecurityDescriptorLength(f->security);
            }
            effect();
        } else if (!f) {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
        if (f->pending) {
            SetLastError(ERROR_ACCESS_DENIED);
            return INVALID_HANDLE_VALUE;
        }
        if ((access & ACCESS_SYSTEM_SECURITY) && privilege_missing) {
            SetLastError(ERROR_PRIVILEGE_NOT_HELD);
            return INVALID_HANDLE_VALUE;
        }
        if ((deny_stage_delete && (access & DELETE) &&
             !lstrcmpiA(path + lstrlenA(path) - 4, ".NEW")) ||
            !model_shared((unsigned)(f - media), 0, path, access, share)) {
            SetLastError(ERROR_SHARING_VIOLATION);
            return INVALID_HANDLE_VALUE;
        }
        return model_open((unsigned)(f - media), path, access, share, 0);
    }
    if (access == FILE_TRAVERSE && flags & FILE_FLAG_BACKUP_SEMANTICS)
        return (HANDLE)8;
    if (watched_stage && !lstrcmpA(path, watched_stage))
        return (HANDLE)4;
    return (HANDLE)1;
}

static BOOL WINAPI fake_close(HANDLE h)
{
    struct model_handle *m = model_handle(h);
    if (m) {
        unsigned file = m->file;
        int dir = m->dir;
        /* Closing a writer or deleter completes a change and may be cut. */
        int change = (access_kind(m->access) & 6) != 0;
        m->used = 0;
        if (!dir && !interrupted) {
            if (media[file].pending && !model_opened(file)) {
                media[file].name[0] = 0;
                media[file].pending = 0;
            }
            if (change)
                effect();
        }
    }
    return TRUE;
}

BOOL WINAPI fake_info(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info)
{
    struct model_handle *m = model_handle(h);
    ZeroMemory(info, sizeof(*info));
    info->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    observed = ++clock_step;
    if (m && m->dir) {
        info->dwFileAttributes = fixture_attrs(m->path) |
                                 (handle_reparse && !lstrcmpA(m->path, record_parent) ? 0x400 : 0);
        info->nNumberOfLinks = 1;
        return info->dwFileAttributes != (DWORD)-1;
    }
    if (h == (HANDLE)8) {
        info->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY | (handle_reparse ? 0x400 : 0);
        info->nNumberOfLinks = 1;
        return TRUE;
    }
    if (h == (HANDLE)3 || h == (HANDLE)4)
        info->nFileSizeLow = 1;
    if (h == (HANDLE)4) {
        info->dwFileAttributes = stage_attributes;
        info->ftCreationTime = stage_created_time;
        info->ftLastAccessTime = stage_access_time;
        info->ftLastWriteTime = stage_write_time;
    }
    if (m) {
        struct model_file *f = &media[m->file];
        info->dwFileAttributes = f->attrs;
        info->nFileSizeLow = f->size;
        info->ftCreationTime = f->created;
        info->ftLastAccessTime = f->accessed;
        info->ftLastWriteTime = f->written;
    }
    info->nNumberOfLinks = links;
    return TRUE;
}

static BOOL WINAPI fake_transfer(HANDLE h, LPCVOID buf, DWORD length, LPDWORD done,
                                 LPOVERLAPPED ov)
{
    struct model_handle *m = model_handle(h);
    (void)ov;
    if (m) {
        if (interrupted || m->dir || !model_store(m->file, m->pos, buf, length))
            return FALSE;
        m->pos += length;
        effect();
    }
    if (route_fixture && length == 1)
        stage_byte = *(const BYTE *)buf;
    *done = length;
    return TRUE;
}

static BOOL WINAPI fake_read(HANDLE h, LPVOID buf, DWORD length, LPDWORD done,
                             LPOVERLAPPED ov)
{
    struct model_handle *m = model_handle(h);
    (void)ov;
    if (m) {
        if (m->dir || length > media[m->file].size - m->pos)
            return FALSE;
        if (watched_stage && !lstrcmpiA(media[m->file].name, watched_stage))
            stage_readback = ++clock_step;
        model_load(m->file, m->pos, buf, length);
        m->pos += length;
        *done = length;
        return TRUE;
    }
    if (length != 1 || (h != (HANDLE)3 && h != (HANDLE)4))
        return FALSE;
    if (h == (HANDLE)4) {
        stage_readback = ++clock_step;
        if (appear_during_stage)
            foreign_byte = 99;
    }
    *(BYTE *)buf = h == (HANDLE)3 ? package_byte : stage_byte;
    *done = length;
    return TRUE;
}

static BOOL WINAPI fake_flush(HANDLE h)
{
    if (model) {
        if (interrupted)
            return FALSE;
        if (h == (HANDLE)2 && !model_durable())
            return FALSE;
        effect();
    }
    flushed = ++clock_step;
    if (h == (HANDLE)2)
        volume_flush = flushed;
    return TRUE;
}

static BOOL WINAPI fake_times(HANDLE h, const FILETIME *c, const FILETIME *a,
                              const FILETIME *w)
{
    struct model_file *f = model_file_of(h);
    if (f) {
        if (interrupted)
            return FALSE;
        f->created = *c;
        f->accessed = *a;
        f->written = *w;
        effect();
    }
    if (route_fixture) {
        stage_created_time = *c;
        stage_access_time = *a;
        stage_write_time = *w;
    }
    return TRUE;
}

static BOOL WINAPI fake_set_attrs(LPCSTR path, DWORD attrs)
{
    if (model) {
        struct model_file *f = model_find(path, 0);
        if (interrupted || !f)
            return FALSE;
        f->attrs = attrs;
        effect();
    }
    if (route_fixture)
        stage_attributes = attrs;
    attributed = ++clock_step;
    return TRUE;
}

static BOOL security_copy(const BYTE *bytes, DWORD size, PSECURITY_DESCRIPTOR sd, DWORD n,
                          LPDWORD actual)
{
    DWORD i;
    ++security_reads;
    *actual = size;
    if (!n && security_probe_adjustment)
        *actual = (DWORD)((int)*actual + security_probe_adjustment);
    if (n < *actual) {
        if (n && security_probe_adjustment < 0)
            *actual += 8;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    for (i = 0; i < *actual; ++i)
        ((BYTE *)sd)[i] = bytes[i];
    if (security_zero_length)
        *actual = 0;
    return TRUE;
}

/* NTFS on NT 3.1, as a guest's own files read: owner, group, SACL, DACL,
 * and a SACL marked present where the descriptor holds none. */
static int nt31_security;

static BOOL nt31_copy(const struct model_file *f, PSECURITY_DESCRIPTOR sd, DWORD n, LPDWORD actual)
{
    BYTE out[sizeof(f->security)];
    SECURITY_DESCRIPTOR_RELATIVE *to = (SECURITY_DESCRIPTOR_RELATIVE *)out;
    DWORD at[4], total = sizeof(*to);
    unsigned i;
    *to = *(const SECURITY_DESCRIPTOR_RELATIVE *)f->security;
    at[0] = to->Owner;
    at[1] = to->Group;
    at[2] = to->Sacl;
    at[3] = to->Dacl;
    for (i = 0; i < 4; ++i) {
        const BYTE *part = f->security + at[i];
        DWORD size = !at[i] ? 0 : i < 2 ? 8 + 4UL * part[1] : ((const ACL *)part)->AclSize;
        at[i] = size ? total : 0;
        CopyMemory(out + total, part, size);
        total += size;
    }
    to->Owner = at[0];
    to->Group = at[1];
    to->Sacl = at[2];
    to->Dacl = at[3];
    to->Control |= SE_SACL_PRESENT;
    return security_copy(out, total, sd, n, actual);
}

/* The private record descriptors are still read by path. */
static BOOL WINAPI fake_get_security(LPCSTR path, SECURITY_INFORMATION what,
                                     PSECURITY_DESCRIPTOR sd, DWORD n, LPDWORD actual)
{
    int app = !lstrcmpA(path, record_parent);
    struct model_file *f = model ? model_find(path, 0) : NULL;
    (void)what;
    if (!lstrcmpA(path, source_path))
        ++source_reads_security;
    if (f && f->security_size)
        return security_copy(f->security, f->security_size, sd, n, actual);
    return security_copy(app ? parent_acl : acl_record, app ? 112 : acl_size, sd, n, actual);
}

static BOOL WINAPI fake_kernel_get(HANDLE h, SECURITY_INFORMATION what,
                                   PSECURITY_DESCRIPTOR sd, DWORD n, LPDWORD actual)
{
    struct model_handle *m = model_handle(h);
    last_get_what = what;
    if (!(what & SACL_SECURITY_INFORMATION))
        sacl_omitted = 1;
    if (m && !m->dir) {
        struct model_file *f = &media[m->file];
        if (!(m->access & READ_CONTROL) ||
            ((what & SACL_SECURITY_INFORMATION) && !(m->access & ACCESS_SYSTEM_SECURITY))) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        if (f->security_size)
            return nt31_security ? nt31_copy(f, sd, n, actual) :
                   security_copy(f->security, f->security_size, sd, n, actual);
    }
    return security_copy(acl_record, acl_size, sd, n, actual);
}

static BOOL WINAPI fake_kernel_set(HANDLE h, SECURITY_INFORMATION what, PSECURITY_DESCRIPTOR sd)
{
    struct model_handle *m = model_handle(h);
    last_set_what = what;
    if (model) {
        struct model_file *f = model_file_of(h);
        DWORD i, n = GetSecurityDescriptorLength(sd);
        if (interrupted || !f || !(m->access & WRITE_DAC) || !n || n > sizeof(f->security) ||
            ((what & SACL_SECURITY_INFORMATION) && !(m->access & ACCESS_SYSTEM_SECURITY)))
            return FALSE;
        for (i = 0; i < n; ++i)
            f->security[i] = ((const BYTE *)sd)[i];
        f->security_size = n;
        effect();
    }
    secured = ++clock_step;
    return TRUE;
}

static UINT WINAPI fake_temp(LPCSTR dir, LPCSTR prefix, UINT unique, LPSTR path)
{
    (void)dir; (void)prefix; (void)unique;
    if (model) {
        char name[] = "\\STAGE0.TMP";
        name[6] = '0' + (char)(temp_sequence++ % 10);
        lstrcpyA(path, dir);
        lstrcatA(path, name);
    } else
        lstrcpyA(path, "C:\\WIN\\STAGE.TMP");
    return 1;
}

static BOOL WINAPI fake_mkdir(LPCSTR path, LPSECURITY_ATTRIBUTES sa)
{
    ++mkdirs;
    if (!lstrcmpA(path, record_parent)) {
        parent_missing = 0;
        if (sa) {
            const SECURITY_DESCRIPTOR *sd = sa->lpSecurityDescriptor;
            ACCESS_ALLOWED_ACE *ace;
            parent_create_acl = sd->Owner && sd->Dacl && sd->Dacl->AceCount == 3 &&
                                (sd->Control & SE_DACL_PROTECTED) &&
                                GetAce(sd->Dacl, 2, (LPVOID *)&ace) &&
                                ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
                                !ace->Header.AceFlags &&
                                ace->Mask == (FILE_GENERIC_READ | FILE_GENERIC_EXECUTE);
        }
    }
    if (!lstrcmpA(path, record_dir))
        record_missing = 0;
    return TRUE;
}

static BOOL WINAPI fake_delete(LPCSTR path)
{
    if (model) {
        struct model_file *f = model_find(path, 0);
        unsigned file;
        if (interrupted || !f) {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return FALSE;
        }
        file = (unsigned)(f - media);
        if (!model_shared(file, 0, path, DELETE, 7)) {
            SetLastError(ERROR_SHARING_VIOLATION);
            return FALSE;
        }
        if (model_opened(file))
            f->pending = 1;
        else
            f->name[0] = 0;
        effect();
    }
    return TRUE;
}

static BOOL WINAPI fake_move(LPCSTR from, LPCSTR to)
{
    if (model) {
        struct model_file *f = model_find(from, 0);
        if (interrupted || !f || f->pending || model_find(to, 0) ||
            !model_shared((unsigned)(f - media), 0, from, DELETE, 7))
            return FALSE;
        lstrcpyA(f->name, to);
        effect();
    }
    if (watched_stage && !lstrcmpA(from, watched_stage))
        publication = ++clock_step;
    if (watched_stage && !lstrcmpA(to, watched_stage)) {
        stage_exists = 1;
        ++stage_created;
    }
    ++moved;
    return TRUE;
}

static unsigned move_refusals;

/* Where the pair of this source starts and ends in the list. */
static int queue_pair(unsigned at, unsigned *target, unsigned *next)
{
    if (at >= queue_units)
        return 0;
    while (model_queue[at])
        ++at;
    *target = ++at;
    while (model_queue[at])
        ++at;
    *next = at + 1;
    return 1;
}

static int queue_drop(const WCHAR *source)
{
    unsigned at = 0, target, next, i;
    while (queue_pair(at, &target, &next)) {
        if (!lstrcmpiW(model_queue + at, source)) {
            for (i = next; i < queue_units; ++i)
                model_queue[at + i - next] = model_queue[i];
            queue_units -= next - at;
            return 1;
        }
        at = next;
    }
    return 0;
}

static LONG WINAPI fake_queue_enum(HKEY key, DWORD index, LPWSTR name, LPDWORD chars,
                                   LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    unsigned at = 0, target, next;
    (void)key; (void)reserved; (void)chars;
    if (!queue_old)
        return ERROR_NO_MORE_ITEMS;
    while (queue_pair(at, &target, &next)) {
        if (!index--) {
            lstrcpyW(name, model_queue + at);
            lstrcpyW((WCHAR *)data, model_queue + target);
            *size = (lstrlenW(model_queue + target) + 1) * sizeof(WCHAR);
            *type = REG_SZ;
            return ERROR_SUCCESS;
        }
        at = next;
    }
    return ERROR_NO_MORE_ITEMS;
}

static LONG WINAPI fake_queue_delete(HKEY key, LPCWSTR name)
{
    (void)key;
    if (interrupted || !queue_drop(name))
        return ERROR_FILE_NOT_FOUND;
    return ERROR_SUCCESS;
}

static BOOL WINAPI fake_move_ex(LPCSTR from, LPCSTR to, DWORD flags)
{
    (void)to;
    if (move_refusals) {
        --move_refusals;
        SetLastError(ERROR_SHARING_VIOLATION);
        return FALSE;
    }
    if (model && (flags & MOVEFILE_DELAY_UNTIL_REBOOT)) {
        const char *part[2];
        unsigned i, at = queue_units;
        if (interrupted || delay_refused || !model_find(from, 0) ||
            (flags & MOVEFILE_REPLACE_EXISTING))
            return FALSE;
        if (queue_old) {
            WCHAR wide[MAX_PATH];
            const char *c;
            unsigned n = 0;
            for (c = "\\??\\"; *c; ++c)
                wide[n++] = (WCHAR)*c;
            for (c = from; *c; ++c)
                wide[n++] = (WCHAR)(unsigned char)*c;
            wide[n] = 0;
            (void)queue_drop(wide);
            at = queue_units;
        }
        part[0] = from;
        part[1] = to;
        for (i = 0; i < 2; ++i) {
            const char *c = part[i];
            if (c) {
                const char *prefix = "\\??\\";
                while (*prefix)
                    model_queue[at++] = (WCHAR)*prefix++;
                while (*c)
                    model_queue[at++] = (WCHAR)(unsigned char)*c++;
            }
            model_queue[at++] = 0;
        }
        queue_units = at;
        if (!to)
            ++delayed_deletes;
        effect();
        return TRUE;
    }
    if (model) {
        struct model_file *existing = model_find(to, 0);
        if (!interrupted && existing && (flags & MOVEFILE_REPLACE_EXISTING))
            existing->name[0] = 0;
        return fake_move(from, to);
    }
    if (foreign_byte) {
        if (!(flags & MOVEFILE_REPLACE_EXISTING)) {
            SetLastError(ERROR_ALREADY_EXISTS);
            return FALSE;
        }
        foreign_byte = stage_byte;
    }
    if (watched_stage && !lstrcmpA(from, watched_stage))
        publication = ++clock_step;
    ++changes;
    return TRUE;
}

static BOOL WINAPI fake_open_token(HANDLE process, DWORD access, PHANDLE token)
{
    (void)process;
    (void)access;
    *token = (HANDLE)0x77;
    return TRUE;
}

static BOOL WINAPI fake_lookup_privilege(LPCSTR system, LPCSTR name, PLUID luid)
{
    (void)system;
    luid->LowPart = 8;
    luid->HighPart = 0;
    return !lstrcmpA(name, SE_SECURITY_NAME);
}

static BOOL WINAPI fake_adjust_privileges(HANDLE token, BOOL disable, PTOKEN_PRIVILEGES set,
                                          DWORD length, PTOKEN_PRIVILEGES previous,
                                          PDWORD returned)
{
    (void)token; (void)disable; (void)length; (void)previous; (void)returned;
    if (set->PrivilegeCount != 1 || set->Privileges[0].Luid.LowPart != 8 ||
        set->Privileges[0].Attributes != SE_PRIVILEGE_ENABLED)
        return FALSE;
    SetLastError(privilege_missing ? ERROR_NOT_ALL_ASSIGNED : ERROR_SUCCESS);
    return TRUE;
}

static int fresh_registry_path, long_group_list;
static DWORD witness_data, witness_sd[32], witness_sd_size, uuid_serial;
static int witness_fixture, witness_exists, witness_blocked;
static int uuid_missing;
static LONG uuid_status;
static WORD witness_second;
static int witness_has_value, witness_write_fails, witness_malformed;
static DWORD witness_view;
static REGSAM witness_access;
static int witness_persistent_copy, witness_protected;
static int witness_establish = -1;
static const char *witness_path = "HARDWARE\\RDCWinHidCalibrationWitness";
static const char *witness_leaf = "RDCWinHidCalibrationWitness";
static unsigned witness_creates, witness_writes;

static LONG WINAPI fake_open_key(HKEY key, LPCSTR name, DWORD reserved,
                                 REGSAM access, PHKEY out)
{
    (void)key; (void)name; (void)reserved; (void)access;
    *out = (HKEY)1;
    if (witness_fixture) {
        if (key != HKEY_LOCAL_MACHINE || reserved)
            return ERROR_ACCESS_DENIED;
        if (!lstrcmpA(name, "HARDWARE"))
            return access == (KEY_CREATE_SUB_KEY | witness_view) ?
                   ERROR_SUCCESS : ERROR_ACCESS_DENIED;
        if (!lstrcmpA(name, witness_path) ||
            !lstrcmpA(name, "Software\\RDC\\WinHid\\CalibrationWitness")) {
            if ((access & ~KEY_SET_VALUE) != (KEY_QUERY_VALUE | READ_CONTROL | witness_view) ||
                (witness_establish >= 0 && !!(access & KEY_SET_VALUE) != witness_establish))
                return ERROR_ACCESS_DENIED;
            witness_access = access;
            *out = (HKEY)5;
            if (!lstrcmpA(name, "Software\\RDC\\WinHid\\CalibrationWitness"))
                return witness_persistent_copy ? ERROR_SUCCESS : ERROR_PATH_NOT_FOUND;
            return witness_exists ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
        }
        return ERROR_FILE_NOT_FOUND;
    }
    if (fresh_registry_path && !lstrcmpiA(name, "Software\\RDC\\WinHid"))
        return ERROR_FILE_NOT_FOUND;
    if (fresh_registry_path && !lstrcmpiA(name, "Software\\RDC"))
        return ERROR_PATH_NOT_FOUND;
    return query_fails ? ERROR_ACCESS_DENIED : ERROR_SUCCESS;
}

static int id_list_case;

static LONG WINAPI fake_query(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type,
                              LPBYTE out, LPDWORD size)
{
    static const WCHAR delete_pair[] = L"\\??\\C:\\TARGET.SYS\0";
    static const WCHAR groups[] =
        L"System Reserved\0Boot Bus Extender\0System Bus Extender\0SCSI miniport\0"
        L"Port\0Primary disk\0SCSI class\0SCSI CDROM class\0File system\0"
        L"Filter\0Boot file system\0Base\0Pointer Port\0Keyboard Port\0";
    static const WCHAR reversed[] = L"Pointer Port\0Base\0";
    static const WCHAR missing[] = L"Base\0Keyboard Port\0";
    static const WCHAR duplicate[] = L"Base\0Base\0Pointer Port\0";
    static const WCHAR empty[] = L"Base\0\0Pointer Port\0";
    static const WCHAR unterminated[] = L"Base\0Pointer Port";
    static const WCHAR before[] = L"SCSI miniport\0Base\0Pointer Port\0Keyboard Port\0Pointer Class\0"
        L"Keyboard Class\0";
    static const WCHAR after_keyboard[] = L"Base\0Keyboard Class\0Pointer Port\0Pointer Class\0";
    static const WCHAR after_pointer[] = L"Base\0Pointer Class\0Pointer Port\0Keyboard Class\0";
    static const WCHAR repeated[] =
        L"Base\0Video\0Pointer Port\0Keyboard Class\0Video\0Pointer Class\0";
    static const struct {
        const WCHAR *list;
        DWORD size;
    } cases[] = {
        { groups, sizeof(groups) }, { reversed, sizeof(reversed) },
        { missing, sizeof(missing) }, { duplicate, sizeof(duplicate) },
        { empty, sizeof(empty) }, { unterminated, sizeof(unterminated) },
        { groups, sizeof(groups) }, { groups, 8194 },
        { before, sizeof(before) }, { after_keyboard, sizeof(after_keyboard) },
        { after_pointer, sizeof(after_pointer) }, { repeated, sizeof(repeated) }
    };
    (void)key; (void)reserved;
    if (id_list_case && name[0] == L'H') {
        /* A controller driver's list: 90 IDs, then the case's own end. */
        static const WCHAR *const ends[] = {
            L"USB\\VID_0430&PID_056A\0", L"USB\\VID_0430&PID_056B\0", L"USB\\VID_0430"
        };
        static const DWORD units[] = { 23, 23, 12 };
        static WCHAR list[2200];
        DWORD capacity = *size, i, k, n = 0;
        if (id_list_case == 4)
            return ERROR_FILE_NOT_FOUND;
        for (i = 0; i < 90; ++i, ++n)
            for (k = 0; k < 21; ++k)
                list[n++] = L"PCI\\VEN_8086&DEV_0000"[k];
        for (i = 0; i < units[id_list_case - 1]; ++i)
            list[n++] = ends[id_list_case - 1][i];
        *type = REG_MULTI_SZ;
        *size = n * sizeof(WCHAR);
        if (!out)
            return ERROR_SUCCESS;
        if (capacity < *size)
            return ERROR_MORE_DATA;
        for (i = 0; i < n; ++i)
            ((WCHAR *)out)[i] = list[i];
        return ERROR_SUCCESS;
    }
    if (long_group_list && name[0] == L'L') {
        unsigned i;
        DWORD capacity = *size;
        unsigned which = (unsigned)long_group_list - 1;
        *size = cases[which].size;
        *type = which == 6 ? REG_SZ : REG_MULTI_SZ;
        if (!out || capacity < *size)
            return ERROR_MORE_DATA;
        for (i = 0; i < *size; ++i)
            out[i] = ((const BYTE *)cases[which].list)[i];
        return ERROR_SUCCESS;
    }
    if (model) {
        unsigned i;
        if (queue_old || lstrcmpW(name, L"PendingFileRenameOperations") || !queue_units)
            return ERROR_FILE_NOT_FOUND;
        *type = REG_MULTI_SZ;
        if (out && *size < (queue_units + 1) * sizeof(WCHAR))
            return ERROR_MORE_DATA;
        *size = (queue_units + 1) * sizeof(WCHAR);
        if (out)
            for (i = 0; i <= queue_units; ++i)
                ((WCHAR *)out)[i] = i < queue_units ? model_queue[i] : 0;
        return ERROR_SUCCESS;
    }
    if (!queued)
        return ERROR_FILE_NOT_FOUND;
    *type = REG_MULTI_SZ;
    *size = sizeof(delete_pair);
    if (out) {
        unsigned i;
        for (i = 0; i < sizeof(delete_pair); ++i)
            out[i] = ((const BYTE *)delete_pair)[i];
    }
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_close_key(HKEY k)
{
    (void)k;
    return ERROR_SUCCESS;
}

BOOL WINAPI fake_truncate(HANDLE h)
{
    struct model_handle *m = model_handle(h);
    if (m && !m->dir) {
        struct model_file *f = &media[m->file];
        if (interrupted)
            return FALSE;
        f->size = m->pos;
        if (f->used > m->pos)
            f->used = m->pos;
        effect();
    }
    return TRUE;
}

static LONG WINAPI fake_flush_key(HKEY key)
{
    (void)key;
    if (model) {
        unsigned i;
        if (interrupted)
            return ERROR_WRITE_FAULT;
        for (i = 0; i < queue_units; ++i)
            durable_queue[i] = model_queue[i];
        durable_units = queue_units;
        effect();
    }
    return ERROR_SUCCESS;
}

#define FindFirstFileA fake_find
#define FindClose fake_close
#define BackupRead fake_backup_read
#define BackupSeek fake_backup_seek
#define SetFilePointer fake_pointer
#define GetFileAttributesA fixture_attrs
#define GetVolumeInformationA fake_volume
#define CreateFileA fake_create
#define CloseHandle fake_close
#define GetFileInformationByHandle fake_info
#define WriteFile fake_transfer
#define ReadFile fake_read
#define FlushFileBuffers fake_flush
#define SetFileTime fake_times
#define SetFileAttributesA fake_set_attrs
#define GetTempFileNameA fake_temp
#define CreateDirectoryA fake_mkdir
#define DeleteFileA fake_delete
#define MoveFileA fake_move
#define OpenProcessToken fake_open_token
#define LookupPrivilegeValueA fake_lookup_privilege
#define AdjustTokenPrivileges fake_adjust_privileges
#define RegFlushKey fake_flush_key
static int witness_descriptor_expected(PSECURITY_DESCRIPTOR descriptor)
{
    static const BYTE administrators[] = { 1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 32, 2, 0, 0 };
    static const BYTE system[] = { 1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0 };
    static const BYTE interactive[] = { 1, 1, 0, 0, 0, 0, 0, 5, 4, 0, 0, 0 };
    const BYTE *trustees[] = { system, administrators, interactive };
    const DWORD masks[] = { KEY_ALL_ACCESS, KEY_ALL_ACCESS, KEY_READ };
    SECURITY_DESCRIPTOR_CONTROL control;
    DWORD revision;
    BOOL present, defaulted;
    PSID owner;
    PACL acl;
    ACCESS_ALLOWED_ACE *ace;
    unsigned i;

    if (!GetSecurityDescriptorControl(descriptor, &control, &revision) ||
        !!(control & SE_DACL_PROTECTED) != witness_protected ||
        !GetSecurityDescriptorOwner(descriptor, &owner, &defaulted) ||
        !owner || !EqualSid(owner, (PSID)administrators) ||
        !GetSecurityDescriptorDacl(descriptor, &present, &acl, &defaulted) ||
        !present || !acl || acl->AceCount != 3)
        return 0;
    for (i = 0; i < 3; ++i)
        if (!GetAce(acl, i, (LPVOID *)&ace) ||
            ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE || ace->Header.AceFlags ||
            ace->Mask != masks[i] ||
            !EqualSid(&ace->SidStart, (PSID)trustees[i]))
            return 0;
    return 1;
}

static LONG WINAPI fake_witness_create(HKEY parent, LPCSTR leaf, DWORD reserved,
    LPSTR cls, DWORD options, REGSAM access, LPSECURITY_ATTRIBUTES sa,
    PHKEY out, LPDWORD disposition)
{
    ++witness_creates;
    if (parent != (HKEY)1 || reserved || cls ||
        lstrcmpA(leaf, witness_leaf) ||
        options != REG_OPTION_VOLATILE || witness_blocked ||
        access != (KEY_QUERY_VALUE | READ_CONTROL | KEY_SET_VALUE | witness_view) ||
        !witness_descriptor_expected(sa->lpSecurityDescriptor))
        return ERROR_ACCESS_DENIED;
    witness_sd_size = sizeof(witness_sd);
    if (!MakeSelfRelativeSD(sa->lpSecurityDescriptor, witness_sd, &witness_sd_size))
        return ERROR_INVALID_DATA;
    *out = (HKEY)5;
    witness_access = access;
    if (disposition)
        *disposition = REG_CREATED_NEW_KEY;
    witness_exists = 1;
    witness_has_value = 0;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_witness_security(HKEY key, SECURITY_INFORMATION what,
                                         PSECURITY_DESCRIPTOR sd, LPDWORD size)
{
    unsigned i;
    if (key != (HKEY)5 || !(witness_access & READ_CONTROL) || what != (OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION) ||
        *size < witness_sd_size)
        return ERROR_ACCESS_DENIED;
    for (i = 0; i < witness_sd_size; ++i)
        ((BYTE *)sd)[i] = ((BYTE *)witness_sd)[i];
    *size = witness_sd_size;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_witness_read(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type,
                                     LPBYTE value, LPDWORD size)
{
    (void)reserved;
    if (key != (HKEY)5 || !(witness_access & KEY_QUERY_VALUE) ||
        lstrcmpA(name, "BootNonce") || *size < sizeof(witness_data))
        return ERROR_ACCESS_DENIED;
    if (!witness_has_value)
        return ERROR_FILE_NOT_FOUND;
    *type = witness_malformed ? REG_BINARY : REG_DWORD;
    *size = sizeof(witness_data);
    *(DWORD *)value = witness_data;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_witness_write(HKEY key, LPCSTR name, DWORD reserved, DWORD type,
                                      const BYTE *value, DWORD size)
{
    ++witness_writes;
    if (key != (HKEY)5 || !(witness_access & KEY_SET_VALUE) ||
        lstrcmpA(name, "BootNonce") || reserved ||
        type != REG_DWORD || size != sizeof(witness_data) || witness_write_fails)
        return ERROR_ACCESS_DENIED;
    witness_has_value = 1;
    witness_data = *(const DWORD *)value;
    return ERROR_SUCCESS;
}

#define RegCreateKeyExA fake_witness_create
#define RegGetKeySecurity fake_witness_security
#define RegQueryValueExA fake_witness_read
#define RegSetValueExA fake_witness_write
#define RegOpenKeyExA fake_open_key
#define RegQueryValueExW fake_query
#define RegCloseKey fake_close_key
#define SetEndOfFile fake_truncate
static void clear_bytes(void *out, DWORD n);

static void WINAPI fake_system_time(LPSYSTEMTIME now)
{
    clear_bytes(now, sizeof(*now));
    now->wSecond = witness_second;
}

static DWORD WINAPI fake_tick_count(void) { return 1000; }
static DWORD WINAPI fake_process_id(void) { return 20; }

#define GetSystemTime fake_system_time
#define GetTickCount fake_tick_count
#define GetCurrentProcessId fake_process_id
/* The progress retry is the NT 3.x Setup build's. */
#if !defined(FAMILY) && !defined(SETUP_INF_ENGINE)
#define FAMILY SETUP_NT34
#endif
#ifndef TEST_FILE_SOURCE
#define TEST_FILE_SOURCE "../portfile.c"
#endif
#include TEST_FILE_SOURCE
#undef OpenProcessToken
#undef LookupPrivilegeValueA
#undef AdjustTokenPrivileges
#undef GetSystemTime
#undef GetTickCount
#undef GetCurrentProcessId
#undef RegCreateKeyExA
#undef RegQueryValueExA
#undef RegSetValueExA
#define missing registry_missing
#ifndef TEST_REG_SOURCE
#define TEST_REG_SOURCE "../portreg.c"
#endif
#include TEST_REG_SOURCE
#undef missing
#include "../setupreal.c"

void real_zero(void *p, unsigned n) { clear_bytes(p, n); }
enum setup_status real_lock(void *p) { (void)p; return PORT_FAILURE; }
void real_unlock(void *p) { (void)p; }
/* porthost.c is not part of this program. */
void real_fill_host(struct real_system *s) { (void)s; }
int real_setup_access(const struct real_system *r, struct setup_system *s)
{ (void)r; (void)s; return 0; }
void real_fill_services(struct real_system *r, struct setup_services_port *p)
{ (void)r; (void)p; }
void real_fill_shell(struct real_system *r, struct setup_shell_port *p)
{ (void)r; (void)p; }
void real_fill_trigger(struct real_system *r, struct setup_apply_port *p)
{ (void)r; (void)p; }
void real_fill_restart(struct real_system *r, struct setup_restart_port *p)
{ (void)r; (void)p; }
void real_fill_agent(struct real_system *r, struct setup_ports *p)
{ (void)r; (void)p; }
void real_fill_apply_core(struct real_system *r, struct setup_apply_port *a,
                          const struct setup_ports *p)
{ (void)r; (void)a; (void)p; }

static LONG WINAPI fake_delete_key(HANDLE key)
{
    (void)key;
    return -1;
}

static LONG WINAPI fake_uuid(GUID *uuid)
{
    if (uuid_status != ERROR_SUCCESS)
        return uuid_status;
    clear_bytes(uuid, sizeof(*uuid));
    uuid->Data1 = ++uuid_serial;
    return ERROR_SUCCESS;
}

static int setter_missing;

/* FileRenameInformation renames within the root handle's directory and
 * never replaces an occupant unless asked. A disposition marks the file
 * for deletion at its last close. */
static LONG WINAPI fake_set_file_info(HANDLE h, struct file_io_status *io,
                                     const void *data, ULONG size, ULONG cls)
{
    struct model_handle *m = model_handle(h);
    struct model_file *f;
    (void)io;
    if (!m || m->dir)
        return -1;
    f = &media[m->file];
    if (!(m->access & DELETE))
        return (LONG)0xC0000022L;
    check_held(f->name);
    if (cls == 10) {
        const struct file_rename *rename = data;
        struct model_handle *root = model_handle(rename->root);
        char dest[MAX_PATH], leaf[MAX_PATH], dir[MAX_PATH];
        struct model_file *g;
        if (!root || !root->dir || size != offsetof(struct file_rename, name) + rename->length ||
            rename->length != (ULONG)lstrlenW(rename->name) * sizeof(WCHAR) ||
            WideCharToMultiByte(CP_ACP, 0, rename->name, -1, leaf, sizeof(leaf), NULL, NULL) <= 1)
            return -1;
        parent(dir, f->name);
        if (lstrcmpiA(dir, root->path))
            return -1;
        lstrcpyA(dest, root->path);
        lstrcatA(dest, "\\");
        lstrcatA(dest, leaf);
        if (occupy_at_rename) {
            static const BYTE foreign = 0x5A;
            occupy_at_rename = 0;
            g = model_find(dest, 1);
            if (!g || !model_store((unsigned)(g - media), 0, &foreign, 1))
                return -1;
        }
        g = model_find(dest, 0);
        if (g) {
            if (!rename->replace || g->pending || model_opened((unsigned)(g - media)))
                return (LONG)0xC0000035L;
            /* A loaded image can refuse to be replaced. */
            if (refuse_replace && !lstrcmpiA(g->name, live_path))
                return (LONG)0xC0000022L;
            g->name[0] = 0;
            /* FAT: the old name goes and the new one comes in two steps. */
            if (driver_route && !use_ntfs)
                effect();
        }
        if (interrupted)
            return -1;
        lstrcpyA(f->name, dest);
        publication = ++clock_step;
        effect();
        return 0;
    }
    if (cls != 13 || size != 1 || !*(const BOOLEAN *)data || interrupted)
        return -1;
    /* STATUS_CANNOT_DELETE: a read-only file, or a refusal on the target. */
    if ((f->attrs & FILE_ATTRIBUTE_READONLY) || (deny_unlink && !lstrcmpiA(f->name, live_path)))
        return (LONG)0xC0000121L;
    f->pending = 1;
    effect();
    return 0;
}

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    (void)module;
    (void)min_os;
    if (witness_fixture && !lstrcmpA(module, "rpcrt4.dll") &&
        !lstrcmpA(name, "UuidCreate") && min_os == OS_NT31)
        return uuid_missing ? NULL : (void *)fake_uuid;
    if (!lstrcmpA(name, "NtSetInformationFile"))
        return setter_missing ? NULL : (void *)fake_set_file_info;
    if (!lstrcmpA(name, "MoveFileExA"))
        return (void *)fake_move_ex;
    if (!lstrcmpA(name, "RegEnumValueW"))
        return (void *)fake_queue_enum;
    if (!lstrcmpA(name, "RegDeleteValueW"))
        return (void *)fake_queue_delete;
    if (fresh_registry_path && !lstrcmpA(name, "NtDeleteKey"))
        return (void *)fake_delete_key;
    if (!lstrcmpA(name, "GetFileSecurityA"))
        return (void *)fake_get_security;
    if (!lstrcmpA(module, "advapi32.dll") && min_os == OS_NT31 &&
        !lstrcmpA(name, "GetKernelObjectSecurity"))
        return (void *)fake_kernel_get;
    if (!lstrcmpA(module, "advapi32.dll") && min_os == OS_NT31 &&
        !lstrcmpA(name, "SetKernelObjectSecurity"))
        return (void *)fake_kernel_set;
    return NULL;
}

static int test_file_logic(void)
{
    static const WCHAR modern[] =
        L"\\??\\C:\\OTHER\0\0\\??\\C:\\WIN\\STAGED.QUE\0!\\??\\C:\\WIN\\SETUP.EXE\0";
    static const WCHAR legacy[] = L"\\DosDevices\\C:\\WIN\\SETUP.EXE\0";
    static const WCHAR plain[] =
        L"\\??\\C:\\WIN\\STAGED.QUE\0\\SystemRoot\\SETUP.EXE\0";
    static const WCHAR foreign[] =
        L"\\??\\C:\\WIN\\OTHER.QUE\0!\\??\\C:\\WIN\\SETUP.EXE\0";
    static const WCHAR duplicate[] =
        L"\\??\\C:\\WIN\\SETUP.EXE\0\0\\SystemRoot\\SETUP.EXE\0";
    static const WCHAR short_pair[] = L"\\??\\C:\\WIN\\SETUP.EXE";
    const char *root = "C:\\WIN", *target = "C:\\WIN\\SETUP.EXE";
    const char *stage = "C:\\WIN\\STAGED.QUE";
    struct file_image image;
    struct setup_object object;
    struct setup_snapshot a, b;
    unsigned char payload[] = { 1, 2, 3 };
    char name[13], path[SETUP_ROOT];
    int op;

    if (!relative_name("System32\\Drivers\\RDCHIDI.SYS", 96) ||
        relative_name("System32\\..\\SETUP.EXE", 96) ||
        relative_name("System32\\NUL.SYS", 96) ||
        relative_name("System32\\lpt1", 96) ||
        relative_name("SETUP.EXE:stream", 96) ||
        relative_name("\\SETUP.EXE", 96) ||
        relative_name("a\\", 96) || relative_name("a", 1) ||
        !join(path, "C:\\", "SETUP.EXE") || lstrcmpA(path, "C:\\SETUP.EXE"))
        return 1;
    if (!scan_queue(modern, sizeof(modern) / sizeof(WCHAR), target, stage, root, &op) || op != 2)
        return 2;
    if (!scan_queue(legacy, sizeof(legacy) / sizeof(WCHAR), target, stage, root, &op) || op != 1)
        return 3;
    if (!scan_queue(plain, sizeof(plain) / sizeof(WCHAR), target, stage, root, &op) || op != 3)
        return 4;
    if (!scan_queue(foreign, sizeof(foreign) / sizeof(WCHAR), target, stage, root, &op) || op != -1)
        return 5;
    if (!scan_queue(duplicate, sizeof(duplicate) / sizeof(WCHAR), target, stage, root, &op) || op != -1)
        return 6;
    if (scan_queue(short_pair, sizeof(short_pair) / sizeof(WCHAR), target, stage, root, &op))
        return 7;

    clear_bytes(&image, sizeof(image));
    clear_bytes(&object, sizeof(object));
    object.kind = OBJ_FILE;
    lstrcpyA(object.name, "RDCHID\\SETUP.EXE");
    image.meta.version = 1;
    image.meta.size = sizeof(payload);
    image.data = payload;
    token(&object, &image, &a);
    object.kind = OBJ_DEFERRED;
    lstrcpyA(object.name, "rdchid\\setup.exe");
    token(&object, &image, &b);
    if (!valid_token(&object, &a) || !matching(&a, &b))
        return 8;
    /* FAT returns coarser times after a restart; other attributes count. */
    image.meta.created.dwLowDateTime = image.meta.written.dwLowDateTime = 1;
    token(&object, &image, &b);
    if (!matching(&a, &b))
        return 9;
    image.meta.created.dwLowDateTime = image.meta.written.dwLowDateTime = 0;
    image.meta.attributes = FILE_ATTRIBUTE_READONLY;
    token(&object, &image, &b);
    if (matching(&a, &b))
        return 9;
    image.meta.attributes = 0;
    payload[1] = 42;
    token(&object, &image, &b);
    if (matching(&a, &b))
        return 10;
    encode_word(b.bytes, 0xa1b2c3d4UL);
    short_name(name, decode_word(b.bytes), ".BAK");
    if (b.bytes[0] != 0xd4 || lstrcmpA(name, "A1B2C3D4.BAK"))
        return 11;
    return 0;
}

/* The private record descriptors: SYSTEM and Administrators with full
 * access, and for the RDCHID parent Builtin Users with read and execute.
 * The first step leaves a NULL DACL. */
static void record_acls(int null_dacl)
{
    /* A self-relative NTFS descriptor with an Administrators owner and
     * a NULL DACL leaves the record accessible to every principal. */
    acl_size = 36;
    acl_record[0] = 1;
    acl_record[2] = 4;
    acl_record[3] = 0x80;
    acl_record[4] = 20;
    acl_record[20] = 1;
    acl_record[21] = 2;
    acl_record[27] = 5;
    acl_record[28] = 32;
    acl_record[32] = 32;
    acl_record[33] = 2;
    acl_record[16] = 0;
    if (null_dacl)
        return;
    /* Replace the NULL DACL with exact full-access ACEs for SYSTEM
     * and Administrators. The same file and directory are now acceptable. */
    acl_size = 88;
    acl_record[16] = 36;
    acl_record[36] = 2;
    acl_record[38] = 52;
    acl_record[40] = 2;
    acl_record[46] = 20;
    acl_record[48] = 0xff;
    acl_record[50] = 0x1f;
    acl_record[49] = 0x01;
    acl_record[52] = 1;
    acl_record[53] = 1;
    acl_record[59] = 5;
    acl_record[60] = 18;
    acl_record[66] = 24;
    acl_record[68] = 0xff;
    acl_record[69] = 0x01;
    acl_record[70] = 0x1f;
    acl_record[72] = 1;
    acl_record[73] = 2;
    acl_record[79] = 5;
    acl_record[80] = 32;
    acl_record[84] = 32;
    acl_record[85] = 2;
    {
        unsigned i;
        for (i = 0; i < acl_size; ++i)
            parent_acl[i] = acl_record[i];
        parent_acl[38] = 76;
        parent_acl[40] = 3;
        parent_acl[90] = 24;
        parent_acl[92] = 0xa9;
        parent_acl[93] = 0;
        parent_acl[94] = 0x12;
        parent_acl[96] = 1;
        parent_acl[97] = 2;
        parent_acl[103] = 5;
        parent_acl[104] = 32;
        parent_acl[108] = 33;
        parent_acl[109] = 2;
    }
}

static unsigned file_regressions(void)
{
    struct real_system r;
    struct setup_object object;
    struct setup_snapshot a, b;
    struct file_image im;
    struct setup_header header;
    unsigned result = 0;
    unsigned char byte = 1;
    char path[SETUP_ROOT];

    clear_bytes(&r, sizeof(r));
    clear_bytes(&im, sizeof(im));
    clear_bytes(&object, sizeof(object));
    lstrcpyA(r.system_root, "C:\\WIN");
    lstrcpyA(r.record_dir, "C:\\WIN\\RDCHID\\Record");
    r.os = OS_NT31;
    r.os_major = 3;
    object.kind = OBJ_DEFERRED;
    lstrcpyA(object.name, "TARGET.SYS");
    im.meta.version = 1;
    im.meta.size = 1;
    im.data = &byte;
    token(&object, &im, &a);
    im.meta.accessed.dwLowDateTime = 23;
    token(&object, &im, &b);
    if (!matching(&a, &b))
        result |= 1;

    use_ntfs = 1;
    record_acls(1);
    if (record_path(&r, "PLAN.BIN", path))
        result |= 2;
    record_acls(0);
    if (!record_path(&r, "PLAN.BIN", path))
        result |= 2;
    /* A Users ACE granting DELETE allows the entire record to be moved. */
    parent_acl[94] |= 0x01;
    mkdirs = 0;
    if (record_path(&r, "PLAN.BIN", path) ||
        prepare_record(&r, path, &use_ntfs) || mkdirs)
        result |= 0x400000;
    parent_acl[94] &= ~0x01;
    parent_acl[27] = 1;
    if (record_path(&r, "PLAN.BIN", path))
        result |= 0x400000;
    parent_acl[27] = 5;
    parent_reparse = 1;
    if (record_path(&r, "PLAN.BIN", path))
        result |= 0x400000;
    parent_reparse = 0;
    r.os_major = 5;
    parent_acl[3] |= 0x10;
    acl_record[3] |= 0x10;
    parent_acl[3] &= ~0x10;
    if (record_path(&r, "PLAN.BIN", path))
        result |= 0x400000;
    parent_acl[3] |= 0x10;
    parent_missing = record_missing = 1;
    mkdirs = parent_create_acl = 0;
    if (!prepare_record(&r, path, &use_ntfs) || !parent_create_acl || mkdirs != 2)
        result |= 0x800000;
    system_missing = 1;
    mkdirs = 0;
    if (prepare_record(&r, path, &use_ntfs) || mkdirs)
        result |= 0x1000000;
    system_missing = 0;
    r.os_major = 3;
    parent_acl[3] &= ~0x10;
    acl_record[3] &= ~0x10;
    acl_record[27] = 1;
    if (record_path(&r, "PLAN.BIN", path))
        result |= 2;
    acl_record[27] = 5;
    reparse = 1;
    if (record_path(&r, "PLAN.BIN", path))
        result |= 2;
    reparse = 0;
    use_ntfs = 0;
    moved = changes = 0;
    clear_bytes(&header, sizeof(header));
    if (store_write(&r, STORE_HEADER0, &header, sizeof(header)) != PORT_OK ||
        moved || changes || creation_mode == CREATE_ALWAYS)
        result |= 128;
    links = 2;
    if (store_write(&r, STORE_HEADER1, &header, sizeof(header)) != PORT_FAILURE)
        result |= 128;
    links = 1;
#ifdef SETUP_SAVE_RETRY
    /* A second opener refuses the replacement for a moment, or for good:
     * then the slot keeps what it held. */
    move_refusals = 3;
    if (store_write(&r, STORE_PROGRESS0, &header, sizeof(header)) != PORT_OK ||
        move_refusals || r.record_error != ERROR_SHARING_VIOLATION)
        result |= 128;
    move_refusals = 1000;
    if (store_write(&r, STORE_PROGRESS1, &header, sizeof(header)) != PORT_FAILURE ||
        move_refusals != 1000 - RECORD_TRIES || r.record_tries != RECORD_TRIES)
        result |= 128;
    move_refusals = 0;
#endif
    moved = changes = 0;

    lstrcpyA(r.system_root, "C:\\");
    if (flush_path("C:\\TARGET.SYS") != PORT_OK || target_access & GENERIC_WRITE)
        result |= 4;

    r.os = OS_NT40;
    r.os_major = 4;
    clear_bytes(&a, sizeof(a));
    a.presence = STATE_PRESENT;
    a.type = SETUP_DELETE;
    query_fails = 1;
    if (write_deferred(&r, &object, &a) != PORT_FAILURE)
        result |= 8;
    query_fails = 0;
    queued = 1;
    if (read_deferred(&r, &object, &b) == PORT_OK)
        result |= 16;
    queued = 0;
    target_access = changes = 0;
    if (write_deferred(&r, &object, &a) != PORT_PENDING || !target_access || changes)
        result |= 32;

    use_ntfs = 1;
    im.meta.security = 1;
    im.security = &byte;
    flushed = secured = attributed = 0;
    if (!stage_image(&r, "C:\\STAGED.QUE", &im) || !secured || !attributed ||
        flushed <= secured || flushed <= attributed || !created_with_acl)
        result |= 64;

    use_ntfs = 0;
    clear_bytes(&im, sizeof(im));
    im.meta.version = 1;
    im.meta.attributes = FILE_ATTRIBUTE_NORMAL;
    token(&object, &im, &a);
    observed = flushed = 0;
    if (durable_stage(&r, &object, "C:\\STAGED.QUE", &a, &im) != PORT_OK ||
        !flushed || observed <= flushed)
        result |= 256;

    return result;
}

static unsigned exact_file_holds(void)
{
    struct real_system r;
    struct setup_step step;
    struct setup_affected set;
    struct setup_ports ports;
    struct setup_apply_port apply;
    unsigned result = 0;
    clear_bytes(&r, sizeof(r));
    clear_bytes(&step, sizeof(step));
    lstrcpyA(r.system_root, "C:\\WIN");
    r.family = SETUP_NT34;
    r.os = OS_NT40;
    r.os_major = 4;
    r.fs = FS_FAT;
    if (real_ports(&r, &ports, &apply) || !r.fact_effects)
        return 0x1C00;
    if (!(r.fact_exact_routes & (1U << OBJ_FILE)))
        result |= 0x200000;
    step.object.kind = OBJ_FILE;
    step.expected.presence = step.inverse.presence = step.intended.presence = STATE_PRESENT;
    route_fixture = 1;
    lstrcpyA(step.object.name, "RDCHID\\README.TXT");
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_PENDING ||
        r.fact_effects(ports.context, &step, 1, &set) != PORT_PENDING)
        result |= 0x400;
    lstrcpyA(step.object.name, "RDCHID\\SETTINGS.TXT");
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_PENDING ||
        r.fact_effects(ports.context, &step, 1, &set) != PORT_PENDING)
        result |= 0x800;
    lstrcpyA(step.object.name, "RDCHID\\SETUP.EXE");
    step.expected.presence = step.inverse.presence = STATE_ABSENT;
    if (r.fact_effects(ports.context, &step, 1, &set) != PORT_PENDING)
        result |= 0x1000;
    route_fixture = 0;
    step.object.kind = OBJ_VALUE;
    lstrcpyA(step.object.name, "sErViCeS\\Fixture");
    lstrcpyA(step.object.value, "Group");
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_CONFLICT)
        result |= 0x2000000;
    lstrcpyA(step.object.name, "HKLM\\System\\ControlSet001\\sErViCeS\\Fixture");
    if (r.fact_effects(ports.context, &step, 1, &set) != PORT_CONFLICT)
        result |= 0x2000000;
    lstrcpyA(step.object.name, "sErViCeS\\Fixture\\Parameters");
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_OK)
        result |= 0x2000000;
    fresh_registry_path = 1;
    lstrcpyA(step.object.name, "Software\\RDC\\WinHid");
    lstrcpyA(step.object.value, "InstallationIdentity");
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_OK || set.count != 2 ||
        lstrcmpA(set.related[0].object.name, "Software\\RDC") ||
        lstrcmpA(set.related[1].object.name, step.object.name))
        result |= 0x4000000;
    query_fails = 1;
    if (r.fact_effects(ports.context, &step, 0, &set) != PORT_FAILURE)
        result |= 0x4000000;
    query_fails = fresh_registry_path = 0;
    return result;
}

static unsigned package_and_stage_routes(void)
{
    struct real_system r;
    struct setup_files_port files;
    struct setup_object o;
    struct setup_snapshot a, b;
    struct file_image im;
    struct fact_hash sha;
    unsigned char digest[32];
    char stage[SETUP_ROOT];
    const char *target = "C:\\WIN\\RDCHID\\README.TXT";
    unsigned result = 0;
    int reused;

    clear_bytes(&r, sizeof(r));
    clear_bytes(&o, sizeof(o));
    clear_bytes(&im, sizeof(im));
    lstrcpyA(r.system_root, "C:\\WIN");
    lstrcpyA(r.record_dir, "C:\\WIN\\RDCHID\\Record");
    lstrcpyA(r.package_dir, "D:\\PKG\\NT");
    r.os = OS_NT40;
    r.os_major = 4;
    lstrcpyA(o.name, "RDCHID\\README.TXT");
    o.kind = OBJ_FILE;
    real_fill_files(&r, &files);
    hash_begin(&sha);
    hash_add(&sha, &package_byte, 1);
    hash_end(&sha, digest);
    route_fixture = 1;
    source_ntfs = 1;
    source_reads_security = 0;
    if (r.source_snapshot(&r, &o, source_path, digest, &a) != PORT_OK)
        result |= 0x2000;
    acl_record[27] ^= 1;
    if (r.source_snapshot(&r, &o, source_path, digest, &b) != PORT_OK ||
        !matching(&a, &b) || source_reads_security)
        result |= 0x2000;
    acl_record[27] ^= 1;
    ++package_byte;
    if (r.source_snapshot(&r, &o, source_path, digest, &b) != PORT_CONFLICT)
        result |= 0x2000;
    --package_byte;

    links = 2;
    if (capture(&r, source_path, &im) == PORT_OK) {
        result |= 0x4000;
        release_image(&im);
    }
    links = 1;

    source_ntfs = 0;
    if (r.source_snapshot(&r, &o, source_path, digest, &b) != PORT_OK ||
        !matching(&a, &b))
        result |= 0x2000;
    ntfs_target = 1;
    if (r.source_snapshot(&r, &o, source_path, digest, &b) != PORT_OK ||
        matching(&a, &b))
        result |= 0x2000;
    ntfs_target = 0;
    source_ntfs = 1;
    /* The immediate route is exercised on the modeled volume. */
    o.kind = OBJ_DEFERRED;
    if (r.source_snapshot(&r, &o, source_path, digest, &a) != PORT_OK ||
        !staged_name(&o, target, ".QUE", stage)) {
        route_fixture = 0;
        return result | 0x2000;
    }
    watched_stage = stage;
    for (reused = 0; reused < 2; ++reused) {
        stage_exists = reused;
        stage_byte = package_byte;
        stage_created = volume_flush = stage_readback = publication = 0;
        if (files.write_deferred(&r, &o, &a) != PORT_OK || !volume_flush ||
            volume_flush >= stage_readback || stage_readback >= publication ||
            stage_created != (unsigned)!reused)
            result |= 0x20000U << reused;
    }
    /* An existing sibling with different bytes cannot be published. */
    ++stage_byte;
    volume_flush = stage_readback = publication = 0;
    if (files.write_deferred(&r, &o, &a) != PORT_FAILURE ||
        !volume_flush || volume_flush >= stage_readback || publication)
        result |= 0x100000U;
    watched_stage = NULL;
    route_fixture = 0;
    return result;
}

static int long_id_lists(void);

static unsigned group_list_fixture(void)
{
    const struct setup_object list = { OBJ_VALUE, "Control\\ServiceGroupOrder", "List" };
    struct real_system system;
    static const struct {
        int list;
        const char *group;
        int want;
    } early[] = {
        { 9, "Pointer Port", 1 }, { 9, "base", 1 }, { 9, "SCSI miniport", 1 },
        { 9, "Keyboard Port", 1 }, { 9, "Pointer Class", 0 },
        { 9, "Keyboard Class", 0 }, { 9, "Video", 0 }, { 10, "Pointer Port", 0 },
        { 11, "Pointer Port", 0 }, { 12, "Video", 0 }, { 1, "Base", 0 }
    };
    struct setup_snapshot snapshot;
    unsigned i, failures = 0;
    real_zero(&system, sizeof(system));
    for (i = 0; i < 8; ++i) {
        enum setup_status status;
        long_group_list = i + 1;
        status = real_registry_read(&system, &list, &snapshot);
        if (i < 3 ? status != PORT_OK || snapshot.presence != STATE_PRESENT ||
                    snapshot.type != SETUP_GROUP_ORDER || snapshot.length != 33 ||
                    snapshot.bytes[0] != (unsigned char)(i == 0) :
                    status != PORT_FAILURE)
            failures |= 0x100000U << i;
    }
    /* A host's group against the two input class groups of the same list. */
    for (i = 0; i < sizeof(early) / sizeof(early[0]); ++i) {
        int answer = -1;
        long_group_list = early[i].list;
        if (group_early(&system, early[i].group, &answer) != PORT_OK || answer != early[i].want)
            failures |= early[i].want ? 0x20000000U : 0x10000000U;
    }
    long_group_list = 0;
    if (!long_id_lists())
        failures |= 0x10000000U;
    return failures;
}

static int disposition_acl(void)
{
    struct real_system r;
    struct private_security public_acl, private_acl;
    ACCESS_ALLOWED_ACE *ace;
    DWORD requested = FILE_GENERIC_READ;
    BYTE relative[128];
    DWORD size = sizeof(relative);
    void *item;

    clear_bytes(&r, sizeof(r));
    r.os_major = 5;
    private_attributes(&public_acl, &r, 1, DISPOSITION_ACL);
    private_attributes(&private_acl, &r, 1, 0);
    if (!MakeSelfRelativeSD(&public_acl.descriptor, relative, &size) ||
        !private_descriptor(relative, size, 1, DISPOSITION_ACL) ||
        private_descriptor(relative, size, 1, 0) ||
        !GetAce(&public_acl.acl.acl, 2, &item))
        return 0;
    ace = item;
    /* The ordinary reader has Interactive and no administrator SID. */
    return EqualSid(&ace->SidStart, (PSID)&interactive_sid) &&
           (ace->Mask & requested) == requested &&
           !(ace->Mask & (FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE | WRITE_DAC | WRITE_OWNER)) &&
           private_acl.acl.acl.AceCount == 2 &&
           !GetAce(&private_acl.acl.acl, 2, &item);
}

static DWORD check_witness(const struct real_system *r, unsigned view, int establish)
{
    DWORD nonce;
    witness_establish = establish;
    nonce = real_calibration_witness(r, view, establish);
    witness_establish = -1;
    return nonce;
}

static int calibration_witness(void)
{
    struct real_system r;
    SECURITY_DESCRIPTOR_RELATIVE *sd = (SECURITY_DESCRIPTOR_RELATIVE *)witness_sd;
    DWORD first, next;
    BYTE *bytes = (BYTE *)witness_sd;

    clear_bytes(&r, sizeof(r));
    r.os_major = 4;
    witness_fixture = 1;
    if (check_witness(&r, 0, 0) || witness_exists)
        return 0;
    first = check_witness(&r, 0, 1);
    if (!first || check_witness(&r, 0, 0) != first ||
        check_witness(&r, 0, 1) != first)
        return 0;
    bytes[sd->Owner + 8] ^= 1;
    if (check_witness(&r, 0, 0) || check_witness(&r, 0, 1))
        return 0;
    bytes[sd->Owner + 8] ^= 1;
    bytes[sd->Dacl + sizeof(ACL) + 4] ^= 1;
    if (check_witness(&r, 0, 0) || check_witness(&r, 0, 1))
        return 0;
    bytes[sd->Dacl + sizeof(ACL) + 4] ^= 1;
    {
        ACL *acl = (ACL *)(bytes + sd->Dacl);
        ACCESS_ALLOWED_ACE *ace;
        if (!GetAce(acl, 2, (LPVOID *)&ace))
            return 0;
        ace->Mask = KEY_ALL_ACCESS;
        if (check_witness(&r, 0, 0) || check_witness(&r, 0, 1))
            return 0;
        ace->Mask = KEY_READ;
        ace->Header.AceFlags = INHERITED_ACE;
        if (check_witness(&r, 0, 0) || check_witness(&r, 0, 1))
            return 0;
    }
    witness_exists = 0;
    if (check_witness(&r, 0, 0))
        return 0;
    next = check_witness(&r, 0, 1);
    if (!next || next == first || check_witness(&r, 0, 0) != next)
        return 0;
    witness_exists = 0;
    witness_blocked = 1;
    if (check_witness(&r, 0, 1) || witness_exists)
        return 0;
    witness_blocked = 0;
    return 1;
}

static int witness_creation_cut(void)
{
    struct real_system r;
    DWORD recovered;

    clear_bytes(&r, sizeof(r));
    r.os_major = 4;
    witness_exists = 0;
    witness_write_fails = 1;
    if (check_witness(&r, 0, 1) || !witness_exists || witness_has_value)
        return 0;
    witness_write_fails = 0;
    if (check_witness(&r, 0, 0) || witness_has_value)
        return 0;
    recovered = check_witness(&r, 0, 1);
    if (!recovered || check_witness(&r, 0, 0) != recovered)
        return 0;
    witness_malformed = 1;
    return !check_witness(&r, 0, 1) && witness_data == recovered;
}

static int witness_boot_hive(void)
{
    struct real_system r;
    SECURITY_DESCRIPTOR_RELATIVE *sd = (SECURITY_DESCRIPTOR_RELATIVE *)witness_sd;
    DWORD nonce, next;
    int ok;

    clear_bytes(&r, sizeof(r));
    r.os_major = 5;
    witness_malformed = witness_exists = witness_persistent_copy = 0;
    witness_protected = 1;
    witness_view = 0x100;
    if (check_witness(&r, witness_view, 0))
        return 0;
    nonce = check_witness(&r, witness_view, 1);
    if (!nonce || check_witness(&r, witness_view, 0) != nonce)
        return 0;
    sd->Control &= ~SE_DACL_PROTECTED;
    ok = !check_witness(&r, witness_view, 0) &&
         !check_witness(&r, witness_view, 1);
    sd->Control |= SE_DACL_PROTECTED;
    witness_exists = 0;  /* The hardware hive is rebuilt at boot. */
    witness_persistent_copy = 1;  /* The obsolete key retains the qualified ACL and nonce. */
    if (!ok || check_witness(&r, witness_view, 0))
        return 0;
    next = check_witness(&r, witness_view, 1);
    return next && next != nonce;
}

static unsigned file_security_size(void)
{
    struct real_system r;
    struct setup_object o;
    struct setup_snapshot exact, readback;
    unsigned result = 0;

    clear_bytes(&r, sizeof(r));
    clear_bytes(&o, sizeof(o));
    r.os = OS_NT31;
    r.os_major = 3;
    lstrcpyA(r.system_root, "C:\\WIN");
    o.kind = OBJ_FILE;
    lstrcpyA(o.name, "RDCHID\\README.TXT");
    use_ntfs = 1;
    if (inspect(&r, &o, &exact) != PORT_OK || !valid_token(&o, &exact))
        result = 0x18000000U;
    security_probe_adjustment = -8;
    if (inspect(&r, &o, &readback) != PORT_OK || !matching(&exact, &readback))
        result |= 0x08000000U;
    security_probe_adjustment = 8;
    if (inspect(&r, &o, &readback) != PORT_OK || !matching(&exact, &readback))
        result |= 0x10000000U;
    security_zero_length = 1;
    if (!private_acl_ok(&r, record_parent, 1, 1))
        result |= 0x20000000U;
    if (inspect(&r, &o, &readback) != PORT_OK || !matching(&exact, &readback))
        result |= 0x20000000U;
    /* A valid descriptor with an aligned gap between the owner and the
     * DACL is the same security. */
    {
        unsigned char saved[sizeof(acl_record)];
        DWORD saved_size = acl_size, i;
        for (i = 0; i < sizeof(acl_record); ++i)
            saved[i] = acl_record[i];
        for (i = 0; i < 52; ++i)
            acl_record[40 + i] = saved[36 + i];
        for (i = 36; i < 40; ++i)
            acl_record[i] = 0;
        acl_record[16] = 40;
        acl_size = 92;
        if (inspect(&r, &o, &readback) != PORT_OK || !matching(&exact, &readback))
            result |= 0x20000000U;
        for (i = 0; i < sizeof(acl_record); ++i)
            acl_record[i] = saved[i];
        acl_size = saved_size;
    }
    /* Only the order is free: another owner, right or trustee is another image. */
    {
        const SECURITY_DESCRIPTOR_RELATIVE *sd = (const SECURITY_DESCRIPTOR_RELATIVE *)acl_record;
        DWORD at[3];
        unsigned i;
        at[0] = sd->Owner + 12;
        at[1] = sd->Dacl + sizeof(ACL) + 4;
        at[2] = sd->Dacl + sizeof(ACL) + 16;
        for (i = 0; i < 3; ++i) {
            acl_record[at[i]] ^= 1;
            if (inspect(&r, &o, &readback) != PORT_OK || matching(&exact, &readback))
                result |= 0x20000000U;
            acl_record[at[i]] ^= 1;
        }
    }
    security_probe_adjustment = 0;
    {
        DWORD saved_size = acl_size;
        acl_size = 19;
        if (inspect(&r, &o, &readback) != PORT_FAILURE)
            result |= 0x02000000U;
        acl_size = saved_size;
        acl_record[8] = 124;
        if (inspect(&r, &o, &readback) != PORT_FAILURE)
            result |= 0x02000000U;
        acl_record[8] = 20;
        if (inspect(&r, &o, &readback) != PORT_FAILURE)
            result |= 0x02000000U;
        acl_record[8] = 0;
    }
    security_zero_length = 0;
    use_ntfs = 0;
    return result;
}

static int setup_boot_witness(void)
{
    struct real_system r;
    unsigned long first, next;
    unsigned creates = witness_creates, writes = witness_writes;

    clear_bytes(&r, sizeof(r));
    r.os_major = 4;
    witness_path = "HARDWARE\\RDCWinHidSetupBoot";
    witness_leaf = "RDCWinHidSetupBoot";
    witness_view = witness_protected = witness_exists = 0;
    witness_establish = 0;
    if (real_setup_boot_witness(&r, 0) || !real_setup_boot_unmarked() ||
        witness_creates != creates || witness_writes != writes)
        return 0;
    witness_establish = 1;
    first = real_setup_boot_witness(&r, 1);
    if (!first || real_setup_boot_witness(&r, 1) != first ||
        witness_creates != ++creates || witness_writes != ++writes)
        return 0;
    witness_establish = 0;
    if (real_setup_boot_witness(&r, 0) != first || real_setup_boot_unmarked() ||
        witness_creates != creates || witness_writes != writes)
        return 0;
    witness_exists = 0;
    if (real_setup_boot_witness(&r, 0) || witness_creates != creates || witness_writes != writes)
        return 0;
    witness_establish = 1;
    next = real_setup_boot_witness(&r, 1);
    return next && next != first &&
           witness_creates == creates + 1 && witness_writes == writes + 1;
}

static int setup_boot_without_uuid(void)
{
    struct real_system r;
    unsigned long first, next;
    unsigned mode;

    clear_bytes(&r, sizeof(r));
    r.os_major = 3;
    uuid_status = RPC_S_UUID_NO_ADDRESS;
    for (mode = 0; mode < 2; ++mode) {
        uuid_missing = mode != 0;
        witness_exists = 0;
        witness_second = 1;
        witness_establish = 1;
        first = real_setup_boot_witness(&r, 1);
        witness_exists = 0;
        witness_second = 2;
        next = real_setup_boot_witness(&r, 1);
        witness_establish = 0;
        if (!first || !next || next == first || real_setup_boot_witness(&r, 0) != next)
            return 0;
    }
    return 1;
}

static int calibration_without_uuid(void)
{
    struct real_system r;
    unsigned mode, writes;

    clear_bytes(&r, sizeof(r));
    r.os_major = 3;
    witness_path = "HARDWARE\\RDCWinHidCalibrationWitness";
    witness_leaf = "RDCWinHidCalibrationWitness";
    witness_view = witness_protected = witness_malformed = witness_write_fails = 0;
    uuid_status = RPC_S_UUID_NO_ADDRESS;
    for (mode = 0; mode < 2; ++mode) {
        uuid_missing = mode != 0;
        witness_exists = 0;
        writes = witness_writes;
        /* The local clock, uptime and process inputs serve Setup only. */
        if (check_witness(&r, 0, 1) || witness_writes != writes || witness_has_value ||
            check_witness(&r, 0, 0))
            return 0;
    }
    uuid_missing = 0;
    uuid_status = ERROR_SUCCESS;
    return check_witness(&r, 0, 1) != 0;
}

static int payload_snapshot(struct real_system *r, const struct setup_object *o,
                            struct setup_snapshot *out)
{
    struct fact_hash sha;
    unsigned char digest[32];
    hash_begin(&sha);
    hash_add(&sha, &package_byte, 1);
    hash_end(&sha, digest);
    return source_snapshot(r, o, source_path, digest, out) == PORT_OK;
}

/* A package file for any payload name on the modeled volume. */
static int model_source(struct real_system *r, const struct setup_object *o, unsigned char byte,
                        struct setup_snapshot *token)
{
    struct fact_hash sha;
    struct model_file *f;
    unsigned char digest[32];
    char path[SETUP_ROOT];
    if (!package_path(r, o, path) || !(f = model_find(path, 1)) ||
        !model_store((unsigned)(f - media), 0, &byte, 1) || !model_durable())
        return 0;
    hash_begin(&sha);
    hash_add(&sha, &byte, 1);
    hash_end(&sha, digest);
    return source_snapshot(r, o, path, digest, token) == PORT_OK;
}

static void route_system(struct real_system *r, int ntfs)
{
    clear_bytes(r, sizeof(*r));
    lstrcpyA(r->system_root, "C:\\WIN");
    lstrcpyA(r->record_dir, record_dir);
    lstrcpyA(r->package_dir, "D:\\PKG\\NT");
    r->family = SETUP_NT34;
    r->os = route_os ? (enum setup_os)route_os : OS_NT40;
    r->os_major = r->os == OS_NT40 ? 4 : 3;
    r->fs = ntfs ? FS_NTFS : FS_FAT;
}

static struct setup_saved_plan *plan_image;

/* The durable plan names the step. Only its header and step are stored;
 * the rest of the fixed-size record reads as zero. */
static int model_plan(const struct setup_step *s, unsigned long serial)
{
    const unsigned off = offsetof(struct setup_saved_plan, checksum);
    const unsigned start = off + sizeof(plan_image->checksum);
    const unsigned extent = offsetof(struct setup_saved_plan, steps) + sizeof(*s);
    const DWORD zero = 0;
    char path[SETUP_ROOT];
    struct model_file *f;
    if (!plan_image)
        plan_image = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*plan_image));
    if (!plan_image)
        return 0;
    ZeroMemory(plan_image, extent);
    plan_image->version = SETUP_PLAN_FORMAT;
    plan_image->length = sizeof(*plan_image);
    plan_image->transaction = 7;
    plan_image->serial = serial;
    plan_image->plan.count = 1;
    plan_image->steps[0] = *s;
    plan_image->checksum = ~crc(crc(crc(MAXDWORD, plan_image, off), &zero, sizeof(zero)),
                                (const BYTE *)plan_image + start, extent - start);
    lstrcpyA(path, record_dir);
    lstrcatA(path, "\\PLAN.BIN");
    f = model_find(path, 1);
    if (!f)
        return 0;
    f->used = f->size = 0;
    if (!model_store((unsigned)(f - media), 0, (const BYTE *)plan_image, extent))
        return 0;
    f->size = sizeof(*plan_image);
    return model_durable();
}

static int exact_live(struct real_system *r, const struct setup_step *s,
                      const struct setup_snapshot *wanted)
{
    struct setup_snapshot live;
    return inspect(r, &s->object, &live) == PORT_OK && matching(&live, wanted);
}

static int wide_name_has(const char *name, const char *part)
{
    int n = lstrlenA(part), i;
    for (; lstrlenA(name) >= n; ++name) {
        for (i = 0; i < n && upper(name[i]) == upper(part[i]); ++i)
            ;
        if (i == n)
            return 1;
    }
    return 0;
}

/* Proofs, stages and the temporaries named after them. */
static unsigned litter(void)
{
    unsigned i, n = 0;
    for (i = 0; i < MODEL_FILES; ++i) {
        const char *name = media[i].name;
        int length = lstrlenA(name);
        /* A cut while the net's copy is written can leave a file that
         * nothing loads. */
        if (wide_name_has(name, "\\Drivers\\RDB"))
            continue;
        if (length > 4 && (!lstrcmpiA(name + length - 4, ".RPL") ||
                           !lstrcmpiA(name + length - 4, ".NEW") || name[length - 1] == '$'))
            ++n;
    }
    return n;
}

/* Seed the installed descriptor with a different group and an audit
 * entry, to tell preservation from the new-file descriptor. */
static int seed_security(void)
{
    struct model_file *file = model_find(live_path, 0);
    SECURITY_DESCRIPTOR_RELATIVE *sd;
    BYTE *ace;
    ACL *acl;
    DWORD at;
    if (!file)
        return 0;
    sd = (SECURITY_DESCRIPTOR_RELATIVE *)file->security;
    at = (file->security_size + 3) & ~3UL;
    if (!sd->Group || sd->Group + 12 >= file->security_size || sd->Sacl ||
        at + 28 > sizeof(file->security))
        return 0;
    file->security[sd->Group + 12] ^= 1;
    acl = (ACL *)(file->security + at);
    ZeroMemory(acl, 28);
    acl->AclRevision = ACL_REVISION;
    acl->AclSize = 28;
    acl->AceCount = 1;
    ace = (BYTE *)(acl + 1);
    ace[0] = SYSTEM_AUDIT_ACE_TYPE;
    ace[1] = SUCCESSFUL_ACCESS_ACE_FLAG | FAILED_ACCESS_ACE_FLAG;
    ace[2] = 20;
    ace[6] = 1; /* DELETE */
    CopyMemory(ace + 8, &system_sid, 12);
    sd->Sacl = at;
    sd->Control |= SE_SACL_PRESENT;
    file->security_size = at + 28;
    return 1;
}

static int route_setup(struct real_system *r, struct setup_step *s, int ntfs)
{
    model_reset();
    route_system(r, ntfs);
    clear_bytes(s, sizeof(*s));
    use_ntfs = ntfs;
    package_byte = 37;
    s->action = STEP_WRITE;
    s->object.kind = OBJ_FILE;
    lstrcpyA(s->object.name, route_name);
    s->first_original.presence = STATE_ABSENT;
    if (inspect(r, &s->object, &s->expected) != PORT_OK ||
        s->expected.presence != STATE_ABSENT)
        return 0;
    s->inverse = s->expected;
    return payload_snapshot(r, &s->object, &s->intended);
}

/* Install an owned image under one closed plan, then describe the next
 * step: an upgrade (operation 1) or a removal (operation 2). */
static int installed_step(struct real_system *r, struct setup_step *s, int ntfs,
                          unsigned operation)
{
    if (!route_setup(r, s, ntfs) || !model_plan(s, 1) || save(r, s) != PORT_OK ||
        replace_checked(r, &s->object, &s->intended, &s->expected) != PORT_OK ||
        !exact_live(r, s, &s->intended) || store_erase(r, STORE_PLAN) != PORT_OK)
        return 0;
    s->expected = s->intended;
    if (ntfs && (!seed_security() || inspect(r, &s->object, &s->expected) != PORT_OK))
        return 0;
    ++package_byte;
    if (!payload_snapshot(r, &s->object, &s->intended))
        return 0;
    if (operation == 2)
        s->intended = s->first_original;
    s->inverse = s->expected;
    return model_plan(s, 2) && model_durable();
}

static unsigned file_refusals(struct real_system *r, struct setup_step *s)
{
    struct model_file *live = model_find(live_path, 0);
    struct setup_snapshot observed;
    unsigned result = 0, before = operations;
    if (!live)
        return 1;
    live_bytes[live - media].p[0]++;
    if (replace_checked(r, &s->object, &s->intended, &s->expected) != PORT_CONFLICT ||
        operations != before)
        result |= 1;
    live_bytes[live - media].p[0]--;
    alternate_stream = 1;
    if (inspect(r, &s->object, &observed) != (use_ntfs ? PORT_CONFLICT : PORT_OK))
        result |= 2;
    alternate_stream = 0;
    unreadable_streams = 1;
    if (inspect(r, &s->object, &observed) != (use_ntfs ? PORT_PENDING : PORT_OK))
        result |= 2;
    unreadable_streams = 0;
    short_seek = 1;
    if (inspect(r, &s->object, &observed) != (use_ntfs ? PORT_PENDING : PORT_OK))
        result |= 2;
    short_seek = 0;
    links = 2;
    if (inspect(r, &s->object, &observed) != PORT_CONFLICT)
        result |= 4;
    links = 1;
    live_reparse = 1;
    if (inspect(r, &s->object, &observed) != PORT_CONFLICT)
        result |= 8;
    live_reparse = 0;
    parent_reparse = 1;
    if (inspect(r, &s->object, &observed) != PORT_CONFLICT)
        result |= 8;
    parent_reparse = 0;
    alias_name = 1;
    if (inspect(r, &s->object, &observed) != PORT_CONFLICT)
        result |= 16;
    alias_name = 0;
    return result;
}

/* The saved step is the durable journal intent. Each cut, from before
 * the image saves through publication, is checked both at the observed
 * medium and at its last volume flush, then recovered forward or back. */
static int panel_id(const struct setup_system *system, const char *id)
{
    (void)system;
    return !lstrcmpiA(id, "USB\\VID_0430&PID_056A");
}

/* A hardware ID list as long as a real controller driver's is read whole. */
static int long_id_lists(void)
{
    static const int wanted[] = { 1, 0, 1, 0 };
    const struct setup_object ids = { OBJ_VALUE, "Services\\WDMHOST\\Drivers\\rdcuxhci", "HardwareIds" };
    struct real_system r;
    int found, ok = 1;
    real_zero(&r, sizeof(r));
    for (id_list_case = 1; id_list_case <= 4; ++id_list_case)
        ok = ok && id_list(&r, &ids, panel_id, NULL, &found) == PORT_OK && found == wanted[id_list_case - 1];
    id_list_case = 0;
    return ok;
}

/* Each installed name leads to a file the kit has. */
static int package_names(void)
{
    static const char *const names[][2] = {
        { SETUP_TSER_IMAGE, "D:\\PKG\\NT\\RDCTSER.SYS" }, { SETUP_TSER_IMAGE_B, "D:\\PKG\\NT\\RDCTSER.SYS" },
        { SETUP_TOUCH_IMAGE, "D:\\PKG\\NT\\RDCTOUCH.SYS" }, { SETUP_TOUCH_IMAGE_B, "D:\\PKG\\NT\\RDCTOUCH.SYS" },
        { SETUP_TPAD_IMAGE, "D:\\PKG\\NT\\RDCUTPAD.SYS" }, { SETUP_TPAD_IMAGE_B, "D:\\PKG\\NT\\RDCUTPAD.SYS" },
        { "RDCHID\\README.TXT", "D:\\PKG\\README.TXT" }, { "RDCHID\\RDCHCF32.EXE", "D:\\PKG\\tools\\RDCHCF32.EXE" }
    };
    struct real_system r;
    struct setup_object o;
    char path[SETUP_ROOT];
    unsigned i;
    int ok = 1;
    model_reset();
    route_system(&r, 0);
    clear_bytes(&o, sizeof(o));
    o.kind = OBJ_FILE;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        lstrcpyA(o.name, names[i][0]);
        ok = ok && package_path(&r, &o, path) && !lstrcmpiA(path, names[i][1]);
    }
    model = 0;
    return ok;
}

/* The upgrade, its cuts among it, for operations first to end - 1. */
static unsigned file_route_model(unsigned first, unsigned end)
{
    struct real_system r;
    struct setup_step s;
    struct setup_snapshot live;
    struct file_image model_image;
    unsigned result = 0, form, ntfs, operation, n, lost;
    unsigned writes;
    for (form = 0; form < 3; ++form) {
        ntfs = form != 0;
        nt31_security = form == 2;
        security_reads = 0;
        for (operation = first; operation < end; ++operation) {
            for (n = 0; ; ++n) {
                enum setup_status status;
                if (operation ? !installed_step(&r, &s, ntfs, operation) :
                    !route_setup(&r, &s, ntfs) || !model_plan(&s, 2)) {
                    result |= 32;
                    goto done;
                }
                /* The refusals are read on the payload of RDCHID only. */
                if (!n && operation == 1 && !driver_route)
                    result |= file_refusals(&r, &s);
                if (ntfs && operation == 1) {
                    struct file_image installed;
                    if (!resolve_image(&r, &s.object, &s.intended, &model_image)) {
                        result |= 2048;
                        goto done;
                    }
                    if (capture(&r, live_path, &installed) != PORT_OK) {
                        release_image(&model_image);
                        result |= 2048;
                        goto done;
                    }
                    if (installed.meta.security != model_image.meta.security ||
                        !((SECURITY_DESCRIPTOR_RELATIVE *)installed.security)->Sacl ||
                        !equal_bytes(installed.security, model_image.security, installed.meta.security))
                        result |= 2048;
                    release_image(&installed);
                    release_image(&model_image);
                }
                if (!model_plan(&s, 2)) {
                    result |= 32;
                    goto done;
                }
                unheld = sacl_omitted = 0;
                operations = 0;
                cut = (n + 1) / 2;
                lost = (n & 1) == 0;
                status = save(&r, &s);
                if (status == PORT_OK)
                    status = replace_checked(&r, &s.object, &s.intended, &s.expected);
                if (status == PORT_OK)
                    status = flush_namespace(&r, &s.object);
                writes = operations;
                cut = interrupted = 0;
                if (!model_power(n && lost)) {
                    result |= 32;
                    goto done;
                }
                /* A loaded driver: whatever the cut, the start after it
                 * leaves a file at the driver's name. */
                if (driver_route) {
                    model_boot();
                    if (!model_find(live_path, 0))
                        result |= 0x2000;
                }
                if (unheld)
                    result |= 8192;
                if (sacl_omitted)
                    result |= 16384;
                if (!n && (status != PORT_OK || !exact_live(&r, &s, &s.intended))) {
                    result |= 128U << operation;
                    goto done;
                }
                if ((n + 1) / 2 > writes)
                    break;
                if (inspect(&r, &s.object, &live) != PORT_OK ||
                    (!matching(&live, &s.expected) && !matching(&live, &s.intended) &&
                     file_intermediate(&r, &s, &live) != PORT_OK)) {
                    result |= 1024;
                    goto done;
                }
                if (!matching(&live, &s.expected)) {
                    if (n % 3 == 1 && !matching(&live, &s.intended)) {
                        if (save(&r, &s) != PORT_OK ||
                            replace_checked(&r, &s.object, &s.intended, &live) != PORT_OK ||
                            !exact_live(&r, &s, &s.intended)) {
                            result |= 1024;
                            goto done;
                        }
                    } else if (replace_checked(&r, &s.object, &s.inverse, &live) != PORT_OK ||
                               !exact_live(&r, &s, &s.inverse)) {
                        result |= 1024;
                        goto done;
                    }
                }
                if (operation && !resolve_image(&r, &s.object, &s.expected, &model_image)) {
                    result |= 1024;
                    goto done;
                }
                if (operation)
                    release_image(&model_image);
                if (unheld)
                    result |= 8192;
                if (store_erase(&r, STORE_PLAN) != PORT_OK || litter()) {
                    result |= 4096;
                    goto done;
                }
            }
        }
        if (!!security_reads != !!ntfs)
            result |= 2048;
    }
done:
    nt31_security = 0;
    model = use_ntfs = cut = interrupted = 0;
    return result;
}

/* Cut an upgrade at increasing points until the slot is absent. */
static int absent_window(struct real_system *r, struct setup_step *s)
{
    struct setup_snapshot live;
    unsigned k;
    for (k = 1; k < 400; ++k) {
        if (!installed_step(r, s, 1, 1) || save(r, s) != PORT_OK || !model_durable())
            return 0;
        operations = 0;
        cut = k;
        replace_checked(r, &s->object, &s->intended, &s->expected);
        cut = interrupted = 0;
        if (!model_power(0) || inspect(r, &s->object, &live) != PORT_OK)
            return 0;
        if (live.presence == STATE_ABSENT)
            return 1;
    }
    return 0;
}

static int route_advertised(struct real_system *r)
{
    struct setup_files_port files;
    clear_bytes(&files, sizeof(files));
    r->fact_exact_routes = 0;
    r->fact_file_effects = NULL;
    real_fill_files(r, &files);
    return files.replace_checked && r->fact_file_effects &&
           (r->fact_exact_routes & (1U << OBJ_FILE));
}

static unsigned file_route_rules(void)
{
    struct real_system r;
    struct setup_step s;
    struct setup_snapshot live;
    struct route_bind bind;
    char stage[SETUP_ROOT];
    unsigned result = 0;
    HANDLE holder;

    /* Interruption evidence belongs to the plan that wrote it. */
    if (!absent_window(&r, &s) || inspect(&r, &s.object, &live) != PORT_OK)
        return result | 0x8000;
    if (file_intermediate(&r, &s, &live) != PORT_OK)
        result |= 2;
    if (!model_plan(&s, 3) || file_intermediate(&r, &s, &live) != PORT_CONFLICT)
        result |= 1;

    /* Closing the plan removes only what is still its exact image. */
    if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK ||
        replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK)
        return result | 0x8000;
    if (bind_step(&r, &s.object, &s.inverse, &s.intended, &bind) != PORT_OK ||
        bind.direction != 1 || !stage_path(&s.object, &bind, live_path, stage) ||
        !model_find(stage, 1))
        return result | 0x8000;
    if (store_erase(&r, STORE_PLAN) != PORT_OK || !model_find(stage, 0) || litter() != 1)
        result |= 4;

    /* The route is advertised only where it is qualified. */
    route_system(&r, 0);
    r.os = OS_NT31;
    r.os_major = 3;
    if (!route_advertised(&r))
        result |= 8;
    route_system(&r, 1);
    if (!route_advertised(&r))
        result |= 8;
    r.family = SETUP_NT_X86;
    r.os = OS_OTHER;
    r.os_major = 5;
    r.os_minor = 1;
    if (!route_advertised(&r))
        result |= 8;
    r.os_major = 6;
    if (!route_advertised(&r))
        result |= 8;
    r.os_minor = 2;
    if (route_advertised(&r))
        result |= 8;
    route_system(&r, 0);
    r.fs = FS_HPFS;
    if (route_advertised(&r))
        result |= 8;
    r.fs = FS_UNKNOWN;
    if (route_advertised(&r))
        result |= 8;
    r.fs = FS_FAT;
    setter_missing = 1;
    if (route_advertised(&r))
        result |= 8;
    setter_missing = 0;
    privilege_missing = 1;
    if (!route_advertised(&r))
        result |= 8;
    r.fs = FS_NTFS;
    if (route_advertised(&r))
        result |= 8;
    privilege_missing = 0;

    /* HPFS stays pending; NTFS needs the security privilege. */
    if (!route_setup(&r, &s, 0) || !model_plan(&s, 2) || save(&r, &s) != PORT_OK ||
        replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK)
        return result | 0x8000;
    hpfs_volume = 1;
    if (inspect(&r, &s.object, &live) != PORT_PENDING)
        result |= 16;
    hpfs_volume = 0;
    privilege_missing = 1;
    if (inspect(&r, &s.object, &live) != PORT_OK)
        result |= 32;
    privilege_missing = 0;
    if (!installed_step(&r, &s, 1, 1))
        return result | 0x8000;
    privilege_missing = 1;
    if (inspect(&r, &s.object, &live) != PORT_PENDING)
        result |= 32;
    privilege_missing = 0;

    /* Descriptors include the SACL, and on NT 6.x the label. */
    if (!(last_get_what & SACL_SECURITY_INFORMATION) || (last_get_what & LABEL_SECURITY))
        result |= 64;
    if (!route_setup(&r, &s, 1))
        return result | 0x8000;
    r.family = SETUP_NT_X86;
    r.os = OS_OTHER;
    r.os_major = 6;
    r.os_minor = 1;
    /* NT 5 and later keep the private record descriptors protected. */
    acl_record[3] |= 0x10;
    parent_acl[3] |= 0x10;
    if (!payload_snapshot(&r, &s.object, &s.intended) || !model_plan(&s, 2) ||
        save(&r, &s) != PORT_OK ||
        replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
        (last_set_what & (SEC | SACL_SECURITY_INFORMATION | LABEL_SECURITY |
                          PROTECTED_DACL | UNPROTECTED_SACL)) !=
        (SEC | SACL_SECURITY_INFORMATION | LABEL_SECURITY | PROTECTED_DACL | UNPROTECTED_SACL) ||
        !(last_get_what & LABEL_SECURITY))
        result |= 64;
    acl_record[3] &= ~0x10;
    parent_acl[3] &= ~0x10;

    /* The stage is checked and held before the target is unlinked. */
    if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK)
        return result | 0x8000;
    deny_stage_delete = 1;
    if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
        !exact_live(&r, &s, &s.expected))
        result |= 128;
    deny_stage_delete = 0;

    /* A reader that shares delete keeps the name until it closes. */
    {
        struct model_file *file = model_find(live_path, 0);
        holder = file ? model_open((unsigned)(file - media), live_path, GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0) :
                        INVALID_HANDLE_VALUE;
    }
    if (holder == INVALID_HANDLE_VALUE ||
        replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
        inspect(&r, &s.object, &live) != PORT_PENDING || !model_find(live_path, 0))
        result |= 256;
    fake_close(holder);
    if (inspect(&r, &s.object, &live) != PORT_OK || live.presence != STATE_ABSENT ||
        file_intermediate(&r, &s, &live) != PORT_OK ||
        replace_checked(&r, &s.object, &s.intended, &live) != PORT_OK ||
        !exact_live(&r, &s, &s.intended))
        result |= 256;

    /* A name that appears after the last check is never replaced. */
    if (!route_setup(&r, &s, 0) || !model_plan(&s, 2) || save(&r, &s) != PORT_OK)
        return result | 0x8000;
    occupy_at_rename = 1;
    {
        struct model_file *file;
        if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_CONFLICT ||
            !(file = model_find(live_path, 0)) || file->size != 1 ||
            live_bytes[file - media].p[0] != 0x5A || litter() != 1)
            result |= 512;
    }
    occupy_at_rename = 0;

    /* A nonempty file needs one unnamed stream of its own size. */
    if (!installed_step(&r, &s, 1, 1))
        return result | 0x8000;
    backup_eof = 1;
    if (inspect(&r, &s.object, &live) != PORT_PENDING)
        result |= 1024;
    backup_eof = 0;
    backup_size_delta = 1;
    if (inspect(&r, &s.object, &live) != PORT_PENDING)
        result |= 2048;
    backup_size_delta = -1;
    if (inspect(&r, &s.object, &live) != PORT_PENDING)
        result |= 2048;
    backup_size_delta = 0;

    /* An ancestor that reports a reparse point by handle is refused. */
    handle_reparse = 1;
    if (inspect(&r, &s.object, &live) != PORT_CONFLICT)
        result |= 4096;
    handle_reparse = 0;
    if (inspect(&r, &s.object, &live) != PORT_OK || !matching(&live, &s.expected))
        result |= 4096;

    /* The stage is flushed and read back before it is published, and an
     * existing stage is reused only while it is the exact image. */
    if (!route_setup(&r, &s, 0) || !model_plan(&s, 2) || save(&r, &s) != PORT_OK)
        return result | 0x8000;
    if (bind_step(&r, &s.object, &s.intended, &s.expected, &bind) != PORT_OK ||
        bind.direction || !stage_path(&s.object, &bind, live_path, stage))
        return result | 0x8000;
    watched_stage = stage;
    deny_stage_delete = 1;
    stage_created = 0;
    if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
        stage_created != 1 || !model_find(stage, 0))
        result |= 8192;
    deny_stage_delete = 0;
    {
        struct model_file *file = model_find(stage, 0);
        if (!file || !file->size)
            return result | 0x8000;
        live_bytes[file - media].p[0] ^= 1;
        volume_flush = stage_readback = publication = 0;
        if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_CONFLICT ||
            publication || !model_find(stage, 0))
            result |= 16384;
        live_bytes[file - media].p[0] ^= 1;
    }
    volume_flush = stage_readback = publication = stage_created = 0;
    if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK || stage_created ||
        !volume_flush || volume_flush >= stage_readback || stage_readback >= publication ||
        !exact_live(&r, &s, &s.intended))
        result |= 8192;
    watched_stage = NULL;

    /* A link-tracking object ID is metadata outside the token; any other
     * extra stream, a named one or a second object ID is refused. */
    if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK)
        return result | 0x8000;
    extra_stream = BACKUP_OBJECT_ID;
    extra_count = 1;
    if (inspect(&r, &s.object, &live) != PORT_OK || !matching(&live, &s.expected) ||
        replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
        !exact_live(&r, &s, &s.intended))
        result |= 0x80000;
    extra_count = 2;
    if (inspect(&r, &s.object, &live) != PORT_CONFLICT)
        result |= 0x80000;
    extra_count = 1;
    extra_name = 2;
    if (inspect(&r, &s.object, &live) != PORT_CONFLICT)
        result |= 0x80000;
    extra_name = 0;
    extra_stream = BACKUP_EA_DATA;
    if (inspect(&r, &s.object, &live) != PORT_CONFLICT)
        result |= 0x80000;
    extra_stream = 0;
    extra_count = 0;

    /* A read-only image is held before planning and before any change,
     * whether it is the present image or the wanted one. */
    if (!installed_step(&r, &s, 0, 1))
        return result | 0x8000;
    {
        struct model_file *file = model_find(live_path, 0);
        struct setup_snapshot plain = s.expected, held;
        unsigned effects;
        if (!file)
            return result | 0x8000;
        file->attrs |= FILE_ATTRIBUTE_READONLY;
        if (!model_durable() || inspect(&r, &s.object, &held) != PORT_OK)
            return result | 0x8000;
        s.expected = s.inverse = held;
        if (!model_plan(&s, 2) || save(&r, &s) != PORT_OK)
            return result | 0x8000;
        effects = operations;
        if (file_effects(&r, &s) != PORT_PENDING ||
            replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
            operations != effects || !exact_live(&r, &s, &held) || litter())
            result |= 0x100000;
        s.intended = s.first_original;
        if (!model_plan(&s, 2) ||
            replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
            operations != effects || !exact_live(&r, &s, &held))
            result |= 0x100000;
        /* Restoring the read-only image over the plain one is held too. */
        file->attrs &= ~FILE_ATTRIBUTE_READONLY;
        if (!model_durable() || !exact_live(&r, &s, &plain))
            return result | 0x8000;
        s.expected = s.inverse = plain;
        s.intended = held;
        if (!model_plan(&s, 2) || save(&r, &s) != PORT_OK)
            return result | 0x8000;
        effects = operations;
        if (file_effects(&r, &s) != PORT_OK ||
            replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
            operations != effects || !exact_live(&r, &s, &plain) || litter())
            result |= 0x100000;
    }

    /* An unlink refused after the proof is written keeps the original and
     * an attributable proof; a retry completes, and rollback retires it. */
    {
        unsigned pass;
        for (pass = 0; pass < 2; ++pass) {
            char proof[SETUP_ROOT];
            if (!installed_step(&r, &s, pass, 1) || save(&r, &s) != PORT_OK ||
                bind_step(&r, &s.object, &s.intended, &s.expected, &bind) != PORT_OK ||
                !proof_path(&r, &s.object, &bind, proof))
                return result | 0x8000;
            deny_unlink = 1;
            if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
                !exact_live(&r, &s, &s.expected) ||
                !proof_matches(proof, &bind, live_path, &s.expected, &s.intended))
                result |= 0x200000;
            deny_unlink = 0;
            if (pass && (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                         !exact_live(&r, &s, &s.intended)))
                result |= 0x200000;
            if (store_erase(&r, STORE_PLAN) != PORT_OK || litter() ||
                !exact_live(&r, &s, pass ? &s.intended : &s.expected))
                result |= 0x200000;
        }
    }

    /* A retirement that cannot remove a stage of the plan keeps the plan,
     * so the close is retried; the retry removes it. */
    if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK ||
        bind_step(&r, &s.object, &s.intended, &s.expected, &bind) != PORT_OK ||
        !stage_path(&s.object, &bind, live_path, stage))
        return result | 0x8000;
    deny_stage_delete = 1;
    {
        char plan[SETUP_ROOT];
        if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
            !store_path(&r, STORE_PLAN, plan) || !model_find(stage, 0))
            return result | 0x8000;
        if (store_erase(&r, STORE_PLAN) == PORT_OK || !model_find(plan, 0) ||
            !model_find(stage, 0))
            result |= 0x400000;
        deny_stage_delete = 0;
        if (store_erase(&r, STORE_PLAN) != PORT_OK || model_find(plan, 0) || litter())
            result |= 0x400000;
    }
    deny_stage_delete = 0;

    /* A leftover temporary is removed only while it is evidently the
     * route's own. A foreign file at the name, larger than the image,
     * holds the staging and survives retirement. A stage temporary cut
     * at any point of its write, with stale data, is removed on the
     * retry and the step completes, on FAT and NTFS. */
    {
        unsigned ntfs, k, leftovers;
        for (ntfs = 0; ntfs < 2; ++ntfs) {
            char temp[SETUP_ROOT];
            struct model_file *file;
            static const BYTE foreign[2] = { 0x77, 0x77 };
            static const BYTE stale = 0;
            if (!route_setup(&r, &s, ntfs) || !model_plan(&s, 2) || save(&r, &s) != PORT_OK ||
                bind_step(&r, &s.object, &s.intended, &s.expected, &bind) != PORT_OK ||
                !stage_path(&s.object, &bind, live_path, stage) || !temp_name(stage, temp) ||
                !(file = model_find(temp, 1)) ||
                !model_store((unsigned)(file - media), 0, foreign, sizeof(foreign)) ||
                !model_durable())
                return result | 0x8000;
            if (replace_checked(&r, &s.object, &s.intended, &s.expected) == PORT_OK ||
                !(file = model_find(temp, 0)) || file->size != sizeof(foreign))
                result |= 0x800000;
            if (store_erase(&r, STORE_PLAN) != PORT_OK ||
                !(file = model_find(temp, 0)) || file->size != sizeof(foreign))
                result |= 0x800000;
            for (k = 1, leftovers = 0; k < 64; ++k) {
                enum setup_status status;
                if (!route_setup(&r, &s, ntfs) || !model_plan(&s, 2) || save(&r, &s) != PORT_OK)
                    return result | 0x8000;
                operations = 0;
                cut = k;
                status = replace_checked(&r, &s.object, &s.intended, &s.expected);
                cut = interrupted = 0;
                if (!model_power(0))
                    return result | 0x8000;
                if (status == PORT_OK && operations < k)
                    break;
                file = model_find(temp, 0);
                if (!file)
                    continue;
                ++leftovers;
                if (file->size)
                    live_bytes[file - media].p[0] ^= 0xFF;
                else if (!model_store((unsigned)(file - media), 0, &stale, 1))
                    return result | 0x8000;
                if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                    model_find(temp, 0) || !exact_live(&r, &s, &s.intended))
                    result |= 0x800000;
            }
            if (leftovers < 3)
                result |= 0x800000;
        }
    }

    /* The legacy RDCHIDI.SYS takes the common route on NT 3.1 to 4.0 as on
     * XP: first placement, upgrade and removal through checked handles. */
    {
        unsigned family;
        for (family = 0; family < 2; ++family) {
            if (!route_setup(&r, &s, 0))
                return result | 0x8000;
            if (family) {
                r.family = SETUP_NT_X86;
                r.os = OS_OTHER;
                r.os_major = 5;
                r.os_minor = 1;
            }
            lstrcpyA(s.object.name, SETUP_HIDI_IMAGE);
            if (inspect(&r, &s.object, &s.expected) != PORT_OK ||
                s.expected.presence != STATE_ABSENT ||
                !model_source(&r, &s.object, 41, &s.intended) || !model_plan(&s, 2) ||
                save(&r, &s) != PORT_OK ||
                replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                !exact_live(&r, &s, &s.intended) || store_erase(&r, STORE_PLAN) != PORT_OK)
                result |= 0x40000;
            s.expected = s.inverse = s.intended;
            if (!model_source(&r, &s.object, 42, &s.intended) || !model_plan(&s, 2) ||
                save(&r, &s) != PORT_OK ||
                replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                !exact_live(&r, &s, &s.intended) || store_erase(&r, STORE_PLAN) != PORT_OK)
                result |= 0x40000;
            s.expected = s.inverse = s.intended;
            s.intended = s.first_original;
            if (!model_plan(&s, 2) || save(&r, &s) != PORT_OK ||
                replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                !exact_live(&r, &s, &s.intended) || store_erase(&r, STORE_PLAN) != PORT_OK ||
                litter())
                result |= 0x40000;
        }
    }

    model = use_ntfs = 0;
    return result;
}

/* Copies of the net that are still there. */
static unsigned nets(void)
{
    unsigned i, n = 0;
    for (i = 0; i < MODEL_FILES; ++i)
        if (media[i].name[0] && wide_name_has(media[i].name, "\\Drivers\\RDB"))
            ++n;
    return n;
}

/* An upgrade of a driver that Windows has loaded, with the same cuts as above,
 * on NT 3.1 to 4.0: where one rename replaces it, where that is refused and it
 * is deleted, and where both are refused and it is renamed aside. Without the
 * net the old driver keeps its name. */
/* Whether the list still names a copy of the net. */
static int net_listed(void)
{
    unsigned at = 0, target, next, i;
    while (queue_pair(at, &target, &next)) {
        char name[MAX_PATH];
        for (i = 0; model_queue[at + i] && i < MAX_PATH - 1; ++i)
            name[i] = (char)model_queue[at + i];
        name[i] = 0;
        if (wide_name_has(name, "\\RDB"))
            return 1;
        at = next;
    }
    return 0;
}

static unsigned loaded_driver_route(void)
{
    static const enum setup_os systems[] = { OS_NT31, OS_NT35, OS_NT351, OS_NT40 };
    struct real_system r;
    struct setup_step s;
    unsigned result = 0, i, mode;
    driver_route = 1;
    live_path = "C:\\WIN\\System32\\Drivers\\RDCPS2.SYS";
    route_name = "System32\\Drivers\\RDCPS2.SYS";
    source_path = "D:\\PKG\\NT\\RDCPS2.SYS";
    for (mode = 0; mode < 3; ++mode)
    for (i = 0; i < 4; ++i) {
        refuse_replace = mode > 0;
        deny_unlink = mode > 1;
        route_os = systems[i];
        queue_old = systems[i] != OS_NT40;
        delayed_deletes = 0;
        result |= file_route_model(1, 2);
        if (!queue_old && !delayed_deletes)
            result |= 0x8000;
        if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK ||
            replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
            !exact_live(&r, &s, &s.intended) || nets())
            result |= 0x4000;
        /* The start after it takes the old file and moves nothing. */
        model_boot();
        if (!exact_live(&r, &s, &s.intended) || nets())
            result |= 0x4000;
        /* The copy that a cut left goes when the plan closes. A file of
         * other bytes at that name stays. */
        {
            char left[SETUP_ROOT];
            unsigned other;
            for (other = 0; other < 2; ++other) {
                struct model_file *f;
                if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK ||
                    heal_net(&r, &s.object, &s.intended, live_path, left) != PORT_OK ||
                    (f = model_find(left, 0)) == NULL) {
                    result |= 0x800;
                    break;
                }
                if (other)
                    live_bytes[f - media].p[0] ^= 1;
                if (store_erase(&r, STORE_PLAN) != PORT_OK || !model_find(left, 0) != !other)
                    result |= 0x800;
                if (other)
                    f->name[0] = 0;
                queue_units = 0;
            }
        }
        /* NT 3.x: the net's own value goes, and another one stays. */
        if (queue_old) {
            if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK ||
                !model_find("C:\\WIN\\other", 1) ||
                !fake_move_ex("C:\\WIN\\other", "C:\\WIN\\there",
                              MOVEFILE_DELAY_UNTIL_REBOOT) ||
                replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_OK ||
                !queue_drop(L"\\??\\C:\\WIN\\other") || net_listed())
                result |= 0x2000000;
        }
        /* The list cannot be written: nothing is renamed. */
        if (!installed_step(&r, &s, 1, 1) || save(&r, &s) != PORT_OK)
            result |= 0x4000;
        delay_refused = 1;
        if (replace_checked(&r, &s.object, &s.intended, &s.expected) != PORT_PENDING ||
            !exact_live(&r, &s, &s.expected) || nets() || queue_units)
            result |= 0x1000;
        delay_refused = 0;
    }
    route_os = queue_old = 0;
    live_path = "C:\\WIN\\RDCHID\\README.TXT";
    route_name = "RDCHID\\README.TXT";
    source_path = "D:\\PKG\\README.TXT";
    deny_unlink = driver_route = refuse_replace = 0;
    model = use_ntfs = 0;
    return result;
}

/* The descriptor that NT's convert leaves, and each thing that must not pass
 * for it. */
static int converted_forms(void)
{
    /* Header, owner S-1-5-32-544, and a list of one entry for S-1-1-0. */
    static const BYTE form[] = {
        1, 0, 0x04, 0x80, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 36, 0, 0, 0,
        1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 32, 2, 0, 0,
        2, 0, 28, 0, 1, 0, 0, 0,
        0, 3, 20, 0, 0xff, 0x01, 0x1f, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0
    };
    /* Offset and value of one changed byte: the control with a protected
     * list and with none, a user as the owner (S-1-5-21-...), SYSTEM's
     * authority, two entries, a deny entry, an entry that nothing
     * inherits, read access only, and Authenticated Users. */
    static const struct { BYTE at, value; } bad[] = {
        { 3, 0x90 }, { 2, 0 }, { 28, 21 }, { 27, 1 }, { 40, 2 }, { 44, 1 },
        { 45, 0 }, { 45, 0x10 }, { 48, 0xa9 }, { 59, 5 }, { 60, 11 }, { 0, 2 }
    };
    BYTE d[sizeof(form)];
    unsigned i, k;
    if (!converted_form(form, sizeof(form)) || converted_form(form, sizeof(form) - 1) ||
        converted_form(form, 12))
        return 0;
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        for (k = 0; k < sizeof(form); ++k)
            d[k] = form[k];
        d[bad[i].at] = bad[i].value;
        if (converted_form(d, sizeof(d)))
            return 0;
    }
    return 1;
}

void FileTestEntry(void)
{
    int basic = test_file_logic();
    unsigned groups, result;
    (void)fake_truncate;
    (void)fake_info;
    if (basic)
        ExitProcess(0x200 | basic);
    if (!package_names())
        ExitProcess(0x400);
    if (!converted_forms())
        ExitProcess(0x401);
    groups = group_list_fixture();
    result = file_regressions();
    if (!groups && !result) {
        unsigned route = file_route_model(0, 3);
        if (route)
            ExitProcess(0x10000 | route);
        route = file_route_rules();
        if (route)
            ExitProcess(0x20000 | route);
        route = loaded_driver_route();
        if (route)
            ExitProcess(0x30000 | route);
    }
    result |= file_security_size();
    result |= exact_file_holds();
    result |= package_and_stage_routes();
    if (!disposition_acl())
        result |= 0x200000;
    if (!calibration_witness())
        result |= 0x400000;
    if (!witness_creation_cut())
        result |= 0x800000;
    if (!witness_boot_hive())
        result |= 0x1000000;
    if (!setup_boot_witness())
        result |= 0x2000000;
    else if (!setup_boot_without_uuid())
        result |= 0x4000000;
    if (!calibration_without_uuid())
        result |= 0x8000000;
    ExitProcess(groups | (result ? result | 0x40000000U : 0));
}
