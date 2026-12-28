/*
 * twproto.h - the interface between TOUCHWIN's drivers and its control program (TWCTL.EXE,
 * TWCTL16.EXE): the same structures on every system, carried by
 *   Windows 2000 and later   HID feature reports of TOUCHWIN.SYS's vendor collection
 *                            (Usage Page FF54h, Usage 57h): report F0h the status (struct
 *                            tw_info, 64 bytes), F1h a command (struct tw_cmd), F2h the
 *                            contacts now (struct tw_touch)
 *   Windows NT 3.1 - 4.0     DeviceIoControl on \\.\TOUCHWIN (TWNT.SYS): IOCTL_TW_INFO,
 *                            IOCTL_TW_CMD, IOCTL_TW_TOUCH
 *   Windows 95 / 98 / ME     DeviceIoControl on \\.\TOUCHWIN.VXD: TW_DIOC_INFO, TW_DIOC_CMD,
 *                            TW_DIOC_TOUCH
 *   Windows 3.x              the VxD's protected mode API (TOUCHWIN.386, device id 3D3Ch):
 *                            AX = 1 info, AX = 2 command, AX = 3 contacts, ES:BX the structure
 * The contacts (struct tw_touch) feed TWCTL's helper: the visual feedback and, before Windows 7,
 * WM_TOUCH / WM_GESTURE for the windows of TWTOUCH.DLL.
 *
 * Copyright (C) 2026 ages2001. GPL-2.0-only.
 */
#ifndef TWPROTO_H
#define TWPROTO_H

#include "twcore.h"

#define TW_MAGIC        0x4E495754UL        /* 'TWIN' */
#define TW_VXD_ID       0x3D3C              /* TOUCHWIN.386 / TOUCHWIN.VXD device id */

/* tw_info.flags */
#define TWI_NATIVE      0x01                /* the device is left to Windows' touch support */
#define TWI_CALIB       0x02                /* reserved legacy calibration flag */
#define TWI_DEVICE      0x04                /* a touch device is there */
#define TWI_MODESET     0x08                /* its Device Mode was set to multi-input */
#define TWI_USBWIN      0x10                /* Windows 3.x / 9x / NT 3.x-4.0: USBWIN's hook is there */
#define TWI_SERIAL      0x20                /* a serial touch screen (Serial=): app, maxc 1, pid its TW_SER_* */

#pragma pack(push, 2)
struct tw_info {                            /* 64 bytes */
    tw_u32 magic;
    tw_u8  vmaj, vmin;
    tw_u8  ndev;                            /* touch devices served */
    tw_u8  flags;                           /* TWI_* */
    tw_u16 vid, pid;                        /* the first device */
    tw_u8  app;                             /* its TW_APP_* */
    tw_u8  maxc;                            /* Contact Count Maximum, 0 unknown */
    tw_u8  state;                           /* gesture engine state (TWS_*) */
    tw_u8  rawdown;                         /* a finger touches now */
    tw_u16 rawx, rawy;                      /* oriented in mode 0, source coordinates in mode 2 */
    tw_u16 scrx, scry;                      /* ... and calibrated (the screen, 0 - 65535) */
    tw_u32 frames, taps, dbltaps, holds, twotaps, drags, scrolls, zooms, notches, rawseq;
};

#define TWC_SETCFG      1                   /* use cfg now (the program keeps it in INI / registry) */
#define TWC_CALIB_ON    2                   /* retired calibration operation */
#define TWC_CALIB_OFF   3                   /* retired calibration operation */
#define TWC_RELOAD      4                   /* read the settings again (registry / SYSTEM.INI) */
#define TWC_GETCFG      5                   /* (NT / 9x / 3.x) the settings in use into cfg */
#define TWC_MARK        6                   /* the driver logs "touchwin: test window ready" (QEMU tests) */
#define TWC_LOG         7                   /* the driver logs cfg's bytes as text (TWCTL's helper; tests) */

#define TW_MAXTOUCH     10
#define TWT_DOWN        0x01                /* tw_tpoint.flags: touching */
struct tw_tpoint {                          /* 8 bytes */
    tw_u16 id;                              /* the contact's id (stays while it touches) */
    tw_u8  flags;                           /* TWT_* */
    tw_u8  rsv;
    tw_u16 x, y;                            /* the screen, 0 - 65535 (calibrated) */
};
struct tw_touch {                           /* 108 bytes */
    tw_u32 magic;
    tw_u16 seq;                             /* frames so far (wraps) */
    tw_u8  n;                               /* contacts in p[] */
    tw_u8  state;                           /* gesture engine state (TWS_*) */
    tw_u16 px, py;                          /* the pointer (screen, 0 - 65535) */
    tw_u16 hold;                            /* press and hold: 0 - 1000 of the time, while a still finger waits */
    tw_u16 evseq;                           /* gesture events so far: ev, evn, evact, evx, evy the last one */
    tw_u8  ev, evn;                         /* TWE_*, its fingers */
    tw_u16 evx, evy;
    tw_u8  evact;                           /* TWE_MULTI: the TWA_* done */
    tw_u8  flags;                           /* TWI_* */
    tw_u32 time;                            /* the driver's ms clock now */
    struct tw_tpoint p[TW_MAXTOUCH];
};
void tw_touch_fill(struct tw_touch *t, const struct tw_engine *e, tw_u32 now);

struct tw_cmd {                             /* 52 bytes */
    tw_u32 magic;
    tw_u8  op;                              /* TWC_* */
    tw_u8  rsv[3];
    struct tw_config cfg;
};
#pragma pack(pop)

/* Windows NT 3.1 - 4.0: CTL_CODE(FILE_DEVICE_UNKNOWN, 0x8C0 / 0x8C1, METHOD_BUFFERED, FILE_ANY_ACCESS) */
#define IOCTL_TW_INFO   0x00223300UL
#define IOCTL_TW_CMD    0x00223304UL
#define IOCTL_TW_TOUCH  0x00223308UL
/* Windows 95 / 98 / ME DeviceIoControl codes of the VxD */
#define TW_DIOC_INFO    0x7701
#define TW_DIOC_CMD     0x7702
#define TW_DIOC_TOUCH   0x7703

/* Windows 2000 and later: the vendor collection's feature reports */
#define TW_REPID_INFO   0xF0
#define TW_REPID_CMD    0xF1
#define TW_REPID_TOUCH  0xF2

#endif
