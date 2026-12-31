/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHCTL_H
#define RDCHCTL_H

/* Record 0007, section 8.4. Device type 8D42h, METHOD_BUFFERED.
 * Set level, mouse grab 809h and touch command 811h use FILE_WRITE_ACCESS.
 * Get version returns version ((major << 8) | minor) and RDCHCAP_* in
 * the first two little-endian dwords, followed by RDCH_DRV_* (rdchdiag.h)
 * if the caller supplies space for a third dword. RDCPS2.SYS on NT 3.1
 * to 4.0 adds a fourth, the RDCH_PORT_* it serves in this boot.
 * Set level and Get snapshot take one input dword (level or device index).
 * PM/V86 function 0 returns version, capabilities and driver code in
 * EAX, ECX and EDX. Functions 30h to 34h use the same buffer for input
 * and output and return bytes written with carry clear, or a retry
 * size with carry set, in EAX.
 * Other errors return FFFFFFFFh with carry set. A header-only answer
 * returns the header length and stores the full answer size in the header. */
#define RDCHCTL_GET_VERSION      0x8d422000UL
#define RDCHCTL_GET_DIAGNOSTICS  0x8d422004UL
#define RDCHCTL_GET_LOG          0x8d422008UL
#define RDCHCTL_LIST_DEVICES     0x8d42200cUL
#define RDCHCTL_SET_LEVEL        0x8d42a010UL
#define RDCHCTL_GET_SNAPSHOT     0x8d422014UL
/* 806h to 808h: for the NT agent RDCHMON.EXE (FILE_ANY_ACCESS,
 * METHOD_BUFFERED), defined by the NT drivers; RDCHID.VXD refuses them. */
#define RDCHCTL_WHEEL_WAIT       0x8d422018UL
#define RDCHCTL_MOUSE_WAIT       0x8d42201cUL
#define RDCHCTL_MOUSE_CAPTURE    0x8d422020UL
/* 809h: NT mouse grab (FILE_WRITE_ACCESS, METHOD_BUFFERED). */
#define RDCHCTL_MOUSE_GRAB       0x8d42a024UL
/* Record 0002, section 26.1 defines the serial module's wire contract for
 * 810h to 813h, including get-config at 813h. RDCHID.VXD serves these
 * requests while the serial module is available for I/O. */
#define RDCHCTL_TOUCH_810        0x8d422040UL
#define RDCHCTL_TOUCH_811        0x8d42a044UL
#define RDCHCTL_TOUCH_812        0x8d422048UL
#define RDCHCTL_TOUCH_813        0x8d42204cUL
/* Record 0013, section 3.2. 815h is reserved for Wait (record 0014),
 * and 81Dh for the pad policy. */
#define RDCHCTL_STATUS           0x8d422050UL
#define RDCHCTL_CAL_BEGIN        0x8d42a058UL
#define RDCHCTL_CAL_READ         0x8d42a05cUL
#define RDCHCTL_CAL_END          0x8d42a060UL
#define RDCHCTL_CAL_SAVE         0x8d42a064UL
#define RDCHCTL_CAL_IDENTITY     0x8d42a068UL
#define RDCHCTL_CAL_STREAM       0x8d42a06cUL
#define RDCHCTL_CAL_APPLY        0x8d42a070UL
/* Record 0047: the newest input of each device, for a program that shows it. */
#define RDCHCTL_LIVE             0x8d422078UL
/* Record 0048: read the settings again. */
#define RDCHCTL_RELOAD           0x8d42a07cUL

/* The device answered at the start and its Windows class driver is connected. */
#define RDCH_PORT_KEYBOARD       0x00000001UL
#define RDCH_PORT_POINTER        0x00000002UL
/* The touch pad says that it can also be reached over SMBus. */
#define RDCH_PAD_SMBUS           0x00000004UL
/* The pad came back from SMBus and does not answer yet. */
#define RDCH_PAD_LOST            0x00000008UL

#define RDCHCAP_PS2              0x00000001UL
#define RDCHCAP_SMBUS            0x00000002UL
#define RDCHCAP_I2C_HID          0x00000004UL
#define RDCHCAP_POINTER_DELIVER  0x00000008UL
#define RDCHCAP_USB_TOUCH        0x00000010UL
#define RDCHCAP_SERIAL_TOUCH     0x00000020UL
#define RDCHCAP_GET_LOG          0x00000100UL
#define RDCHCAP_GET_DIAGNOSTICS  0x00000200UL
#define RDCHCAP_LIST_DEVICES     0x00000400UL
#define RDCHCAP_GET_SNAPSHOT     0x00000800UL
#define RDCHCAP_SET_LEVEL        0x00001000UL
/* Record 0016, section 5.1. */
#define RDCHCAP_SNAPSHOT_DETAIL  0x00002000UL
#define RDCHCAP_WHEEL_WAIT       0x00010000UL
#define RDCHCAP_MOUSE_WAIT       0x00020000UL
#define RDCHCAP_MOUSE_CAPTURE    0x00040000UL
#define RDCHCAP_TOUCH_FUNCTIONS  0x00080000UL   /* 810h to 813h */
#define RDCHCAP_WHEEL_ZOOM 0x00100000UL   /* 806h carries zoom detents */
#define RDCHCAP_STATUS           0x00200000UL
/* Bit 22 is reserved. */
#define RDCHCAP_CALIB            0x00800000UL
#define RDCHCAP_STREAM_CHECK     0x01000000UL
#define RDCHCAP_PAD_POLICY       0x02000000UL
#define RDCHCAP_INI_GATE         0x04000000UL
#define RDCHCAP_LIVE             0x08000000UL
#define RDCHCAP_RELOAD           0x10000000UL
#define RDCHCAP_VALID            0x80000000UL

#define RDCHAPI_GET_DIAGNOSTICS  0x30
#define RDCHAPI_GET_LOG          0x31
#define RDCHAPI_LIST_DEVICES     0x32
#define RDCHAPI_SET_LEVEL        0x33
#define RDCHAPI_GET_SNAPSHOT     0x34
#define RDCHAPI_TOUCH_35         0x35
#define RDCHAPI_TOUCH_36         0x36
#define RDCHAPI_TOUCH_37         0x37
#define RDCHAPI_STATUS           0x38
#define RDCHAPI_CAL_BEGIN        0x39
#define RDCHAPI_CAL_READ         0x3a
#define RDCHAPI_CAL_END          0x3b
#define RDCHAPI_CAL_SAVE         0x3c
#define RDCHAPI_CAL_IDENTITY     0x3d
#define RDCHAPI_CAL_STREAM       0x3e
#define RDCHAPI_DOS_PROBE        0x3f
#define RDCHAPI_CAL_APPLY        0x40
#define RDCHAPI_INI_GATE         0x42

#define RDCH_RESULT_REFUSED_ROUTE 10

#endif
