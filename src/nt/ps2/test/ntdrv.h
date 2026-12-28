/*
 * ntdrv.h - minimal NT host declarations for the PS/2 give-back fixture.
 * In kernel mode
 * usbos.h supplies the real NT 4.0 DDK types and declarations. The harness
 * supplies its own types and tps2give.c supplies the corresponding fakes.
 */

#ifndef NTDRV_H
#define NTDRV_H

#include "usbos.h"
#include "usbinput.h"

#ifdef USB_HARNESS
typedef unsigned short WCHAR;
typedef void           VOID;
#define NTAPI          __stdcall
typedef UCHAR         *PUCHAR;
typedef void          *PKINTERRUPT;
typedef ULONG          KIRQL;
typedef ULONG          KAFFINITY;
typedef LONG           NTSTATUS;
typedef struct _KSPIN_LOCK { ULONG X; } KSPIN_LOCK, *PKSPIN_LOCK;
typedef struct _KDPC { PVOID P; } KDPC, *PKDPC;
typedef enum _KINTERRUPT_MODE { LevelSensitive, Latched } KINTERRUPT_MODE;
typedef enum _INTERFACE_TYPE { Internal, Isa, Eisa, MicroChannel, TurboChannel, PCIBus } INTERFACE_TYPE;
typedef VOID (NTAPI *PKDEFERRED_ROUTINE)(struct _KDPC *, PVOID, PVOID, PVOID);
typedef BOOLEAN (NTAPI *PKSERVICE_ROUTINE)(PKINTERRUPT, PVOID);
typedef BOOLEAN (NTAPI *PKSYNCHRONIZE_ROUTINE)(PVOID);

#define RtlZeroMemory(d, n)              UsbMemSet((d), 0, (ULONG)(n))
#define NT_SUCCESS(Status)               (((NTSTATUS)(Status)) >= 0)
#else
BOOLEAN NtI8042prtActive(void);
#endif

#endif
