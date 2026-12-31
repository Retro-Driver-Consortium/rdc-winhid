/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What startwin.c uses of Windows, for tstartwin.c on the build machine. */
#ifndef FAKEWIN_H
#define FAKEWIN_H
#include <stddef.h>
#define WINAPI
#define CALLBACK
#define VOID void
#define TRUE 1
#define FALSE 0
typedef int BOOL, INT;
typedef unsigned int UINT, DWORD, ULONG;
typedef int LONG;
typedef unsigned char BYTE, *PBYTE;
typedef DWORD *PDWORD;
typedef const char *LPCSTR, *PCSTR;
typedef char *PSTR;
typedef void *HANDLE, *HWND, *HMODULE, *HKEY, *HINSTANCE;
typedef void (*FARPROC)(void);
typedef void (*TIMERPROC)(HWND, UINT, UINT, DWORD);
typedef struct { int unused; } GUID, MSG;
typedef struct { DWORD LowPart; LONG HighPart; } LUID;
typedef struct { LUID AuthenticationId; } TOKEN_STATISTICS;
enum { TokenStatistics = 10 };
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define HKEY_LOCAL_MACHINE ((HKEY)1)
#define HKEY_CURRENT_USER ((HKEY)2)
enum {
    ERROR_SUCCESS = 0, ERROR_FILE_NOT_FOUND = 2, ERROR_INVALID_DATA = 13, ERROR_NO_MORE_ITEMS = 259,
    WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258, SYNCHRONIZE = 0x100000, TOKEN_QUERY = 8,
    KEY_QUERY_VALUE = 1, KEY_SET_VALUE = 2, REG_OPTION_VOLATILE = 1, REG_SZ = 1, REG_DWORD = 4,
    MAX_PATH = 260, SW_SHOWNORMAL = 1, IDYES = 6, IDNO = 7,
    MB_OK = 0, MB_YESNO = 4, MB_RETRYCANCEL = 5, MB_DEFBUTTON2 = 0x100, MB_ICONWARNING = 0x30, MB_SETFOREGROUND = 0x10000, PM_REMOVE = 1, WM_QUIT = 0x12
};
typedef DWORD REGSAM;
DWORD GetVersion(void);
DWORD GetTickCount(void);
UINT GetSystemDirectoryA(char *, UINT);
DWORD GetLastError(void);
DWORD WaitForSingleObject(HANDLE, DWORD);
HANDLE GetCurrentProcess(void);
HANDLE OpenMutexA(DWORD, BOOL, LPCSTR);
HANDLE CreateThread(void *, DWORD, DWORD (*)(void *), void *, DWORD, DWORD *);
BOOL CloseHandle(HANDLE);
BOOL DuplicateHandle(HANDLE, HANDLE, HANDLE, HANDLE *, DWORD, BOOL, DWORD);
HMODULE LoadLibraryA(LPCSTR);
HMODULE GetModuleHandleA(LPCSTR);
FARPROC GetProcAddress(HMODULE, LPCSTR);
BOOL FreeLibrary(HMODULE);
BOOL OpenProcessToken(HANDLE, DWORD, HANDLE *);
BOOL GetTokenInformation(HANDLE, int, void *, DWORD, DWORD *);
LONG RegOpenKeyExA(HKEY, LPCSTR, DWORD, DWORD, HKEY *);
LONG RegCreateKeyExA(HKEY, LPCSTR, DWORD, char *, DWORD, DWORD, void *, HKEY *, DWORD *);
LONG RegQueryValueExA(HKEY, LPCSTR, DWORD *, DWORD *, BYTE *, DWORD *);
LONG RegSetValueExA(HKEY, LPCSTR, DWORD, DWORD, const BYTE *, DWORD);
LONG RegDeleteValueA(HKEY, LPCSTR);
LONG RegCloseKey(HKEY);
UINT SetTimer(HWND, UINT, UINT, TIMERPROC);
BOOL KillTimer(HWND, UINT);
BOOL PeekMessageA(MSG *, HWND, UINT, UINT, UINT);
BOOL PostThreadMessageA(DWORD, UINT, DWORD, LONG);
void PostQuitMessage(int);
int MessageBoxA(HWND, LPCSTR, LPCSTR, UINT);
int lstrlenA(LPCSTR);
char *lstrcpyA(char *, LPCSTR);
char *lstrcatA(char *, LPCSTR);
int wsprintfA(char *, LPCSTR, ...);
#endif
