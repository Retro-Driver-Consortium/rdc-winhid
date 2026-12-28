/*
 * i2chid.h - HID client lifecycle.
 */
#ifndef I2CHID_H
#define I2CHID_H

#include "usbos.h"
#include "i2cbus.h"

typedef int (*HID_MODE_FN)(void *Context, UCHAR Id, const UCHAR *Report, ULONG Length);
void *HidExtTouchStart(const UCHAR *Desc, ULONG Length,
                       HID_MODE_FN SetMode, void *Context, int *Status);
void *HidExtI2cPointerStart(const UCHAR *Desc, ULONG Length, HID_MODE_FN SetMode, void *Context,
                           const HID_MOUSE_LAYOUT *Layout, const HID_MOUSE_LAYOUT *Layout2,
                           int *Status, UCHAR *TouchOn, UCHAR *Kinds, UCHAR *ManualOff);
unsigned HidExtTouchScreenContacts(void *Handle);
#ifdef RDC_NT_STATUS
ULONG NtStatusConsoleEpoch(ULONG *Session);
void HidExtReportEpoch(void *Handle, const UCHAR *Rep, ULONG Len, ULONG Epoch);
ULONG HidExtTouchStatus(void *Handle, USHORT Kind);
#endif
void HidExtTouchReset(void *Handle);
struct tw_frame;
void *HidExtI2cFramesStart(void);
void HidExtTouchFrame(void *Handle, const struct tw_frame *Frame, ULONG Epoch);
void HidExtTouchFallback(void *Handle, const HID_MOUSE_LAYOUT *Layout,
                         const HID_MOUSE_LAYOUT *Layout2);

#ifdef RDC_NT_CAL
struct _NT_CAL_START;
struct rdch_st_row;
/* Calibration of the touch engine behind a handle (record 0013). */
void HidExtCalStart(void *Handle, const struct _NT_CAL_START *Start);
void HidExtCalStop(void *Handle);
void HidExtCalRow(void *Handle, struct rdch_st_row *Row);
/* The image's ACPI controller path of an attached target (section 7.4): its
 * length, 0 when the firmware does not identify it, below 0 to ask again. */
int HidiControllerPath(void *Context, int Controller, UCHAR Address, char *Path, int Capacity);
#endif

#ifdef PLAT_HIDI_WDM
int I2cHidConnect(const I2C_BUS *Interface, int Controller, int Candidate, void *Context);
BOOLEAN I2cHidHasPad(void *Context);
void I2cHidCapabilities(void *Context, BOOLEAN *Keyboard, BOOLEAN *Mouse);
void I2cHidDeviceSleep(void *Context);
void I2cHidDeviceWake(void *Context);
void I2cHidDisconnect(void *Context, BOOLEAN PowerDown);
void WdmHidKeyboard(void *Context, const USB_KEY_EVENT *Events, ULONG Count);
void WdmHidMouse(void *Context, const USB_MOUSE_EVENT *Event);
#endif

BOOLEAN I2cHidEnabled(void);
int I2cHidStart(const I2C_BUS *Bus);
void I2cHidService(void);
void I2cHidStop(void);
void I2cHidClientSuspend(void);
void I2cHidClientResume(void);
int I2cHidDescribeDevice(int Index, char *Buf, int Size);
BOOLEAN I2cHidDeviceInfo(int Index, UCHAR *Kind, char *Name, int NameSize,
                         char *Detail, int DetailSize);
#endif
