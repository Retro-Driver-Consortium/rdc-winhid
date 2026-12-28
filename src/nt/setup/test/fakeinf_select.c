/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "../setupreal.h"
#include "fakeinf.h"

/* Extensions of the fake world for the selector fixture, kept out of
 * fakeinf.c: a fresh world with a matching real_system, the stock
 * msmouse.inf, keyboard.inf and input.inf texts, and a property reader
 * that reports one device property as truncated or mistyped, which the
 * fake device store cannot hold. */

typedef BOOL (WINAPI *P_Property)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);

enum { FAKESEL_GOOD, FAKESEL_TRUNCATED, FAKESEL_MISTYPED };

static P_Property inner;
static unsigned bad_device;             /* device index + 1 */
static DWORD bad_property;
static int bad_mode;

static BOOL WINAPI bad_get(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD property, PDWORD type,
                           PBYTE buffer, DWORD size, PDWORD required)
{
    BOOL ok = inner(h, d, property, type, buffer, size, required);
    if (!bad_mode || !d || d->DevInst != bad_device || property != bad_property)
        return ok;
    if (bad_mode == FAKESEL_TRUNCATED) {
        if (required)
            *required = size + 64;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (ok && type)
        *type = REG_BINARY;
    return ok;
}

/* The upper filter value of every device in the registry itself, which the
 * fake store does not have. */
static DWORD value_type, value_length;
static LONG (WINAPI *inner_query)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);

static LONG WINAPI enum_open(HKEY key, LPCSTR path, DWORD options, REGSAM access, PHKEY opened)
{
    static const char root[] = "SYSTEM\\CurrentControlSet\\Enum\\";
    (void)options;
    (void)access;
    if (key != HKEY_LOCAL_MACHINE || strncmp(path, root, sizeof(root) - 1) || !path[sizeof(root) - 1])
        return ERROR_FILE_NOT_FOUND;
    ++fakeinf.open_keys;
    *opened = (HKEY)0x77;
    return ERROR_SUCCESS;
}

static LONG WINAPI enum_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                              LPDWORD size)
{
    if (key != (HKEY)0x77)
        return inner_query(key, name, reserved, type, data, size);
    if (strcmp(name, "UpperFilters"))
        return ERROR_FILE_NOT_FOUND;
    *type = value_type;
    *size = value_length;
    return ERROR_SUCCESS;
}

static LONG WINAPI enum_close(HKEY key)
{
    (void)key;
    --fakeinf.open_keys;
    return ERROR_SUCCESS;
}

static void *resolve_enum(const char *module, const char *name)
{
    (void)module;
    return !strcmp(name, "RegOpenKeyExA") ? (void *)enum_open :
           !strcmp(name, "RegQueryValueExA") ? (void *)enum_query :
           !strcmp(name, "RegCloseKey") ? (void *)enum_close : NULL;
}

void fakesel_filter_value(DWORD type, DWORD length)
{
    fakeinf.resolve = NULL;
    *(void **)&inner_query = real_resolve("advapi32.dll", "RegQueryValueExA", OS_OTHER);
    value_type = type;
    value_length = length;
    fakeinf.resolve = resolve_enum;
}

static void *resolve(const char *module, const char *name)
{
    (void)module;
    if (bad_mode && !strcmp(name, "SetupDiGetDeviceRegistryPropertyA"))
        return (void *)bad_get;
    return NULL;
}

/* Report property of device as truncated (mode 1) or with the REG_SZ
 * REG_BINARY type (mode 2) until the next fakesel_world. */
void fakesel_bad_property(unsigned device, DWORD property, int mode)
{
    if (!inner) {
        void *(*saved)(const char *, const char *) = fakeinf.resolve;
        fakeinf.resolve = NULL;
        inner = (P_Property)real_resolve("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA", OS_OTHER);
        fakeinf.resolve = saved;
    }
    bad_device = device + 1;
    bad_property = property;
    bad_mode = mode;
    fakeinf.resolve = resolve;
}

/* A fresh world under root and the real_system the modules read. */
int fakesel_world(const char *root, unsigned long major, unsigned long minor,
                  struct real_system *r)
{
    bad_mode = FAKESEL_GOOD;
    memset(r, 0, sizeof(*r));
    r->family = SETUP_NT_X86;
    r->arch = ARCH_X86;
    r->os = OS_OTHER;
    r->os_major = major;
    r->os_minor = minor;
    strcpy(r->system_root, root);
    return fakeinf_init(root, major, minor);
}

static const char msmouse[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=Mouse\r\n"
    "ClassGUID={4D36E96F-E325-11CE-BFC1-08002BE10318}\r\n"
    "\r\n"
    "[PS2_Inst]\r\n"
    "CopyFiles=PS2_Inst.CopyFiles\r\n"
    "\r\n"
    "%s"
    "[PS2_Inst.Services]\r\n"
    "AddService=i8042prt,0x00000002,i8042prt_Service_Inst\r\n"
    "AddService=mouclass,,mouclass_Service_Inst\r\n"
    "\r\n"
    "[PS2_Inst.HW]\r\n"
    "AddReg=%s\r\n"
    "\r\n"
    "[MouClass.Services]\r\n"
    "AddService=mouclass,,mouclass_Service_Inst\r\n"
    "\r\n"
    "[HID_Mouse_Inst.NT.HW]\r\n"
    "AddReg=HID_Mouse_Inst.AddReg\r\n";
static const char decorated[] =
    "[PS2_Inst.NT]\r\n"
    "CopyFiles=PS2_Inst.CopyFiles\r\n"
    "\r\n";
static const char keyboard[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=Keyboard\r\n"
    "\r\n"
    "[KbdClass.Services]\r\n"
    "AddService=kbdclass,,kbdclass_Service_Inst\r\n"
    "\r\n"
    "[HID_Keyboard_Inst.NT.HW]\r\n"
    "AddReg=HID_Keyboard_Inst.AddReg\r\n";
static const char input[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=HIDClass\r\n"
    "\r\n"
    "[HID_Inst.NT]\r\n"
    "CopyFiles=HID_Inst.CopyFiles.NT\r\n";

/* Write the stock INFs into root\Inf. decorate adds [PS2_Inst.NT], the
 * form whose actual install section is decorated; hw names the AddReg
 * section of [PS2_Inst.HW]; omit leaves keyboard.inf out. */
int fakesel_stock(const char *root, int decorate, const char *hw, int omit)
{
    char path[MAX_PATH], text[4096];
    sprintf(path, "%s\\Inf\\msmouse.inf", root);
    sprintf(text, msmouse, decorate ? decorated : "", hw ? hw : "PS2_Inst.HW.AddReg");
    if (!fakeinf_write_file(path, text))
        return 0;
    sprintf(path, "%s\\Inf\\keyboard.inf", root);
    if (omit)
        DeleteFileA(path);
    else if (!fakeinf_write_file(path, keyboard))
        return 0;
    sprintf(path, "%s\\Inf\\input.inf", root);
    return fakeinf_write_file(path, input);
}
