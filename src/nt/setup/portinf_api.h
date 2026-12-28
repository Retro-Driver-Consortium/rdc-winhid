/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PORTINF_API_H
#define RDC_PORTINF_API_H
#include <windows.h>
#include <setupapi.h>
#include "portinf_logic.h"
#include "setupreal.h"

/* Run-time SetupAPI and NewDev entry points shared by the x86 INF
 * modules. Every pointer is resolved through real_resolve, so no
 * module adds a static import. */
typedef BOOL (WINAPI *P_CopyOEMInf)(PCSTR, PCSTR, DWORD, DWORD, PSTR, DWORD, PDWORD, PSTR *);
typedef HDEVINFO (WINAPI *P_GetClassDevs)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL (WINAPI *P_EnumDeviceInfo)(HDEVINFO, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_GetInstanceId)(HDEVINFO, PSP_DEVINFO_DATA, PSTR, DWORD, PDWORD);
typedef BOOL (WINAPI *P_DestroyList)(HDEVINFO);
typedef HDEVINFO (WINAPI *P_CreateList)(const GUID *, HWND);
typedef BOOL (WINAPI *P_OpenDevice)(HDEVINFO, PCSTR, HWND, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_UninstallOEMInf)(PCSTR, DWORD, PVOID);
typedef BOOL (WINAPI *P_Mode)(BOOL);
typedef HKEY (WINAPI *P_OpenDriverKey)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, DWORD, DWORD, REGSAM);
typedef LONG (WINAPI *P_OpenPolicy)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *P_QueryValue)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *P_CloseKey)(HKEY);

/* The floor headers predate SP_DRVINFO_DATA_V2_A. setupapi.h packs its
 * structures to one byte on x86, so nothing stands before DriverVersion
 * there; the x64 ABI has a pointer-sized Reserved. SetupAPI refuses any
 * other size. */
typedef struct {
    DWORD size, type;
    UINT_PTR reserved;
    char description[LINE_LEN], manufacturer[LINE_LEN], provider[LINE_LEN];
    FILETIME date;
    DWORD version_low, version_high;
} INF_DRIVER_NODE;
#ifndef _WIN64
typedef char inf_driver_node_size[sizeof(INF_DRIVER_NODE) == 796 ? 1 : -1];
#endif
typedef BOOL (WINAPI *P_BuildDrivers)(HDEVINFO, PSP_DEVINFO_DATA, DWORD);
typedef BOOL (WINAPI *P_EnumDriver)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, DWORD, INF_DRIVER_NODE *);
typedef BOOL (WINAPI *P_DriverDetail)(HDEVINFO, PSP_DEVINFO_DATA, INF_DRIVER_NODE *,
                                    PSP_DRVINFO_DETAIL_DATA_A, DWORD, PDWORD);
typedef BOOL (WINAPI *P_SelectDriver)(HDEVINFO, PSP_DEVINFO_DATA, INF_DRIVER_NODE *);
typedef BOOL (WINAPI *P_DestroyDrivers)(HDEVINFO, PSP_DEVINFO_DATA, DWORD);
typedef BOOL (WINAPI *P_DevParams)(HDEVINFO, PSP_DEVINFO_DATA, PSP_DEVINSTALL_PARAMS_A);
typedef BOOL (WINAPI *P_ClassParams)(HDEVINFO, PSP_DEVINFO_DATA, PSP_CLASSINSTALL_HEADER, DWORD);
typedef BOOL (WINAPI *P_CallClassInstaller)(DI_FUNCTION, HDEVINFO, PSP_DEVINFO_DATA);
/* DiInstallDevice exists for wide text only and takes the W node. */
typedef struct {
    DWORD size, type;
    UINT_PTR reserved;
    WCHAR description[LINE_LEN], manufacturer[LINE_LEN], provider[LINE_LEN];
    FILETIME date;
    DWORD version_low, version_high;
} INF_DRIVER_NODE_W;
#ifndef _WIN64
typedef char inf_driver_node_w_size[sizeof(INF_DRIVER_NODE_W) == 1564 ? 1 : -1];
#endif
typedef BOOL (WINAPI *P_Install)(HWND, HDEVINFO, PSP_DEVINFO_DATA, INF_DRIVER_NODE_W *, DWORD, PBOOL);
typedef BOOL (WINAPI *P_SelectedDriver)(HDEVINFO, PSP_DEVINFO_DATA, INF_DRIVER_NODE_W *);

struct inf_api {
    P_CopyOEMInf copy;
    P_GetClassDevs get_class;
    P_EnumDeviceInfo enum_device;
    P_GetInstanceId instance;
    P_DestroyList destroy;
    P_CreateList create;
    P_OpenDevice open;
    P_UninstallOEMInf uninstall;
    P_Mode mode;
    P_BuildDrivers build;
    P_EnumDriver driver;
    P_DriverDetail detail;
    P_SelectDriver select;
    P_DestroyDrivers drop;
    P_DevParams get_params, set_params;
    P_CallClassInstaller call;
    P_Install install;
    P_SelectedDriver selected;
};

/* The public x86 layouts of CATALOG_INFO, SIP_INDIRECT_DATA with its
 * blobs, CRYPTCATMEMBER (mscat.h), WINTRUST_CATALOG_INFO, WINTRUST_DATA
 * (wintrust.h, ending at dwProvFlags as on Windows 2000, so every row
 * reads it as a complete structure) and DRIVER_VER_INFO (softpub.h),
 * which the floor headers lack. */
typedef struct {
    DWORD size;
    WCHAR file[MAX_PATH];
} INF_CATALOG_INFO;
typedef struct {
    DWORD size;
    BYTE *data;
} INF_BLOB;
typedef struct {
    LPSTR oid;
    INF_BLOB value;
} INF_TYPE_VALUE;
typedef struct {
    LPSTR oid;
    INF_BLOB parameters;
} INF_ALGORITHM;
typedef struct {
    INF_TYPE_VALUE data;
    INF_ALGORITHM algorithm;
    INF_BLOB digest;
} INF_INDIRECT;
typedef struct {
    DWORD size;
    LPWSTR tag, file;
    GUID subject;
    DWORD flags;
    INF_INDIRECT *indirect;
    DWORD cert_version, reserved;
    HANDLE reserved_handle;
    INF_BLOB encoded_indirect, encoded_member;
} INF_CAT_MEMBER;
typedef struct {
    DWORD size, catalog_version;
    LPCWSTR catalog, tag, member;
    HANDLE member_file;
    BYTE *hash;
    DWORD hash_size;
    const void *catalog_context;
} INF_TRUST_CATALOG;
typedef struct {
    DWORD size;
    LPVOID policy, sip;
    DWORD ui, revocation, choice;
    INF_TRUST_CATALOG *catalog;
    DWORD state_action;
    HANDLE state;
    LPWSTR url;
    DWORD provider_flags;
} INF_TRUST_DATA;
typedef struct {
    DWORD major, minor;
} INF_DRIVER_VERSION;
/* signer is a PCCERT_CONTEXT the caller frees. */
typedef struct {
    DWORD size;
    UINT_PTR reserved1, reserved2;
    DWORD platform, version;
    WCHAR version_text[MAX_PATH], signed_by[MAX_PATH];
    const void *signer;
    INF_DRIVER_VERSION low, high;
    DWORD build_low, build_high;
} INF_DRIVER_VER_INFO;

/* The families this port serves: x86 systems from 5.0, and x64 systems
 * from 5.2 in the native worker. real_ports requires the matching process
 * width, which a host fixture cannot have for x64. */
int real_inf_family(const struct real_system *);
/* The x64 family reads the NTamd64 sections. */
#define REAL_INF_AMD64(r) ((r)->family == SETUP_NT_X64)
/* Resolve the table for the exact route row of r. Return zero,
 * leaving the table unusable, when the family, architecture, row or
 * any export the row requires is unavailable. */
int real_inf_api_load(const struct real_system *, struct inf_api *);
int real_inf_terminated(const char *, unsigned);
#endif
