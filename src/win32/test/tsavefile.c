/* SPDX-License-Identifier: GPL-2.0-or-later */
/* savefile.c over real files, on a system with a replacing move and on one
 * without it (Windows 95 to Me). */
#include <stdio.h>
#include <string.h>
#include <windows.h>

static int no_replace, no_move;         /* no_move: which MoveFileA call fails */
static int no_more;                     /* and every one after it */
static unsigned moves;
static BOOL WINAPI test_replace(LPCSTR from, LPCSTR to, DWORD flags)
{
    if (no_replace) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }
    return MoveFileExA(from, to, flags);
}
static BOOL WINAPI test_move(LPCSTR from, LPCSTR to)
{
    ++moves;
    if (moves == (unsigned)no_move || (no_more && moves > (unsigned)no_move)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return MoveFileA(from, to);
}
static int half_replace;                /* ReplaceFile takes the old file and fails */
static DWORD refuses;                   /* ReplaceFile fails with this, and does nothing */
static BOOL WINAPI test_refuse(LPCSTR path, LPCSTR temp, LPCSTR backup, DWORD flags, LPVOID a, LPVOID b)
{
    (void)path; (void)temp; (void)backup; (void)flags; (void)a; (void)b;
    SetLastError(refuses);
    return FALSE;
}
static BOOL WINAPI test_half(LPCSTR path, LPCSTR temp, LPCSTR backup, DWORD flags, LPVOID a, LPVOID b)
{
    (void)temp; (void)backup; (void)flags; (void)a; (void)b;
    DeleteFileA(path);
    SetLastError(half_replace == 2 ? 1177 : 1176);
    return FALSE;
}

/* Without a replacing move there is no ReplaceFile either. */
static FARPROC WINAPI test_symbol(HMODULE module, LPCSTR name)
{
    if (half_replace) return (FARPROC)test_half;
    if (refuses) return (FARPROC)test_refuse;
    return no_replace ? NULL : GetProcAddress(module, name);
}
#define GetProcAddress test_symbol
#define MoveFileExA test_replace
#define MoveFileA test_move
#include "../savefile.c"
#undef GetProcAddress
#undef MoveFileExA
#undef MoveFileA

const char *cf_basename(const char *path)
{
    const char *name = path;
    for (; *path; ++path)
        if (*path == '\\' || *path == '/' || *path == ':') name = path + 1;
    return name;
}

static int failed;
static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL %s\n", what);
        ++failed;
    }
}

static void put(const char *path, const char *text)
{
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD n;
    WriteFile(file, text, lstrlenA(text), &n, NULL);
    CloseHandle(file);
}

static int holds(const char *path, const char *text)
{
    char got[16];
    DWORD n = 0;
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ReadFile(file, got, sizeof(got) - 1, &n, NULL);
    CloseHandle(file);
    got[n] = 0;
    return !strcmp(got, text);
}

/* Whether one of the files the save made holds this. */
static int beside_holds(const char *text)
{
    WIN32_FIND_DATAA found;
    HANDLE list = FindFirstFileA("rdc*.tmp", &found);
    int is = 0;
    if (list == INVALID_HANDLE_VALUE) return 0;
    do is |= holds(found.cFileName, text); while (FindNextFileA(list, &found));
    FindClose(list);
    return is;
}

static int left_over(void)
{
    WIN32_FIND_DATAA found;
    HANDLE list = FindFirstFileA("rdc*.tmp", &found);
    if (list == INVALID_HANDLE_VALUE) return 0;
    FindClose(list);
    return 1;
}

int main(void)
{
    char temp[CF_PATH];
    HANDLE held;

    for (no_replace = 0; no_replace < 2; ++no_replace) {
        put("save.txt", "old");
        check(cf_save_beside("save.txt", temp) && temp[0], "a file there is saved beside");
        put(temp, "new");
        check(holds("save.txt", "old"), "the old file is whole during the write");
        moves = 0;
        check(cf_save_place(temp, "save.txt", CF_DONE) == CF_DONE && holds("save.txt", "new") &&
              !left_over(), "the new file takes its place");
        check(cf_save_beside("save.txt", temp) && temp[0], "saved beside again");
        put(temp, "half");
        check(cf_save_place(temp, "save.txt", CF_FAILED) == CF_FAILED && holds("save.txt", "new") &&
              !left_over(), "a failed save leaves the old file");
    }
    /* A stream beside the text stays where Windows has ReplaceFile (NTFS). */
    no_replace = 0;
    put("save.txt", "old");
    put("save.txt:note", "kept");
    if (holds("save.txt:note", "kept")) {
        cf_save_beside("save.txt", temp);
        put(temp, "new");
        check(cf_save_place(temp, "save.txt", CF_DONE) == CF_DONE && holds("save.txt", "new") &&
              holds("save.txt:note", "kept"), "the replaced file keeps its streams");
    }
    /* ReplaceFile gives up with the old file gone already. */
    half_replace = 1;
    put("save.txt", "old");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    moves = 0;
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_DONE && holds("save.txt", "new") &&
          !left_over(), "the new file takes the name ReplaceFile left");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    moves = 0;
    no_move = 1;
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_FAILED && holds(temp, "new"),
          "where it cannot, the only copy stays");
    no_move = 0;
    DeleteFileA(temp);
    /* The same where it says that the old file has another name now. */
    half_replace = 2;
    put("save.txt", "old");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_DONE && holds("save.txt", "new") &&
          !left_over(), "the new file takes the name also then");
    half_replace = 0;
    /* Any other failure keeps the old file and fails the save. */
    refuses = 1175;                     /* ERROR_UNABLE_TO_REMOVE_REPLACED */
    put("save.txt", "old");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_FAILED && holds("save.txt", "old") &&
          !left_over(), "a refused replacement keeps the old file");
    /* A Windows that only has the name. */
    refuses = ERROR_CALL_NOT_IMPLEMENTED;
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_DONE && holds("save.txt", "new") &&
          !left_over(), "where ReplaceFile is not there the move serves");
    refuses = 0;
    put("save.txt", "old");
    put("save.txt:note", "kept");
    check(cf_save_beside("save.txt:note", temp) && !temp[0], "a stream is written directly");
    /* Without a replacing move, the new file does not take the name. */
    no_replace = 1;
    put("save.txt", "old");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    moves = 0;
    no_move = 2;
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_FAILED && holds("save.txt", "old") &&
          !left_over(), "the old file comes back");
    cf_save_beside("save.txt", temp);
    put(temp, "new");
    moves = 0;
    no_more = 1;
    check(cf_save_place(temp, "save.txt", CF_DONE) == CF_FAILED && holds(temp, "new") &&
          beside_holds("old"), "where it cannot, the old and the new file both stay");
    no_more = 0;
    {
        WIN32_FIND_DATAA found;
        HANDLE list = FindFirstFileA("rdc*.tmp", &found);
        do DeleteFileA(found.cFileName); while (FindNextFileA(list, &found));
        FindClose(list);
    }
    put("save.txt", "old");
    no_move = 0;
    no_replace = 0;
    DeleteFileA("save.txt");
    check(cf_save_beside("save.txt", temp) && !temp[0], "a new name is written directly");
    check(cf_save_beside("NUL", temp) && !temp[0], "a device is written directly");
    put("save.txt", "old");
    SetFileAttributesA("save.txt", FILE_ATTRIBUTE_READONLY);
    check(!cf_save_beside("save.txt", temp) && !temp[0], "a read-only file is not replaced");
    SetFileAttributesA("save.txt", FILE_ATTRIBUTE_NORMAL);
    held = CreateFileA("save.txt", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(!cf_save_beside("save.txt", temp), "a file in use is not replaced");
    CloseHandle(held);
    DeleteFileA("save.txt");
    printf("save beside: %d failed\n", failed);
    return failed != 0;
}
