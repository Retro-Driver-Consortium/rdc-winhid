/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_TOOLHELP64_H
#define RDC_TOOLHELP64_H
/* The public ToolHelp structures in their 64-bit layout, for the ANSI
 * exports. The WinDDK 7.1 kit has no tlhelp32.h, and the header of the
 * floor compiler has a 32-bit heap identifier. */
#define TH32CS_SNAPPROCESS 0x00000002UL
#define TH32CS_SNAPMODULE 0x00000008UL

typedef struct {
    DWORD dwSize, cntUsage, th32ProcessID;
    UINT_PTR th32DefaultHeapID;
    DWORD th32ModuleID, cntThreads, th32ParentProcessID;
    LONG pcPriClassBase;
    DWORD dwFlags;
    CHAR szExeFile[MAX_PATH];
} PROCESSENTRY32, *LPPROCESSENTRY32;

typedef struct {
    DWORD dwSize, th32ModuleID, th32ProcessID, GlblcntUsage, ProccntUsage;
    BYTE *modBaseAddr;
    DWORD modBaseSize;
    HMODULE hModule;
    char szModule[256];
    char szExePath[MAX_PATH];
} MODULEENTRY32, *LPMODULEENTRY32;
#endif
