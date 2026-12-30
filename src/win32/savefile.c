/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A save over a file that is there: written beside it, flushed by the caller,
 * then put in its place, so that the old file is whole until the new one is.
 * ReplaceFile where Windows has it, else a move, on Windows 95 and NT 3.1 up. */
#include <windows.h>
#include "client.h"

#ifndef ERROR_UNABLE_TO_MOVE_REPLACEMENT
#define ERROR_UNABLE_TO_MOVE_REPLACEMENT 1176L
#endif
#ifndef ERROR_UNABLE_TO_MOVE_REPLACEMENT_2
#define ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 1177L
#endif

typedef BOOL (WINAPI *replace_fn)(LPCSTR, LPCSTR, LPCSTR, DWORD, LPVOID, LPVOID);

/* Where to write a save of path: temp is a new file beside it, or empty for
 * a new name or a device, which are written directly. 0 when the save cannot
 * be made. */
int cf_save_beside(const char *path, char temp[CF_PATH])
{
    char folder[CF_PATH];
    HANDLE file;
    DWORD type, length;
    temp[0] = 0;
    /* What would refuse to be written over is not replaced either. */
    file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        /* Anything else is for the write itself to meet. */
        type = GetLastError();
        return type != ERROR_ACCESS_DENIED && type != ERROR_SHARING_VIOLATION;
    }
    type = GetFileType(file);
    CloseHandle(file);
    if (type != FILE_TYPE_DISK) return 1;
    length = (DWORD)(cf_basename(path) - path);
    /* A stream of a file (name:stream) has no folder of its own. */
    if (length > 2 && path[length - 1] == ':') return 1;
    if (length + 2 > sizeof(folder)) return 0;
    CopyMemory(folder, path, length);
    lstrcpyA(folder + length, ".");
    if (GetTempFileNameA(folder, "rdc", 0, temp)) return 1;
    temp[0] = 0;
    return 0;
}

/* The written file takes the place of path, or goes after a failed save. */
int cf_save_place(const char *temp, const char *path, int result)
{
    char old[CF_PATH], folder[CF_PATH];
    replace_fn replace;
    DWORD length, error;
    if (!temp[0]) return result;
    if (result != CF_FAILED) {
        /* Windows 2000 and later keep the old file's rights and streams. */
        replace = (replace_fn)GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "ReplaceFileA");
        if (replace) {
            if (replace(path, temp, NULL, 0, NULL, NULL)) return result;
            error = GetLastError();
            /* Only these two say that the old name is gone or can be. The
             * new file then stays also where it cannot take the name. */
            if (error == ERROR_UNABLE_TO_MOVE_REPLACEMENT ||
                error == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2) {
                if (MoveFileA(temp, path)) return result;
                if (GetFileAttributesA(path) == (DWORD)-1) return CF_FAILED;
            }
            /* Any other failure keeps the old file and is one of the save.
             * Where Windows only has the name, the moves below serve. */
            if (error != ERROR_CALL_NOT_IMPLEMENTED) {
                DeleteFileA(temp);
                return CF_FAILED;
            }
        }
        if (MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) return result;
        /* Windows 95 to Me have no replacing move: the old file steps aside
         * and comes back where the new one does not take its name. */
        length = (DWORD)(cf_basename(temp) - temp);
        CopyMemory(folder, temp, length);
        lstrcpyA(folder + length, ".");
        if (GetLastError() == ERROR_CALL_NOT_IMPLEMENTED &&
            GetTempFileNameA(folder, "rdc", 0, old) && DeleteFileA(old) &&
            MoveFileA(path, old)) {
            if (MoveFileA(temp, path)) {
                DeleteFileA(old);
                return result;
            }
            /* Where it cannot come back either, both stay. */
            if (!MoveFileA(old, path))
                return CF_FAILED;
        }
    }
    DeleteFileA(temp);
    return CF_FAILED;
}
