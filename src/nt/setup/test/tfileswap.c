/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The real file port over an in-memory FAT volume. It drives the legacy
 * RDCHIDI.SYS replacement, removal and first-placement inverse the way the
 * apply engine calls them, with other writers and an interruption injected
 * before the unlink and the publication. The route unlinks and renames
 * through checked handles with the native file setter, never replacing an
 * occupant. Each failed case prints a FAIL line naming its row and case;
 * the run ends with a completion line, so an abnormal exit is never read
 * as a result. */
#include <windows.h>
#include <setjmp.h>
#include <string.h>
#include <stdio.h>

#define NODES 64

struct node {
    char path[MAX_PATH];
    int used, dir;
    BYTE *data;
    DWORD size, capacity, attrs;
    FILETIME created, accessed, written;
};

static struct node nodes[NODES];
static struct { int node; DWORD pos, access; } handles[16];
static int pending[NODES];
static int have_move_ex = 1, have_setter = 1, temp_serial;
static DWORD stale_error;
static unsigned renames;
/* A write to a file with this suffix stops halfway and cuts the run. */
static const char *cut_write_leaf;

/* A hook runs before each rename or delete and can change the volume or
 * cut the run. */
static void (*before_rename)(const char *from, const char *to);
static void (*before_open)(const char *path);
static jmp_buf cut_point;

static int suffix(const char *path, const char *tail)
{
    int n = lstrlenA(path), m = lstrlenA(tail);
    return n >= m && !lstrcmpiA(path + n - m, tail);
}

static struct node *find(const char *path)
{
    unsigned i;
    for (i = 0; i < NODES; ++i)
        if (nodes[i].used && !lstrcmpiA(nodes[i].path, path))
            return &nodes[i];
    return NULL;
}

static int parent_exists(const char *path)
{
    char dir[MAX_PATH];
    struct node *n;
    int i = lstrlenA(path);
    lstrcpyA(dir, path);
    while (i > 0 && dir[i - 1] != '\\')
        --i;
    if (i <= 3)
        return 1;
    dir[i - 1] = 0;
    n = find(dir);
    return n && n->dir;
}

static void drop(struct node *n)
{
    if (n->data)
        HeapFree(GetProcessHeap(), 0, n->data);
    ZeroMemory(n, sizeof(*n));
    pending[n - nodes] = 0;
}

static int reserve(struct node *n, DWORD size)
{
    BYTE *data;
    if (size <= n->capacity)
        return 1;
    data = n->data ? HeapReAlloc(GetProcessHeap(), 0, n->data, size) :
                     HeapAlloc(GetProcessHeap(), 0, size);
    if (!data)
        return 0;
    n->data = data;
    n->capacity = size;
    return 1;
}

static struct node *add(const char *path, int dir)
{
    unsigned i;
    for (i = 0; i < NODES; ++i)
        if (!nodes[i].used) {
            drop(&nodes[i]);
            nodes[i].used = 1;
            nodes[i].dir = dir;
            nodes[i].attrs = dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
            lstrcpyA(nodes[i].path, path);
            return &nodes[i];
        }
    return NULL;
}

static void put(const char *path, BYTE fill, DWORD size, DWORD stamp)
{
    struct node *n = find(path);
    DWORD i;
    if (!n)
        n = add(path, 0);
    if (!reserve(n, size))
        return;
    n->size = size;
    for (i = 0; i < size; ++i)
        n->data[i] = (BYTE)(fill + i);
    n->created.dwLowDateTime = n->written.dwLowDateTime = stamp;
    n->accessed.dwLowDateTime = stamp;
}

static int count_suffix(const char *tail)
{
    unsigned i;
    int count = 0;
    for (i = 0; i < NODES; ++i)
        if (nodes[i].used && suffix(nodes[i].path, tail))
            ++count;
    return count;
}

static DWORD WINAPI fs_attrs(LPCSTR path)
{
    struct node *n = find(path);
    if (!n) {
        SetLastError(parent_exists(path) ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND);
        return (DWORD)-1;
    }
    return n->attrs;
}

static BOOL WINAPI fs_set_attrs(LPCSTR path, DWORD attrs)
{
    struct node *n = find(path);
    if (!n)
        return FALSE;
    n->attrs = attrs ? attrs : FILE_ATTRIBUTE_NORMAL;
    return TRUE;
}

static BOOL WINAPI fs_volume(LPCSTR root, LPSTR name, DWORD names, LPDWORD serial,
                             LPDWORD component, LPDWORD flags, LPSTR fs, DWORD length)
{
    (void)root; (void)name; (void)names; (void)serial; (void)component;
    *flags = 0;
    /* A successful call can leave an earlier error code in place. */
    if (stale_error)
        SetLastError(stale_error);
    if (fs && length >= 4)
        lstrcpyA(fs, "FAT");
    return TRUE;
}

static HANDLE open_handle(int node, DWORD access)
{
    unsigned i;
    for (i = 1; i < 16; ++i)
        if (!handles[i].node) {
            handles[i].node = node + 1;
            handles[i].pos = 0;
            handles[i].access = access;
            return (HANDLE)(unsigned long)(0x100 + i);
        }
    return INVALID_HANDLE_VALUE;
}

static struct node *by_handle(HANDLE h, DWORD **pos)
{
    unsigned long i = (unsigned long)h - 0x100;
    if (i < 1 || i >= 16 || !handles[i].node)
        return NULL;
    if (pos)
        *pos = &handles[i].pos;
    return &nodes[handles[i].node - 1];
}

static HANDLE WINAPI fs_create(LPCSTR path, DWORD access, DWORD share,
                               LPSECURITY_ATTRIBUTES sa, DWORD mode, DWORD flags, HANDLE t)
{
    struct node *n;
    (void)share; (void)sa; (void)t;
    if (!lstrcmpiA(path, "\\\\.\\C:"))
        return (HANDLE)(unsigned long)0x1FF;
    if (before_open && (access & DELETE))
        before_open(path);
    n = find(path);
    if (n && n->dir) {
        if (!(flags & FILE_FLAG_BACKUP_SEMANTICS) || mode != OPEN_EXISTING) {
            SetLastError(ERROR_ACCESS_DENIED);
            return INVALID_HANDLE_VALUE;
        }
        return open_handle((int)(n - nodes), access);
    }
    if (n && pending[n - nodes]) {
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    if (mode == CREATE_NEW && n) {
        SetLastError(ERROR_FILE_EXISTS);
        return INVALID_HANDLE_VALUE;
    }
    if (!n && mode == OPEN_EXISTING) {
        SetLastError(parent_exists(path) ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (!n) {
        if (!parent_exists(path)) {
            SetLastError(ERROR_PATH_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
        n = add(path, 0);
    }
    return open_handle((int)(n - nodes), access);
}

static int opened(int node)
{
    unsigned i;
    for (i = 1; i < 16; ++i)
        if (handles[i].node == node + 1)
            return 1;
    return 0;
}

/* A file with a delete disposition goes at its last close. */
static BOOL WINAPI fs_close(HANDLE h)
{
    unsigned long i = (unsigned long)h - 0x100;
    if (i >= 1 && i < 16 && handles[i].node) {
        int node = handles[i].node - 1;
        handles[i].node = 0;
        if (pending[node] && !opened(node))
            drop(&nodes[node]);
    }
    return TRUE;
}

static HANDLE WINAPI fs_find(LPCSTR path, LPWIN32_FIND_DATAA data)
{
    const char *p, *leaf = path;
    struct node *n = find(path);
    if (!n) {
        SetLastError(parent_exists(path) ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    for (p = path; *p; ++p)
        if (*p == '\\')
            leaf = p + 1;
    ZeroMemory(data, sizeof(*data));
    data->dwFileAttributes = n->attrs;
    lstrcpyA(data->cFileName, leaf);
    return (HANDLE)(unsigned long)0x1FE;
}

static BOOL WINAPI fs_find_close(HANDLE h)
{
    (void)h;
    return TRUE;
}

static BOOL WINAPI fs_info(HANDLE h, LPBY_HANDLE_FILE_INFORMATION info)
{
    struct node *n = by_handle(h, NULL);
    if (!n)
        return FALSE;
    ZeroMemory(info, sizeof(*info));
    info->dwFileAttributes = n->attrs;
    info->nFileSizeLow = n->size;
    info->ftCreationTime = n->created;
    info->ftLastAccessTime = n->accessed;
    info->ftLastWriteTime = n->written;
    info->nNumberOfLinks = 1;
    return TRUE;
}

static BOOL WINAPI fs_read(HANDLE h, LPVOID buf, DWORD length, LPDWORD done, LPOVERLAPPED ov)
{
    DWORD *pos, i;
    struct node *n = by_handle(h, &pos);
    (void)ov;
    if (!n)
        return FALSE;
    for (i = 0; i < length && *pos < n->size; ++i)
        ((BYTE *)buf)[i] = n->data[(*pos)++];
    *done = i;
    return TRUE;
}

static BOOL WINAPI fs_write(HANDLE h, LPCVOID buf, DWORD length, LPDWORD done,
                            LPOVERLAPPED ov)
{
    DWORD *pos, i;
    struct node *n = by_handle(h, &pos);
    (void)ov;
    if (!n || !reserve(n, *pos + length))
        return FALSE;
    if (cut_write_leaf && suffix(n->path, cut_write_leaf)) {
        cut_write_leaf = NULL;
        for (i = 0; i < length / 2; ++i)
            n->data[(*pos)++] = ((const BYTE *)buf)[i];
        if (*pos > n->size)
            n->size = *pos;
        longjmp(cut_point, 1);
    }
    for (i = 0; i < length; ++i)
        n->data[(*pos)++] = ((const BYTE *)buf)[i];
    if (*pos > n->size)
        n->size = *pos;
    *done = length;
    return TRUE;
}

static BOOL WINAPI fs_end(HANDLE h)
{
    DWORD *pos;
    struct node *n = by_handle(h, &pos);
    if (!n)
        return FALSE;
    n->size = *pos;
    return TRUE;
}

static BOOL WINAPI fs_flush(HANDLE h)
{
    (void)h;
    return TRUE;
}

static BOOL WINAPI fs_times(HANDLE h, const FILETIME *c, const FILETIME *a, const FILETIME *w)
{
    struct node *n = by_handle(h, NULL);
    if (!n)
        return FALSE;
    n->created = *c;
    n->accessed = *a;
    n->written = *w;
    return TRUE;
}

static UINT WINAPI fs_temp(LPCSTR dir, LPCSTR prefix, UINT unique, LPSTR path)
{
    static const char digits[] = "0123456789ABCDEF";
    char name[13];
    unsigned i;
    (void)unique;
    lstrcpyA(name, prefix);
    for (i = 0; i < 4; ++i)
        name[3 + i] = digits[(++temp_serial >> (4 * i)) & 15];
    name[7] = 0;
    lstrcatA(name, ".TMP");
    lstrcpyA(path, dir);
    lstrcatA(path, "\\");
    lstrcatA(path, name);
    return 1;
}

static BOOL WINAPI fs_mkdir(LPCSTR path, LPSECURITY_ATTRIBUTES sa)
{
    (void)sa;
    if (find(path)) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (!parent_exists(path)) {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    return add(path, 1) != NULL;
}

static BOOL WINAPI fs_delete(LPCSTR path)
{
    struct node *n = find(path);
    if (!n || n->dir) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    drop(n);
    return TRUE;
}

static BOOL rename_node(LPCSTR from, LPCSTR to, int replace)
{
    struct node *n, *t;
    ++renames;
    if (before_rename)
        before_rename(from, to);
    n = find(from);
    t = find(to);
    if (!n) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (t && !replace) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (t)
        drop(t);
    lstrcpyA(n->path, to);
    return TRUE;
}

static BOOL WINAPI fs_move(LPCSTR from, LPCSTR to)
{
    return rename_node(from, to, 0);
}

/* A name given no successor is deleted at the next restart. */
static char at_restart[MAX_PATH];
static int refuse_at_restart;
/* The file of a program that runs refuses its delete disposition. */
static const char *running_file;

static BOOL WINAPI fs_move_ex(LPCSTR from, LPCSTR to, DWORD flags)
{
    if (!to) {
        if (refuse_at_restart || !(flags & MOVEFILE_DELAY_UNTIL_REBOOT) || !find(from))
            return FALSE;
        lstrcpyA(at_restart, from);
        return TRUE;
    }
    return rename_node(from, to, (flags & MOVEFILE_REPLACE_EXISTING) != 0);
}

#define GetFileAttributesA fs_attrs
#define SetFileAttributesA fs_set_attrs
#define GetVolumeInformationA fs_volume
#define CreateFileA fs_create
#define CloseHandle fs_close
#define FindFirstFileA fs_find
#define FindClose fs_find_close
#define GetFileInformationByHandle fs_info
#define ReadFile fs_read
#define WriteFile fs_write
#define SetEndOfFile fs_end
#define FlushFileBuffers fs_flush
#define SetFileTime fs_times
#define GetTempFileNameA fs_temp
#define CreateDirectoryA fs_mkdir
#define DeleteFileA fs_delete
#define MoveFileA fs_move
/* The NT 3.x Setup build sets this in setupreal.h from its FAMILY. */
#ifndef SETUP_INF_ENGINE
#define SETUP_SAVE_RETRY
#endif
#ifndef TEST_FILE_SOURCE
#define TEST_FILE_SOURCE "../portfile.c"
#endif
#include TEST_FILE_SOURCE

/* FileRenameInformation into the root handle's directory, replacing an
 * occupant only when asked, and FileDispositionInformation. */
static LONG WINAPI fs_set_info(HANDLE h, struct file_io_status *io, const void *data,
                               ULONG size, ULONG cls)
{
    unsigned long i = (unsigned long)h - 0x100;
    struct node *n = by_handle(h, NULL);
    (void)io;
    if (!n || n->dir || !(handles[i].access & DELETE))
        return -1;
    if (cls == 10) {
        const struct file_rename *rename = data;
        struct node *root = by_handle(rename->root, NULL);
        char to[MAX_PATH], from[MAX_PATH], leaf[MAX_PATH];
        int k;
        if (!root || !root->dir || size != offsetof(struct file_rename, name) + rename->length ||
            !rename->length)
            return -1;
        /* The name is counted, not terminated. */
        k = WideCharToMultiByte(CP_ACP, 0, rename->name, (int)(rename->length / sizeof(WCHAR)),
                                leaf, sizeof(leaf) - 1, NULL, NULL);
        if (k <= 0)
            return -1;
        leaf[k] = 0;
        lstrcpyA(to, root->path);
        lstrcatA(to, "\\");
        lstrcatA(to, leaf);
        lstrcpyA(from, n->path);
        return rename_node(from, to, rename->replace) ? 0 : (LONG)0xC0000035L;
    }
    if (cls != 13 || size != 1 || !*(const BOOLEAN *)data ||
        (running_file && !lstrcmpiA(n->path, running_file)))
        return -1;
    pending[n - nodes] = 1;
    return 0;
}

static struct real_system sys;

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    (void)module;
    if (have_move_ex && !lstrcmpA(name, "MoveFileExA") && min_os <= sys.os)
        return (void *)fs_move_ex;
    if (have_setter && !lstrcmpA(name, "NtSetInformationFile"))
        return (void *)fs_set_info;
    return NULL;
}

/* A driver that nothing keeps loaded: the loaded ones go by one rename under
 * the net, which tportfile.c covers. */
static const char target_file[] = "C:\\WIN\\System32\\Drivers\\RDCTOUCH.SYS";
static struct setup_files_port files;
static struct setup_apply_port stores;
static struct setup_object image_object;
static struct setup_snapshot old_image, new_image, absent_image;

static void reset_volume(void)
{
    static const char *dirs[] = {
        "C:\\WIN", "C:\\WIN\\System32", "C:\\WIN\\System32\\Drivers",
        "C:\\WIN\\RDCHID", "C:\\WIN\\RDCHID\\Record"
    };
    unsigned i;
    for (i = 0; i < NODES; ++i)
        drop(&nodes[i]);
    ZeroMemory(handles, sizeof(handles));
    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i)
        add(dirs[i], 1);
    before_rename = NULL;
    before_open = NULL;
}

static int live_is(const struct setup_snapshot *s)
{
    struct setup_snapshot now;
    return files.inspect(&sys, &image_object, &now) == PORT_OK && matching(&now, s);
}

/* Save both images the way the engine does before a step, then leave the
 * old image live. MoveFileEx is present unless the system is NT 3.1 or the
 * case removes it. */
static int arrange(enum setup_os os, int move_ex_present)
{
    int saved;
    ZeroMemory(&sys, sizeof(sys));
    sys.family = SETUP_NT34;
    sys.os = os;
    sys.os_major = os == OS_NT40 ? 4 : 3;
    sys.fs = FS_FAT;
    have_setter = 1;
    lstrcpyA(sys.system_root, "C:\\WIN");
    lstrcpyA(sys.record_dir, "C:\\WIN\\RDCHID\\Record");
    lstrcpyA(sys.package_dir, "D:\\PKG\\NT");
    have_move_ex = os != OS_NT31;
    ZeroMemory(&image_object, sizeof(image_object));
    image_object.kind = OBJ_FILE;
    lstrcpyA(image_object.name, "System32\\Drivers\\RDCTOUCH.SYS");
    absent_image.presence = STATE_ABSENT;
    real_fill_files(&sys, &files);
    real_fill_stores(&sys, &stores);
    reset_volume();
    put(target_file, 0x50, 12, 2000);
    if (files.inspect(&sys, &image_object, &new_image) != PORT_OK ||
        !save_image(&sys, &image_object, &new_image))
        return 0;
    put(target_file, 0x20, 9, 1000);
    saved = files.inspect(&sys, &image_object, &old_image) == PORT_OK &&
            save_image(&sys, &image_object, &old_image) && !matching(&old_image, &new_image);
    have_move_ex = move_ex_present;
    return saved;
}

/* Stages, interruption proofs and the temporaries named after them. */
static int clean_siblings(void)
{
    return !count_suffix(".OLD") && !count_suffix(".NEW") && !count_suffix(".TMP") &&
           !count_suffix(".RPL") && !count_suffix("$");
}

/* Another writer swaps the live image just before it is opened for delete. */
static void swap_before_unlink(const char *path)
{
    if (!lstrcmpiA(path, target_file)) {
        before_open = NULL;
        put(target_file, 0x70, 7, 3000);
    }
}

/* Another writer places a file in the empty name before publication. */
static void appear_before_publish(const char *from, const char *to)
{
    if (!lstrcmpiA(to, target_file) && suffix(from, ".NEW")) {
        before_rename = NULL;
        put(target_file, 0x70, 7, 3000);
    }
}

/* The run ends between the unlink and the publication. */
static void cut_before_publish(const char *from, const char *to)
{
    if (!lstrcmpiA(to, target_file) && suffix(from, ".NEW")) {
        before_rename = NULL;
        longjmp(cut_point, 1);
    }
}

/* Another writer replaces the folder of a leftover temporary before it is
 * opened for delete. A folder that is held open cannot be renamed. */
static int folder_replaced;
static void replace_folder(const char *path)
{
    struct node *folder = find("C:\\WIN\\System32\\Drivers");
    if (suffix(path, "$") && folder && !opened((int)(folder - nodes))) {
        before_open = NULL;
        put(path, 0x70, 5, 3000);
        folder_replaced = 1;
    }
}

static struct setup_step step;

/* The saved plan names the step, as APPLY writes it before the step. */
static int plan_step(const struct setup_snapshot *expected, const struct setup_snapshot *intended)
{
    static struct setup_saved_plan saved;
    const unsigned off = offsetof(struct setup_saved_plan, checksum);
    const unsigned start = off + sizeof(saved.checksum);
    const unsigned char *bytes = (const unsigned char *)&saved;
    const DWORD zero = 0;
    unsigned extent;
    ZeroMemory(&step, sizeof(step));
    step.action = STEP_WRITE;
    step.object = image_object;
    step.expected = step.inverse = step.first_original = *expected;
    step.intended = *intended;
    ZeroMemory(&saved, sizeof(saved));
    saved.version = SETUP_PLAN_FORMAT;
    saved.length = sizeof(saved);
    saved.transaction = 3;
    saved.serial = ++temp_serial;
    saved.plan.count = 1;
    saved.steps[0] = step;
    extent = offsetof(struct setup_saved_plan, steps) + sizeof(saved.steps[0]);
    saved.checksum = ~crc(crc(crc(MAXDWORD, bytes, off), &zero, sizeof(zero)),
                          bytes + start, extent - start);
    return store_write(&sys, STORE_PLAN, &saved, sizeof(saved)) == PORT_OK;
}

/* Close the plan as APPLY does after commit or rollback. */
static int close_plan(void)
{
    return stores.erase(&sys, STORE_PLAN) == PORT_OK;
}

/* Lose the journal's saved copy of an image. */
static int unsave(const struct setup_snapshot *image)
{
    char saved[SETUP_ROOT];
    if (!backup_path(&sys, image, saved) || !find(saved))
        return 0;
    fs_delete(saved);
    return !find(saved);
}

/* Damage the data of the journal's saved copy of an image. */
static int spoil(const struct setup_snapshot *image)
{
    char saved[SETUP_ROOT];
    struct node *n;
    if (!backup_path(&sys, image, saved))
        return 0;
    n = find(saved);
    if (!n || !n->size)
        return 0;
    n->data[n->size - 1] ^= 1;
    return 1;
}

static unsigned legacy_routes(enum setup_os os, int move_ex_present)
{
    unsigned failed = 0;
    struct setup_snapshot foreign;

    /* Upgrade: the planner's present-to-present write. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_OK ||
        !live_is(&new_image) || !close_plan() || !clean_siblings())
        failed |= 0x1;

    /* Uninstall: the undo plan's delete of the image. */
    if (!plan_step(&new_image, &absent_image) ||
        files.replace_checked(&sys, &image_object, &absent_image, &new_image) != PORT_OK ||
        !live_is(&absent_image) || !close_plan() || !clean_siblings())
        failed |= 0x2;

    /* Rollback of a first placement: place, then the present-to-absent inverse. */
    if (!plan_step(&absent_image, &new_image) ||
        files.replace_checked(&sys, &image_object, &new_image, &absent_image) != PORT_OK ||
        !live_is(&new_image) ||
        files.replace_checked(&sys, &image_object, &absent_image, &new_image) != PORT_OK ||
        !live_is(&absent_image) || !close_plan() || !clean_siblings())
        failed |= 0x4;

    /* A swap before the checked open is refused and left in place. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    before_open = swap_before_unlink;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_CONFLICT ||
        before_open || files.inspect(&sys, &image_object, &foreign) != PORT_OK ||
        matching(&foreign, &old_image) || matching(&foreign, &new_image))
        failed |= 0x8;
    put(target_file, 0x20, 9, 1000);
    before_open = swap_before_unlink;
    if (files.replace_checked(&sys, &image_object, &absent_image, &old_image) != PORT_CONFLICT ||
        before_open || !live_is(&foreign))
        failed |= 0x10;

    /* A file that appears in the empty name is kept; the stage stays. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    before_rename = appear_before_publish;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_CONFLICT ||
        before_rename || !live_is(&foreign) || count_suffix(".NEW") != 1)
        failed |= 0x20;

    /* An interruption with the name empty: the plan-bound proof and stage
     * qualify it, and recovery in either direction publishes; closing the
     * plan removes the proof and the stage it did not publish. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    before_rename = cut_before_publish;
    if (!setjmp(cut_point)) {
        files.replace_checked(&sys, &image_object, &new_image, &old_image);
        failed |= 0x40;
    }
    ZeroMemory(handles, sizeof(handles));
    if (!live_is(&absent_image) || count_suffix(".NEW") != 1 ||
        stores.file_intermediate(&sys, &step, &absent_image) != PORT_OK ||
        files.replace_checked(&sys, &image_object, &new_image, &absent_image) != PORT_OK ||
        !live_is(&new_image) || !close_plan() || !clean_siblings())
        failed |= 0x40;
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    before_rename = cut_before_publish;
    if (!setjmp(cut_point)) {
        files.replace_checked(&sys, &image_object, &new_image, &old_image);
        failed |= 0x80;
    }
    ZeroMemory(handles, sizeof(handles));
    if (stores.file_intermediate(&sys, &step, &absent_image) != PORT_OK ||
        files.replace_checked(&sys, &image_object, &old_image, &absent_image) != PORT_OK ||
        !live_is(&old_image) || !close_plan() || !clean_siblings())
        failed |= 0x80;

    /* A verified stage an earlier attempt of this plan left is reused; a
     * foreign file under the stage name holds the replacement. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    {
        struct route_bind bind;
        char stage[SETUP_ROOT];
        if (bind_step(&sys, &image_object, &new_image, &old_image, &bind) != PORT_OK ||
            !stage_path(&image_object, &bind, target_file, stage)) {
            failed |= 0x100;
        } else {
            put(stage, 0x70, 7, 3000);
            if (files.replace_checked(&sys, &image_object, &new_image, &old_image) !=
                PORT_CONFLICT || !live_is(&old_image) || !find(stage) ||
                find(stage)->data[0] != 0x70)
                failed |= 0x100;
            fs_delete(stage);
            put(stage, 0x50, 12, 2000);
            fs_set_attrs(stage, FILE_ATTRIBUTE_ARCHIVE);
            /* Only the proof and the publication are renamed; the stage is not
             * written again. */
            renames = 0;
            if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_OK ||
                !live_is(&new_image) || renames != 2 || !close_plan() || !clean_siblings())
                failed |= 0x100;
        }
    }

    /* After a completed upgrade, the inverse restores the old image and
     * retirement and plan close leave no copy behind. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_OK ||
        files.replace_checked(&sys, &image_object, &old_image, &new_image) != PORT_OK ||
        !live_is(&old_image) || !close_plan() || !clean_siblings())
        failed |= 0x200;
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_OK ||
        stores.retire(&sys, NULL, 0) != PORT_OK || !live_is(&new_image) || !close_plan() ||
        !clean_siblings())
        failed |= 0x400;

    /* Without the saved copy a rollback could not restore the image, so
     * neither an upgrade nor a removal changes anything. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image) || !unsave(&old_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_PENDING ||
        !live_is(&old_image) || !clean_siblings())
        failed |= 0x800;
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &absent_image) ||
        !unsave(&old_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &absent_image, &old_image) != PORT_PENDING ||
        !live_is(&old_image) || !clean_siblings())
        failed |= 0x1000;
    /* A damaged copy is no copy. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image) || !spoil(&old_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &new_image, &old_image) != PORT_PENDING ||
        !live_is(&old_image) || !clean_siblings())
        failed |= 0x2000;
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &absent_image) || !spoil(&old_image))
        return 0x80000000U;
    if (files.replace_checked(&sys, &image_object, &absent_image, &old_image) != PORT_PENDING ||
        !live_is(&old_image) || !clean_siblings())
        failed |= 0x4000;

    /* The folder of a leftover temporary is held while the file goes. */
    if (!arrange(os, move_ex_present) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    {
        struct route_bind bind;
        char stage[SETUP_ROOT], temp[SETUP_ROOT];
        if (bind_step(&sys, &image_object, &new_image, &old_image, &bind) != PORT_OK ||
            !stage_path(&image_object, &bind, target_file, stage) || !temp_name(stage, temp))
            return 0x80000000U;
        put(temp, 0x50, 5, 2000);
        folder_replaced = 0;
        before_open = replace_folder;
        if (!close_plan() || folder_replaced || !clean_siblings())
            failed |= 0x8000;
        before_open = NULL;
    }
    return failed;
}

/* Without the native setter the route holds pending and changes nothing,
 * whatever error code an earlier call left. */
static unsigned missing_setter(void)
{
    unsigned failed;
    if (!arrange(OS_NT35, 1) || !plan_step(&old_image, &new_image))
        return 0x80000000U;
    have_setter = 0;
    stale_error = ERROR_ALREADY_EXISTS;
    failed = files.replace_checked(&sys, &image_object, &new_image, &old_image) ==
             PORT_PENDING && live_is(&old_image) && clean_siblings() ? 0 : 0x1000000;
    stale_error = 0;
    have_setter = 1;
    return failed;
}

/* NT 3.1 first placement keeps a file that appeared. */
static unsigned nt31_first_placement(void)
{
    if (!arrange(OS_NT31, 0))
        return 0x80000000U;
    fs_delete(target_file);
    if (!plan_step(&absent_image, &new_image))
        return 0x80000000U;
    before_rename = appear_before_publish;
    return files.replace_checked(&sys, &image_object, &new_image, &absent_image) ==
           PORT_CONFLICT && !before_rename && find(target_file) &&
           find(target_file)->data[0] == 0x70 ? 0 : 0x2000000;
}

static int same_list(const DWORD *a, const DWORD *b)
{
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (a[i] != b[i])
            return 0;
    return 1;
}

/* The shell list keeps two validated slots written in place. A write cut on
 * NT 3.1 leaves the earlier list readable and no staged file, a later write
 * recovers the torn slot, and erasure leaves neither slot. */
static unsigned shell_list_slots(void)
{
    DWORD a[8], b[8], c[8], out[8];
    unsigned failed = 0, i;
    if (!arrange(OS_NT31, 0))
        return 0x80000000U;
    for (i = 0; i < 8; ++i) {
        a[i] = i;
        b[i] = 100 + i;
        c[i] = 200 + i;
    }
    if (real_shell_record(&sys, out, sizeof(out), 0) != PORT_NO_CHANGE ||
        real_shell_record(&sys, a, sizeof(a), 1) != PORT_OK ||
        real_shell_record(&sys, b, sizeof(b), 1) != PORT_OK ||
        real_shell_record(&sys, out, sizeof(out), 0) != PORT_OK || !same_list(out, b))
        failed |= 0x4000000;
    cut_write_leaf = "SHELL0.BIN";
    if (!setjmp(cut_point)) {
        real_shell_record(&sys, c, sizeof(c), 1);
        failed |= 0x4000000;
    }
    cut_write_leaf = NULL;
    if (real_shell_record(&sys, out, sizeof(out), 0) != PORT_OK || !same_list(out, b) ||
        count_suffix(".TMP") || count_suffix(".NEW"))
        failed |= 0x8000000;
    if (real_shell_record(&sys, c, sizeof(c), 1) != PORT_OK ||
        real_shell_record(&sys, out, sizeof(out), 0) != PORT_OK || !same_list(out, c))
        failed |= 0x8000000;
    /* A damaged newer slot falls back to the earlier list. */
    for (i = 0; i < NODES; ++i)
        if (nodes[i].used && suffix(nodes[i].path, "SHELL0.BIN"))
            nodes[i].data[0] ^= 1;
    if (real_shell_record(&sys, out, sizeof(out), 0) != PORT_OK || !same_list(out, b))
        failed |= 0x8000000;
    if (real_shell_record(&sys, out, sizeof(out), -1) != PORT_OK ||
        count_suffix("SHELL0.BIN") || count_suffix("SHELL1.BIN") ||
        real_shell_record(&sys, out, sizeof(out), 0) != PORT_NO_CHANGE)
        failed |= 0x10000000;
    return failed;
}

/* The removal of the installed program while it runs, as when NT 4.0 starts
 * it to finish that removal. */
static unsigned running_program(void)
{
    static const char program[] = "C:\\WIN\\RDCHID\\SETUP.EXE";
    unsigned failed = 0, i;
    int os31;
    for (i = 0; i < 3; ++i) {
        os31 = i == 2;
        if (!arrange(os31 ? OS_NT31 : OS_NT40, !os31))
            return 0x80000000U;
        lstrcpyA(image_object.name, "RDCHID\\SETUP.EXE");
        put(program, 0x20, 9, 1000);
        have_move_ex = 1;
        if (files.inspect(&sys, &image_object, &old_image) != PORT_OK ||
            !save_image(&sys, &image_object, &old_image))
            return 0x80000000U;
        if (!plan_step(&old_image, &absent_image))
            return 0x80000000U;
        running_file = program;
        refuse_at_restart = i == 1;
        at_restart[0] = 0;
        if (i != 1) {
            if (files.replace_checked(&sys, &image_object, &absent_image, &old_image) !=
                PORT_OK || !live_is(&absent_image) || !find(at_restart) ||
                strncmp(at_restart, "C:\\WIN\\RDC", 10) || find(program))
                failed |= os31 ? 0x4 : 0x1;
        } else if (files.replace_checked(&sys, &image_object, &absent_image, &old_image) !=
                   PORT_PENDING || !live_is(&old_image) || at_restart[0]) {
            failed |= 0x2;
        }
        running_file = NULL;
        refuse_at_restart = 0;
    }
    return failed;
}

static const struct {
    unsigned bits;
    const char *name;
} cases[] = {
    { 0x001, "upgrade" }, { 0x002, "uninstall" }, { 0x004, "first-placement-rollback" },
    { 0x008, "swap-before-replacement" }, { 0x010, "swap-before-removal" },
    { 0x020, "appearing-file-kept" }, { 0x040, "interrupted-forward" },
    { 0x080, "interrupted-reverse" }, { 0x100, "stage-reuse" },
    { 0x200, "inverse-after-upgrade" }, { 0x400, "retirement" },
    { 0x800, "unsaved-upgrade-held" },
    { 0x1000, "unsaved-removal-held" },
    { 0x2000, "damaged-copy-upgrade-held" }, { 0x4000, "damaged-copy-removal-held" },
    { 0x8000, "temporary-folder-held" }
};

static unsigned failures;

static void failed_case(const char *row, const char *name)
{
    printf("FAIL %s %s\n", row, name);
    ++failures;
}

static void report(const char *row, unsigned failed)
{
    unsigned i;
    if (failed & 0x80000000U)
        failed_case(row, "arrange");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        if (failed & cases[i].bits)
            failed_case(row, cases[i].name);
}

int main(void)
{
    unsigned failed;
    report("nt40", legacy_routes(OS_NT40, 1));
    report("nt31", legacy_routes(OS_NT31, 0));
    if (missing_setter())
        failed_case("nt35", "missing-setter");
    if (nt31_first_placement())
        failed_case("nt31", "first-placement-keeps-appearing-file");
    failed = shell_list_slots();
    if (failed & 0x80000000U)
        failed_case("nt31", "shell-list-arrange");
    if (failed & 0x4000000)
        failed_case("nt31", "shell-list-read-back");
    if (failed & 0x8000000)
        failed_case("nt31", "shell-list-earlier-slot-kept");
    if (failed & 0x10000000)
        failed_case("nt31", "shell-list-erased");
    failed = running_program();
    if (failed & 0x80000000U)
        failed_case("nt40", "running-program-arrange");
    if (failed & 0x1)
        failed_case("nt40", "running-program-removed");
    if (failed & 0x2)
        failed_case("nt40", "running-program-kept-where-no-restart-delete");
    if (failed & 0x4)
        failed_case("nt31", "running-program-removed");
    printf("tfileswap done: %u failures\n", failures);
    return failures != 0;
}
