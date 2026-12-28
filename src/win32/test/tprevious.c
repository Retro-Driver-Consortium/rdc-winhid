/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "client.h"

struct cf_app app;
static BYTE large[RDCH_SN_MAX], small[RDCH_SN_MAX];
static DWORD large_bytes, small_bytes, bound;
static unsigned requests[2], lists;

static void check(int ok, const char *expression)
{
    if (!ok) {
        printf("FAIL %s\n", expression);
        exit(1);
    }
}
#define CHECK(e) check(!!(e), #e)

static DWORD load(const char *name, BYTE *data, DWORD cap)
{
    FILE *file = fopen(name, "rb");
    DWORD count;
    CHECK(file);
    count = (DWORD)fread(data, 1, cap, file);
    CHECK(fgetc(file) == EOF && !ferror(file));
    CHECK(fclose(file) == 0);
    return count;
}

int cf_ioctl(DWORD code, const DWORD *index, void *out, DWORD cap, DWORD *got)
{
    struct rdch_evidence row;
    if (code == RDCHCTL_LIST_DEVICES) {
        CHECK(!index && cap >= 2 * RDCH_EV_SIZE && !lists++);
        memset(&row, 0, sizeof(row));
        row.function = RDCH_FN_USB_TOUCH;
        row.index = 41;
        rdch_evidence_write(out, &row);
        row.index = 42;
        rdch_evidence_write((BYTE *)out + RDCH_EV_SIZE, &row);
        *got = 2 * RDCH_EV_SIZE;
        return 1;
    }
    CHECK(code == RDCHCTL_GET_SNAPSHOT && index && cap == bound);
    CHECK(*index == 41 || *index == 42);
    ++requests[*index - 41];
    /* RDCTOUCH supplies the blocks. Adapt only its envelope for the VxD
     * reader and the two enumerated indexes in this fixture. */
    *got = *index == 41 ? large_bytes : small_bytes;
    CHECK(*got <= cap);
    memcpy(out, *index == 41 ? large : small, *got);
    rdch_put32((BYTE *)out + 12, RDCH_DRV_VXD);
    rdch_put32((BYTE *)out + 16, *index);
    if (*index == 41 && bound == RDCH_SN_MAX)
        rdch_put32((BYTE *)out + 8, bound + 1);
    return 1;
}

int cf_join(char *out, const char *folder, const char *file)
{
    if (strlen(folder) + strlen(file) + 2 > CF_PATH) return 0;
    sprintf(out, "%s\\%s", folder, file);
    return 1;
}

HANDLE cf_output_file(const char *path, DWORD disposition)
{
    return CreateFileA(path, GENERIC_WRITE, 0, NULL, disposition, 0, NULL);
}

int cf_file_write(void *file, const void *bytes, unsigned count)
{
    DWORD written;
    return WriteFile(file, bytes, count, &written, NULL) && written == count;
}

int cf_finish(HANDLE file, int result)
{
    return CloseHandle(file) ? result : CF_FAILED;
}

int cf_read_settings(struct cf_output *out)
{
    cf_text(out, "Settings\r\n");
    return !out->failed;
}

void cf_private_text(struct cf_output *out, const char *text, unsigned n,
                     const struct cf_private_paths *paths)
{
    (void)out; (void)text; (void)n; (void)paths;
    CHECK(0);
}

int cf_docs(char *out) { (void)out; return 0; }
void cf_zero(void *out, unsigned n) { memset(out, 0, n); }
const char *cf_path_next(const char *p) { return p + 1; }
int cf_save_report(const char *path, const char *origin, DWORD disposition)
{
    (void)path; (void)origin; (void)disposition;
    CHECK(0);
    return CF_FAILED;
}

static void result_path(char *path, const char *folder, const char *extension)
{
    WIN32_FIND_DATAA data;
    HANDLE search;
    char pattern[CF_PATH];
    CHECK(cf_join(pattern, folder, extension));
    search = FindFirstFileA(pattern, &data);
    if (search == INVALID_HANDLE_VALUE) {
        path[0] = 0;
        return;
    }
    CHECK(cf_join(path, folder, data.cFileName));
    CHECK(!FindNextFileA(search, &data) && FindClose(search));
}

int main(int argc, char **argv)
{
    char path[CF_PATH];
    BYTE output[RDCH_SN_MAX];
    DWORD size;
    CHECK(argc == 3);
    bound = (DWORD)atoi(argv[1]);
    CHECK(bound == 4096 || bound == RDCH_SN_MAX);
    large_bytes = load("snapshot-header.bin", large, sizeof(large));
    small_bytes = load("snapshot-complete.bin", small, sizeof(small));
    CHECK(large_bytes == RDCH_SN_SIZE && rdch_get32(large + 8) > 4096);
    CHECK(small_bytes <= 4096);
    CHECK(CreateDirectoryA(argv[2], NULL));
    app.vxd = 1;
    app.caps = RDCHCAP_LIST_DEVICES | RDCHCAP_GET_SNAPSHOT;
    CHECK(cf_snapshots(argv[2], NULL, 0) == CF_INCOMPLETE);
    CHECK(lists == 1 && requests[0] == 1 && requests[1] == 1);
    result_path(path, argv[2], "*.R0");
    CHECK(!path[0]);
    result_path(path, argv[2], "*.S0");
    if (bound == 4096) {
        CHECK(!path[0]);
    } else {
        size = load(path, output, sizeof(output) - 1);
        output[size] = 0;
        CHECK(strstr((char *)output, "Driver device index: 41"));
        CHECK(strstr((char *)output, "Incomplete: the snapshot needs 16385 bytes."));
    }
    result_path(path, argv[2], "*.S1");
    size = load(path, output, sizeof(output) - 1);
    output[size] = 0;
    CHECK(strstr((char *)output, "Driver device index: 42"));
    CHECK(strstr((char *)output, "Skipped unknown block: 10"));
    result_path(path, argv[2], "*.R1");
    size = load(path, output, sizeof(output));
    CHECK(size > RDCH_SN_SIZE && rdch_get32(output + 16) == 42);
    result_path(path, argv[2], "*.SET");
    CHECK(path[0]);
    puts("PASS previous client bounded save and unknown blocks");
    return 0;
}
