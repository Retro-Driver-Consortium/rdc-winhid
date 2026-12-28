/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: test/fakeinf.c */
/* s5-tests: fakeinf_oem_allocation fakeinf_refcounts fakeinf_fault_ordinal fakeinf_rebind fakeinf_inf_text fakeinf_cm fakeinf_trust fakeinf_store */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "../portinf_api.h"
#include "../setupreal.h"
#include "fakeinf.h"

/* Self-tests of the fake PnP and SetupAPI world. Each test starts a new
 * world in the fixture's working directory and drives it through the
 * resolved fakes, the way Setup does. */

static int errors;
static const char *current;
static char root[MAX_PATH], record[MAX_PATH], source_dir[MAX_PATH], source_inf[MAX_PATH];
#define CHECK(e) do { if (!(e)) { ++errors; printf("%s FAIL %d\n", current, __LINE__); } } while (0)

#define MOUSE_CLASS "{4D36E96F-E325-11CE-BFC1-08002BE10318}"
static const char test_inf[] =
    "; Fixture package\r\n"
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=Mouse\r\n"
    "ClassGUID=" MOUSE_CLASS "\r\n"
    "Provider=%Provider%\r\n"
    "DriverVer=x,1.2.3.4\r\n"
    "CatalogFile=rdctest.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Provider%=RDC,NTamd64\r\n"
    "\r\n"
    "[RDC]\r\n"
    "%Desc%=RDCTEST.Install,*PNP0F13,*PNP0F03\r\n"
    "\r\n"
    "[RDC.NTamd64]\r\n"
    "%Desc%=RDCTEST.Install,*PNP0F13\r\n"
    "\r\n"
    "[RDCTEST.Install.NT]\r\n"
    "CopyFiles=RDCTEST.Copy\r\n"
    "\r\n"
    "[RDCTEST.Install.NT.Services]\r\n"
    "AddService=RDCTEST,0x00000002,RDCTEST.Service\r\n"
    "\r\n"
    "[RDCTEST.Install.NT.HW]\r\n"
    "AddReg=RDCTEST.Filters\r\n"
    "\r\n"
    "[RDCTEST.Filters]\r\n"
    "HKR,,UpperFilters,0x00010008,rdctest\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Provider=\"Retro Driver Consortium\"\r\n"
    "Desc=\"Test pointer (RDC)\"\r\n";

typedef BOOL (WINAPI *P_Copy)(PCSTR, PCSTR, DWORD, DWORD, PSTR, DWORD, PDWORD, PSTR *);
typedef BOOL (WINAPI *P_Uninstall)(PCSTR, DWORD, PVOID);
typedef HINF (WINAPI *P_OpenInf)(PCSTR, PCSTR, DWORD, PUINT);
typedef VOID (WINAPI *P_CloseInf)(HINF);
typedef BOOL (WINAPI *P_FirstLine)(HINF, PCSTR, PCSTR, PINFCONTEXT);
typedef BOOL (WINAPI *P_NextLine)(PINFCONTEXT, PINFCONTEXT);
typedef BOOL (WINAPI *P_Field)(PINFCONTEXT, DWORD, PSTR, DWORD, PDWORD);
typedef BOOL (WINAPI *P_Actual)(HINF, PCSTR, PSTR, DWORD, PDWORD, PSTR *);
typedef DWORD (WINAPI *P_Status)(PULONG, PULONG, DWORD, ULONG);
typedef DWORD (WINAPI *P_Parent)(PDWORD, DWORD, ULONG);
typedef DWORD (WINAPI *P_DeviceId)(DWORD, PSTR, ULONG, ULONG);
typedef BOOL (WINAPI *P_GetProperty)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *P_SetProperty)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, const BYTE *, DWORD);
typedef LONG (WINAPI *P_Query)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *P_Close)(HKEY);
typedef BOOL (WINAPI *P_Acquire)(HANDLE *, const GUID *, DWORD);
typedef BOOL (WINAPI *P_Release)(HANDLE, DWORD);
typedef BOOL (WINAPI *P_Hash)(HANDLE, DWORD *, BYTE *, DWORD);
typedef HANDLE (WINAPI *P_EnumCatalog)(HANDLE, BYTE *, DWORD, DWORD, HANDLE *);
typedef BOOL (WINAPI *P_CatalogInfo)(HANDLE, void *, DWORD);
typedef BOOL (WINAPI *P_ReleaseCatalog)(HANDLE, HANDLE, DWORD);
typedef HANDLE (WINAPI *P_CatOpen)(LPWSTR, DWORD, DWORD, DWORD, DWORD);
typedef void *(WINAPI *P_Member)(HANDLE, LPWSTR);
typedef BOOL (WINAPI *P_CatClose)(HANDLE);
typedef LONG (WINAPI *P_Verify)(HWND, GUID *, LPVOID);

static void *api(const char *dll, const char *name)
{
    void *fn = real_resolve(dll, name, OS_OTHER);
    CHECK(fn != NULL);
    return fn;
}

static void path(char *out, const char *dir, const char *name)
{
    sprintf(out, "%s\\%s", dir, name);
}

static int exists(const char *p)
{
    return GetFileAttributesA(p) != 0xFFFFFFFFUL;
}

/* A fresh world with the fixture package in record\INF\1 and its catalog. */
static void world(unsigned long major, unsigned long minor)
{
    char p[MAX_PATH];
    CHECK(fakeinf_init(root, major, minor));
    CreateDirectoryA(record, NULL);
    path(p, record, "INF");
    CreateDirectoryA(p, NULL);
    CreateDirectoryA(source_dir, NULL);
    CHECK(fakeinf_write_file(source_inf, test_inf));
    path(p, source_dir, "rdctest.sys");
    CHECK(fakeinf_write_file(p, "MZ fixture driver"));
    path(p, source_dir, "rdctest.cat");
    CHECK(fakeinf_write_file(p, "fixture catalog"));
    CHECK(fakeinf_catalog_add("rdctest.cat", source_dir, "rdctest.inf|rdctest.sys",
                              FAKEINF_WHQL, 1) >= 0);
}

static int publish(char *dest, DWORD size)
{
    P_Copy copy = (P_Copy)api("setupapi.dll", "SetupCopyOEMInfA");
    DWORD need = 0;
    PSTR name = NULL;
    BOOL ok = copy(source_inf, source_dir, SPOST_PATH, 0, dest, size, &need, &name);
    if (ok)
        CHECK(need == strlen(dest) + 1 && name == dest + strlen(root) + 5);
    return ok;
}

static void fakeinf_oem_allocation(void)
{
    char dest[MAX_PATH], p[MAX_PATH], second[MAX_PATH];
    struct fakeinf_published *pub;
    world(5, 1);
    fakeinf.next_oem = 3;
    path(p, root, "Inf\\oem3.inf");
    CHECK(fakeinf_write_file(p, "foreign"));
    CHECK(publish(dest, sizeof(dest)));
    path(p, root, "Inf\\oem4.inf");
    CHECK(!strcmp(dest, p));
    pub = fakeinf_find_published("oem4.inf");
    CHECK(pub && pub->pnf && pub->catalog && !pub->store && pub->copies == 1);
    CHECK(pub && !strcmp(pub->original_inf, "rdctest.inf") && !strcmp(pub->original_catalog, "rdctest.cat"));
    path(p, root, "Inf\\oem4.pnf");
    CHECK(exists(p));
    /* Identical bytes reuse the publication; different bytes get the next name. */
    CHECK(publish(second, sizeof(second)) && !strcmp(second, dest) && pub && pub->copies == 2);
    CHECK(fakeinf_write_file(source_inf, "[Version]\r\nSignature=\"$Windows NT$\"\r\n"));
    CHECK(publish(second, sizeof(second)));
    path(p, root, "Inf\\oem5.inf");
    CHECK(!strcmp(second, p));
    CHECK(!publish(dest, 4) && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
}

static void fakeinf_refcounts(void)
{
    P_Uninstall uninstall;
    char dest[MAX_PATH], p[MAX_PATH];
    int ghost, live;
    world(5, 1);
    CHECK(publish(dest, sizeof(dest)));
    live = fakeinf_device("ACPI\\PNP0F13\\4&1", -1, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE_CLASS, 1);
    ghost = fakeinf_device("ACPI\\PNP0F13\\4&2", -1, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE_CLASS, 0);
    CHECK(live > 0 && ghost > 0);
    fakeinf_driver_key((unsigned)live, "oem0.inf", "RDCTEST.Install.NT", "*PNP0F13", "1.2.3.4", "RDC");
    fakeinf_driver_key((unsigned)ghost, "OEM0.INF", "RDCTEST.Install.NT", "*PNP0F13", "1.2.3.4", "RDC");
    CHECK(fakeinf_references("oem0.inf") == 2);
    uninstall = (P_Uninstall)api("setupapi.dll", "SetupUninstallOEMInfA");
    CHECK(!uninstall("oem0.inf", 0, NULL) && GetLastError() == 0xE000023DUL);
    fakeinf_driver_key((unsigned)live, NULL, NULL, NULL, NULL, NULL);
    CHECK(fakeinf_references("oem0.inf") == 1);
    CHECK(!uninstall("oem0.inf", 0, NULL));
    fakeinf_driver_key((unsigned)ghost, NULL, NULL, NULL, NULL, NULL);
    CHECK(uninstall("oem0.inf", 0, NULL));
    CHECK(!fakeinf_find_published("oem0.inf"));
    path(p, root, "Inf\\oem0.inf");
    CHECK(!exists(p));
    path(p, root, "Inf\\oem0.pnf");
    CHECK(!exists(p));
    CHECK(!uninstall("oem0.inf", 0, NULL) && GetLastError() == ERROR_FILE_NOT_FOUND);
    /* Windows 2000 has no SetupUninstallOEMInfA. */
    world(5, 0);
    CHECK(real_resolve("setupapi.dll", "SetupUninstallOEMInfA", OS_OTHER) == NULL);
}

static void fakeinf_fault_ordinal(void)
{
    static const char *const effects[] = {
        "SetupCopyOEMInfA", "SetupCopyOEMInfA:inf", "SetupCopyOEMInfA:pnf",
        "SetupCopyOEMInfA:catalog", "SetupCopyOEMInfA:end"
    };
    char dest[MAX_PATH], inf[MAX_PATH], pnf[MAX_PATH];
    unsigned clean, i, at;
    world(5, 1);
    CHECK(publish(dest, sizeof(dest)));
    clean = fakeinf.ordinal;
    CHECK(clean == 5);
    for (i = 0; i < 5; ++i)
        CHECK(fakeinf_trace_find(effects[i], 1) == i + 1);
    path(inf, root, "Inf\\oem0.inf");
    path(pnf, root, "Inf\\oem0.pnf");
    for (at = 1; at <= clean; ++at) {
        world(5, 1);
        fakeinf.fault_at = at;
        fakeinf.fault_error = ERROR_DISK_FULL;
        CHECK(!publish(dest, sizeof(dest)) && GetLastError() == ERROR_DISK_FULL);
        CHECK(fakeinf.ordinal == at);
        /* Earlier subeffects stay, later ones never happen. */
        CHECK(exists(inf) == (at > 2));
        CHECK(exists(pnf) == (at > 3));
        CHECK((fakeinf_find_published("oem0.inf") != NULL) == (at > 2));
        CHECK(publish(dest, sizeof(dest)));
    }
}

static void fakeinf_rebind(void)
{
    P_Query query = (P_Query)api("advapi32.dll", "RegQueryValueExA");
    P_Close close_key = (P_Close)api("advapi32.dll", "RegCloseKey");
    typedef HKEY (WINAPI *P_DriverKey)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, DWORD, DWORD, REGSAM);
    P_CreateList create = (P_CreateList)api("setupapi.dll", "SetupDiCreateDeviceInfoList");
    P_OpenDevice open = (P_OpenDevice)api("setupapi.dll", "SetupDiOpenDeviceInfoA");
    P_DestroyList destroy = (P_DestroyList)api("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    P_DriverKey driver_key = (P_DriverKey)api("setupapi.dll", "SetupDiOpenDevRegKey");
    SP_DEVINFO_DATA d;
    HDEVINFO list;
    HKEY key;
    char value[64];
    DWORD type, bytes = sizeof(value);
    int dev;
    world(5, 1);
    dev = fakeinf_device("ACPI\\PNP0F13\\4&1", -1, "*PNP0F13", "", MOUSE_CLASS, 1);
    fakeinf_driver_key((unsigned)dev, "msmouse.inf", "PS2_Inst", "*PNP0F13", "5.1.0.0", "Microsoft");
    fakeinf.rebind[0].at = fakeinf.ordinal + 2;
    fakeinf.rebind[0].device = (unsigned)dev;
    strcpy(fakeinf.rebind[0].inf_path, "oem9.inf");
    strcpy(fakeinf.rebind[0].inf_section, "Other.NT");
    list = create(NULL, NULL);
    CHECK(list != INVALID_HANDLE_VALUE);
    CHECK(!strcmp(fakeinf.device[dev].inf_path, "msmouse.inf"));
    memset(&d, 0, sizeof(d));
    d.cbSize = sizeof(d);
    CHECK(open(list, "acpi\\pnp0f13\\4&1", NULL, 0, &d));
    CHECK(fakeinf.rebind[0].fired && !strcmp(fakeinf.device[dev].inf_path, "oem9.inf"));
    key = driver_key(list, &d, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    CHECK(key != (HKEY)INVALID_HANDLE_VALUE);
    CHECK(query(key, "InfPath", NULL, &type, (LPBYTE)value, &bytes) == ERROR_SUCCESS &&
          type == REG_SZ && bytes == sizeof("oem9.inf") && !strcmp(value, "oem9.inf"));
    bytes = 2;
    CHECK(query(key, "InfSection", NULL, &type, (LPBYTE)value, &bytes) == ERROR_MORE_DATA &&
          bytes == sizeof("Other"));
    bytes = sizeof(value);
    CHECK(query(key, "InfSectionExt", NULL, &type, (LPBYTE)value, &bytes) == ERROR_SUCCESS &&
          !strcmp(value, ".NT"));
    CHECK(close_key(key) == ERROR_SUCCESS && destroy(list));
    CHECK(!fakeinf.open_keys && !fakeinf.open_lists);
}

static void fakeinf_inf_text(void)
{
    P_OpenInf open = (P_OpenInf)api("setupapi.dll", "SetupOpenInfFileA");
    P_CloseInf close_inf = (P_CloseInf)api("setupapi.dll", "SetupCloseInfFile");
    P_FirstLine first = (P_FirstLine)api("setupapi.dll", "SetupFindFirstLineA");
    P_NextLine next = (P_NextLine)api("setupapi.dll", "SetupFindNextLine");
    P_Field get = (P_Field)api("setupapi.dll", "SetupGetStringFieldA");
    P_Actual actual = (P_Actual)api("setupapi.dll", "SetupDiGetActualSectionToInstallA");
    INFCONTEXT c, n;
    HINF h;
    char text[128];
    DWORD need = 0;
    PSTR ext = NULL;
    UINT line = 7;
    world(5, 1);
    h = open(source_inf, NULL, INF_STYLE_WIN4, &line);
    CHECK(h != INVALID_HANDLE_VALUE && !line && fakeinf.open_infs == 1);
    CHECK(open(source_inf, "Keyboard", INF_STYLE_WIN4, NULL) == INVALID_HANDLE_VALUE &&
          GetLastError() == ERROR_CLASS_MISMATCH);
    CHECK(first(h, "Version", "Provider", &c));
    CHECK(get(&c, 1, text, sizeof(text), &need) && !strcmp(text, "Retro Driver Consortium") &&
          need == sizeof("Retro Driver Consortium"));
    CHECK(get(&c, 0, text, sizeof(text), NULL) && !strcmp(text, "Provider"));
    CHECK(!get(&c, 1, text, 3, &need) && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
    CHECK(first(h, "RDC", NULL, &c));
    CHECK(get(&c, 1, text, sizeof(text), NULL) && !strcmp(text, "RDCTEST.Install"));
    CHECK(get(&c, 3, text, sizeof(text), NULL) && !strcmp(text, "*PNP0F03"));
    CHECK(!get(&c, 4, text, sizeof(text), NULL));
    CHECK(!next(&c, &n) && GetLastError() == ERROR_LINE_NOT_FOUND);
    CHECK(first(h, "RDCTEST.Filters", NULL, &c));
    CHECK(!get(&c, 0, text, sizeof(text), NULL));
    CHECK(get(&c, 2, text, sizeof(text), NULL) && !text[0]);
    CHECK(get(&c, 4, text, sizeof(text), NULL) && !strcmp(text, "0x00010008"));
    CHECK(!first(h, "Missing", NULL, &c) && GetLastError() == ERROR_LINE_NOT_FOUND);
    CHECK(actual(h, "RDCTEST.Install", text, sizeof(text), &need, &ext) &&
          !strcmp(text, "RDCTEST.Install.NT") && ext == text + 15 && need == sizeof("RDCTEST.Install.NT"));
    CHECK(actual(h, "RDC", text, sizeof(text), NULL, &ext) && !strcmp(text, "RDC") && !ext);
    close_inf(h);
    CHECK(!fakeinf.open_infs);
}

static void fakeinf_cm(void)
{
    P_Status status = (P_Status)api("cfgmgr32.dll", "CM_Get_DevNode_Status");
    P_Parent parent = (P_Parent)api("cfgmgr32.dll", "CM_Get_Parent");
    P_DeviceId device_id = (P_DeviceId)api("cfgmgr32.dll", "CM_Get_Device_IDA");
    P_GetProperty property = (P_GetProperty)api("setupapi.dll", "SetupDiGetDeviceRegistryPropertyA");
    P_SetProperty set_property = (P_SetProperty)api("setupapi.dll", "SetupDiSetDeviceRegistryPropertyA");
    P_CreateList create = (P_CreateList)api("setupapi.dll", "SetupDiCreateDeviceInfoList");
    P_OpenDevice open = (P_OpenDevice)api("setupapi.dll", "SetupDiOpenDeviceInfoA");
    P_DestroyList destroy = (P_DestroyList)api("setupapi.dll", "SetupDiDestroyDeviceInfoList");
    SP_DEVINFO_DATA d;
    HDEVINFO list;
    ULONG st, problem;
    DWORD up, type, need;
    char text[64];
    BYTE bytes[64];
    int bus, child, ghost;
    world(5, 1);
    bus = fakeinf_device("ACPI\\PNP0303\\4&1", -1, "ACPI\\PNP0303", "", "", 1);
    child = fakeinf_device("ACPI\\PNP0F13\\4&1", bus, "*PNP0F13", "*PNP0F03|*PNP0F0E", MOUSE_CLASS, 1);
    ghost = fakeinf_device("ACPI\\PNP0F13\\4&2", bus, "*PNP0F13", "", MOUSE_CLASS, 0);
    CHECK(fakeinf_class(MOUSE_CLASS, "mouclass|rdcupper", "") == 0);
    fakeinf_device_filters((unsigned)child, 1, "rdctest");
    CHECK(parent(&up, (DWORD)child + 1, 0) == 0 && up == (DWORD)bus + 1);
    CHECK(parent(&up, up, 0) == 0 && up == 1);
    CHECK(parent(&up, up, 0) == 0x0D);
    CHECK(device_id((DWORD)child + 1, text, sizeof(text), 0) == 0 && !strcmp(text, "ACPI\\PNP0F13\\4&1"));
    memset(text, 'x', sizeof(text));
    CHECK(device_id((DWORD)child + 1, text, 16, 0) == 0 && text[15] == '1' && text[16] == 'x');
    CHECK(device_id((DWORD)child + 1, text, 15, 0) == 0x1A);
    CHECK(status(&st, &problem, (DWORD)child + 1, 0) == 0 && (st & 0x8) && !problem);
    CHECK(status(&st, &problem, (DWORD)ghost + 1, 0) == 0x0D);
    list = create(NULL, NULL);
    memset(&d, 0, sizeof(d));
    d.cbSize = sizeof(d);
    CHECK(open(list, "ACPI\\PNP0F13\\4&1", NULL, 0, &d) && d.DevInst == (DWORD)child + 1);
    CHECK(property(list, &d, SPDRP_COMPATIBLEIDS, &type, bytes, sizeof(bytes), &need) &&
          type == REG_MULTI_SZ && need == sizeof("*PNP0F03\0*PNP0F0E\0") &&
          !memcmp(bytes, "*PNP0F03\0*PNP0F0E\0", need));
    CHECK(property(list, &d, SPDRP_CLASSGUID, &type, bytes, sizeof(bytes), &need) &&
          !strcmp((char *)bytes, MOUSE_CLASS));
    CHECK(property(list, &d, SPDRP_UPPERFILTERS, &type, bytes, sizeof(bytes), &need) &&
          need == sizeof("rdctest") + 1);
    CHECK(!property(list, &d, SPDRP_LOWERFILTERS, &type, bytes, sizeof(bytes), &need) &&
          GetLastError() == ERROR_INVALID_DATA);
    CHECK(set_property(list, &d, SPDRP_UPPERFILTERS, (const BYTE *)"a\0b\0", 5) &&
          fakeinf.device[child].upper_len == 5);
    CHECK(!set_property(list, &d, SPDRP_UPPERFILTERS, (const BYTE *)"ab", 2));
    CHECK(set_property(list, &d, SPDRP_UPPERFILTERS, NULL, 0) && !fakeinf.device[child].upper_len);
    CHECK(destroy(list));
    CHECK(!fakeinf.open_keys && !fakeinf.open_lists);
}

static void fakeinf_trust(void)
{
    P_Acquire acquire = (P_Acquire)api("wintrust.dll", "CryptCATAdminAcquireContext");
    P_Release release = (P_Release)api("wintrust.dll", "CryptCATAdminReleaseContext");
    P_Hash hash = (P_Hash)api("wintrust.dll", "CryptCATAdminCalcHashFromFileHandle");
    P_EnumCatalog find = (P_EnumCatalog)api("wintrust.dll", "CryptCATAdminEnumCatalogFromHash");
    P_CatalogInfo info = (P_CatalogInfo)api("wintrust.dll", "CryptCATCatalogInfoFromContext");
    P_ReleaseCatalog release_catalog = (P_ReleaseCatalog)api("wintrust.dll",
                                                            "CryptCATAdminReleaseCatalogContext");
    P_CatOpen cat_open = (P_CatOpen)api("wintrust.dll", "CryptCATOpen");
    P_Member member = (P_Member)api("wintrust.dll", "CryptCATGetMemberInfo");
    P_CatClose cat_close = (P_CatClose)api("wintrust.dll", "CryptCATClose");
    P_Verify verify = (P_Verify)api("wintrust.dll", "WinVerifyTrust");
    static GUID driver = { 0xF750E6C3, 0x38EE, 0x11D1, { 0x85, 0xE5, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE } };
    static GUID generic = { 0x00AAC56B, 0xCD44, 0x11D0, { 0x8C, 0xC2, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE } };
    struct { DWORD size; WCHAR file[MAX_PATH]; } catalog_info;
    struct { DWORD size, version; LPCWSTR catalog, tag, member; HANDLE file; } wvt_catalog;
    struct { DWORD size; LPVOID policy, sip; DWORD ui, revocation, choice; void *catalog;
             DWORD state_action; HANDLE state; LPWSTR url; DWORD flags, context; } wvt;
    struct { DWORD size; DWORD r1, r2; DWORD platform, version; WCHAR version_text[MAX_PATH],
             signed_by[MAX_PATH]; const void *signer; OSVERSIONINFOA low, high; DWORD bl, bh; } ver;
    struct { DWORD size; LPWSTR tag, file; } *m;
    char dest[MAX_PATH], sys[MAX_PATH], tag[41], text[MAX_PATH];
    WCHAR wide_tag[41], wide_cat[MAX_PATH], wide_sys[MAX_PATH];
    HANDLE admin = NULL, file, ctx, cat, previous;
    BYTE digest[20];
    DWORD length = 0;
    unsigned i;
    world(5, 1);
    CHECK(publish(dest, sizeof(dest)));
    path(sys, source_dir, "rdctest.sys");
    CHECK(fakeinf_sha1_file(sys, tag));
    CHECK(acquire(&admin, &driver, 0) && admin);
    file = CreateFileA(sys, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(!hash(file, &length, NULL, 0) && length == 20);
    CHECK(hash(file, &length, digest, 0));
    CloseHandle(file);
    previous = NULL;
    ctx = find(admin, digest, 20, 0, &previous);
    CHECK(ctx != NULL);
    catalog_info.size = sizeof(catalog_info);
    CHECK(info(ctx, &catalog_info, 0));
    for (i = 0; catalog_info.file[i]; ++i)
        text[i] = (char)catalog_info.file[i];
    text[i] = 0;
    CHECK(strstr(text, "\\System32\\CatRoot\\" FAKEINF_CATROOT "\\oem0.cat") != NULL);
    previous = ctx;
    CHECK(find(admin, digest, 20, 0, &previous) == NULL && !previous);
    CHECK(!fakeinf.open_catinfo);
    ctx = find(admin, digest, 20, 0, NULL);
    CHECK(release_catalog(admin, ctx, 0) && !fakeinf.open_catinfo);
    for (i = 0; i <= 40; ++i)
        wide_tag[i] = (WCHAR)tag[i];
    sprintf(text, "%s\\rdctest.cat", source_dir);
    for (i = 0; text[i]; ++i)
        wide_cat[i] = (WCHAR)text[i];
    wide_cat[i] = 0;
    cat = cat_open(wide_cat, 0, 0, 0, 0);
    CHECK(cat != INVALID_HANDLE_VALUE);
    m = member(cat, wide_tag);
    CHECK(m && m->tag && m->file && m->file[0] == 'r');
    CHECK(cat_close(cat) && release(admin, 0));
    CHECK(!fakeinf.open_admins && !fakeinf.open_catalogs);
    for (i = 0; sys[i]; ++i)
        wide_sys[i] = (WCHAR)sys[i];
    wide_sys[i] = 0;
    memset(&wvt_catalog, 0, sizeof(wvt_catalog));
    wvt_catalog.size = sizeof(wvt_catalog);
    wvt_catalog.catalog = wide_cat;
    wvt_catalog.tag = wide_tag;
    wvt_catalog.member = wide_sys;
    memset(&wvt, 0, sizeof(wvt));
    wvt.size = sizeof(wvt);
    wvt.ui = 2;
    wvt.choice = 2;
    wvt.catalog = &wvt_catalog;
    wvt.flags = 0x1000;
    memset(&ver, 0, sizeof(ver));
    ver.size = sizeof(ver);
    wvt.policy = &ver;
    CHECK(verify((HWND)INVALID_HANDLE_VALUE, &driver, &wvt) == 0);
    CHECK(fakeinf.wvt_driver_action && fakeinf.wvt_ui == 2 && fakeinf.wvt_provflags == 0x1000);
    CHECK(ver.signed_by[0] == 'M' && ver.signed_by[10] == 'W' && !ver.signer);
    fakeinf.catalog[0].trust = FAKEINF_PUBLISHER;
    strcpy(fakeinf.catalog[0].signer, "Retro Driver Consortium");
    CHECK(verify(NULL, &driver, &wvt) == (LONG)0x800B0004UL && ver.signed_by[0] == 'R');
    CHECK(verify(NULL, &generic, &wvt) == 0 && !fakeinf.wvt_driver_action);
    fakeinf.catalog[0].trust = FAKEINF_UNTRUSTED;
    CHECK(verify(NULL, &driver, &wvt) == (LONG)0x800B0004UL);
    CHECK(verify(NULL, &generic, &wvt) == (LONG)0x800B0109UL);
    fakeinf.catalog[0].trust = FAKEINF_UNSIGNED;
    CHECK(verify(NULL, &driver, &wvt) == (LONG)0x800B0100UL);
    /* A SHA-256-only signature fails on 5.x and Vista and passes on 7. */
    fakeinf.catalog[0].trust = FAKEINF_WHQL;
    fakeinf.catalog[0].sha1_signature = 0;
    CHECK(verify(NULL, &driver, &wvt) == (LONG)0x800B0100UL);
    fakeinf.os_major = 6;
    fakeinf.os_minor = 1;
    CHECK(verify(NULL, &driver, &wvt) == 0);
    /* A tampered member fails its digest. */
    CHECK(fakeinf_write_file(sys, "MZ tampered driver"));
    CHECK(verify(NULL, &driver, &wvt) == (LONG)0x80096010UL);
    CHECK(fakeinf.wvt_calls == 9);
}

/* From Windows Vista on a published package also has a store folder. */
static void fakeinf_store(void)
{
    char name[MAX_PATH];
    struct fakeinf_published *pub;
    world(6, 1);
    CHECK(publish(name, sizeof(name)));
    pub = fakeinf_find_published(strrchr(name, '\\') + 1);
    CHECK(pub && pub->store &&
          strstr(pub->store_path, "\\DriverStore\\FileRepository\\rdctest.inf_x86_0\\") != NULL);
    world(5, 1);
    CHECK(publish(name, sizeof(name)));
    pub = fakeinf_find_published(strrchr(name, '\\') + 1);
    CHECK(pub && !pub->store);
}

struct test {
    const char *name;
    void (*run)(void);
};
static const struct test tests[] = {
    { "fakeinf_oem_allocation", fakeinf_oem_allocation },
    { "fakeinf_refcounts", fakeinf_refcounts },
    { "fakeinf_fault_ordinal", fakeinf_fault_ordinal },
    { "fakeinf_rebind", fakeinf_rebind },
    { "fakeinf_inf_text", fakeinf_inf_text },
    { "fakeinf_cm", fakeinf_cm },
    { "fakeinf_trust", fakeinf_trust },
    { "fakeinf_store", fakeinf_store }
};

int main(int argc, char **argv)
{
    unsigned i, ran = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!GetCurrentDirectoryA(sizeof(root) - 64, root))
        return 2;
    strcat(root, "\\world");
    CreateDirectoryA(root, NULL);
    path(record, root, "Record");
    path(source_dir, record, "INF\\1");
    path(source_inf, source_dir, "rdctest.inf");
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        int before = errors;
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        tests[i].run();
        ++ran;
        if (errors == before)
            printf("%s ok\n", tests[i].name);
    }
    if (!ran) {
        printf("no test named %s\n", argc > 1 ? argv[1] : "");
        return 2;
    }
    return errors != 0;
}
