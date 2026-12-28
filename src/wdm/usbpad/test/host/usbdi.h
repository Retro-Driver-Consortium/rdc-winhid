/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The USBD requests rdcutpad.sys makes, for the host test tdrv.c: field names as the DDK
   documents them, values of its own. */
#ifndef UT_FAKE_USBDI_H
#define UT_FAKE_USBDI_H
typedef int USBD_STATUS;
typedef PVOID USBD_PIPE_HANDLE, USBD_CONFIGURATION_HANDLE;
#define USBD_SUCCESS(s) ((USBD_STATUS)(s) >= 0)
#define USBD_STATUS_STALL_PID     ((USBD_STATUS)0xC0000004)
#define USBD_STATUS_DATA_OVERRUN  ((USBD_STATUS)0xC0000008)
#define USBD_STATUS_DATA_UNDERRUN ((USBD_STATUS)0xC0000009)
#define USBD_TRANSFER_DIRECTION_OUT 0
#define USBD_TRANSFER_DIRECTION_IN 1
#define USBD_SHORT_TRANSFER_OK 2
#define USB_DEVICE_DESCRIPTOR_TYPE 1
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 2
#define USB_INTERFACE_DESCRIPTOR_TYPE 4
#define USB_ENDPOINT_DESCRIPTOR_TYPE 5
enum { URB_FUNCTION_SELECT_CONFIGURATION, URB_FUNCTION_ABORT_PIPE, URB_FUNCTION_RESET_PIPE,
       URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE,
       URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE, URB_FUNCTION_CLASS_INTERFACE };
struct _URB_HEADER { USHORT Length, Function; USBD_STATUS Status; };
struct _URB_CONTROL_DESCRIPTOR_REQUEST {
    struct _URB_HEADER Hdr; UCHAR DescriptorType; USHORT LanguageId; PVOID TransferBuffer; ULONG TransferBufferLength;
};
struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST {
    struct _URB_HEADER Hdr; ULONG TransferFlags; PVOID TransferBuffer; ULONG TransferBufferLength;
    UCHAR Request; USHORT Value, Index;
};
struct _URB_PIPE_REQUEST { struct _URB_HEADER Hdr; USBD_PIPE_HANDLE PipeHandle; };
struct _URB_BULK_OR_INTERRUPT_TRANSFER {
    struct _URB_HEADER Hdr; USBD_PIPE_HANDLE PipeHandle; ULONG TransferFlags; PVOID TransferBuffer;
    ULONG TransferBufferLength;
};
typedef struct { UCHAR EndpointAddress; USBD_PIPE_HANDLE PipeHandle; ULONG MaximumTransferSize; } USBD_PIPE_INFORMATION;
typedef struct {
    USHORT Length; UCHAR InterfaceNumber, AlternateSetting; ULONG NumberOfPipes; USBD_PIPE_INFORMATION Pipes[1];
} USBD_INTERFACE_INFORMATION, *PUSBD_INTERFACE_INFORMATION;
typedef struct { UCHAR bLength; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
#pragma pack(push, 1)
typedef struct {
    UCHAR bLength, bDescriptorType; USHORT bcdUSB; UCHAR bDeviceClass, bDeviceSubClass, bDeviceProtocol,
    bMaxPacketSize0; USHORT idVendor, idProduct, bcdDevice; UCHAR iManufacturer, iProduct, iSerialNumber,
    bNumConfigurations;
} USB_DEVICE_DESCRIPTOR;
#pragma pack(pop)
struct _URB_SELECT_CONFIGURATION {
    struct _URB_HEADER Hdr; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
    USBD_CONFIGURATION_HANDLE ConfigurationHandle; USBD_INTERFACE_INFORMATION Interface;
};
typedef union { struct _URB_HEADER UrbHeader; } URB, *PURB;
#endif
