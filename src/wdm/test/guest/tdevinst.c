/* SPDX-License-Identifier: GPL-2.0-or-later */
/* TDEVINST.EXE - guest-only helper of the RDCTOUCH.SYS readings, and the
   reference for the installer's and the settings client's collection step
   (record 0002, section 22).

     TDEVINST hwid inf   give the present device whose hardware id is hwid the
                         driver of the INF (UpdateDriverForPlugAndPlayDevices,
                         INSTALLFLAG_FORCE), then do the collection step
     TDEVINST hwid       the collection step alone (after the device was
                         restarted for a changed TouchNative)

   The collection step: for each present USB device whose instance id starts
   with the prefix of hwid (or the one device whose full instance id is given), find
   its HID collection devices (HID\VID_x&PID_y&COLnn, or HID\VID_x&PID_y&MI_nn&COLnn
   for a function; present or not) by the device's ParentIdPrefix, remove them
   (DIF_REMOVE), and
   re-enumerate that USB device, so the collections install again for the
   descriptor the driver presents now. Another device with the same ids is
   handled by its own prefix; an install of a hardware id that two devices
   share refreshes both, so a client names the instance id. Output: TDEVINST lines, one for each step.
   Exit code 0 when everything worked, 1 when a step failed or a device needs the
   manual step (no ParentIdPrefix, or no collection of its own found), 2 on a bad call,
   3 when everything worked but a restart is needed (a removal or the update
   asked for one). A failure wins over 3.
   The prefixes come from the bound id (tdevid.h, record 0030 section 9 item 3): a
   &REV_rrrr part is dropped, an &MI_nn part kept, so a function's cleanup never reaches
   a sibling function; a hardware id takes only nodes that have it among their own, so a
   &REV_rrrr id reaches no other revision. A device whose ParentIdPrefix cannot be read,
   or with no matching collection, loses nothing and is named with the manual step of
   section 22.
   The x86 build cannot install or remove devices on x64 Windows. */
#include <windows.h>
#include <stdio.h>
#include <setupapi.h>
#include "tdevid.h"

#define MAXPAR 16
#define MAXID 200   /* MAX_DEVICE_ID_LEN */

typedef DWORD (WINAPI *LOCFN)(DWORD *, LPCSTR, ULONG);
typedef DWORD (WINAPI *REENFN)(DWORD, ULONG);
typedef DWORD (WINAPI *WAITFN)(DWORD);
typedef BOOL (WINAPI *UPDFN)(HWND, LPCSTR, LPCSTR, DWORD, PBOOL);

static int prefix(const char *s, const char *p)
{
    for (; *p; s++, p++) {
        char a = *s, b = *p;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return 1;
}

/* the ParentIdPrefix the system gave a USB device's children, 0 when none */
static int parent_prefix(const char *usbid, char *out, DWORD size)
{
    char key[400];
    HKEY k;
    DWORD type = 0, n = size;
    int ok = 0;
    wsprintfA(key, "SYSTEM\\CurrentControlSet\\Enum\\%s", usbid);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueExA(k, "ParentIdPrefix", NULL, &type, (BYTE *)out, &n) == ERROR_SUCCESS &&
        type == REG_SZ && n > 1 && n < size) { out[n] = 0; ok = 1; }
    RegCloseKey(k);
    return ok;
}

/* a collection's instance id (after the last backslash) starts with the parent's prefix and an & */
static int child_of(const char *childid, const char *pfx)
{
    const char *inst = childid, *p;
    int len = lstrlenA(pfx);
    for (p = childid; *p; p++) if (*p == '\\') inst = p + 1;
    return prefix(inst, pfx) && inst[len] == '&';
}

/* record 0002, section 22, step 2; this guest-only text is a draft, not Setup's wording */
static void manual_step(void)
{
    printf("TDEVINST manual step (record 0002, section 22, step 2): set "
           "DEVMGR_SHOW_NONPRESENT_DEVICES=1 in the environment of Device Manager, show hidden "
           "devices, uninstall every device with an id HID\\VID_x&PID_y&COLnn, or "
           "HID\\VID_x&PID_y&MI_nn&COLnn for a function, whatever name it shows (with two "
           "identical devices, only those whose part after the last backslash begins with the "
           "ParentIdPrefix of the touch device and an &), then unplug and replug the device or "
           "scan for hardware changes\n");
}

static int refresh_children(const char *hwid)
{
    char hid[TDEV_PREFIX_MAX], usb[TDEV_PREFIX_MAX];
    const char *exact = NULL;
    char par[MAXPAR][MAXID + 1], pfx[MAXPAR][64], id[512], ids[2048];
    int removedn[MAXPAR];
    int npar = 0, p, rc = 0, ndone = 0, restart = 0, instance;
    HDEVINFO set;
    SP_DEVINFO_DATA d;
    DWORD i, nremoved = 0;
    HMODULE cm, sa;
    LOCFN loc;
    REENFN reen;
    WAITFN wait;
    if (lstrlenA(hwid) > MAXID || !tdev_prefixes(hwid, hid, usb, &instance)) {
        printf("TDEVINST refresh bad hardware id\n");
        return 1;
    }
    /* a hardware id takes every such device; a full instance id takes that device alone */
    if (instance) exact = hwid;
    cm = LoadLibraryA("cfgmgr32.dll");
    sa = LoadLibraryA("setupapi.dll");
    loc = cm ? (LOCFN)GetProcAddress(cm, "CM_Locate_DevNodeA") : NULL;
    reen = cm ? (REENFN)GetProcAddress(cm, "CM_Reenumerate_DevNode") : NULL;
    if (!loc || !reen) { printf("TDEVINST refresh no cfgmgr32 entry points\n"); return 1; }
    /* XP and later: let pending installs of earlier collections finish before the list is taken */
    wait = sa ? (WAITFN)GetProcAddress(sa, "CMP_WaitNoPendingInstallEvents") : NULL;
    if (!wait && cm) wait = (WAITFN)GetProcAddress(cm, "CMP_WaitNoPendingInstallEvents");
    if (wait && wait(30000) != 0) printf("TDEVINST refresh pending installs did not finish in 30 s\n");

    /* the present USB devices with these ids, each with its own prefix */
    set = SetupDiGetClassDevsA(NULL, "USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) { printf("TDEVINST refresh no USB device list %08lX\n", GetLastError()); return 1; }
    for (i = 0; d.cbSize = sizeof d, SetupDiEnumDeviceInfo(set, i, &d); i++) {
        if (!SetupDiGetDeviceInstanceIdA(set, &d, id, sizeof id, NULL) || !prefix(id, usb)) continue;
        if (exact) {
            if (lstrcmpiA(id, exact) != 0) continue;
        } else {
            /* the instance id shows no revision: the bound id must be one of the node's own */
            DWORD type = 0, got = 0;
            if (!SetupDiGetDeviceRegistryPropertyA(set, &d, SPDRP_HARDWAREID, &type, (BYTE *)ids,
                                                   sizeof ids, &got) ||
                type != REG_MULTI_SZ || got > sizeof ids) {
                printf("TDEVINST refresh %s: hardware ids unread, skipped\n", id);
                rc = 1;
                continue;
            }
            if (!tdev_has_id(ids, got, hwid)) continue;
        }
        if (npar == MAXPAR || lstrlenA(id) > MAXID) { printf("TDEVINST refresh too many devices or a long id\n"); rc = 1; continue; }
        lstrcpyA(par[npar], id);
        if (!parent_prefix(id, pfx[npar], sizeof pfx[npar])) {
            printf("TDEVINST refresh %s: no ParentIdPrefix, skipped\n", id);
            manual_step();
            rc = 1;
            continue;
        }
        removedn[npar++] = 0;
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) { printf("TDEVINST refresh USB list ended early %08lX\n", GetLastError()); rc = 1; }
    SetupDiDestroyDeviceInfoList(set);
    if (npar == 0) { printf("TDEVINST refresh no device %s\n", hwid); return 1; }

    /* every HID device of the system, present or not */
    set = SetupDiGetClassDevsA(NULL, "HID", NULL, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) { printf("TDEVINST refresh no HID device list %08lX\n", GetLastError()); return 1; }
    for (i = 0; d.cbSize = sizeof d, SetupDiEnumDeviceInfo(set, i, &d); i++) {
        if (!SetupDiGetDeviceInstanceIdA(set, &d, id, sizeof id, NULL) || !prefix(id, hid)) continue;
        for (p = 0; p < npar; p++) {
            if (child_of(id, pfx[p])) {
                BOOL ok = SetupDiCallClassInstaller(DIF_REMOVE, set, &d);
                SP_DEVINSTALL_PARAMS_A ip;
                int need = 0;
                ip.cbSize = sizeof ip;
                if (ok) {
                    if (SetupDiGetDeviceInstallParamsA(set, &d, &ip)) need = (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART)) != 0;
                    else { printf("TDEVINST removed %s: restart flags unknown %08lX\n", id, GetLastError()); rc = 1; }
                }
                printf("TDEVINST removed %s %s %08lX%s\n", id, ok ? "OK" : "FAILED", ok ? 0UL : GetLastError(), need ? " REBOOT-NEEDED" : "");
                if (ok) { removedn[p]++; nremoved++; } else rc = 1;
                if (need) restart = 1;
                break;
            }
        }
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) { printf("TDEVINST refresh HID list ended early %08lX\n", GetLastError()); rc = 1; }
    SetupDiDestroyDeviceInfoList(set);
    for (p = 0; p < npar; p++) {
        DWORD node = 0, r;
        if (!removedn[p]) {
            printf("TDEVINST refresh %s: no collection of its own found\n", par[p]);
            manual_step();
            rc = 1;
            continue;
        }
        ndone++;
        r = loc(&node, par[p], 0);
        if (r == 0) r = reen(node, 1);
        printf("TDEVINST reenumerate %s %08lX\n", par[p], r);
        if (r != 0) rc = 1;
    }
    printf("TDEVINST refresh removed %lu from %d device(s) of %d found\n", nremoved, ndone, npar);
    return rc ? 1 : restart ? 3 : 0;
}

int main(int argc, char **argv)
{
    HMODULE h;
    UPDFN fn;
    BOOL reboot = FALSE, ok;
    DWORD err, n;
    char full[MAX_PATH];
    char *part;
    if (argc == 2) return refresh_children(argv[1]);
    if (argc != 3) { printf("usage: TDEVINST hwid [inf]\n"); return 2; }
    n = GetFullPathNameA(argv[2], sizeof full, full, &part);
    if (!n || n >= sizeof full) { printf("TDEVINST bad path\n"); return 2; }
    h = LoadLibraryA("newdev.dll");
    if (!h) { printf("TDEVINST %s no newdev.dll %08lX 0\n", argv[1], GetLastError()); return 1; }
    fn = (UPDFN)GetProcAddress(h, "UpdateDriverForPlugAndPlayDevicesA");
    if (!fn) { printf("TDEVINST %s no UpdateDriverForPlugAndPlayDevicesA\n", argv[1]); return 1; }
    ok = fn(NULL, argv[1], full, 1, &reboot);
    err = ok ? 0 : GetLastError();
    printf("TDEVINST %s %s %08lX %d\n", argv[1], ok ? "OK" : "FAILED", err, reboot ? 1 : 0);
    if (!ok) return 1;
    n = (DWORD)refresh_children(argv[1]);
    return n == 1 ? 1 : (n == 3 || reboot) ? 3 : 0;
}
