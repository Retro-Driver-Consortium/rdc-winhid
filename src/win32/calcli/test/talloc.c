/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "../calstore.h"
#include "../calmain.h"
#include "rdchbind.h"
#include "../../test/inventory-alloc.inc"

static unsigned device_opens;
static DWORD device_error = ERROR_FILE_NOT_FOUND;
static int device_there;
static unsigned status_flags;

static HANDLE no_device(enum cal_source source, int write)
{
    (void)source;
    (void)write;
    ++device_opens;
    if (device_there) return (HANDLE)1;
    SetLastError(device_error);
    return INVALID_HANDLE_VALUE;
}

static void no_close(enum cal_source source, HANDLE handle)
{
    (void)source;
    (void)handle;
}

static LONG WINAPI binding_open(HKEY root, LPCSTR path, DWORD options, REGSAM access, PHKEY key)
{
    (void)root;
    (void)path;
    (void)options;
    (void)access;
    *key = (HKEY)1;
    return ERROR_SUCCESS;
}

static LONG WINAPI binding_enum(HKEY key, DWORD index, LPSTR name, LPDWORD length,
                                LPDWORD reserved, LPSTR type, LPDWORD type_size, PFILETIME time)
{
    (void)key;
    (void)reserved;
    (void)type;
    (void)type_size;
    (void)time;
    if (index) return ERROR_NO_MORE_ITEMS;
    strcpy(name, "binding");
    *length = 7;
    return ERROR_SUCCESS;
}

static LONG WINAPI binding_close(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

/* The suite runs unattended: a message is counted, not shown. */
static unsigned messages;
static int WINAPI no_box(HWND owner, LPCSTR text, LPCSTR title, UINT style)
{
    (void)owner;
    (void)title;
    (void)style;
    if (!strcmp(text, "Calibration is unavailable for this touch screen.")) ++messages;
    return IDOK;
}

#define MessageBoxA no_box
#define GlobalAlloc inventory_alloc
#define GlobalFree inventory_free
#define cal_device_open no_device
#define cal_device_close no_close
#define cal_status_read listed_status
struct cal_status;
int listed_status(struct cal_status *, enum cal_source, HANDLE *);
#define RegOpenKeyExA binding_open
#define RegEnumKeyExA binding_enum
#define RegCloseKey binding_close
#include "../calmain.c"
#undef GlobalAlloc
#undef GlobalFree

int listed_status(struct cal_status *status, enum cal_source source, HANDLE *handle)
{
    (void)source;
    (void)handle;
    status->flags = (rdch_u16)status_flags;
    status->count = 0;
    return 1;
}

static unsigned failures;

/* Whether a census that met this may say that there is no touch screen. */
static void census_case(int there, DWORD error, unsigned flags, int partial, const char *name)
{
    static struct cal_choice rows[CAL_MAX_CHOICES];

    device_there = there;
    device_error = error;
    status_flags = flags;
    census(rows, NULL);
    if (census_partial != partial) {
        ++failures;
        printf("FAIL %s\n", name);
    } else printf("PASS %s\n", name);
}

static void fail_next(void)
{
    inventory_allocations = inventory_live = device_opens = 0;
    inventory_fail_at = 1;
}

static void expect(int ok, const char *name)
{
    inventory_fail_at = 0;
    if (!ok || inventory_allocations != 1 || inventory_live || device_opens) {
        ++failures;
        printf("FAIL %s\n", name);
    } else printf("PASS %s\n", name);
}

int main(void)
{
    static struct cal_run run;
    static struct cal_store store;
    struct rdch_cal_record record = {0};
    struct cal_publish_context publish = { &run, &store, NULL };
    struct cal_args args = cal_parse("/RESET");
    rdch_u32 token = 0;
    HANDLE child;
    int result;

    app.device = INVALID_HANDLE_VALUE;
    fail_next();
    expect(!cal_has_offer(), "Calibration offer rows allocation");

    run.root = "fixture";
    strcpy(run.session.identity.binding, "binding");
    record.revision = 1;
    if (!rdch_cal_encode(store.attempted.record, RDCH_CAL_BYTES, &record)) return 1;
    store.attempted_valid = 1;

    fail_next();
    expect(authorize(&run, RDCH_CAP_RESET, store.attempted.record, &token) ==
           RDCH_REG_AUTH_UNKNOWN && !token, "Calibration authorization rows allocation");

    run.peer_count = 1;
    run.peer_rows[0].row.fit_required = 1;
    fail_next();
    expect(apply_peers(&publish) == CAL_INVALID, "Calibration peer rows allocation");
    run.peer_count = 0;

    fail_next();
    expect(transact(&run, args.command, 0) == CAL_FAIL, "Calibration transaction workspace allocation");

    child = (HANDLE)1;
    fail_next();
    result = run_command(args, &child, NULL, 0, NULL);
    expect(result == CAL_FAIL && !child, "Calibration command workspace allocation");

    child = (HANDLE)1;
    fail_next();
    messages = 0;
    result = cal_command_line("/RESET", &child);
    expect(result == CAL_FAIL && !child && messages == 1, "Calibration command rows allocation");

    census_case(0, ERROR_FILE_NOT_FOUND, 0, 0, "Census of absent drivers");
    census_case(0, ERROR_GEN_FAILURE, 0, 1, "Census of a driver that did not open");
    census_case(0, ERROR_ACCESS_DENIED, 0, 1, "Census of a refused driver");
    census_case(1, 0, 0, 0, "Census of whole lists");
    census_case(1, 0, RDCH_ST_F_WITHHELD, 1, "Census of a withheld list");
    census_case(1, 0, RDCH_ST_F_OVERFLOW, 1, "Census of a cut list");

    return failures != 0;
}
