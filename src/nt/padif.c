/*
 * padif.c - shared state table and internal, kernel-only interface query.
 */
#ifndef USB_HARNESS
#include "ntdrv.h"
#endif
#include "padif.h"

#define INVALID PAD_STATE_COUNT

/*                         BEGIN        TAKEN        REFUSED      RETURN         RETURNED */
static const PAD_STATE Next[PAD_STATE_COUNT][PAD_EVENT_COUNT] = {
    /* PS2       */       { PAD_HANDING, INVALID,     INVALID,     INVALID,       INVALID },
    /* HANDING   */       { INVALID,     PAD_SMBUS,   PAD_PS2,     INVALID,       INVALID },
    /* SMBUS     */       { INVALID,     INVALID,     INVALID,     PAD_RETURNING, INVALID },
    /* RETURNING */       { INVALID,     INVALID,     INVALID,     INVALID,       PAD_PS2 }
};

BOOLEAN NtPadTransition(PAD_STATE *State, PAD_EVENT Event)
{
    PAD_STATE next;

    if ((unsigned)*State >= PAD_STATE_COUNT || (unsigned)Event >= PAD_EVENT_COUNT)
        return FALSE;
    next = Next[*State][Event];
    if (next == INVALID) return FALSE;
    *State = next;
    return TRUE;
}

BOOLEAN NtPadValid(const PAD_IF_HEADER *Header, ULONG Returned, ULONG Required)
{
    return (BOOLEAN)(Returned >= Required && Header->Size >= Required &&
                     Header->Version == PAD_IF_VERSION &&
                     Header->Reference != NULL && Header->Dereference != NULL);
}

#ifndef USB_HARNESS
/* NT 3.1 exports the stdcall entry, before the DDK's fastcall alias. */
#undef IoCallDriver
NTSTATUS NTAPI IoCallDriver(PDEVICE_OBJECT Device, PIRP Irp);

NTSTATUS NtPadQuery(PIRP Irp, const PAD_IF_HEADER *Table)
{
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;

    Irp->IoStatus.Information = 0;
    if (Table != NULL && Irp->RequestorMode == KernelMode &&
        stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_PLAT_PAD_QUERY) {
        ULONG size = stack->Parameters.DeviceIoControl.OutputBufferLength;

        /* Return a prefix to an older client. It checks version and size. */
        if (size >= sizeof(*Table) && Irp->AssociatedIrp.SystemBuffer != NULL) {
            if (size > Table->Size) size = Table->Size;
            RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, Table, size);
            Irp->IoStatus.Information = size;
            status = STATUS_SUCCESS;
        } else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
    }
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

BOOLEAN NtPadOpen(const WCHAR *Name, PAD_IF_HEADER *Table, ULONG Size, PFILE_OBJECT *File)
{
    UNICODE_STRING name;
    PDEVICE_OBJECT device;
    KEVENT done;
    IO_STATUS_BLOCK ios;
    PIRP irp;
    NTSTATUS status;

    *File = NULL;
    RtlInitUnicodeString(&name, Name);
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(&name, FILE_READ_DATA, File, &device)))
        return FALSE;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    ios.Information = 0;
    irp = IoBuildDeviceIoControlRequest(IOCTL_PLAT_PAD_QUERY, device, NULL, 0,
                                       Table, Size, TRUE, &done, &ios);
    if (irp != NULL) {
        status = IoCallDriver(device, irp);
        if (status == STATUS_PENDING) {
            KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
            status = ios.Status;
        }
        if (NT_SUCCESS(status) && NtPadValid(Table, (ULONG)ios.Information, Size)) {
            Table->Reference();
            return TRUE;
        }
    }
    ObDereferenceObject(*File);
    *File = NULL;
    return FALSE;
}

void NtPadClose(const PAD_IF_HEADER *Table, PFILE_OBJECT File)
{
    Table->Dereference();
    ObDereferenceObject(File);
}
#endif
