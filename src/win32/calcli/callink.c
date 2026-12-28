/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "callink.h"

/* WINWDM record 0029 and vmm-gateway.md, version 1. */
#define CAL_WK_VERSION 0x83372800UL
#define CAL_WK_OPEN    0x83372804UL
#define CAL_WK_CLOSE   0x83372808UL

static int hosted_95(enum cal_source source)
{
    return source == CAL_USB && app.vxd &&
           app.os.dwMajorVersion == 4 && app.os.dwMinorVersion == 0;
}

static HANDLE gateway_open(DWORD access)
{
    static const char name[] = "RdcTouch";
    BYTE request[4 + sizeof name], version[16];
    DWORD got, error;
    HANDLE handle = CreateFileA("\\\\.\\WDMKIT", 0, 0, NULL, OPEN_EXISTING, 0, NULL);

    if (handle == INVALID_HANDLE_VALUE) return handle;
    cf_zero(version, sizeof version);
    rdch_put32(request, access);
    CopyMemory(request + 4, name, sizeof name);
    if (!DeviceIoControl(handle, CAL_WK_VERSION, NULL, 0, version, sizeof version, &got, NULL)) {
        error = GetLastError();
    } else if (got != sizeof version || rdch_get32(version) != 1) {
        error = ERROR_NOT_SUPPORTED;
    } else {
        if (DeviceIoControl(handle, CAL_WK_OPEN, request, sizeof request, NULL, 0, &got, NULL))
            return handle;
        error = GetLastError();
    }
    CloseHandle(handle);
    SetLastError(error);
    return INVALID_HANDLE_VALUE;
}

void cal_device_close(enum cal_source source, HANDLE handle)
{
    DWORD got;
    if (handle == INVALID_HANDLE_VALUE) return;
    if (hosted_95(source))
        DeviceIoControl(handle, CAL_WK_CLOSE, NULL, 0, NULL, 0, &got, NULL);
    CloseHandle(handle);
}

HANDLE cal_device_open(enum cal_source source, int write)
{
    static const char *const paths[] = {
        "\\\\.\\RDCHID", "\\\\.\\RDCPS2", "\\\\.\\RDCSMB",
        "\\\\.\\RDCHIDI", "\\\\.\\RdcTouch", "\\\\.\\RDCTSER"
    };
    DWORD access = write ? GENERIC_WRITE : 0;
    DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;

    if (source != CAL_USB && (source == CAL_VXD) != app.vxd) {
        SetLastError(ERROR_NOT_SUPPORTED);
        return INVALID_HANDLE_VALUE;
    }
    if (source == CAL_SERIAL) {
        if (app.os.dwMajorVersion >= 5) return cal_pipe_open();
        SetLastError(ERROR_NOT_SUPPORTED);
        return INVALID_HANDLE_VALUE;
    }
    if (hosted_95(source)) return gateway_open(access);
    /* The VxD uses its DIOC open path and ignores NT access bits. */
    if (source == CAL_VXD) {
        access = 0;
        share = 0;
    }
    return CreateFileA(paths[source], access, share, NULL, OPEN_EXISTING, 0, NULL);
}

static int device_call(void *ctx, rdch_u32 op, const rdch_u8 *in, unsigned size,
                       rdch_u8 *out, unsigned capacity, unsigned *written)
{
    DWORD got = 0;
    DWORD error;

    *written = 0;
    if (out) cf_zero(out, capacity);
    if (DeviceIoControl(*(HANDLE *)ctx, op, (void *)in, size, out, capacity, &got, NULL)) {
        *written = (unsigned)got;
        return CAL_OK;
    }
    error = GetLastError();
    switch (error) {
    case ERROR_ACCESS_DENIED: return CAL_UNAUTHORIZED;
    case ERROR_INSUFFICIENT_BUFFER:
    case ERROR_MORE_DATA: return CAL_SHORT;
    case ERROR_INVALID_PARAMETER: return CAL_MALFORMED;
    default: return CAL_UNSUPPORTED;
    }
}

void cal_device_link(struct cal_link *link, enum cal_source source, HANDLE *handle)
{
    link->ctx = handle;
    link->call = source == CAL_SERIAL ? cal_pipe_call : device_call;
}
