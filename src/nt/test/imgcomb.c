/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Combined-image fixture for the pad interface test. */
#include "ntdrv.h"
#include "platimg.h"
#include "platver.h"
#include "smbtp.h"
#include "platsmb.h"
#include "i2cctrl.h"

static const NT_INPUT_OPS InputOps = {
    NtPs2SetLeds, NtPs2SetTypematic, NtPs2MouseWheel, NtPs2MouseButtons,
    HidSetLeds, HidSetTypematic, HidMouseHasWheel, HidMouseButtons
};

static void Init(PDRIVER_OBJECT Drv)
{
    NTSTATUS st;

    NtInputRegisterOps(&InputOps);
    st = NtInputCreate(Drv);

    if (!NT_SUCCESS(st)) {
        /* Without a usable input port the i8042 stays with i8042prt. */
        UsbLog(LOG_ERR, "no input port (%x): the i8042 stays with i8042prt\n", st);
    }
    PlatScan(Drv, TRUE);
    I2cHidInit();                       /* also finds ACPI-only controllers */
    SmbusHoldDirectProbe(NtI8042prtActive());
    NtSmbClaimInit(Drv);
    SmbusInit();                        /* hosts and pads that already answer */
    if (NT_SUCCESS(st)) {
        SmbusSetPs2GiveBack(NtPs2SmbusGiveBack);
        NtPs2SetSmbusTakeOver(SmbusTouchpadTakeOver);
        NtPs2Init();                    /* includes the SMBus pad take-over */
    }
}

static void Service(BOOLEAN Boot)
{
    HidService();
    I2cControllerService();
    I2cHidService();
    SmbusService();
    if (!Boot) {
#ifndef USB_WDM
        NtClockCheck();
#endif
        NtPs2Service();
        NtInputService();
    }
}

static void Poll(void)
{
    HidTick();
    NtPs2Poll();
}

static void Shutdown(void)
{
    I2cHidShutdown();
    SmbusShutdown();
#ifdef PLAT_SMB_LEGACY
    NtSmbShutdown();
#endif
}

const PLAT_IMAGE PlatImage = {
    PLAT_IMAGE_NAME, PLAT_FILE_VERSION_STRING, PLAT_SERVICE_NAME,
    NULL, NULL,                         /* anonymous shutdown device */
    Init, Service, Poll,
    NULL, NULL,                         /* NT 3.1-4.0 has no host sleep path */
    Shutdown, NtInputIoctl, NULL
};
