/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A kind gets a line only where its driver's own answer shows that a device
 * is there; a driver that is merely installed or once loaded gets none. A USB
 * touch pad has no such answer: rdcutpad.sys keeps its control object after
 * the last pad has gone. */
#include "hosted.h"
#include "calcli/calstat.h"
#include "../wdm/pad/rdcupbr.h"

static void line(struct cf_output *o, const char *name, const char *driver)
{
    if (cf_device_seen) {
        struct cf_seen seen = { 0 };
        seen.name = name;
        seen.cls = "HIDClass";
        seen.service = driver;
        seen.provider = "";
        seen.filters = "";
        seen.keyed = 1;
        seen.state = CF_STATE_UNKNOWN;
        cf_device_seen(&seen);
        return;
    }
    cf_text(o, name);
    cf_text(o, " - driver: ");
    cf_text(o, driver);
    cf_text(o, "\r\n");
}

static HANDLE open_control(const char *path)
{
    return CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
}

/* rdcupad.sys's joystick table (record 0037) holds a pad from its start to its
 * stop or surprise removal, and a wireless receiver's only while a controller
 * is on. The object itself lasts longer, so it says nothing. Reading the
 * table changes nothing. */
static int game_pad(void)
{
    XP_BRIDGE bridge;
    HANDLE device = open_control("\\\\.\\RdcUsbPad");
    DWORD got = 0;
    unsigned i;
    int there = 0;

    if (device == INVALID_HANDLE_VALUE) return 0;
    if (DeviceIoControl(device, IOCTL_RDCUPAD_BRIDGE, NULL, 0, &bridge, sizeof(bridge), &got,
                        NULL) &&
        got == sizeof(bridge) && bridge.Size == sizeof(bridge) && bridge.Version == XP_BR_VERSION)
        for (i = 0; i < XP_BR_SLOTS; ++i)
            if (bridge.Pad[i].Present) there = 1;
    CloseHandle(device);
    return there;
}

/* rdctouch.sys names its screens in its Status answer, the one the Devices
 * page reads for its Status lines too. A screen that was unplugged or did not
 * start shows a device fault until it is removed. */
static int touch_screen(void)
{
    BYTE bytes[RDCH_ST_MAX_BLOCK];
    struct cal_status *status;
    HANDLE device;
    DWORD got = 0;
    unsigned i;
    int there = 0;

    device = open_control("\\\\.\\RdcTouch");
    if (device == INVALID_HANDLE_VALUE) return 0;
    status = GlobalAlloc(GPTR, sizeof(*status));
    if (status &&
        DeviceIoControl(device, RDCHCTL_STATUS, NULL, 0, bytes, sizeof(bytes), &got, NULL) &&
        cal_status_decode(status, bytes, got))
        for (i = 0; i < status->count; ++i)
            if (status->rows[i].kind == RDCH_ST_KIND_SCREEN &&
                (status->rows[i].state & RDCH_ST_S_PRESENT) &&
                !(status->rows[i].reason &
                  (RDCH_ST_R_DEVICE_FAULT | RDCH_ST_R_BINDING_REFUSED)))
                there = 1;
    if (status) GlobalFree(status);
    CloseHandle(device);
    return there;
}

void cf_hosted_devices(struct cf_output *o)
{
    if (game_pad()) line(o, "USB game pad", "RDCUPAD");
    if (touch_screen()) line(o, "USB touch screen", "RDCTOUCH");
}
