/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "wizbrowse.h"

#define TEXT_SIZE 262144U

void wiz_copy(char *to, const char *from, unsigned size)
{
    unsigned i;

    for (i = 0; i + 1 < size && from[i]; ++i) to[i] = from[i];
    to[i] = 0;
}

/* The last backslash that is one: in Chinese, Japanese and Korean names the
 * second byte of a letter can look like it. NULL: none. */
static const char *last_slash(const char *path)
{
    const char *found = NULL;

    for (; *path; path = CharNextA(path))
        if (*path == '\\') found = path;
    return found;
}

static int ends_in_slash(const char *path)
{
    const char *s = last_slash(path);

    return s && !s[1];
}

int wiz_browse_depth(const struct wiz_browse *b)
{
    int n = 0;
    const char *s;

    for (s = b->base + 3; *s; s = CharNextA(s)) n += *s == '\\';
    return b->base[3] ? n + 1 : 0;
}

/* 0: the name does not fit; the path then ends early, still longer than any
 * folder Setup takes. */
static int below(char *path, const char *name, unsigned size)
{
    unsigned n = (unsigned)lstrlenA(path);

    if (!ends_in_slash(path) && n + 1 < size) {
        path[n++] = '\\';
        path[n] = 0;
    }
    wiz_copy(path + n, name, size - n);
    return n + (unsigned)lstrlenA(name) < size;
}

/* The way down to a row that is on it. */
static void way(const struct wiz_browse *b, int row, char *path)
{
    const char *s;

    for (s = b->base + 3; row && *s; s = CharNextA(s))
        if (*s == '\\' && !--row) break;
    wiz_copy(path, b->base, (unsigned)(s - b->base) + 1);
}

static int path_of(const struct wiz_browse *b, int row, char *path)
{
    int depth = wiz_browse_depth(b);

    if (row <= depth) {
        way(b, row, path);
        return 1;
    }
    wiz_copy(path, b->base, WIZ_LONG);
    return below(path, b->child[row - depth - 1], WIZ_LONG);
}

static void result(struct wiz_browse *b)
{
    path_of(b, b->chosen, b->result);
    if (b->name[0]) below(b->result, b->name, WIZ_LONG);
}

static void read_folders(struct wiz_browse *b)
{
    WIN32_FIND_DATAA found;
    HANDLE search;
    UINT mode;
    char all[WIZ_LONG + 4];
    int i, low, high;

    b->count = 0;
    b->used = 0;
    if (!b->text) return;
    lstrcpyA(all, b->base);
    if (!ends_in_slash(all)) lstrcatA(all, "\\");
    lstrcatA(all, "*.*");
    /* A disk that is not ready says nothing. */
    mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    search = FindFirstFileA(all, &found);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            unsigned length = (unsigned)lstrlenA(found.cFileName);

            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                !lstrcmpA(found.cFileName, ".") || !lstrcmpA(found.cFileName, "..")) continue;
            if (b->count == WIZ_FOLDERS || b->used + length + 1 > TEXT_SIZE) break;
            lstrcpyA(b->text + b->used, found.cFileName);
            for (low = 0, high = b->count; low < high; ) {
                i = (low + high) / 2;
                if (lstrcmpiA(b->child[i], b->text + b->used) > 0) high = i;
                else low = i + 1;
            }
            for (i = b->count; i > low; --i) b->child[i] = b->child[i - 1];
            b->child[i] = b->text + b->used;
            ++b->count;
            b->used += length + 1;
        } while (FindNextFileA(search, &found));
        FindClose(search);
    }
    SetErrorMode(mode);
}

static void open_path(struct wiz_browse *b, const char *path)
{
    wiz_copy(b->base, path, sizeof(b->base));
    read_folders(b);
    b->top = 0;
    wiz_browse_choose(b, wiz_browse_depth(b), WIZ_BROWSE_FIT);
}

static int is_folder(const char *path)
{
    UINT mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    DWORD what = GetFileAttributesA(path);

    SetErrorMode(mode);
    return what != 0xffffffffUL && (what & FILE_ATTRIBUTE_DIRECTORY);
}

void wiz_browse_disk(struct wiz_browse *b, char letter)
{
    char root[4];

    root[0] = letter;
    root[1] = ':';
    root[2] = '\\';
    root[3] = 0;
    open_path(b, root);
}

void wiz_browse_begin(struct wiz_browse *b, const char *path)
{
    DWORD drives = GetLogicalDrives();
    char root[4], from[WIZ_LONG];
    int i, n, known = 0;

    lstrcpyA(root, "A:\\");
    b->disks = 0;
    b->name[0] = 0;
    b->text = VirtualAlloc(NULL, TEXT_SIZE, MEM_COMMIT, PAGE_READWRITE);
    for (i = 0; i < 26; ++i) {
        root[0] = (char)('A' + i);
        if (!(drives & (1UL << i)) || GetDriveTypeA(root) != DRIVE_FIXED) continue;
        b->disk[b->disks++] = root[0];
        known |= (path[0] & ~32) == root[0];
    }
    wiz_copy(from, path, sizeof(from));
    if (!known || from[1] != ':' || from[2] != '\\') {
        wiz_browse_disk(b, (char)(b->disks ? b->disk[0] : 'C'));
        return;
    }
    from[0] = (char)(from[0] & ~32);
    /* The nearest folder there is; what is not there is the new name. */
    while (from[3] && ends_in_slash(from)) from[lstrlenA(from) - 1] = 0;
    while (from[3] && !is_folder(from)) {
        n = (int)(last_slash(from) - from) + 1;
        wiz_copy(b->name, path + n, sizeof(b->name));
        from[n > 3 ? n - 1 : 3] = 0;
    }
    open_path(b, from);
}

void wiz_browse_end(struct wiz_browse *b)
{
    if (b->text) VirtualFree(b->text, 0, MEM_RELEASE);
    b->text = NULL;
    b->count = 0;
}

int wiz_browse_rows(const struct wiz_browse *b)
{
    return wiz_browse_depth(b) + 1 + b->count;
}

const char *wiz_browse_name(const struct wiz_browse *b, int row, int *level)
{
    static char part[WIZ_LONG];
    int depth = wiz_browse_depth(b);
    const char *last;

    if (row > depth) {
        *level = depth + 1;
        return b->child[row - depth - 1];
    }
    *level = row;
    way(b, row, part);
    if (!row) return part;
    last = last_slash(part);
    return last ? last + 1 : part;
}

void wiz_browse_choose(struct wiz_browse *b, int row, int fit)
{
    int rows = wiz_browse_rows(b);

    if (row >= rows) row = rows - 1;
    b->chosen = row < 0 ? 0 : row;
    if (b->top > b->chosen) b->top = b->chosen;
    if (b->chosen >= b->top + fit) b->top = b->chosen - fit + 1;
    result(b);
}

void wiz_browse_open(struct wiz_browse *b)
{
    char path[WIZ_LONG];

    if (path_of(b, b->chosen, path)) open_path(b, path);
}

void wiz_browse_up(struct wiz_browse *b)
{
    int depth = wiz_browse_depth(b);

    if (b->chosen > depth) b->chosen = depth;
    else if (b->chosen) {
        --b->chosen;
        wiz_browse_open(b);
    }
    result(b);
}

void wiz_browse_named(struct wiz_browse *b, const char *name)
{
    wiz_copy(b->name, name, sizeof(b->name));
    result(b);
}

const char *wiz_browse_result(const struct wiz_browse *b)
{
    return b->result;
}
