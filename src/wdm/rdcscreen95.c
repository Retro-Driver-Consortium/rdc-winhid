/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The two VxD calls of rdcscreen95.h, each an int 20h site in the form the
 * DDK's VxDCall emits (CD 20 and the service dword), which VMM rewrites in
 * place at the first call. The image of rdc-usb-windows' hidclass.sys for
 * Windows 95 reaches VMM and VMOUSE this way under the same loader.
 * x86 alone, and entered only where the loader is *wdmkit of Windows 95.
 *
 *   Get_DDB        00010146h   EAX device id, EDI 0; ECX the DDB or 0
 *   HID service 3  6D420003h   ESI the call; EAX the result
 *
 * A VxD call of a service past a VxD's table stops Windows, so the count of
 * RDCHID.VXD's services is read from its DDB first (VMM.INC, VxD_Desc_Block:
 * device id at 6, service table size at 34h).
 */
#include <ntddk.h>
#include "rdcscreen95.h"
#include "hidid.h"

#if !defined(_M_IX86)
#error rdcscreen95.c is built for x86 alone
#endif

/* EBP is pushed and popped around each call. */
#pragma warning(disable:4731)

#define DDB_DEVICE_ID      6
#define DDB_SERVICE_COUNT  0x34

int RdcScreen95Present(void)
{
    const UCHAR *ddb;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov eax, HID_VXD_ID
        xor ecx, ecx
        xor edi, edi
        int 20h
        _emit 0x46
        _emit 0x01
        _emit 0x01
        _emit 0x00
        pop ebp
        jnc found
        xor ecx, ecx
    found:
        mov ddb, ecx
        pop edi
        pop esi
        pop ebx
    }
    return ddb && *(const USHORT *)(ddb + DDB_DEVICE_ID) == HID_VXD_ID &&
           *(const ULONG *)(ddb + DDB_SERVICE_COUNT) > HID_SCREEN_TOUCH;
}

unsigned long RdcScreen95Call(struct hid_screen_call *request)
{
    unsigned long result;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov esi, request
        xor eax, eax
        int 20h
        _emit 0x03          /* HID_SCREEN_TOUCH */
        _emit 0x00
        _emit 0x42          /* HID_VXD_ID */
        _emit 0x6D
        pop ebp
        mov result, eax
        pop edi
        pop esi
        pop ebx
    }
    return result;
}
