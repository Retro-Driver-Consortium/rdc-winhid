/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_USBVIEW_WORK_H
#define CF_USBVIEW_WORK_H
#include "usbview.h"

#define USB_PIPE_LIMIT 32U

struct usb_connection {
    CF_USB_CONNECTION_INFO_EX info;
    CF_USB_PIPE_INFO pipes[USB_PIPE_LIMIT];
    BYTE speed, complete;
};

struct usb_slice {
    unsigned bytes, pages, unknown, after_interface;
    const char *state;
    BYTE input, named, rejected;
};

struct usb_evidence {
    struct cf_usb_node physical;
    ULONG interface_node[256];
    unsigned key_slot;
    BYTE ownership[256], windows[256], mappings[256], hid_child, readable, joined, contradictory, physical_read;
};

struct usb_setting {
    unsigned length, packet, uses_pipes, offset;
};

struct port_work {
    struct usb_evidence original, current;
    struct usb_connection latest;
    BYTE fallback[256], bindings[256], single_used[256];
    struct usb_slice slices[257];
    struct usb_setting settings[256];
};
#endif
