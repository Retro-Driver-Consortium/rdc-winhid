; SPDX-License-Identifier: GPL-2.0-or-later
; Match the C definitions in hidid.h.
%include "platfloor.inc"

HID_VXD_ID          equ 6D42h
%define HID_DDB_NAME 'RDCHID  '
HID_INIT_ORDER      equ 015000001h
HID_VERSION         equ 0100h
HID_POINTER_CLOSED  equ 6D428002h

; No released winhid predates W0, so these levels equal the first release's versions.
; Setup reads the DOS version at offset 4 of the INT 2Fh installation answer's control block.
HID_W0_LEVEL_DOS    equ 0121h
; Setup reads the 386 version in the DDB version bytes or PM function 0's answer.
HID_W0_LEVEL_386    equ 0100h

; First platform version whose capability word defines bit 4 (record 0017, section 4.1).
HID_PLAT_CAP_MIN_VERSION equ PLATFLOOR_BIT4
HID_PLAT_386_I2C_VERSION equ 0123h

HID_PLAT_ARRIVED    equ 0
HID_GET_VERSION     equ 1
HID_POINTER_DELIVER equ 2
HID_SCREEN_TOUCH       equ 3

HID_PM_MOUSE_ASYNC   equ 4D50h
HID_PM_MOUSE_PENDING equ 1
HID_MOUSE_PS2_READY  equ 2
HID_PS2_LEAVE_ALONE  equ 20h
HID_MOUSE_ROUTE_LOST equ 4
HID_MOUSE_KEYS       equ 5
HID_MOUSE_RAISED     equ 100h
HID_PM_MOUSE_KEYS    equ 4B59h
HID_PS2_STAND_IN     equ 0FFFCh
