/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Which touch pads and TrackPoints our drivers serve here. */
#include "client.h"
#include "padpage.h"
#include "calcli/callink.h"
#include "calcli/calstat.h"

#define CONFIG_ENUM "Config Manager\\Enum"
#define CLASS_KEYS "System\\CurrentControlSet\\Services\\Class\\"

static struct padset_device *add(struct padpage_setup *setup, unsigned place)
{
    struct padset_device *device;

    if (setup->count >= PADPAGE_DEVICES) return NULL;
    device = &setup->device[setup->count];
    cf_zero(device, sizeof(*device));
    device->place = place;
    return device;
}

static void keep(struct padpage_setup *setup, struct padset_device *device)
{
    if (!device->keys && padset_key(device->place, &setup->system, device->key[0]))
        device->keys = 1;
    if (device->keys && (device->pad || device->stick)) ++setup->count;
}

/* The driver's Status answer names the pads and sticks it serves. */
static void rows(struct padset_device *device, const BYTE *bytes, DWORD size)
{
    struct cal_status *status = GlobalAlloc(GPTR, sizeof(*status));
    unsigned i;

    if (status && cal_status_decode(status, bytes, size))
        for (i = 0; i < status->count; ++i) {
            /* A row that only says a pad was refused is not one we serve. */
            if (status->rows[i].reason & RDCH_ST_R_BINDING_REFUSED) continue;
            if (status->rows[i].kind == RDCH_ST_KIND_PAD) device->pad = 1;
            if (status->rows[i].kind == RDCH_ST_KIND_STICK) device->stick = 1;
        }
    if (status) GlobalFree(status);
}

static void find_drivers(struct padpage_setup *setup)
{
    static const struct {
        enum cal_source source;
        unsigned place;
    } nt[] = {
        { CAL_PS2, PADSET_PS2 }, { CAL_SMB, PADSET_SMBUS }, { CAL_I2C, PADSET_I2C }
    };
    BYTE bytes[RDCH_ST_MAX_BLOCK];
    struct padset_device *device;
    HANDLE handle;
    DWORD size;
    unsigned i;

    if (app.vxd) {
        device = add(setup, PADSET_RDCHID);
        if (device && (app.caps & RDCHCAP_STATUS) &&
            cf_ioctl(RDCHCTL_STATUS, NULL, bytes, sizeof(bytes), &size)) {
            rows(device, bytes, size);
            keep(setup, device);
        }
        return;
    }
    for (i = 0; i < sizeof(nt) / sizeof(nt[0]); ++i) {
        handle = cal_device_open(nt[i].source, 0);
        if (handle == INVALID_HANDLE_VALUE) continue;
        device = add(setup, nt[i].place);
        if (device && DeviceIoControl(handle, RDCHCTL_STATUS, NULL, 0, bytes, sizeof(bytes),
                                      &size, NULL)) {
            rows(device, bytes, size);
            keep(setup, device);
        }
        cal_device_close(nt[i].source, handle);
    }
}

/* A class key below Services\Class joins the device when rdcutpad.sys is its
 * driver. */
static void usb_class(struct padset_device *device, const char *driver)
{
    char path[CF_PATH], image[64];
    HKEY key;
    unsigned i;
    int found;

    if (lstrlenA(CLASS_KEYS) + lstrlenA(driver) >= PADSET_PATH) return;
    lstrcpyA(path, CLASS_KEYS);
    lstrcatA(path, driver);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    found = cf_reg_text(key, "NTMPDriver", image, sizeof(image)) &&
            !lstrcmpiA(image, "rdcutpad.sys");
    RegCloseKey(key);
    if (!found) return;
    for (i = 0; i < device->keys; ++i)
        if (!lstrcmpiA(device->key[i], path)) return;
    if (device->keys < PADSET_KEYS) lstrcpyA(device->key[device->keys++], path);
}

/* The keys of installed pads that are not plugged in now: each reads its own
 * when it comes back, and all pads are to have the same settings. */
static void usb_installed(struct padset_device *device)
{
    char name[64], driver[80];
    DWORD i, length;
    HKEY root;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, CLASS_KEYS "HIDClass", 0, KEY_READ, &root) !=
        ERROR_SUCCESS)
        return;
    for (i = 0; ; ++i) {
        length = sizeof(name);
        if (RegEnumKeyExA(root, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        lstrcpyA(driver, "HIDClass\\");
        lstrcatA(driver, name);
        usb_class(device, driver);
    }
    RegCloseKey(root);
}

/* The class key of a present devnode. */
static void usb_devnode(struct padset_device *device, HKEY live, const char *name)
{
    char hardware[CF_PATH], path[CF_PATH], driver[CF_PATH];
    HKEY key;
    int found;

    if (RegOpenKeyExA(live, name, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    found = cf_reg_text(key, "HardWareKey", hardware, sizeof(hardware));
    RegCloseKey(key);
    if (!found || !cf_join(path, "Enum", hardware) ||
        RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    found = cf_reg_text(key, "Driver", driver, sizeof(driver));
    RegCloseKey(key);
    if (found) usb_class(device, driver);
}

static void find_usb(struct padpage_setup *setup)
{
    struct padset_device *device = add(setup, PADSET_USB);
    char name[256];
    DWORD i, length, count = 0;
    HKEY root;

    if (!device) return;
    if (app.vxd) {
        if (RegOpenKeyExA(HKEY_DYN_DATA, CONFIG_ENUM, 0, KEY_READ, &root) != ERROR_SUCCESS)
            return;
        for (i = 0; ; ++i) {
            length = sizeof(name);
            if (RegEnumKeyExA(root, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            usb_devnode(device, root, name);
        }
        RegCloseKey(root);
        /* The page is offered for a pad that is here now; its key is first,
         * and its values are the ones shown. */
        device->pad = device->keys != 0;
        if (device->pad) usb_installed(device);
    } else if (app.os.dwMajorVersion >= 5) {
        /* The service's list of the devices it drives now. */
        if (cf_service_key("rdcutpad", "Enum", &root) != ERROR_SUCCESS) return;
        device->pad = cf_dword(root, "Count", &count) == ERROR_SUCCESS && count != 0;
        RegCloseKey(root);
    } else {
        /* rdc-winwdm's host keeps no such list: offered once installed. */
        if (cf_service_key("WDMHOST\\Drivers\\RDCUTPAD", NULL, &root) != ERROR_SUCCESS) return;
        device->pad = 1;
        RegCloseKey(root);
    }
    keep(setup, device);
}

int padpage_touchpad(const struct padpage_setup *setup)
{
    unsigned i;
    int found = -1;

    for (i = 0; i < setup->count; ++i) {
        if (!setup->device[i].pad) continue;
        if (setup->device[i].place == PADSET_SMBUS) return (int)i;
        if (found < 0) found = (int)i;
    }
    return found;
}

int padpage_stick(const struct padpage_setup *setup)
{
    unsigned i;

    /* The first in the order of the sources, which is the Devices list's, so
     * that the row selected there is the stick the page shows. */
    for (i = 0; i < setup->count; ++i)
        if (setup->device[i].stick &&
            (padset_fields(&setup->device[i], &setup->system) & PADSET_STICK_FIELDS))
            return (int)i;
    return -1;
}

/* "Service Pack 6" gives 6. */
static unsigned service_pack(const char *text)
{
    unsigned pack = 0;

    while (*text && (*text < '0' || *text > '9')) ++text;
    while (*text >= '0' && *text <= '9') pack = pack * 10 + (unsigned)(*text++ - '0');
    return pack;
}

void padpage_find(struct padpage_setup *setup)
{
    setup->registry = &padset_windows_registry;
    setup->system.major = app.os.dwMajorVersion;
    setup->system.minor = app.os.dwMinorVersion;
    setup->system.win9x = app.vxd;
    setup->system.pack = service_pack(app.os.szCSDVersion);
    setup->count = 0;
    setup->first = 0;
    setup->stick = 0;
    find_drivers(setup);
    find_usb(setup);
}
