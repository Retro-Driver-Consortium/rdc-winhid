/*
 * pnpinst.c - instusb on Windows 2000 / XP (x86 and x64): Plug and Play
 * installation of the WDM driver from the 2kxp folder next to instusb.exe.
 *
 *  - USBWIN INF files of an earlier installation are taken out of the INF
 *    folder, the new ones go in (SetupCopyOEMInf)
 *  - the USBWIN device bus is created (root enumerated, USBWIN\Bus) - not
 *    where text-mode setup installed the driver (TXTSETUP.OEM): there the
 *    first host controller is the bus (the system may boot from its disks)
 *  - every present device that usbwin.inf names gets usbwin.sys - but USB host
 *    controllers only as the controller policy says:
 *      UHCI, OHCI   Windows' own driver (2000: uhcd / openhci, XP: usbuhci /
 *                   usbohci), which both systems have
 *      EHCI         Windows' driver where Windows has one (2000 SP4 and
 *                   later, XP SP1 and later, XP x64 / Server 2003, or a USB
 *                   2.0 package that put usbehci.sys in), otherwise USBWIN
 *      xHCI, USB4   USBWIN (Windows 2000 / XP have no driver)
 *    /all gives every controller to USBWIN (as earlier test builds did), /ehci the EHCI
 *    controllers, /noehci none of them.  A controller an earlier installation
 *    gave to USBWIN that the policy now leaves to Windows gets Windows' driver
 *    back.  Card readers, Thunderbolt / USB4 host interfaces and I2C
 *    controllers are always USBWIN's.
 *  - the driver parameters that follow from it: IntelRouteToXhci (2 when
 *    Windows drives the EHCI: only SuperSpeed goes to xHCI), WindowsCamera
 *    (1 when Windows has its camera driver usbvideo.sys)
 *  - the keyboard and mouse of the bus get their driver
 *  - i8042prt's PS/2 mouse gets usbwin as an upper filter (touch pads, see
 *    wdmps2.c) unless /nops2 is given
 *  - the disks of Windows' USB storage driver (USBSTOR\...) get usbwin as a
 *    lower filter of disk.sys (RemovableAsFixed, see wdmflt.c); instusb
 *    /filters does that for disks that came later (usbmon runs it)
 *
 * Removal gives the devices back to Windows' drivers.  SetupAPI cannot
 * install devices from a 32 bit program on 64 bit Windows: there the 64 bit
 * instusb.exe (2kxp\amd64) does the work.
 *
 * SetupAPI and newdev are loaded at run time: instusb.exe also runs on NT 3.1.
 */

#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

void PnpPrint(const char *Fmt, ...);
#define Print PnpPrint

#ifndef INSTALLFLAG_FORCE
#define INSTALLFLAG_FORCE 0x00000001
#endif
#ifndef DICD_GENERATE_ID
#define DICD_GENERATE_ID 0x00000001
#endif

typedef BOOL (WINAPI *P_UpdateDriver)(HWND, LPCSTR, LPCSTR, DWORD, PBOOL);
typedef BOOL (WINAPI *P_CopyOEMInf)(PCSTR, PCSTR, DWORD, DWORD, PSTR, DWORD, PDWORD, PSTR *);
typedef HDEVINFO (WINAPI *P_GetClassDevs)(const GUID *, PCSTR, HWND, DWORD);
typedef BOOL (WINAPI *P_EnumDeviceInfo)(HDEVINFO, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_GetDevRegProp)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);
typedef BOOL (WINAPI *P_SetDevRegProp)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, const BYTE *, DWORD);
typedef HDEVINFO (WINAPI *P_CreateList)(const GUID *, HWND);
typedef BOOL (WINAPI *P_CreateInfo)(HDEVINFO, PCSTR, const GUID *, PCSTR, HWND, DWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_CallClassInstaller)(DI_FUNCTION, HDEVINFO, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_DestroyList)(HDEVINFO);
typedef BOOL (WINAPI *P_UninstallOEMInf)(PCSTR, DWORD, PVOID);
typedef DWORD (WINAPI *P_LocateDevNode)(PDWORD, PCSTR, ULONG);
typedef DWORD (WINAPI *P_Reenumerate)(DWORD, ULONG);
typedef BOOL (WINAPI *P_BuildDrivers)(HDEVINFO, PSP_DEVINFO_DATA, DWORD);
typedef BOOL (WINAPI *P_EnumDriver)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, DWORD, PSP_DRVINFO_DATA_V2_A);
typedef BOOL (WINAPI *P_DriverParams)(HDEVINFO, PSP_DEVINFO_DATA, PSP_DRVINFO_DATA_V2_A, PSP_DRVINSTALL_PARAMS);
typedef BOOL (WINAPI *P_DriverDetail)(HDEVINFO, PSP_DEVINFO_DATA, PSP_DRVINFO_DATA_V2_A, PSP_DRVINFO_DETAIL_DATA_A, DWORD,
                                      PDWORD);
typedef BOOL (WINAPI *P_SelectDriver)(HDEVINFO, PSP_DEVINFO_DATA, PSP_DRVINFO_DATA_V2_A);
typedef BOOL (WINAPI *P_DestroyDrivers)(HDEVINFO, PSP_DEVINFO_DATA, DWORD);
typedef BOOL (WINAPI *P_DevParams)(HDEVINFO, PSP_DEVINFO_DATA, PSP_DEVINSTALL_PARAMS_A);
typedef BOOL (WINAPI *P_SetClassInstallParams)(HDEVINFO, PSP_DEVINFO_DATA, PSP_CLASSINSTALL_HEADER, DWORD);
typedef BOOL (WINAPI *P_GetInstanceId)(HDEVINFO, PSP_DEVINFO_DATA, PSTR, DWORD, PDWORD);

static P_UpdateDriver UpdateDriver;
static P_CopyOEMInf CopyOEMInf;
static P_GetClassDevs GetClassDevs;
static P_EnumDeviceInfo EnumDeviceInfo;
static P_GetDevRegProp GetDevRegProp;
static P_SetDevRegProp SetDevRegProp;
static P_CreateList CreateList;
static P_CreateInfo CreateInfo;
static P_CallClassInstaller CallClassInstaller;
static P_DestroyList DestroyList;
static P_UninstallOEMInf UninstallOEMInf;
static P_LocateDevNode LocateDevNode;
typedef CONFIGRET (WINAPI *P_NodeStatus)(PULONG, PULONG, DEVINST, ULONG);
static P_NodeStatus NodeStatus;
static P_Reenumerate Reenumerate;
static P_BuildDrivers BuildDrivers;
static P_EnumDriver EnumDriver;
static P_DriverParams DriverParams;
static P_DriverDetail DriverDetail;
static P_SelectDriver SelectDriver;
static P_DestroyDrivers DestroyDrivers;
static P_DevParams GetDevParams;
static P_SetClassInstallParams SetClassInstallParams;
static P_GetInstanceId GetInstanceId;

/* no C runtime: ZeroMemory needs memset */
void *memset(void *D, int C, size_t N)
{
    volatile unsigned char *d = (volatile unsigned char *)D;

    while (N-- > 0) {
        *d++ = (unsigned char)C;
    }
    return D;
}

static const GUID GuidUsb = { 0x36FC9E60, 0xC465, 0x11CF, { 0x80, 0x56, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const char *Infs[] = { "usbwin.inf", "usbwkbd.inf", "usbwmou.inf" };

static BOOL Load(void)
{
    HMODULE s = LoadLibraryA("setupapi.dll");
    HMODULE n = LoadLibraryA("newdev.dll");
    HMODULE c = LoadLibraryA("cfgmgr32.dll");

    if (s == NULL || n == NULL || c == NULL) {
        Print("SetupAPI is not available (error %lu)\r\n", GetLastError());
        return FALSE;
    }
    UpdateDriver = (P_UpdateDriver)GetProcAddress(n, "UpdateDriverForPlugAndPlayDevicesA");
    CopyOEMInf = (P_CopyOEMInf)GetProcAddress(s, "SetupCopyOEMInfA");
    GetClassDevs = (P_GetClassDevs)GetProcAddress(s, "SetupDiGetClassDevsA");
    EnumDeviceInfo = (P_EnumDeviceInfo)GetProcAddress(s, "SetupDiEnumDeviceInfo");
    GetDevRegProp = (P_GetDevRegProp)GetProcAddress(s, "SetupDiGetDeviceRegistryPropertyA");
    SetDevRegProp = (P_SetDevRegProp)GetProcAddress(s, "SetupDiSetDeviceRegistryPropertyA");
    CreateList = (P_CreateList)GetProcAddress(s, "SetupDiCreateDeviceInfoList");
    CreateInfo = (P_CreateInfo)GetProcAddress(s, "SetupDiCreateDeviceInfoA");
    CallClassInstaller = (P_CallClassInstaller)GetProcAddress(s, "SetupDiCallClassInstaller");
    DestroyList = (P_DestroyList)GetProcAddress(s, "SetupDiDestroyDeviceInfoList");
    UninstallOEMInf = (P_UninstallOEMInf)GetProcAddress(s, "SetupUninstallOEMInfA");    /* XP and later */
    LocateDevNode = (P_LocateDevNode)GetProcAddress(s, "CM_Locate_DevNodeA");
    Reenumerate = (P_Reenumerate)GetProcAddress(s, "CM_Reenumerate_DevNode");
    NodeStatus = (P_NodeStatus)GetProcAddress(c, "CM_Get_DevNode_Status");
    BuildDrivers = (P_BuildDrivers)GetProcAddress(s, "SetupDiBuildDriverInfoList");
    EnumDriver = (P_EnumDriver)GetProcAddress(s, "SetupDiEnumDriverInfoA");
    DriverParams = (P_DriverParams)GetProcAddress(s, "SetupDiGetDriverInstallParamsA");
    DriverDetail = (P_DriverDetail)GetProcAddress(s, "SetupDiGetDriverInfoDetailA");
    SelectDriver = (P_SelectDriver)GetProcAddress(s, "SetupDiSetSelectedDriverA");
    DestroyDrivers = (P_DestroyDrivers)GetProcAddress(s, "SetupDiDestroyDriverInfoList");
    GetDevParams = (P_DevParams)GetProcAddress(s, "SetupDiGetDeviceInstallParamsA");
    SetClassInstallParams = (P_SetClassInstallParams)GetProcAddress(s, "SetupDiSetClassInstallParamsA");
    GetInstanceId = (P_GetInstanceId)GetProcAddress(s, "SetupDiGetDeviceInstanceIdA");
    if (UpdateDriver == NULL || CopyOEMInf == NULL || GetClassDevs == NULL || EnumDeviceInfo == NULL ||
        GetDevRegProp == NULL || SetDevRegProp == NULL || CreateList == NULL || CreateInfo == NULL ||
        CallClassInstaller == NULL || DestroyList == NULL || BuildDrivers == NULL || EnumDriver == NULL ||
        DriverParams == NULL || DriverDetail == NULL || SelectDriver == NULL || DestroyDrivers == NULL ||
        GetDevParams == NULL || NodeStatus == NULL) {
        Print("SetupAPI lacks a function this program needs\r\n");
        return FALSE;
    }
    return TRUE;
}

static BOOL SameNoCase(const char *A, const char *B)
{
    while (*A && *B) {
        char a = *A++, b = *B++;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) {
            return FALSE;
        }
    }
    return *A == 0 && *B == 0;
}

static BOOL Contains(const char *Text, const char *Part)
{
    int n = lstrlenA(Part);
    const char *p;

    for (p = Text; *p; p++) {
        int i;
        for (i = 0; i < n && p[i] == Part[i]; i++) {
        }
        if (i == n) {
            return TRUE;
        }
    }
    return FALSE;
}

/* the hardware ids usbwin.inf names: "%x.Desc% = Section, ID" lines of the [USBWIN] section */
#define MAX_IDS 512
static char IdBuf[32768];
static char *Ids[MAX_IDS];
static int NIds;

static BOOL ReadIds(const char *Inf)
{
    HANDLE f = CreateFileA(Inf, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0;
    char *p, *line;
    BOOL in = FALSE;

    if (f == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    ReadFile(f, IdBuf, sizeof(IdBuf) - 1, &n, NULL);
    CloseHandle(f);
    IdBuf[n] = 0;
    for (p = IdBuf; *p && NIds < MAX_IDS;) {
        line = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        while (*p == '\r' || *p == '\n') *p++ = 0;
        if (line[0] == '[') {
            in = SameNoCase(line, "[USBWIN]");
            continue;
        }
        if (in && line[0] == '%') {
            char *c = line;
            while (*c && *c != ',') c++;
            if (*c == ',') {
                c++;
                while (*c == ' ') c++;
                Ids[NIds++] = c;
            }
        }
    }
    return NIds > 0;
}

static BOOL Named(const char *MultiSz)
{
    const char *s;
    int i;

    for (s = MultiSz; *s; s += lstrlenA(s) + 1) {
        for (i = 0; i < NIds; i++) {
            if (SameNoCase(s, Ids[i])) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

static BOOL BusExists(void)
{
    HDEVINFO h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA d;
    char buf[1024];
    DWORD i, type;
    BOOL found = FALSE;

    if (h == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    for (i = 0; !found; i++) {
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(buf, sizeof(buf));
        if (GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)buf, sizeof(buf) - 2, NULL) &&
            SameNoCase(buf, "USBWIN\\Bus")) {
            found = TRUE;
        }
    }
    DestroyList(h);
    return found;
}

/* text-mode setup installed usbwin.sys from the driver disk (TXTSETUP.OEM [Config.usbwin]) */
static BOOL FromTextSetup(void)
{
    HKEY k;
    DWORD v = 0, type = 0, len = sizeof(v);

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Services\\usbwin\\Parameters", 0, KEY_READ,
                      &k) != ERROR_SUCCESS) {
        return FALSE;
    }
    if (RegQueryValueExA(k, "OemSetup", NULL, &type, (LPBYTE)&v, &len) != ERROR_SUCCESS || type != REG_DWORD) {
        v = 0;
    }
    RegCloseKey(k);
    return v == 1;
}

static BOOL MakeBus(void)
{
    HDEVINFO h = CreateList(&GuidUsb, NULL);
    SP_DEVINFO_DATA d;
    static const char hw[] = "USBWIN\\Bus\0";
    BOOL ok;

    if (h == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    d.cbSize = sizeof(d);
    ok = CreateInfo(h, "USB", &GuidUsb, NULL, NULL, DICD_GENERATE_ID, &d) &&
         SetDevRegProp(h, &d, SPDRP_HARDWAREID, (const BYTE *)hw, sizeof(hw)) &&
         CallClassInstaller(DIF_REGISTERDEVICE, h, &d);
    if (!ok) {
        Print("  cannot create the USBWIN device bus (error %lu)\r\n", GetLastError());
    }
    DestroyList(h);
    return ok;
}

/* usbwin.sys for the device with this id (and the others that have it), also over Windows' own driver */
static BOOL Update(const char *Id, const char *Inf, BOOL *Reboot)
{
    BOOL r = FALSE;

    if (UpdateDriver(NULL, Id, Inf, INSTALLFLAG_FORCE, &r)) {
        if (r) {
            *Reboot = TRUE;
        }
        return TRUE;
    }
    return FALSE;
}

/* Dir ends with a backslash: the INF files are in Dir\2kxp (instusb.exe of the
   release), Dir (instusb.exe inside 2kxp) or Dir\.. (2kxp\amd64\instusb.exe) */
static void InfPath(char *Out, const char *Dir, const char *Name)
{
    static const char *where[] = { "2kxp\\", "", "..\\" };
    int i;

    for (i = 0; i < 3; i++) {
        char full[MAX_PATH], *part;
        wsprintfA(full, "%s%s%s", Dir, where[i], Name);
        if (GetFullPathNameA(full, MAX_PATH, Out, &part) == 0) {
            lstrcpyA(Out, full);
        }
        if (GetFileAttributesA(Out) != 0xFFFFFFFF) {
            return;
        }
    }
    wsprintfA(Out, "%s2kxp\\%s", Dir, Name);
}

BOOL PnpWow64(void)
{
    typedef BOOL (WINAPI *P_IsWow64)(HANDLE, PBOOL);
    P_IsWow64 f = (P_IsWow64)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process");
    BOOL w = FALSE;

    return f != NULL && f(GetCurrentProcess(), &w) && w;
}

/* 64 bit Windows: the 64 bit instusb.exe does it */
static int RunNative(const char *Dir, const char *Cmd)
{
    char exe[MAX_PATH], line[1024];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD rc = 1;
    const char *args = Cmd;

    /* the arguments after the program name */
    if (*args == '"') {
        args++;
        while (*args && *args != '"') args++;
        if (*args) args++;
    } else {
        while (*args && *args != ' ') args++;
    }
    wsprintfA(exe, "%s2kxp\\amd64\\instusb.exe", Dir);
    if (GetFileAttributesA(exe) == 0xFFFFFFFF) {
        wsprintfA(exe, "%samd64\\instusb.exe", Dir);
    }
    {
        /* the copy the 64 bit instusb left in the 64 bit system folder (usbmon runs instusb
           /filters from the system folder); a 32 bit program sees that folder only with the file
           system redirection off */
        typedef BOOL (WINAPI *P_Redir)(PVOID *);
        HMODULE k = GetModuleHandleA("kernel32.dll");
        P_Redir off = (P_Redir)GetProcAddress(k, "Wow64DisableWow64FsRedirection");
        P_Redir on = (P_Redir)GetProcAddress(k, "Wow64RevertWow64FsRedirection");
        PVOID old = NULL;
        char win[MAX_PATH];
        BOOL ok = FALSE;
        if (GetFileAttributesA(exe) == 0xFFFFFFFF && off != NULL && on != NULL && GetWindowsDirectoryA(win, MAX_PATH)) {
            wsprintfA(exe, "%s\\System32\\instusb64.exe", win);
            if (off(&old)) {
                wsprintfA(line, "\"%s\"%s /pnp", exe, args);
                ZeroMemory(&si, sizeof(si));
                si.cb = sizeof(si);
                ok = GetFileAttributesA(exe) != 0xFFFFFFFF &&
                     CreateProcessA(exe, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
                on(old);
            }
            if (ok) {
                goto started;
            }
        }
    }
    if (GetFileAttributesA(exe) == 0xFFFFFFFF) {
        Print("This is 64 bit Windows: 2kxp\\amd64\\instusb.exe is needed and missing.\r\n");
        return 1;
    }
    wsprintfA(line, "\"%s\"%s /pnp", exe, args);
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessA(exe, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        Print("Cannot start %s (error %lu)\r\n", exe, GetLastError());
        return 1;
    }
started:
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &rc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)rc;
}

/* ------------------------------------------------------------------ */
/* What Windows has                                                     */
/* ------------------------------------------------------------------ */

static BOOL FileExists(const char *Path)
{
    return GetFileAttributesA(Path) != 0xFFFFFFFF;
}

/* lstrcpynA is missing on NT 3.1 */
static void Cpyn(char *D, const char *S, int N)
{
    int i;

    for (i = 0; i + 1 < N && S[i]; i++) {
        D[i] = S[i];
    }
    if (N > 0) {
        D[i] = 0;
    }
}

/* Windows version and service pack (GetVersionExA is looked up: instusb.exe also runs on NT 3.1) */
static void WinVersion(DWORD *Maj, DWORD *Min, DWORD *Sp)
{
    typedef BOOL (WINAPI *P_GetVersionEx)(OSVERSIONINFOA *);
    P_GetVersionEx gv = (P_GetVersionEx)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetVersionExA");
    OSVERSIONINFOEXA v;

    ZeroMemory(&v, sizeof(v));
    v.dwOSVersionInfoSize = sizeof(v);
    *Maj = 5;
    *Min = 0;
    *Sp = 0;
    if (gv != NULL && gv((OSVERSIONINFOA *)&v)) {
        *Maj = v.dwMajorVersion;
        *Min = v.dwMinorVersion;
        *Sp = v.wServicePackMajor;
    }
}

/*
 * Windows has a USB 2.0 (EHCI) driver: Windows 2000 from SP4 on (usb2.inf, usbehci.sys, usbhub20.sys),
 * XP from SP1 on (usbport.inf), XP x64 and Server 2003 always.  Windows 2000 SP0 - SP3 and XP RTM have
 * none in the box; the USB 2.0 packages of the time (Windows Update / OEMs) put usbehci.sys in.
 */
static BOOL EhciByOs(void)
{
    DWORD maj, min, sp;
    char f[MAX_PATH];

    WinVersion(&maj, &min, &sp);
    if (maj > 5 || (maj == 5 && min >= 2) || (maj == 5 && min == 1 && sp >= 1) || (maj == 5 && min == 0 && sp >= 4)) {
        return TRUE;
    }
    GetSystemDirectoryA(f, sizeof(f));
    lstrcatA(f, "\\drivers\\usbehci.sys");
    return FileExists(f);
}

/* Windows' camera driver (usbvideo.sys, USB Video Class): XP SP2 and later, Server 2003 SP1 and XP x64 */
static BOOL UvcByOs(void)
{
    char f[MAX_PATH];

    GetWindowsDirectoryA(f, sizeof(f));
    lstrcatA(f, "\\inf\\usbvideo.inf");
    return FileExists(f);
}

/* "/set Name=" on the command line: the user decides that parameter */
static BOOL UserSets(const char *Cmd, const char *Name)
{
    char pat[80];
    int n, i;
    const char *p;

    wsprintfA(pat, "/set %s=", Name);
    n = lstrlenA(pat);
    for (p = Cmd; *p; p++) {
        for (i = 0; i < n && p[i]; i++) {
            char a = p[i], b = pat[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) {
                break;
            }
        }
        if (i == n) {
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL Switch(const char *Cmd, const char *Arg)
{
    int n = lstrlenA(Arg), i;
    const char *p;

    for (p = Cmd; *p; p++) {
        for (i = 0; i < n; i++) {
            char a = p[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (a != Arg[i]) {
                break;
            }
        }
        if (i == n && (p[n] == 0 || p[n] == ' ' || p[n] == '\t')) {
            return TRUE;
        }
    }
    return FALSE;
}

#define PARAMS "SYSTEM\\CurrentControlSet\\Services\\usbwin\\Parameters"

/* a driver parameter; TRUE when it changed */
static BOOL SetParam(const char *Name, DWORD Value)
{
    HKEY k;
    DWORD old = 0xFFFFFFFF, t = 0, n = sizeof(old);
    BOOL changed;

    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, PARAMS, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL) != ERROR_SUCCESS) {
        return FALSE;
    }
    if (RegQueryValueExA(k, Name, NULL, &t, (BYTE *)&old, &n) != ERROR_SUCCESS || t != REG_DWORD) {
        old = 0xFFFFFFFF;
    }
    changed = old != Value;
    RegSetValueExA(k, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(k);
    return changed;
}

/* WindowsCamera: cameras go to Windows' usbvideo.sys where Windows has it (or as /set says) */
BOOL PnpWindowsCamera(const char *Cmd)
{
    DWORD v = 0, t = 0, n = sizeof(v);
    HKEY k;

    if (UserSets(Cmd, "WindowsCamera")) {
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, PARAMS, 0, KEY_READ, &k) == ERROR_SUCCESS) {
            if (RegQueryValueExA(k, "WindowsCamera", NULL, &t, (BYTE *)&v, &n) != ERROR_SUCCESS || t != REG_DWORD) {
                v = 0;
            }
            RegCloseKey(k);
        }
        return v != 0;
    }
    return UvcByOs();
}

/* ------------------------------------------------------------------ */
/* Controller policy                                                    */
/* ------------------------------------------------------------------ */

enum { K_OTHER, K_UHCI, K_OHCI, K_EHCI, K_XHCI, K_USB4, K_NONE };
static const char *KindName[] = { "", "UHCI", "OHCI", "EHCI", "xHCI", "USB4", "USB" };

static int HexDigit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* the controller type from the class code in the ids (PCI\CC_0C03pp, ...&CC_0C03pp) */
static int KindOf(const char *Hw, const char *Cp)
{
    const char *lists[2], *s;
    int l;

    lists[0] = Hw;
    lists[1] = Cp;
    for (l = 0; l < 2; l++) {
        for (s = lists[l]; *s; s += lstrlenA(s) + 1) {
            const char *p;
            for (p = s; *p; p++) {
                if ((p[0] == 'C' || p[0] == 'c') && (p[1] == 'C' || p[1] == 'c') && p[2] == '_' && p[3] == '0' &&
                    (p[4] == 'C' || p[4] == 'c') && p[5] == '0' && p[6] == '3' && HexDigit(p[7]) >= 0 &&
                    HexDigit(p[8]) >= 0) {
                    int pi = HexDigit(p[7]) * 16 + HexDigit(p[8]);
                    return pi == 0x00 ? K_UHCI : pi == 0x10 ? K_OHCI : pi == 0x20 ? K_EHCI : pi == 0x30 ? K_XHCI :
                           pi == 0x40 ? K_USB4 : K_NONE;
                }
            }
        }
    }
    return K_OTHER;
}

/* the best driver for the device that is not USBWIN's (selected in the set); FALSE: Windows has none */
static BOOL WindowsDriver(HDEVINFO H, PSP_DEVINFO_DATA D, char *Inf, char *Desc)
{
    SP_DRVINFO_DATA_V2_A dr, best;
    SP_DRVINSTALL_PARAMS ip;
    DWORD i, rank = 0xFFFFFFFF;
    static char detail[4096];

    Inf[0] = Desc[0] = 0;
    if (!BuildDrivers(H, D, SPDIT_COMPATDRIVER)) {
        return FALSE;
    }
    for (i = 0;; i++) {
        ZeroMemory(&dr, sizeof(dr));
        dr.cbSize = sizeof(dr);
        if (!EnumDriver(H, D, SPDIT_COMPATDRIVER, i, &dr)) {
            break;
        }
        if (SameNoCase(dr.ProviderName, "USBWIN")) {
            continue;
        }
        ZeroMemory(&ip, sizeof(ip));
        ip.cbSize = sizeof(ip);
        if (!DriverParams(H, D, &dr, &ip)) {
            continue;
        }
        if (ip.Rank < rank) {
            rank = ip.Rank;
            best = dr;
        }
    }
    if (rank == 0xFFFFFFFF) {
        return FALSE;
    }
    if (!SelectDriver(H, D, &best)) {
        return FALSE;
    }
    {
        PSP_DRVINFO_DETAIL_DATA_A dd = (PSP_DRVINFO_DETAIL_DATA_A)detail;
        DWORD need = 0;
        ZeroMemory(detail, sizeof(detail));
        dd->cbSize = sizeof(SP_DRVINFO_DETAIL_DATA_A);
        if (DriverDetail(H, D, &best, dd, sizeof(detail), &need)) {
            const char *b = dd->InfFileName, *q;
            for (q = b; *q; q++) {
                if (*q == '\\') b = q + 1;
            }
            Cpyn(Inf, b, 64);
        }
    }
    Cpyn(Desc, best.Description, 128);
    return TRUE;
}

/* Windows' driver (selected by WindowsDriver) goes on the device */
static BOOL InstallWindows(HDEVINFO H, PSP_DEVINFO_DATA D, BOOL *Reboot)
{
    SP_DEVINSTALL_PARAMS_A dp;

    if (!CallClassInstaller(DIF_INSTALLDEVICE, H, D)) {
        return FALSE;
    }
    ZeroMemory(&dp, sizeof(dp));
    dp.cbSize = sizeof(dp);
    if (GetDevParams(H, D, &dp) && (dp.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))) {
        *Reboot = TRUE;
    }
    return TRUE;
}

/* usbwin.sys names its controllers itself when they start ("Renesas uPD720202 USB 3.0 Host
   Controller (USBWIN)", wdmtree.c) - also where text-mode setup installed it: no name from here */
static const char *FriendlyName(int Kind)
{
    (void)Kind;
    return NULL;
}

/* the INF copies of USBWIN (oemN.inf whose provider is USBWIN, WINUSB: the name up to 1.3, or
   USBNT: the separate NT package up to 1.3)
   leave the INF folder */
static void RemoveOurInfs(void)
{
    char win[MAX_PATH], pat[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE f;

    GetWindowsDirectoryA(win, sizeof(win));
    wsprintfA(pat, "%s\\inf\\oem*.inf", win);
    f = FindFirstFileA(pat, &fd);
    while (f != INVALID_HANDLE_VALUE) {
        HANDLE fh;
        char head[1024];
        DWORD got = 0;
        wsprintfA(path, "%s\\inf\\%s", win, fd.cFileName);
        fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            ReadFile(fh, head, sizeof(head) - 1, &got, NULL);
            CloseHandle(fh);
            head[got] = 0;
            if (got > 0 && (Contains(head, "Provider=%USBWIN%") || Contains(head, "Provider=%WINUSB%") ||
                            Contains(head, "Provider=%USBNT%"))) {
                if (UninstallOEMInf == NULL || !UninstallOEMInf(fd.cFileName, 1, NULL)) {
                    int l = lstrlenA(path);
                    DeleteFileA(path);
                    path[l - 3] = 'p';                  /* the .pnf next to it */
                    DeleteFileA(path);
                }
                Print("  %s (USBWIN) removed\r\n", fd.cFileName);
            }
        }
        if (!FindNextFileA(f, &fd)) {
            FindClose(f);
            break;
        }
    }
}

static BOOL ServiceRunning(const char *Name)
{
    SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT), svc;
    SERVICE_STATUS st;
    BOOL run = FALSE;

    if (scm == NULL) {
        return FALSE;
    }
    svc = OpenServiceA(scm, Name, SERVICE_QUERY_STATUS);
    if (svc != NULL) {
        run = QueryServiceStatus(svc, &st) && st.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return run;
}

/* what the policy says: TRUE = USBWIN; *Why for the message */
#define POL_AUTO    0
#define POL_ALL     1
#define POL_EHCI    2
#define POL_NOEHCI  3

static int Policy(const char *Cmd)
{
    if (Switch(Cmd, "/all")) return POL_ALL;
    if (Switch(Cmd, "/noehci")) return POL_NOEHCI;
    if (Switch(Cmd, "/ehci")) return POL_EHCI;
    return POL_AUTO;
}

/* D_USBWIN: usbwin.sys; D_WINDOWS: Windows' driver; D_NONE: no driver (EHCI with /noehci and no Windows driver);
   D_SKIP: not a device of ours */
enum { D_SKIP, D_USBWIN, D_WINDOWS, D_NONE };

static int Decide(int Pol, int Kind, BOOL HaveWin, BOOL EhciOs)
{
    switch (Kind) {
    case K_NONE:
        return D_SKIP;
    case K_UHCI:
    case K_OHCI:
        return (Pol == POL_ALL || !HaveWin) ? D_USBWIN : D_WINDOWS;
    case K_EHCI:
        if (Pol == POL_ALL || Pol == POL_EHCI) return D_USBWIN;
        if (Pol == POL_NOEHCI) return HaveWin ? D_WINDOWS : D_NONE;
        return (EhciOs && HaveWin) ? D_WINDOWS : D_USBWIN;
    default:
        return D_USBWIN;
    }
}

#define MAX_DEVS 512
static void DisableSplit(void);
static DWORD SvcStart(const char *Name);
static BOOL SetSvcStart(const char *Name, DWORD Start);

/* The keyboard / mouse nodes of the device bus (USBWIN\Keyboard, USBWIN\Mouse) that the other
   USBWIN build installed (usbwin.sys or the split set's uwhid.sys).  Once the controller has
   changed over they are not present until the next start, so UpdateDriverForPlugAndPlayDevices
   does not reach them, and the core gives them the same instance ids again: Plug and Play would
   load the other build's service, which is disabled now (code 32).  Their service changes here,
   as the core changes that of the hub and device nodes. */
static int InputNodesTo(const char *From, const char *To)
{
    static char hw[1024], svc[64];
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type;
    int n = 0;

    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES);   /* the nodes not present as well */
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    for (i = 0; i < 4096; i++) {
        const char *p;
        BOOL input = FALSE;
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(hw, sizeof(hw));
        ZeroMemory(svc, sizeof(svc));
        if (!GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)hw, sizeof(hw) - 2, NULL) ||
            !GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL) || !SameNoCase(svc, From)) {
            continue;
        }
        for (p = hw; *p; p += lstrlenA(p) + 1) {
            if (SameNoCase(p, "USBWIN\\Keyboard") || SameNoCase(p, "USBWIN\\Mouse")) {
                input = TRUE;
            }
        }
        if (input && SetDevRegProp(h, &d, SPDRP_SERVICE, (const BYTE *)To, lstrlenA(To) + 1)) {
            n++;
        }
    }
    DestroyList(h);
    if (n) {
        Print("  %d keyboard / mouse node(s) of the device bus: %s -> %s\r\n", n, From, To);
    }
    return n;
}

/* an installation under an earlier name: its device nodes (the bus's children - keyboards,
   mice, hubs - not only the controllers the INF names) and its critical device database
   entries still name the old service, which the takeover deleted; they move to usbwin */
static void RetireOldNodes(void)
{
    static const char *old[] = { "usbwinnt", "winusbnt", "usbnt", NULL };
    static char svc[64], name[256], key[384];
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, n;
    HKEY k, e;
    int j, nodes = 0, cdd = 0;
    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES);   /* the nodes not present as well */
    if (h != INVALID_HANDLE_VALUE) {
        for (i = 0; i < 4096; i++) {
            d.cbSize = sizeof(d);
            if (!EnumDeviceInfo(h, i, &d)) {
                break;
            }
            ZeroMemory(svc, sizeof(svc));
            if (!GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL)) {
                continue;
            }
            for (j = 0; old[j] != NULL && !SameNoCase(svc, old[j]); j++) {
            }
            if (old[j] != NULL && SetDevRegProp(h, &d, SPDRP_SERVICE, (const BYTE *)"usbwin", 7)) {
                nodes++;
            }
        }
        DestroyList(h);
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\CriticalDeviceDatabase", 0,
                      KEY_ALL_ACCESS, &k) == ERROR_SUCCESS) {
        for (i = 0; ; ) {
            n = sizeof(name);
            if (RegEnumKeyExA(k, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) {
                break;
            }
            svc[0] = 0;
            if (RegOpenKeyExA(k, name, 0, KEY_READ, &e) == ERROR_SUCCESS) {
                n = sizeof(svc) - 1;
                if (RegQueryValueExA(e, "Service", NULL, &type, (BYTE *)svc, &n) != ERROR_SUCCESS) {
                    svc[0] = 0;
                }
                svc[sizeof(svc) - 1] = 0;
                RegCloseKey(e);
            }
            for (j = 0; old[j] != NULL && !SameNoCase(svc, old[j]); j++) {
            }
            if (old[j] != NULL && RegDeleteKeyA(k, name) == ERROR_SUCCESS) {
                cdd++;
                continue;                       /* the next one is at the same index now */
            }
            i++;
        }
        RegCloseKey(k);
    }
    (void)key;
    if (nodes || cdd) {
        Print("  an earlier name's %d device node(s) moved to usbwin, %d critical device entr%s removed\r\n",
              nodes, cdd, cdd == 1 ? "y" : "ies");
    }
}

int PnpInstall(const char *Dir, const char *Cmd)
{
    static char inf[MAX_PATH], oem[MAX_PATH], buf[2048], hw[1024], cp[1024], svc[64], winf[64], wdesc[128];
    static UCHAR decision[MAX_DEVS], kinds[MAX_DEVS];
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, maj, min, sp;
    BOOL reboot = FALSE, ehciOs, running, ehciWin = FALSE, cam;
    BOOL controllerBus = FALSE, rootBus;
    int k, done = 0, pol = Policy(Cmd);
    char *seen[64];
    int nseen = 0;

    if (PnpWow64()) {
        return RunNative(Dir, Cmd);
    }
    if (!Load()) {
        return 1;
    }
    WinVersion(&maj, &min, &sp);
    ehciOs = EhciByOs();
    running = ServiceRunning("usbwin");
    Print("Installing the USB driver (Windows %lu.%lu SP%lu, %s)\r\n", maj, min, sp, sizeof(void *) == 8 ? "x64" : "x86");
    Print("  Windows' own drivers: UHCI / OHCI yes, EHCI %s, cameras (usbvideo.sys) %s\r\n", ehciOs ? "yes" : "no",
          UvcByOs() ? "yes" : "no");
    Print("  controllers: %s\r\n", pol == POL_ALL ? "all to USBWIN (/all)" : pol == POL_EHCI ? "EHCI to USBWIN (/ehci)" :
          pol == POL_NOEHCI ? "EHCI not to USBWIN (/noehci)" : "Windows' drivers where Windows has one, USBWIN for the rest");
    /* an older USBWIN INF in the INF folder would still win Windows' own driver search for controllers */
    RemoveOurInfs();
    RetireOldNodes();
    DisableSplit();
    if (SvcStart("usbwin") == 4) {
        SetSvcStart("usbwin", 0);             /* disabled by instusb /install /split earlier */
    }
    for (k = 0; k < 3; k++) {
        InfPath(inf, Dir, Infs[k]);
        oem[0] = 0;
        {
            /* Windows may be looking at INF files just now (a Found New Hardware Wizard): try again */
            int t;
            BOOL ok = FALSE;
            DWORD e = 0;
            for (t = 0; t < 30 && !ok; t++) {
                ok = CopyOEMInf(inf, NULL, SPOST_PATH, 0, oem, sizeof(oem), NULL, NULL);
                if (!ok) {
                    e = GetLastError();
                    if (e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) {
                        break;
                    }
                    Sleep(1000);
                }
            }
            if (!ok) {
                Print("  %s: cannot copy (error %lu)\r\n", inf, e);
                return 1;
            }
        }
        Print("  %s -> %s\r\n", Infs[k], oem);
    }
    InfPath(inf, Dir, "usbwin.inf");
    if (!ReadIds(inf)) {
        Print("  %s names no devices\r\n", inf);
        return 1;
    }

    /* what goes where */
    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) {
        Print("  cannot list the devices (error %lu)\r\n", GetLastError());
        return 1;
    }
    for (i = 0; i < MAX_DEVS; i++) {
        BOOL win = FALSE;
        decision[i] = D_SKIP;
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(hw, sizeof(hw));
        ZeroMemory(cp, sizeof(cp));
        GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)hw, sizeof(hw) - 2, NULL);
        GetDevRegProp(h, &d, SPDRP_COMPATIBLEIDS, &type, (PBYTE)cp, sizeof(cp) - 2, NULL);
        if (hw[0] == 0 || SameNoCase(hw, "USBWIN\\Bus") || (!Named(hw) && !Named(cp))) {
            continue;
        }
        kinds[i] = (UCHAR)KindOf(hw, cp);
        /* A started USBWIN HCD already supplies the bus when no root bus is
           installed. Creating one during upgrade would reparent every child
           at the next boot, losing existing network and input bindings. */
        if (running && kinds[i] >= K_UHCI && kinds[i] <= K_XHCI) {
            ULONG status = 0, problem = 0;
            svc[0] = 0;
            if (GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc), NULL) &&
                SameNoCase(svc, "usbwin") && NodeStatus(&status, &problem, d.DevInst, 0) == CR_SUCCESS &&
                (status & DN_STARTED) && problem == 0) {
                controllerBus = TRUE;
            }
        }
        if (kinds[i] == K_UHCI || kinds[i] == K_OHCI || kinds[i] == K_EHCI) {
            win = WindowsDriver(h, &d, winf, wdesc);
        }
        decision[i] = (UCHAR)Decide(pol, kinds[i], win, ehciOs);
        if (kinds[i] == K_EHCI && decision[i] == D_WINDOWS) {
            ehciWin = TRUE;
        }
    }
    /* parameters before the driver (re)starts on a controller */
    if (!UserSets(Cmd, "IntelRouteToXhci")) {
        if (SetParam("IntelRouteToXhci", ehciWin ? 2 : 1) && running) {
            reboot = TRUE;
        }
        Print("  IntelRouteToXhci = %d (%s)\r\n", ehciWin ? 2 : 1,
              ehciWin ? "Intel chipsets: only SuperSpeed to xHCI, USB 2.0 ports stay with Windows' EHCI driver" :
              "Intel chipsets: USB 2.0 ports to xHCI");
    }
    cam = PnpWindowsCamera(Cmd);
    if (!UserSets(Cmd, "WindowsCamera")) {
        if (SetParam("WindowsCamera", cam ? 1 : 0) && running) {
            reboot = TRUE;
        }
    }
    Print("  WindowsCamera = %d (%s)\r\n", cam ? 1 : 0,
          cam ? "USB cameras go to Windows' usbvideo.sys" : "USB cameras on USBWIN's controllers: USBWIN's camera driver");

    rootBus = BusExists();
    if (!rootBus && (controllerBus || FromTextSetup())) {
        Print("  USBWIN device bus: preserving the existing host-controller parent\r\n");
    } else {
        if (!rootBus && !MakeBus()) {
            DestroyList(h);
            return 1;
        }
        if (Update("USBWIN\\Bus", inf, &reboot)) {
            Print("  USBWIN device bus installed\r\n");
        } else {
            Print("  USBWIN device bus: error %lu\r\n", GetLastError());
        }
    }
    /* the controllers and the rest the INF names */
    for (i = 0; i < MAX_DEVS; i++) {
        char *id;
        int j;
        BOOL dup = FALSE, ours;
        const char *fn;
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        if (decision[i] == D_SKIP) {
            continue;
        }
        ZeroMemory(hw, sizeof(hw));
        ZeroMemory(svc, sizeof(svc));
        ZeroMemory(buf, sizeof(buf));
        GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)hw, sizeof(hw) - 2, NULL);
        GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL);
        GetDevRegProp(h, &d, SPDRP_DEVICEDESC, &type, (PBYTE)buf, sizeof(buf) - 2, NULL);
        ours = SameNoCase(svc, "usbwin");
        fn = FriendlyName(kinds[i]);
        if (decision[i] != D_USBWIN) {
            if (!ours) {
                Print("  %s %s: %s%s\r\n", KindName[kinds[i]], buf, svc[0] ? svc : "no driver",
                      decision[i] == D_WINDOWS ? " (Windows' driver stays)" : "");
                continue;
            }
            /* an earlier installation took it: back to Windows */
            SetDevRegProp(h, &d, SPDRP_FRIENDLYNAME, NULL, 0);
            if (decision[i] == D_WINDOWS && WindowsDriver(h, &d, winf, wdesc) && InstallWindows(h, &d, &reboot)) {
                Print("  %s %s: back to Windows' driver (%s, %s)\r\n", KindName[kinds[i]], buf, wdesc, winf);
            } else if (decision[i] == D_NONE && CallClassInstaller(DIF_REMOVE, h, &d)) {
                Print("  %s %s: usbwin.sys removed, no driver\r\n", KindName[kinds[i]], buf);
                reboot = TRUE;
            } else {
                Print("  %s %s: cannot give it back to Windows (error %lu)\r\n", KindName[kinds[i]], buf,
                      GetLastError());
            }
            continue;
        }
        for (j = 0; j < nseen; j++) {
            if (SameNoCase(seen[j], hw)) dup = TRUE;
        }
        if (dup || nseen >= 64) {
            if (fn != NULL) {
                SetDevRegProp(h, &d, SPDRP_FRIENDLYNAME, (const BYTE *)fn, (DWORD)lstrlenA(fn) + 1);
            }
            continue;
        }
        id = (char *)LocalAlloc(LMEM_FIXED, lstrlenA(hw) + 1);
        lstrcpyA(id, hw);
        seen[nseen++] = id;
        if (Update(id, inf, &reboot)) {
            Print("  %s %s (%s): usbwin.sys\r\n", KindName[kinds[i]], buf, id);
            if (fn != NULL) {
                SetDevRegProp(h, &d, SPDRP_FRIENDLYNAME, (const BYTE *)fn, (DWORD)lstrlenA(fn) + 1);
            }
            done++;
        } else {
            Print("  %s %s (%s): error %lu\r\n", KindName[kinds[i]], buf, id, GetLastError());
        }
    }
    DestroyList(h);
    if (done == 0) {
        Print("  no device for usbwin.sys found (the USB controllers stay with Windows' drivers)\r\n");
    }
    /* the keyboard and mouse of the bus come once it runs */
    Sleep(3000);
    InfPath(inf, Dir, "usbwkbd.inf");
    Update("USBWIN\\Keyboard", inf, &reboot);
    InfPath(inf, Dir, "usbwmou.inf");
    Update("USBWIN\\Mouse", inf, &reboot);
    InputNodesTo("uwhid", "usbwin");           /* those of the split set (instusb /install /split) */
    Print(reboot ? "Done. Restart Windows to finish.\r\n" : "Done.\r\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* The split set: instusb /install /split (docs/SPLIT-DESIGN.md)        */
/*                                                                      */
/* From the SPLIT folder of the release (its INFs, i386\ and amd64\):   */
/* the INFs go into the INF store, the settings of usbwin go to       */
/* Services\uwport\Parameters, the drivers without a device of their    */
/* own (UWHID, UWHUB, UWMSC, UWCAM, UWSER, UWSMB, UWPS2) are installed  */
/* from their [DefaultInstall] and started - before the first           */
/* controller, so their classes are registered when its devices come    */
/* (the core starts at the first device) - then the controllers, card   */
/* readers, Thunderbolt and I2C controllers get their drivers (the same */
/* controller policy as usbwin.sys), the hub / device nodes and the   */
/* device bus uwhub, the keyboard / mouse nodes uwhid.  usbwin is     */
/* disabled, not removed: instusb /install (without /split) goes back.  */
/* Never both at once: UWPORT.SYS does not start while usbwin runs.   */
/* ------------------------------------------------------------------ */

static const char *SplitSvcs[] = { "uwxhci", "uwehci", "uwohci", "uwuhci", "uwhub", "uwhid", "uwmsc", "uwcam",
                                   "uwser", "uwi2c", "uwsmb", "uwps2", "uwtbt", "uwsdhc", NULL };
static const char *SplitInfs[] = { "uwhub.inf", "uwhidk.inf", "uwhidm.inf", "uwhcd.inf", "uwmsc.inf", "uwcam.inf",
                                   "uwser.inf", "uwsmb.inf", "uwps2.inf", "uwi2c.inf", "uwtbt.inf", "uwsdhc.inf", NULL };
/* the INFs whose models name devices of the machine, in the order the devices are matched */
static const char *SplitDevInfs[] = { "uwhcd.inf", "uwtbt.inf", "uwsdhc.inf", "uwi2c.inf", "uwcam.inf", NULL };
static const char *SplitDefault[] = { "uwhub.inf", "uwhidk.inf", "uwmsc.inf", "uwcam.inf", "uwser.inf", "uwsmb.inf",
                                      "uwps2.inf", NULL };
static const char *SplitStart[] = { "uwhid", "uwmsc", "uwcam", "uwser", "uwsmb", "uwps2", NULL };
#define WUPORT_PARAMS "SYSTEM\\CurrentControlSet\\Services\\uwport\\Parameters"

static BOOL SplitService(const char *Svc)
{
    int i;
    for (i = 0; SplitSvcs[i] != NULL; i++) {
        if (SameNoCase(Svc, SplitSvcs[i])) {
            return TRUE;
        }
    }
    return FALSE;
}

#define NO_SERVICE 0xFFFFFFFFUL

static DWORD SvcStart(const char *Name)
{
    char key[160];
    HKEY k;
    DWORD v = NO_SERVICE, t = 0, n = sizeof(v);

    wsprintfA(key, "SYSTEM\\CurrentControlSet\\Services\\%s", Name);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k) != ERROR_SUCCESS) {
        return NO_SERVICE;
    }
    if (RegQueryValueExA(k, "Start", NULL, &t, (BYTE *)&v, &n) != ERROR_SUCCESS || t != REG_DWORD) {
        v = NO_SERVICE;
    }
    RegCloseKey(k);
    return v;
}

static BOOL SetSvcStart(const char *Name, DWORD Start)
{
    char key[160];
    HKEY k;
    BOOL ok;

    wsprintfA(key, "SYSTEM\\CurrentControlSet\\Services\\%s", Name);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) {
        return FALSE;
    }
    ok = RegSetValueExA(k, "Start", 0, REG_DWORD, (const BYTE *)&Start, sizeof(Start)) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

/* the split set is the one installed: its hub service is there and usbwin is not started */
static BOOL SplitMode(void)
{
    DWORD m = SvcStart("usbwin");
    return SvcStart("uwhub") != NO_SERVICE && SvcStart("uwhub") != 4 && (m == NO_SERVICE || m == 4);
}

/* the split set's INFs: SPLIT\ next to instusb.exe (the release's NT folder), or up from 2kxp\amd64 */
static void SplitInfPath(char *Out, const char *Dir, const char *Name)
{
    static const char *where[] = { "SPLIT\\", "..\\..\\SPLIT\\", "..\\SPLIT\\", "" };
    int i;

    for (i = 0; i < 4; i++) {
        char full[MAX_PATH], *part;
        wsprintfA(full, "%s%s%s", Dir, where[i], Name);
        if (GetFullPathNameA(full, MAX_PATH, Out, &part) == 0) {
            lstrcpyA(Out, full);
        }
        if (GetFileAttributesA(Out) != 0xFFFFFFFF) {
            return;
        }
    }
    wsprintfA(Out, "%sSPLIT\\%s", Dir, Name);
}

/* every value of Services\usbwin\Parameters (instusb /set wrote them there) into uwport's */
static int CopyParams(void)
{
    HKEY from, to;
    DWORD i, nl, dl, t;
    char name[128];
    static BYTE data[4096];
    int n = 0;

    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, WUPORT_PARAMS, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &to, NULL) != ERROR_SUCCESS) {
        return -1;
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, PARAMS, 0, KEY_READ, &from) == ERROR_SUCCESS) {
        for (i = 0;; i++) {
            nl = sizeof(name);
            dl = sizeof(data);
            if (RegEnumValueA(from, i, name, &nl, NULL, &t, data, &dl) != ERROR_SUCCESS) {
                break;
            }
            if (RegSetValueExA(to, name, 0, t, data, dl) == ERROR_SUCCESS) {
                n++;
            }
        }
        RegCloseKey(from);
    }
    RegCloseKey(to);
    return n;
}

static BOOL SetSplitParam(const char *Name, DWORD Value)
{
    HKEY k;
    BOOL ok;

    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, WUPORT_PARAMS, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL) != ERROR_SUCCESS) {
        return FALSE;
    }
    ok = RegSetValueExA(k, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value)) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

/* a boot driver started now: the service control manager starts only demand-start ones */
static BOOL StartBoot(const char *Name)
{
    SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS), svc;
    DWORD start = SvcStart(Name), err = 0;
    BOOL ok = FALSE;

    if (scm == NULL || start == NO_SERVICE) {
        if (scm != NULL) CloseServiceHandle(scm);
        return FALSE;
    }
    SetSvcStart(Name, 3);
    svc = OpenServiceA(scm, Name, SERVICE_START);
    if (svc != NULL) {
        ok = StartServiceA(svc, 0, NULL) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING;
        err = ok ? 0 : GetLastError();
        CloseServiceHandle(svc);
    } else {
        err = GetLastError();
    }
    SetSvcStart(Name, start);
    CloseServiceHandle(scm);
    SetLastError(err);                          /* the caller reports it */
    return ok;
}

typedef HINF (WINAPI *P_OpenInf)(PCSTR, PCSTR, DWORD, PUINT);
typedef VOID (WINAPI *P_CloseInf)(HINF);
typedef BOOL (WINAPI *P_ActualSection)(HINF, PCSTR, PSTR, DWORD, PDWORD, PSTR *);
typedef PVOID (WINAPI *P_InitCb)(HWND, HWND, UINT, DWORD, PVOID);
typedef VOID (WINAPI *P_TermCb)(PVOID);
typedef BOOL (WINAPI *P_FromSection)(HWND, HINF, PCSTR, UINT, HKEY, PCSTR, UINT, PSP_FILE_CALLBACK_A, PVOID,
                                     HDEVINFO, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *P_ServicesFromSection)(HINF, PCSTR, DWORD);

/* [DefaultInstall] of a split INF (decorated for this machine: .NTamd64 on x64; 64-bit Windows
   ignores the plain one) - the files from the INF's folder, then its services - without UI */
static BOOL InfDefault(const char *Inf)
{
    HMODULE s = GetModuleHandleA("setupapi.dll");
    P_OpenInf openInf = (P_OpenInf)GetProcAddress(s, "SetupOpenInfFileA");
    P_CloseInf closeInf = (P_CloseInf)GetProcAddress(s, "SetupCloseInfFile");
    P_ActualSection actual = (P_ActualSection)GetProcAddress(s, "SetupDiGetActualSectionToInstallA");
    P_InitCb initCb = (P_InitCb)GetProcAddress(s, "SetupInitDefaultQueueCallbackEx");
    P_TermCb termCb = (P_TermCb)GetProcAddress(s, "SetupTermDefaultQueueCallback");
    PSP_FILE_CALLBACK_A cb = (PSP_FILE_CALLBACK_A)GetProcAddress(s, "SetupDefaultQueueCallbackA");
    P_FromSection fromSection = (P_FromSection)GetProcAddress(s, "SetupInstallFromInfSectionA");
    P_ServicesFromSection services = (P_ServicesFromSection)GetProcAddress(s, "SetupInstallServicesFromInfSectionA");
    char dir[MAX_PATH], sect[80], svc[100];
    HINF h;
    PVOID ctx;
    BOOL ok;
    int i, last = -1;

    if (!openInf || !closeInf || !actual || !initCb || !termCb || !cb || !fromSection || !services) {
        return FALSE;
    }
    lstrcpyA(dir, Inf);
    for (i = 0; dir[i]; i++) {
        if (dir[i] == '\\') last = i;
    }
    if (last >= 0) dir[last] = 0;
    h = openInf(Inf, NULL, INF_STYLE_WIN4, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    if (!actual(h, "DefaultInstall", sect, sizeof(sect), NULL, NULL)) {
        lstrcpyA(sect, "DefaultInstall");
    }
    ctx = initCb(NULL, (HWND)INVALID_HANDLE_VALUE, 0, 0, NULL);
    ok = fromSection(NULL, h, sect, SPINST_FILES, NULL, dir, SP_COPY_NEWER_OR_SAME, cb, ctx, NULL, NULL);
    termCb(ctx);
    wsprintfA(svc, "%s.Services", sect);
    ok = ok && services(h, svc, 0);
    closeInf(h);
    return ok;
}

int PnpInstallSplit(const char *Dir, const char *Cmd)
{
    static char inf[MAX_PATH], oem[MAX_PATH], hw[1024], cp[1024], desc[256], winf[64],
        wdesc[128];
    static UCHAR done[MAX_DEVS];
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, maj, min, sp;
    BOOL reboot = FALSE, running, ehciOs, ehciWin = FALSE, cam;
    int k, n, pol = Policy(Cmd), devs = 0;

    if (PnpWow64()) {
        return RunNative(Dir, Cmd);
    }
    if (!Load()) {
        return 1;
    }
    WinVersion(&maj, &min, &sp);
    ehciOs = EhciByOs();
    running = ServiceRunning("usbwin");
    Print("Installing the split USB drivers (Windows %lu.%lu SP%lu, %s)\r\n", maj, min, sp,
          sizeof(void *) == 8 ? "x64" : "x86");
    RemoveOurInfs();
    for (k = 0; SplitInfs[k] != NULL; k++) {
        SplitInfPath(inf, Dir, SplitInfs[k]);
        oem[0] = 0;
        if (!CopyOEMInf(inf, NULL, SPOST_PATH, 0, oem, sizeof(oem), NULL, NULL)) {
            Print("  %s: cannot copy (error %lu)\r\n", inf, GetLastError());
            return 1;
        }
        Print("  %s -> %s\r\n", SplitInfs[k], oem);
    }
    n = CopyParams();
    Print("  settings: %d value(s) of usbwin's Parameters -> Services\\uwport\\Parameters\r\n", n < 0 ? 0 : n);
    /* the drivers without a device of their own, and the hub / HID services the core's nodes name */
    for (k = 0; SplitDefault[k] != NULL; k++) {
        SplitInfPath(inf, Dir, SplitDefault[k]);
        if (InfDefault(inf)) {
            Print("  %s: service installed\r\n", SplitDefault[k]);
        } else {
            Print("  %s: cannot install its service (error %lu)\r\n", SplitDefault[k], GetLastError());
        }
    }
    if (!running) {
        for (k = 0; SplitStart[k] != NULL; k++) {
            if (StartBoot(SplitStart[k])) {
                Print("  %s: started\r\n", SplitStart[k]);
            } else {
                Print("  %s: not started (error %lu; at the next boot)\r\n", SplitStart[k], GetLastError());
            }
        }
    } else {
        Print("  usbwin.sys runs: the split drivers start at the next boot\r\n");
        reboot = TRUE;
    }
    /* the device bus */
    if (BusExists() || (!running && !FromTextSetup() && MakeBus())) {
        SplitInfPath(inf, Dir, "uwhub.inf");
        Print("  USBWIN device bus: %s\r\n", Update("USBWIN\\Bus", inf, &reboot) ? "uwhub.sys" : "not installed");
    }
    /* the devices the INFs name, by INF */
    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) {
        Print("  cannot list the devices (error %lu)\r\n", GetLastError());
        return 1;
    }
    ZeroMemory(done, sizeof(done));
    for (k = 0; SplitDevInfs[k] != NULL; k++) {
        SplitInfPath(inf, Dir, SplitDevInfs[k]);
        NIds = 0;
        if (!ReadIds(inf)) {
            continue;
        }
        for (i = 0; i < MAX_DEVS; i++) {
            int kind, dec = D_USBWIN;
            d.cbSize = sizeof(d);
            if (!EnumDeviceInfo(h, i, &d)) {
                break;
            }
            if (done[i]) {
                continue;
            }
            ZeroMemory(hw, sizeof(hw));
            ZeroMemory(cp, sizeof(cp));
            ZeroMemory(desc, sizeof(desc));
            GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)hw, sizeof(hw) - 2, NULL);
            GetDevRegProp(h, &d, SPDRP_COMPATIBLEIDS, &type, (PBYTE)cp, sizeof(cp) - 2, NULL);
            GetDevRegProp(h, &d, SPDRP_DEVICEDESC, &type, (PBYTE)desc, sizeof(desc) - 2, NULL);
            if (hw[0] == 0 || (!Named(hw) && !Named(cp))) {
                continue;
            }
            done[i] = 1;
            kind = KindOf(hw, cp);
            if (kind == K_UHCI || kind == K_OHCI || kind == K_EHCI) {
                dec = Decide(pol, kind, WindowsDriver(h, &d, winf, wdesc), ehciOs);
                if (dec != D_USBWIN) {
                    if (kind == K_EHCI) {
                        ehciWin = TRUE;
                    }
                    Print("  %s %s: Windows' driver stays\r\n", KindName[kind], desc);
                    continue;
                }
            }
            if (Update(hw, inf, &reboot)) {
                Print("  %s (%s): %s\r\n", desc, hw, SplitDevInfs[k]);
                devs++;
            } else {
                Print("  %s (%s): error %lu\r\n", desc, hw, GetLastError());
            }
        }
    }
    DestroyList(h);
    if (!UserSets(Cmd, "IntelRouteToXhci")) {
        SetSplitParam("IntelRouteToXhci", ehciWin ? 2 : 1);
    }
    cam = PnpWindowsCamera(Cmd);
    if (!UserSets(Cmd, "WindowsCamera")) {
        SetSplitParam("WindowsCamera", cam ? 1 : 0);
    }
    /* the root hub, hub and device nodes usbwin.sys made (the core changes their service as
       well, at its next start), then the keyboard and mouse of the bus */
    SplitInfPath(inf, Dir, "uwhub.inf");
    Update("USBWIN\\ROOT_HUB", inf, &reboot);
    Update("USBWIN\\HUB", inf, &reboot);
    Update("USBWIN\\DEVICE", inf, &reboot);
    Sleep(3000);
    SplitInfPath(inf, Dir, "uwhidk.inf");
    Update("USBWIN\\Keyboard", inf, &reboot);
    SplitInfPath(inf, Dir, "uwhidm.inf");
    Update("USBWIN\\Mouse", inf, &reboot);
    InputNodesTo("usbwin", "uwhid");
    if (SvcStart("usbwin") != NO_SERVICE) {
        SetSvcStart("usbwin", 4);
        Print("  usbwin.sys disabled (kept: instusb /install without /split goes back to it)\r\n");
        reboot = TRUE;
    }
    if (devs == 0) {
        Print("  no controller for the split drivers found (the USB controllers stay with Windows' drivers)\r\n");
    }
    Print(reboot ? "Done. Restart Windows to finish.\r\n" : "Done.\r\n");
    return 0;
}

/* instusb /install (the one driver) after the split set: the split drivers are disabled */
static void DisableSplit(void)
{
    int k, n = 0;
    for (k = 0; SplitSvcs[k] != NULL; k++) {
        if (SvcStart(SplitSvcs[k]) != NO_SERVICE && SvcStart(SplitSvcs[k]) != 4 && SetSvcStart(SplitSvcs[k], 4)) {
            n++;
        }
    }
    if (n) {
        Print("  the split drivers (wu*.sys) disabled: %d service(s)\r\n", n);
    }
}

/* devices with usbwin.sys go back to Windows' drivers (or have none); the INF copies go */
int PnpRemove(const char *Dir)
{
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, root;
    char svc[64], desc[256], winf[64], wdesc[128];
    int n = 0, pass;
    BOOL reboot = FALSE;

    (void)Dir;
    if (PnpWow64()) {
        return RunNative(Dir, GetCommandLineA());
    }
    if (!Load()) {
        return 1;
    }
    /* two passes: a bus whose children Windows will not let go of (ERROR_NOT_DISABLEABLE, the
       USBWIN device bus with the keyboard on it) is removed again after them */
    for (pass = 0; pass < 2; pass++) {
        BOOL again = FALSE;
        h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES);
        if (h == INVALID_HANDLE_VALUE) {
            break;
        }
        for (i = 0;; i++) {
            d.cbSize = sizeof(d);
            if (!EnumDeviceInfo(h, i, &d)) {
                break;
            }
            ZeroMemory(svc, sizeof(svc));
            if (!GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL) ||
                (!SameNoCase(svc, "usbwin") && !SplitService(svc))) {
                continue;
            }
            ZeroMemory(desc, sizeof(desc));
            GetDevRegProp(h, &d, SPDRP_DEVICEDESC, &type, (PBYTE)desc, sizeof(desc) - 1, NULL);
            SetDevRegProp(h, &d, SPDRP_FRIENDLYNAME, NULL, 0);
            if (WindowsDriver(h, &d, winf, wdesc) && InstallWindows(h, &d, &reboot)) {
                Print("  %s: Windows' driver again (%s, %s)\r\n", desc, wdesc, winf);
                n++;
            } else if (CallClassInstaller(DIF_REMOVE, h, &d)) {
                Print("  %s removed\r\n", desc);
                n++;
            } else if (pass == 0 && GetLastError() == 0xE0000231UL) {   /* ERROR_NOT_DISABLEABLE */
                again = TRUE;
            } else {
                Print("  %s: error %lu\r\n", desc, GetLastError());
            }
        }
        DestroyList(h);
        if (!again) {
            break;
        }
    }
    RemoveOurInfs();
    DisableSplit();                             /* the split set's drivers without a device */
    /* Windows looks for drivers again: its own USB drivers come back */
    if (LocateDevNode != NULL && Reenumerate != NULL && LocateDevNode(&root, NULL, 0) == 0) {
        Reenumerate(root, 1);
    }
    Print(n ? "Done. Windows' own drivers are back; restart Windows.\r\n" : "No device had usbwin.sys.\r\n");
    return 0;
}

/* the filter services: usbwin.sys, or in the split set (docs/SPLIT-DESIGN.md) uwmsc.sys for
   the disks and uwps2.sys for the PS/2 mouse; the other build's name is always taken out */
static BOOL SplitMode(void);
static const char *FltOther;

/* Name in (Add) or out of (!Add) a REG_MULTI_SZ list; TRUE if the list changed.  instusb
   1.3 up to 2026-11-12 wrote the name cut to "winusb" (no such service: Windows then fails the
   device with code 19); such an entry is always taken out, as is FltOther and the names before
   the rename to USBWIN (winusbnt, wumsc, wups2: up to 1.3 the package was WINUSB). */
/* the first filter of a list that is not USBWIN's under any of its names (NULL: none) */
static const char *ForeignFilter(const char *List, DWORD Len)
{
    static const char *ours[] = { "usbwin", "uwps2", "winusb", "winusbnt", "usbwinnt", "usbnt", "wumsc", "wups2", NULL };
    const char *p = List, *end = List + Len;
    int i;
    while (p < end && *p) {
        for (i = 0; ours[i] != NULL && !SameNoCase(p, ours[i]); i++) {
        }
        if (ours[i] == NULL) {
            return p;
        }
        p += lstrlenA(p) + 1;
    }
    return NULL;
}

static BOOL FilterList(char *List, DWORD *Len, BOOL Add, const char *Name)
{
    char *p = List, *end = List + *Len;
    BOOL found = FALSE, stale = FALSE;

    while (p < end && *p) {
        int n = lstrlenA(p) + 1;
        if (SameNoCase(p, "winusb") || SameNoCase(p, "winusbnt") || SameNoCase(p, "usbwinnt") ||
            SameNoCase(p, "usbnt") || SameNoCase(p, "wumsc") ||
            SameNoCase(p, "wups2") || (FltOther != NULL && SameNoCase(p, FltOther))) {
            char *q;
            stale = TRUE;
            for (q = p; q + n < end; q++) {
                *q = q[n];
            }
            end -= n;
            *end = 0;
            continue;
        }
        if (SameNoCase(p, Name)) {
            found = TRUE;
            if (!Add) {
                char *q;
                for (q = p; q + n < end; q++) {
                    *q = q[n];
                }
                end -= n;
                *end = 0;
                continue;
            }
        }
        p += n;
    }
    if (Add && !found) {
        lstrcpyA(p, Name);
        p += lstrlenA(p) + 1;
        *p++ = 0;                               /* the empty string that ends a REG_MULTI_SZ */
        *Len = (DWORD)(p - List);
        return TRUE;
    }
    if ((!Add && found) || stale) {
        *Len = (DWORD)(end - List);
        if (*Len <= 1) {
            *Len = 0;
        }
        return TRUE;
    }
    return FALSE;
}

/* the disks of Windows' USB storage driver: usbwin as a lower filter of disk.sys (Add) or not
   (it reports media with several partitions as fixed, wdmflt.c); disks that are there now are
   restarted.  Quiet: no output when nothing changed (usbmon). */
int PnpFilters(const char *Dir, BOOL Add, BOOL Quiet)
{
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, len;
    char svc[64], id[512];
    static char list[2048];
    int changed = 0, failed = 0;

    if (PnpWow64()) {
        return RunNative(Dir, GetCommandLineA());
    }
    FltOther = SplitMode() ? "usbwin" : "uwmsc";
    if (!Load()) {
        return 1;
    }
    h = GetClassDevs(NULL, "USBSTOR", NULL, DIGCF_ALLCLASSES);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(svc, sizeof(svc));
        if (!GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL) ||
            !SameNoCase(svc, "disk")) {
            continue;                           /* a CD-ROM or a disk without its driver yet */
        }
        ZeroMemory(list, sizeof(list));
        len = 0;
        if (!GetDevRegProp(h, &d, SPDRP_LOWERFILTERS, &type, (PBYTE)list, sizeof(list) - 8, &len) || type != REG_MULTI_SZ) {
            ZeroMemory(list, sizeof(list));
            len = 0;
        }
        if (!FilterList(list, &len, Add, SplitMode() ? "uwmsc" : "usbwin")) {
            continue;
        }
        id[0] = 0;
        if (GetInstanceId != NULL) {
            GetInstanceId(h, &d, id, sizeof(id), NULL);
        }
        if (!SetDevRegProp(h, &d, SPDRP_LOWERFILTERS, len ? (const BYTE *)list : NULL, len)) {
            Print("  %s: cannot change its filters (error %lu)\r\n", id, GetLastError());
            failed++;
            continue;
        }
        changed++;
        /* the new driver stack: stopped and started again (a disk that is not there gets it when it comes) */
        if (SetClassInstallParams != NULL) {
            SP_PROPCHANGE_PARAMS pc;
            ZeroMemory(&pc, sizeof(pc));
            pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
            pc.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
            pc.StateChange = DICS_PROPCHANGE;
            pc.Scope = DICS_FLAG_CONFIGSPECIFIC;
            pc.HwProfile = 0;
            if (SetClassInstallParams(h, &d, &pc.ClassInstallHeader, sizeof(pc)) &&
                CallClassInstaller(DIF_PROPERTYCHANGE, h, &d)) {
                Print("  %s: usbwin filter %s, disk restarted\r\n", id, Add ? "added" : "removed");
                continue;
            }
        }
        Print("  %s: usbwin filter %s\r\n", id, Add ? "added" : "removed");
    }
    DestroyList(h);
    if (!Quiet || changed || failed) {
        Print("%d USB storage disk(s) %s the usbwin filter\r\n", changed, Add ? "got" : "lost");
    }
    return failed ? 1 : 0;
}

/* i8042prt's PS/2 mouse: usbwin as its upper filter (Add) or not - the touch pad protocols of
   wdmps2.c.  Not where another filter is there already (a touch pad vendor's driver). */
int PnpPs2Filter(const char *Dir, BOOL Add)
{
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    SP_DEVINSTALL_PARAMS_A dp;
    DWORD i, type, len;
    char svc[64], cls[32], id[512];
    static char list[2048];
    int changed = 0, failed = 0;
    BOOL reboot = FALSE;
    const char *ps2 = SplitMode() ? "uwps2" : "usbwin";

    if (PnpWow64()) {
        return RunNative(Dir, GetCommandLineA());
    }
    if (!Load()) {
        return 1;
    }
    FltOther = SplitMode() ? "usbwin" : "uwps2";
    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(svc, sizeof(svc));
        ZeroMemory(cls, sizeof(cls));
        if (!GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL) ||
            !SameNoCase(svc, "i8042prt") ||
            !GetDevRegProp(h, &d, SPDRP_CLASS, &type, (PBYTE)cls, sizeof(cls) - 1, NULL) || !SameNoCase(cls, "Mouse")) {
            continue;
        }
        id[0] = 0;
        if (GetInstanceId != NULL) {
            GetInstanceId(h, &d, id, sizeof(id), NULL);
        }
        ZeroMemory(list, sizeof(list));
        len = 0;
        if (!GetDevRegProp(h, &d, SPDRP_UPPERFILTERS, &type, (PBYTE)list, sizeof(list) - 8, &len) ||
            type != REG_MULTI_SZ) {
            ZeroMemory(list, sizeof(list));
            len = 0;
        }
        /* another driver's filter (a touch pad's): left alone; an earlier name of USBWIN's own
           (usbwinnt ...) is replaced */
        if (Add && ForeignFilter(list, len) != NULL) {
            Print("  %s: has the filter %s (a touch pad driver?), %s is not added\r\n", id, ForeignFilter(list, len), ps2);
            continue;
        }
        if (!FilterList(list, &len, Add, ps2)) {
            continue;
        }
        if (!SetDevRegProp(h, &d, SPDRP_UPPERFILTERS, len ? (const BYTE *)list : NULL, len)) {
            Print("  %s: cannot change its filters (error %lu)\r\n", id, GetLastError());
            failed++;
            continue;
        }
        changed++;
        if (SetClassInstallParams != NULL) {
            SP_PROPCHANGE_PARAMS pc;
            ZeroMemory(&pc, sizeof(pc));
            pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
            pc.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
            pc.StateChange = DICS_PROPCHANGE;
            pc.Scope = DICS_FLAG_CONFIGSPECIFIC;
            pc.HwProfile = 0;
            if (SetClassInstallParams(h, &d, &pc.ClassInstallHeader, sizeof(pc))) {
                CallClassInstaller(DIF_PROPERTYCHANGE, h, &d);
            }
        }
        ZeroMemory(&dp, sizeof(dp));
        dp.cbSize = sizeof(dp);
        if (GetDevParams(h, &d, &dp) && (dp.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))) {
            reboot = TRUE;
        }
        Print("  %s: %s %s as its upper filter (touch pads)\r\n", id, ps2, Add ? "added" : "removed");
    }
    DestroyList(h);
    if (changed && reboot) {
        Print("  the PS/2 mouse gets its new drivers when Windows starts again\r\n");
    }
    return failed ? 1 : 0;
}

/* the devices with usbwin.sys, and who drives the USB host controllers */
int PnpStatus(void)
{
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    DWORD i, type, maj, min, sp;
    static char svc[64], desc[256], hw[1024], cp[1024];
    int n = 0;

    if (!Load()) {
        return 1;
    }
    WinVersion(&maj, &min, &sp);
    Print("Windows %lu.%lu SP%lu: EHCI driver of Windows %s, camera driver of Windows (usbvideo.sys) %s\r\n", maj, min,
          sp, EhciByOs() ? "yes" : "no", UvcByOs() ? "yes" : "no");
    h = GetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }
    for (i = 0;; i++) {
        int kind;
        BOOL ours;
        d.cbSize = sizeof(d);
        if (!EnumDeviceInfo(h, i, &d)) {
            break;
        }
        ZeroMemory(svc, sizeof(svc));
        ZeroMemory(hw, sizeof(hw));
        ZeroMemory(cp, sizeof(cp));
        GetDevRegProp(h, &d, SPDRP_SERVICE, &type, (PBYTE)svc, sizeof(svc) - 1, NULL);
        GetDevRegProp(h, &d, SPDRP_HARDWAREID, &type, (PBYTE)hw, sizeof(hw) - 2, NULL);
        GetDevRegProp(h, &d, SPDRP_COMPATIBLEIDS, &type, (PBYTE)cp, sizeof(cp) - 2, NULL);
        ours = SameNoCase(svc, "usbwin");
        kind = (hw[0] && Contains(hw, "PCI\\")) ? KindOf(hw, cp) : K_OTHER;
        if (!ours && (kind == K_OTHER || kind == K_NONE)) {
            continue;
        }
        ZeroMemory(desc, sizeof(desc));
        if (!GetDevRegProp(h, &d, SPDRP_FRIENDLYNAME, &type, (PBYTE)desc, sizeof(desc) - 1, NULL) || !desc[0]) {
            GetDevRegProp(h, &d, SPDRP_DEVICEDESC, &type, (PBYTE)desc, sizeof(desc) - 1, NULL);
        }
        if (kind != K_OTHER && kind != K_NONE) {
            Print("%s controller: %s - %s\r\n", KindName[kind], desc, ours ? "usbwin" : (svc[0] ? svc : "no driver"));
        } else {
            Print("usbwin: %s\r\n", desc);
        }
        n += ours;
    }
    DestroyList(h);
    Print("%d device(s) with usbwin.sys\r\n", n);
    return 0;
}
