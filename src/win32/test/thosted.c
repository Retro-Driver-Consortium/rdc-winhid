/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of hosted.c: the device lines of Windows NT 3.1 to 4.0, against
 * control objects held in memory. */
#include "client.h"
#include "calcli/calstat.h"
#include "../../wdm/pad/rdcupbr.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
static int pad_object, screen_object, open_handles, status_fails;
static XP_BRIDGE bridge;
static DWORD bridge_bytes = sizeof(XP_BRIDGE);
static int bridge_fails;
static struct rdch_st_row rows[4];
static unsigned row_count;
static char output[512];

static void check(int ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", what);
    }
}

void (*cf_device_seen)(const struct cf_seen *);
static int seen_count;

static void see(const struct cf_seen *seen)
{
    if (!strcmp(seen->cls, "HIDClass") && seen->state == CF_STATE_UNKNOWN) ++seen_count;
}

void cf_text(struct cf_output *o, const char *text)
{
    (void)o;
    strcat(output, text);
}

static HANDLE WINAPI mock_create(LPCSTR path, DWORD access, DWORD share,
                                 LPSECURITY_ATTRIBUTES security, DWORD creation, DWORD flags,
                                 HANDLE pattern)
{
    (void)security; (void)flags; (void)pattern;
    check(!access && creation == OPEN_EXISTING && share == (FILE_SHARE_READ | FILE_SHARE_WRITE),
          "the objects are opened without any access, beside their other users");
    if (!strcmp(path, "\\\\.\\RdcUsbPad") && pad_object) {
        ++open_handles;
        return (HANDLE)1;
    }
    if (!strcmp(path, "\\\\.\\RdcTouch") && screen_object) {
        ++open_handles;
        return (HANDLE)2;
    }
    return INVALID_HANDLE_VALUE;
}

static BOOL WINAPI mock_close(HANDLE handle)
{
    (void)handle;
    --open_handles;
    return TRUE;
}

static BOOL WINAPI mock_control(HANDLE handle, DWORD code, LPVOID in, DWORD in_size, LPVOID out,
                                DWORD out_size, LPDWORD got, LPOVERLAPPED overlapped)
{
    struct rdch_st_state state;

    (void)in; (void)in_size;
    /* The joystick table and the screens' Status, and nothing that waits or
     * takes anything from another program. */
    check(!overlapped && ((handle == (HANDLE)1 && code == IOCTL_RDCUPAD_BRIDGE) ||
                          (handle == (HANDLE)2 && code == RDCHCTL_STATUS)),
          "only the two reading requests");
    if (handle == (HANDLE)1) {
        check(out_size >= sizeof(bridge), "room for the table");
        memcpy(out, &bridge, sizeof(bridge));
        *got = bridge_bytes;
        return !bridge_fails;
    }
    /* The answer the driver builds, by its own code. */
    rdch_st_init(&state, 0);
    check(!rdch_st_update(&state, rows, row_count), "a row the driver could send");
    *got = rdch_st_answer(&state, 1, out, out_size);
    return !status_fails;
}

/* calstat.c's decoder, without the rest of that file. */
int cal_status_decode(struct cal_status *status, const rdch_u8 *bytes, unsigned size)
{
    struct rdch_st_reply reply;
    unsigned i;

    if (!rdch_st_decode(&reply, bytes, size)) return 0;
    for (i = 0; i < reply.count; ++i) status->rows[i] = reply.rows[i];
    status->count = reply.count;
    return 1;
}

#define CreateFileA mock_create
#define CloseHandle mock_close
#define DeviceIoControl mock_control
#include "../hosted.c"

static const char *list(void)
{
    struct cf_output o = { 0 };

    output[0] = 0;
    cf_hosted_devices(&o);
    check(!open_handles, "every object is closed again");
    return output;
}

static void screen_row(unsigned kind, unsigned state, unsigned reason)
{
    memset(rows, 0, sizeof(rows));
    rows[0].id = 1;
    rows[0].generation = 1;
    rows[0].kind = (rdch_u16)kind;
    rows[0].state = state;
    rows[0].reason = reason;
    row_count = 1;
}

int main(void)
{
    bridge.Size = sizeof(bridge);
    bridge.Version = XP_BR_VERSION;
    check(!*list(), "nothing attached, no line");
    pad_object = 1;
    check(!*list(), "a game pad driver without a pad gives no line");
    bridge.Pad[3].Present = 1;
    check(!strcmp(list(), "USB game pad - driver: RDCUPAD\r\n"), "a game pad has its line");
    seen_count = 0;
    cf_device_seen = see;
    check(!*list() && seen_count == 1, "the Devices list is given the pad and no line");
    cf_device_seen = NULL;
    bridge_fails = 1;
    check(!*list(), "a failed table read gives no line");
    bridge_fails = 0;
    bridge_bytes = 4;
    check(!*list(), "a short table gives no line");
    bridge_bytes = sizeof(bridge);
    bridge.Version = XP_BR_VERSION + 1;
    check(!*list(), "another table version gives no line");
    bridge.Version = XP_BR_VERSION;
    pad_object = 0;
    screen_object = 1;
    row_count = 0;
    check(!*list(), "a touch driver without a screen gives no line");
    screen_row(RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT, 0);
    check(!strcmp(list(), "USB touch screen - driver: RDCTOUCH\r\n"), "a screen has its line");
    screen_row(RDCH_ST_KIND_PEN, RDCH_ST_S_PRESENT, 0);
    check(!*list(), "a pen alone is no touch screen");
    screen_row(RDCH_ST_KIND_SCREEN, 0, 0);
    check(!*list(), "a screen that is not present gives no line");
    screen_row(RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
               RDCH_ST_R_BINDING_REFUSED);
    check(!*list(), "a refused screen gives no line");
    screen_row(RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
               RDCH_ST_R_DEVICE_FAULT);
    check(!*list(), "a screen that is gone or did not start gives no line");
    screen_row(RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT, 0);
    status_fails = 1;
    check(!*list(), "a failed Status gives no line");
    status_fails = 0;
    pad_object = 1;
    check(!strcmp(list(), "USB game pad - driver: RDCUPAD\r\n"
                          "USB touch screen - driver: RDCTOUCH\r\n"), "both, one line each");
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
