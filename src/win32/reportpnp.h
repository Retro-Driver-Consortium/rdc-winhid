/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_REPORTPNP_H
#define CF_REPORTPNP_H

#include "reportabi.h"

#define CF_PNP_BUFFER 4096U
#define CF_HID_LIMIT 1024U

struct cf_hid_api {
    cf_hid_guid_fn guid;
    cf_hid_attributes_fn attributes;
    cf_hid_preparsed_fn preparsed;
    cf_hid_free_fn free_preparsed;
    cf_hid_caps_fn caps;
    cf_hid_links_fn links;
    cf_hid_values_fn values;
    cf_hid_buttons_fn buttons;
};

struct cf_pnp_api {
    cf_pnp_devs_fn devices;
    cf_pnp_interface_fn next_interface;
    cf_pnp_detail_fn detail;
    cf_pnp_node_fn node;
    cf_pnp_property_fn property;
    cf_pnp_destroy_fn destroy;
    HDEVINFO (WINAPI *create_set)(const GUID *, HWND);
    BOOL (WINAPI *open_node)(HDEVINFO, PCSTR, HWND, DWORD, PSP_DEVINFO_DATA);
    cf_cm_parent_fn parent, child, sibling;
    DWORD (WINAPI *status)(PULONG, PULONG, DWORD, ULONG);
    cf_cm_id_fn id;
    cf_cm_property_fn cm_property;
};

struct cf_io_api {
    HANDLE (*open)(void *, const char *, DWORD, DWORD, DWORD, DWORD, DWORD *);
    HANDLE (*event)(void *);
    BOOL (*submit)(void *, HANDLE, DWORD, void *, DWORD, void *, DWORD,
                   DWORD *, OVERLAPPED *, DWORD *);
    DWORD (*wait)(void *, HANDLE, DWORD);
    BOOL (*complete)(void *, HANDLE, OVERLAPPED *, DWORD *, DWORD *);
    void (*cancel)(void *, HANDLE);
    void (*close)(void *, HANDLE);
    DWORD (*error)(void *);
    /* Optional normalized evidence. Windows hub IOCTL errors do not prove a stall. */
    int (*descriptor_stall)(void *, DWORD);
};

struct cf_loader {
    HMODULE (WINAPI *load)(LPCSTR);
    FARPROC (WINAPI *resolve)(HMODULE, LPCSTR);
    BOOL (WINAPI *unload)(HMODULE);
};

struct cf_pnp_index;

enum cf_r4_allocation {
    CF_R4_ALLOC_REQUEST, CF_R4_ALLOC_HUBS, CF_R4_ALLOC_STAGE,
    CF_R4_ALLOC_USB_ROW, CF_R4_ALLOC_HID_ROW, CF_R4_ALLOC_HID_PATH
};

struct cf_readers {
    struct cf_hid_api hid;
    struct cf_pnp_api pnp;
    struct cf_io_api io;
    void *context;
    int nt;
    struct cf_pnp_index *index;
    HMODULE hid_module, setup_module, cm_module;
    /* An injected failure leaves allocation ownership with the process heap. */
    int (*allocation_fails)(void *, enum cf_r4_allocation);
};

struct cf_read_budget {
    DWORD calls, bytes;
    int early_cut, cut;
};

#define CF_READ_CALLS 8192UL
#define CF_READ_RESERVE 4096UL
#define CF_READ_BYTES (16UL * 1024UL * 1024UL)

void *cf_r4_alloc(const struct cf_readers *, enum cf_r4_allocation, DWORD);
int cf_r4_charge(struct cf_read_budget *, int, DWORD);
void cf_r4_bind(struct cf_readers *, const struct cf_loader *);
void cf_r4_unbind(struct cf_readers *, const struct cf_loader *);
int cf_r4_has_hid(const struct cf_readers *);
int cf_r4_model_id(char *, const char *, DWORD, DWORD);
int cf_r4_location(char *, const char *, DWORD);
int cf_r4_interface(const struct cf_readers *, struct cf_read_budget *, int, HDEVINFO,
                    const GUID *, DWORD, void *, SP_DEVINFO_DATA *, DWORD *);

typedef HANDLE (WINAPI *cf_event_fn)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCSTR);
typedef DWORD (WINAPI *cf_wait_fn)(HANDLE, DWORD);
typedef BOOL (WINAPI *cf_complete_fn)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
typedef BOOL (WINAPI *cf_cancel_fn)(HANDLE);
struct cf_win_io {
    cf_event_fn event;
    cf_wait_fn wait;
    cf_complete_fn complete;
    cf_cancel_fn cancel;
};
struct cf_r4_pending {
    void *request;
    const char *stage;
    int descriptor;
    DWORD (*wait)(void *, HANDLE, DWORD);
    void (*close)(void *, HANDLE);
    void *context;
};
enum cf_r4_result {CF_R4_FAILED, CF_R4_READ, CF_R4_LIMIT, CF_R4_TIMEOUT};
void cf_r4_win_io(struct cf_readers *, struct cf_win_io *, const struct cf_loader *, HMODULE);
int cf_r4_poll(struct cf_r4_pending *);
int cf_r4_descriptor_work(struct cf_read_budget *, DWORD);
HANDLE cf_r4_open_usb(const struct cf_readers *, struct cf_read_budget *, const char *, DWORD *);
/* A timed-out submission closes file. Its stage and I/O context must
 * remain valid until the outstanding event can be polled and released. */
enum cf_r4_result cf_r4_request(const struct cf_readers *, struct cf_read_budget *,
    struct cf_r4_pending *, HANDLE, DWORD, const void *, DWORD, void *, DWORD,
    DWORD, const char *, DWORD *, DWORD *);

#define CF_PNP_MAX_NODES 4096U
struct cf_pnp_node {
    SP_DEVINFO_DATA data;
    BYTE enumerator;
};
struct cf_ancestry_entry;
struct cf_pnp_index {
    struct cf_pnp_node *nodes;
    struct cf_ancestry_entry *ancestry;
    unsigned ancestors;
    HDEVINFO set[2];
    unsigned count, pass;
    DWORD item;
    int complete, paused;
};
int cf_r4_pnp_index(struct cf_pnp_index *, const struct cf_readers *, struct cf_read_budget *, int);
void cf_r4_free_index(struct cf_pnp_index *, const struct cf_readers *);
int cf_r4_service(char *, const char *, ULONG);
/* The length of a string value with its terminator, or the given size where
 * none ends it.  Windows 98 can report the size of the whole buffer. */
DWORD cf_r4_sz_size(const char *, DWORD);
int cf_r4_legacy_driver_ref(const char *);
/* UNREAD: a read failed or was malformed. NONE: a started *ntkern node's
 * class key names no minidriver of its own. */
enum cf_legacy_minidriver { CF_LEGACY_UNREAD, CF_LEGACY_NONE, CF_LEGACY_HIDUSB, CF_LEGACY_OTHER };
int cf_r4_touch_stack(const struct cf_readers *, struct cf_read_budget *, int, ULONG, char *,
                      enum cf_legacy_minidriver *);
int cf_r4_node_property(const struct cf_readers *, struct cf_read_budget *, int, ULONG,
                        DWORD, ULONG, ULONG, void *, ULONG *, char *);

struct cf_usb_route {
    USHORT controller, parent_hub, pci_vendor, pci_device;
    BYTE pci_model, pci_address, bus, device, function, depth, ports[7], speed;
    char service[64], location[21];
    ULONG controller_node, root_node;
    BYTE controller_known, root_known;
};

struct cf_hub_ancestry {
    struct cf_usb_route route;
    ULONG node;
    int read;
};

struct cf_usb_identity {
    USHORT vid, pid, revision;
    BYTE revision_known, interface_known, interface_number;
};

struct cf_usb_node {
    struct cf_usb_identity usb;
    struct cf_usb_route route;
    ULONG physical;
    BYTE physical_known, model_known, contradictory, legacy_touch, legacy_windows;
    char service[64];
};

int cf_r4_usb_id(const char *, struct cf_usb_identity *);
int cf_r4_compatible_route(const struct cf_usb_route *, const struct cf_usb_route *);
void cf_r4_ancestry(const struct cf_readers *, struct cf_read_budget *, int, int,
                    ULONG, struct cf_usb_node *, char *);

void cf_r4_usb_walk(const struct cf_readers *, struct cf_read_budget *, ULONG,
                    struct cf_usb_node *, char *, struct cf_hub_ancestry *, const struct cf_usb_node *);

void cf_r4_usb_map(const struct cf_readers *, struct cf_read_budget *, ULONG,
                   struct cf_usb_node *, char *);

struct cf_hid_fact {
    ULONG node, physical;
    struct cf_usb_route route;
    USHORT vid, pid, revision, page, usage;
    BYTE interface_number, interface_known, physical_known, attributes, classified, i2c_owner;
    BYTE legacy_touch_parent;
};
#endif
