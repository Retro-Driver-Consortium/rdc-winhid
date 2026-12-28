/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char root_path[] = "Software\\RDC\\WinHid\\Calibration";
static const char *const names[] = {"TouchCalData", "TouchCalBackup"};
static const char *const cases[] = {"absent", "canonical", "backup", "case-only", "damaged"};

static int seed(const char *path)
{
    char scenario[16], id[100], found[100];
    unsigned char bytes[76], readback[76];
    HKEY root, key;
    DWORD size, type, disposition;
    LONG status;
    unsigned i, mode, index;
    int selected, ok = 0;
    FILE *input = fopen(path, "rb");
    if (!input) return 1;
    i = fscanf(input, "%15s %99s", scenario, id);
    if (i != 2) {
        fclose(input);
        return 1;
    }
    for (mode = 0; mode < sizeof cases / sizeof cases[0]; ++mode)
        if (strcmp(scenario, cases[mode]) == 0) break;
    if (mode == sizeof cases / sizeof cases[0]) {
        fclose(input);
        return 1;
    }
    for (i = 0; mode && i < sizeof bytes; ++i) {
        unsigned byte;
        if (fscanf(input, "%2x", &byte) != 1) {
            fclose(input);
            return 1;
        }
        bytes[i] = (unsigned char)byte;
    }
    fclose(input);
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, root_path, 0, NULL, 0, KEY_ALL_ACCESS,
                        NULL, &root, &disposition) != ERROR_SUCCESS) return 1;
    status = RegOpenKeyExA(root, id, 0, KEY_READ, &key);
    if (status == ERROR_SUCCESS) RegCloseKey(key);
    if (status != ERROR_FILE_NOT_FOUND) goto close_root;
    if (!mode) {
        ok = 1;
        goto close_root;
    }
    if (RegCreateKeyExA(root, id, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, &disposition)
        != ERROR_SUCCESS) goto close_root;
    selected = mode == 2;
    if (disposition != REG_CREATED_NEW_KEY ||
        RegSetValueExA(key, names[selected], 0, REG_BINARY, bytes, sizeof bytes) != ERROR_SUCCESS ||
        RegFlushKey(key) != ERROR_SUCCESS) goto close_key;
    size = sizeof readback;
    if (RegQueryValueExA(key, names[selected], NULL, &type, readback, &size) != ERROR_SUCCESS ||
        type != REG_BINARY || size != sizeof bytes || memcmp(bytes, readback, sizeof bytes) != 0 ||
        RegQueryValueExA(key, names[!selected], NULL, NULL, NULL, NULL) != ERROR_FILE_NOT_FOUND)
        goto close_key;
    for (index = 0; ; ++index) {
        size = sizeof found;
        status = RegEnumKeyExA(root, index, found, &size, NULL, NULL, NULL, NULL);
        if (status != ERROR_SUCCESS) break;
        if (strcmp(found, id) == 0) {
            ok = 1;
            break;
        }
    }
close_key:
    RegCloseKey(key);
close_root:
    RegCloseKey(root);
    if (!ok) return 1;
    printf("E0 CAL seed %s %s %s", scenario, id, mode ? names[selected] : "none");
    for (i = 0; mode && i < sizeof bytes; ++i)
        printf("%s%02x", i ? "" : " ", (unsigned)readback[i]);
    puts("");
    return 0;
}

static int cursor(const char *label)
{
    POINT p;
    if (!GetCursorPos(&p)) return 1;
    printf("E0 CAL cursor %s %ld %ld %d %d\n", label, p.x, p.y,
           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    return 0;
}

static int snapshot(const char *folder)
{
    WIN32_FIND_DATAA entry;
    char path[MAX_PATH];
    HANDLE search;
    int ok = 1, count = 0;

    if (strlen(folder) + 14 >= sizeof path) return 1;
    sprintf(path, "%s\\*.R?", folder);
    search = FindFirstFileA(path, &entry);
    if (search == INVALID_HANDLE_VALUE) return 1;
    do {
        unsigned char row[32];
        unsigned i;
        size_t n;
        FILE *file;
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (strlen(entry.cFileName) != 11 || entry.nFileSizeHigh ||
            entry.nFileSizeLow > 16384) {
            ok = 0;
            break;
        }
        sprintf(path, "%s\\%s", folder, entry.cFileName);
        file = fopen(path, "rb");
        if (!file) {
            ok = 0;
            break;
        }
        printf("E0 CAL snapshot %s %lu\n", entry.cFileName, entry.nFileSizeLow);
        while ((n = fread(row, 1, sizeof row, file)) != 0) {
            printf("E0 CAL hex ");
            for (i = 0; i < n; ++i) printf("%02x", (unsigned)row[i]);
            puts("");
        }
        ok = !ferror(file);
        fclose(file);
        puts("E0 CAL snapshot-end");
        ++count;
    } while (ok && FindNextFileA(search, &entry));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = 0;
    FindClose(search);
    return !ok || !count;
}

int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    if (strcmp(argv[1], "seed") == 0) return seed(argv[2]);
    if (strcmp(argv[1], "cursor") == 0) return cursor(argv[2]);
    if (strcmp(argv[1], "snapshot") == 0) return snapshot(argv[2]);
    return 1;
}
