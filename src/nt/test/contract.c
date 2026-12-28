/*
 * contract.c - the header-contract check of record 0002, section 8.
 *
 * It takes every symbol the modules expect (record 0002, section 2) and the
 * module entries the host calls, and binds each to its prototype exactly as
 * WINUSB 1.4 declares it: a function to a pointer with that prototype, a
 * variable to a pointer with that type.  Any mismatch is a compile error.
 *
 * Compiled with MSVC 6.0 in two modes (hosttest.py runs both):
 *   kernel  cl /c /W3 /WX /Gz /Zp8 -D_X86_=1 -Di386=1 -DSTD_CALL \
 *              -DCONDITION_HANDLING=1 -DNT_UP=1 -DNT_INST=0 -DWIN32=100 \
 *              -D_NT1X_=100 -DWINNT=1 -D_WIN32_WINNT=0x0400 \
 *              -DWIN32_LEAN_AND_MEAN=1 -DDBG=0 -DFPO=1
 *   harness cl /c /W3 /WX -DUSB_HARNESS
 * The include path is the staged src/nt/src; the kernel mode also has the
 * NT 4.0 DDK's inc and inc\ddk on it.
 *
 * The host headers also check the new declarations in both modes. Line numbers in the
 * comments are WINUSB 1.4's (the snapshot), not this repository's.
 */

#include "usbos.h"
#include "winusbnt.h"
#include "usbinput.h"
#include "smbtp.h"
#include "padif.h"
#include "platsmb.h"
#include "platpm.h"
#include "platimg.h"
#include "i2cctrl.h"
#include "i2chid.h"
#include "i2cif_query.h"
#include "gpio.h"

/* ------------------------------------------------------------------ */
/* OS services (usbos.h)                                                */
/* ------------------------------------------------------------------ */
void   *(*const p_OsAlloc)(ULONG Size) = OsAlloc;                    /* usbos.h:56 */
void    (*const p_OsFree)(void *Ptr) = OsFree;                       /* usbos.h:57 */
void    (*const p_OsStallUs)(ULONG Us) = OsStallUs;                  /* usbos.h:62 */
ULONG   (*const p_OsTimeMs)(void) = OsTimeMs;                        /* usbos.h:63 */
void    (*const p_OsSleepMs)(ULONG Ms) = OsSleepMs;                  /* usbos.h:64 */
ULONG   (*const p_OsPciRead)(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, int Size) = OsPciRead;  /* usbos.h:67 */
void    (*const p_OsPciWrite)(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off, ULONG Val, int Size) = OsPciWrite;  /* usbos.h:68 */
void   *(*const p_OsMapMmio)(UCHAR Bus, ULONG Phys, ULONG Len) = OsMapMmio;  /* usbos.h:71 */
void    (*const p_OsUnmapMmio)(void *Va, ULONG Len) = OsUnmapMmio;   /* usbos.h:72 */
UCHAR   (*const p_OsIn8)(ULONG Port) = OsIn8;                        /* usbos.h:73 */
USHORT  (*const p_OsIn16)(ULONG Port) = OsIn16;                      /* usbos.h:74 */
ULONG   (*const p_OsIn32)(ULONG Port) = OsIn32;                      /* usbos.h:75 */
void    (*const p_OsOut8)(ULONG Port, UCHAR Val) = OsOut8;           /* usbos.h:76 */
void    (*const p_OsOut16)(ULONG Port, USHORT Val) = OsOut16;        /* usbos.h:77 */
void    (*const p_OsOut32)(ULONG Port, ULONG Val) = OsOut32;         /* usbos.h:78 */
OS_IRQL (*const p_OsLock)(void) = OsLock;                            /* usbos.h:88 */
void    (*const p_OsUnlock)(OS_IRQL Irql) = OsUnlock;                /* usbos.h:89 */
OS_IRQL (*const p_OsRaise)(void) = OsRaise;                          /* usbos.h:92 */
void    (*const p_OsLower)(OS_IRQL Irql) = OsLower;                  /* usbos.h:93 */
ULONG   (*const p_OsGetConfig)(const char *Name, ULONG Default) = OsGetConfig;  /* usbos.h:111 */
void    (*const p_OsWakeWorker)(void) = OsWakeWorker;                /* usbos.h:102 */

/* ------------------------------------------------------------------ */
/* Helpers (winusbnt.h)                                                 */
/* ------------------------------------------------------------------ */
void    (*const p_UsbLog)(ULONG Level, const char *Fmt, ...) = UsbLog;    /* winusbnt.h:22 */
int     (*const p_UsbFormat)(char *Buf, int Size, const char *Fmt, ...) = UsbFormat;  /* winusbnt.h:21 */
void    (*const p_UsbMemSet)(void *Dst, int Val, ULONG Len) = UsbMemSet;  /* winusbnt.h:18 */
void    (*const p_UsbMemCpy)(void *Dst, const void *Src, ULONG Len) = UsbMemCpy;  /* winusbnt.h:17 */
int     (*const p_UsbMemCmp)(const void *A, const void *B, ULONG Len) = UsbMemCmp;  /* winusbnt.h:19 */
ULONG  *const p_UsbPollWantMs = &UsbPollWantMs;                       /* winusbnt.h:432 */

/* ------------------------------------------------------------------ */
/* PCI (winusbnt.h)                                                    */
/* ------------------------------------------------------------------ */
ULONG   (*const p_UsbPciRelocateBar)(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Off) = UsbPciRelocateBar;  /* winusbnt.h:429 */
void    (*const p_UsbPciRelocateAll)(void) = UsbPciRelocateAll;       /* winusbnt.h:430 */

/* ------------------------------------------------------------------ */
/* HID input (usbinput.h)                                               */
/* ------------------------------------------------------------------ */
int     (*const p_HidParsePtp)(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out) = HidParsePtp;  /* usbinput.h:153 */
int     (*const p_HidParseMouse)(const UCHAR *Desc, ULONG Len, HID_MOUSE_LAYOUT *Out) = HidParseMouse;  /* usbinput.h:154 */
int     (*const p_HidParseMouse2)(const UCHAR *Desc, ULONG Len, const HID_MOUSE_LAYOUT *First, HID_MOUSE_LAYOUT *Out) = HidParseMouse2;  /* usbinput.h:157 */
int     (*const p_HidParseKeyboard)(const UCHAR *Desc, ULONG Len, HID_KBD_LAYOUT *Out) = HidParseKeyboard;  /* usbinput.h:158 */
BOOLEAN (*const p_HidKbdToBoot)(const HID_KBD_LAYOUT *L, const UCHAR *Rep, ULONG Len, UCHAR *Boot) = HidKbdToBoot;  /* usbinput.h:159 */
ULONG   (*const p_HidKbdLedReport)(const HID_KBD_LAYOUT *L, UCHAR HidLeds, UCHAR *Out, ULONG Max) = HidKbdLedReport;  /* usbinput.h:160 */
LONG    (*const p_HidGetField)(const UCHAR *Report, ULONG Len, const HID_FIELD *F, ULONG Index) = HidGetField;  /* usbinput.h:161 */
void   *(*const p_HidExtAdd)(UCHAR Kind, const HID_MOUSE_LAYOUT *Layout, HID_LED_FN LedFn, void *LedCtx) = HidExtAdd;  /* usbinput.h:168 */
void    (*const p_HidExtSecond)(void *Handle, const HID_MOUSE_LAYOUT *Layout2) = HidExtSecond;  /* usbinput.h:169 */
void    (*const p_HidExtReport)(void *Handle, const UCHAR *Rep, ULONG Len) = HidExtReport;  /* usbinput.h:170 */
void    (*const p_HidExtMouse)(void *Handle, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan) = HidExtMouse;  /* usbinput.h:173 */
void    (*const p_HidExtRemove)(void *Handle) = HidExtRemove;         /* usbinput.h:174 */

/* ------------------------------------------------------------------ */
/* Input ports (usbinput.h)                                             */
/* ------------------------------------------------------------------ */
void    (*const p_OsKbdInput)(const USB_KEY_EVENT *Events, ULONG Count) = OsKbdInput;  /* usbinput.h:49 */
void    (*const p_OsMouseInput)(const USB_MOUSE_EVENT *Event) = OsMouseInput;  /* usbinput.h:50 */

/* ------------------------------------------------------------------ */
/* Counts                                                               */
/* ------------------------------------------------------------------ */
int    *const p_I2cHidCount = &I2cHidCount;                           /* winusbnt.h:431 */
int    *const p_SmbHostCount = &SmbHostCount;                         /* smbtp.h:26 */
int    *const p_SmbTpCount = &SmbTpCount;                             /* smbtp.h:149 */

/* ------------------------------------------------------------------ */
/* Module entries the host calls                                        */
/* ------------------------------------------------------------------ */
void    (*const p_I2cPciProbe)(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id, ULONG Class) = I2cPciProbe;  /* winusbnt.h:420 */
void    (*const p_I2cHidInit)(void) = I2cHidInit;                     /* winusbnt.h:417 */
void    (*const p_SmbusInit)(void) = SmbusInit;                        /* smbtp.h:150 */
void    (*const p_I2cHidService)(void) = I2cHidService;                /* winusbnt.h:418 */
void    (*const p_SmbusService)(void) = SmbusService;                  /* smbtp.h:151 */
void    (*const p_I2cHidShutdown)(void) = I2cHidShutdown;              /* winusbnt.h:419 */
void    (*const p_SmbusShutdown)(void) = SmbusShutdown;                /* smbtp.h:152 */
BOOLEAN (*const p_SmbusTouchpadTakeOver)(const SMB_PS2_IO *Io) = SmbusTouchpadTakeOver;  /* smbtp.h:80 */

/* ntdrv.h declares these three; it is not included here because its other
 * declarations need DDK types the harness mode does not provide.  All three
 * are void (void), so their prototype is written out exactly (ntdrv.h). */
void    NtPs2Init(void);                                            /* ntdrv.h:139 */
void    NtPs2Poll(void);                                            /* ntdrv.h:141 */
void    NtPs2Service(void);                                         /* ntdrv.h:142 */
void    (*const p_NtPs2Init)(void) = NtPs2Init;                     /* ntdrv.h:139 */
void    (*const p_NtPs2Poll)(void) = NtPs2Poll;                     /* ntdrv.h:141 */
void    (*const p_NtPs2Service)(void) = NtPs2Service;               /* ntdrv.h:142 */

/* The ownership lists are read through OsGetConfig by I2cHidInit and
   SmbusInit, bound above. SmbHostProbe is the SMBus scan's probe entry. */
void    (*const p_SmbHostProbe)(UCHAR Bus, UCHAR Dev, UCHAR Fn, ULONG Id, ULONG Class) = SmbHostProbe;

void    (*const p_I2cHidSuspend)(void) = I2cHidSuspend;
void    (*const p_I2cHidResume)(void) = I2cHidResume;
void    (*const p_SmbusSuspend)(void) = SmbusSuspend;
void    (*const p_SmbusResume)(void) = SmbusResume;
void    (*const p_SmbHostStart)(SMB_HOST *Host) = SmbHostStart;
void    (*const p_SmbusSetPs2GiveBack)(SMB_PS2_GIVE_BACK GiveBack) = SmbusSetPs2GiveBack;

const PLAT_IMAGE *const p_PlatImage = &PlatImage;
void (*const p_NtImageSuspend)(void) = NtImageSuspend;
void (*const p_NtImageResume)(void) = NtImageResume;
void (*const p_NtInputRegisterOps)(const NT_INPUT_OPS *) = NtInputRegisterOps;

BOOLEAN (*const p_NtPadTransition)(PAD_STATE *, PAD_EVENT) = NtPadTransition;
BOOLEAN (*const p_NtPadValid)(const PAD_IF_HEADER *, ULONG, ULONG) = NtPadValid;
BOOLEAN (*const p_NtPs2HandOver)(SMB_PS2_TAKE_OVER) = NtPs2HandOver;
const SMB_PS2_IO *(*const p_NtPs2PadIo)(void) = NtPs2PadIo;
SMB_PS2_GIVE_BACK const p_NtPs2SmbusGiveBack = NtPs2SmbusGiveBack;
void (*const p_NtSmbClaimInit)(PDRIVER_OBJECT) = NtSmbClaimInit;
void (*const p_SmbHostSetClaim)(SMB_HOST_CLAIM) = SmbHostSetClaim;
#ifndef USB_HARNESS
NTSTATUS (*const p_NtPadQuery)(PIRP, const PAD_IF_HEADER *) = NtPadQuery;
BOOLEAN (*const p_NtPadOpen)(const WCHAR *, PAD_IF_HEADER *, ULONG, PFILE_OBJECT *) = NtPadOpen;
void (*const p_NtPadClose)(const PAD_IF_HEADER *, PFILE_OBJECT) = NtPadClose;
#endif

const I2C_BUS *const p_I2cControllerBus = &I2cControllerBus;
void (*const p_I2cControllerSetMode)(ULONG) = I2cControllerSetMode;
void (*const p_I2cControllerInit)(void) = I2cControllerInit;
void (*const p_I2cControllerService)(void) = I2cControllerService;
void (*const p_I2cControllerSuspend)(void) = I2cControllerSuspend;
void (*const p_I2cControllerResume)(void) = I2cControllerResume;
void (*const p_I2cControllerShutdown)(void) = I2cControllerShutdown;
int (*const p_I2cHidStart)(const I2C_BUS *) = I2cHidStart;
void (*const p_I2cHidClientSuspend)(void) = I2cHidClientSuspend;
void (*const p_I2cHidClientResume)(void) = I2cHidClientResume;
void (*const p_I2cHidStop)(void) = I2cHidStop;
void (*const p_GpioSetClaim)(GPIO_CLAIM) = GpioSetClaim;
BOOLEAN (*const p_I2cBusValid)(const I2C_BUS *, ULONG) = I2cBusValid;
#ifndef USB_HARNESS
NTSTATUS (*const p_NtI2cQuery)(PIRP, const I2C_BUS *) = NtI2cQuery;
BOOLEAN (*const p_NtI2cOpen)(I2C_BUS *, PFILE_OBJECT *) = NtI2cOpen;
void (*const p_NtI2cClose)(const I2C_BUS *, PFILE_OBJECT) = NtI2cClose;
#endif

void I2cBusContract(const I2C_BUS *Bus)
{
    void (*reference)(void) = Bus->Reference;
    void (*release)(void) = Bus->Release;
    int (*inventory)(int *, int *, BOOLEAN *) = Bus->Inventory;
    int (*open)(int, int, UCHAR, I2C_TARGET **, I2C_TARGET_INFO *) = Bus->Open;
    void (*close)(I2C_TARGET *) = Bus->Close;
    int (*write)(I2C_TARGET *, const UCHAR *, ULONG) = Bus->Write;
    int (*read)(I2C_TARGET *, BOOLEAN, UCHAR *, ULONG) = Bus->Read;
    int (*writeRead)(I2C_TARGET *, BOOLEAN, const UCHAR *, ULONG, UCHAR *, ULONG) = Bus->WriteRead;
    int (*eval)(I2C_TARGET *, I2C_METHOD, I2C_METHOD_RESULT *) = Bus->Evaluate;
    int (*gpio)(I2C_TARGET *, I2C_GPIO_OP, BOOLEAN *) = Bus->Gpio;
    int (*poll)(I2C_TARGET *, I2C_POLL_OP, UCHAR *, ULONG) = Bus->Poll;
    int (*state)(I2C_TARGET *) = Bus->State;
    void (*attached)(I2C_TARGET *) = Bus->Attached;

    (void)reference; (void)release; (void)inventory; (void)open; (void)close;
    (void)write; (void)read; (void)writeRead; (void)eval; (void)gpio;
    (void)poll; (void)state; (void)attached;
}

void PlatImageContract(const PLAT_IMAGE *Image, const NT_INPUT_OPS *Ops)
{
    void (*init)(PDRIVER_OBJECT) = Image->Init;
    void (*service)(BOOLEAN) = Image->Service;
    void (*poll)(void) = Image->Poll;
    void (*suspend)(void) = Image->Suspend;
    void (*resume)(void) = Image->Resume;
    void (*shutdown)(void) = Image->Shutdown;
    NTSTATUS (*input)(PDEVICE_OBJECT, PIRP) = Image->InputIoctl;
    NTSTATUS (*control)(PIRP) = Image->ControlIoctl;
    void (*ps2Leds)(ULONG) = Ops->Ps2SetLeds;
    void (*hidLeds)(ULONG) = Ops->HidSetLeds;
    void (*ps2Rate)(ULONG, ULONG) = Ops->Ps2SetTypematic;
    void (*hidRate)(ULONG, ULONG) = Ops->HidSetTypematic;
    BOOLEAN (*ps2Wheel)(void) = Ops->Ps2MouseWheel;
    BOOLEAN (*hidWheel)(void) = Ops->HidMouseHasWheel;
    ULONG (*ps2Buttons)(void) = Ops->Ps2MouseButtons;
    ULONG (*hidButtons)(void) = Ops->HidMouseButtons;

    (void)init; (void)service; (void)poll; (void)suspend; (void)resume; (void)shutdown; (void)input;
    (void)control; (void)ps2Leds; (void)hidLeds; (void)ps2Rate; (void)hidRate;
    (void)ps2Wheel; (void)hidWheel; (void)ps2Buttons; (void)hidButtons;
}

/*
 * Also not bound here, having no header declaration: the keyboard and
 * pointer port devices of section 2's "input ports" (kernel device objects,
 * ntinput.c), and the report translation HidExt* calls (KbdReport,
 * MouseReport, HidTick; usbhid.c 1092-1211).
 */
