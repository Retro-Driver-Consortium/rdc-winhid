/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The SETUP.EXE in the top folder of the package: it starts the Setup of
   the running Windows with the same switches and ends with its result. One
   image for Windows 95 and NT 3.1 up to 64-bit Windows, so it imports only names that
   both have, and looks every later one up. */
#include <windows.h>
#include "pick.h"
#include "../../nt/setup/setupargs.h"

#define TITLE "RDC WinHID Setup"
#define UNSUPPORTED "RDC WinHID Setup does not support this version of Windows or this processor."
#define MISSING "A file of the package is missing. Extract the whole package again."
#define NOT_STARTED "Setup could not be started. Windows error "
#define LONGEST_LINE 32767          /* what CreateProcess takes, with its NUL */
#define REFUSED 1                   /* setup_exit_code(EXIT_REFUSED) */
#define AMD64_ARCH 9

/* Not on the stack: a large frame needs the compiler's probe helper. */
static char directory[MAX_PATH], program[MAX_PATH], line[LONGEST_LINE];
static struct setup_args parsed;

static FARPROC late(const char *module, const char *name)
{
    HMODULE handle = GetModuleHandleA(module);
    return handle ? GetProcAddress(handle, name) : NULL;
}

#ifdef LAUNCH_TEST
/* The host test's build: no box, and the system it is told to be. */
static void say(const char *text)
{
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, lstrlenA(text), &written, NULL);
}

static unsigned digits(const char **p)
{
    unsigned n = 0;
    while (**p >= '0' && **p <= '9')
        n = n * 10 + (unsigned)(*(*p)++ - '0');
    if (**p == ' ')
        ++*p;
    return n;
}

static const char *system_folder(int *nt)
{
    char value[32];
    const char *p = value;
    unsigned platform, major, minor, arch;

    value[0] = 0;
    GetEnvironmentVariableA("RDC_LAUNCH_SYSTEM", value, sizeof(value));
    platform = digits(&p);
    major = digits(&p);
    minor = digits(&p);
    arch = digits(&p);
    *nt = platform == LAUNCH_NT;
    return launch_folder((enum launch_platform)platform, major, minor, (enum launch_arch)arch);
}
#else
static void say(const char *text)
{
    MessageBoxA(NULL, text, TITLE, MB_OK | MB_ICONSTOP | MB_SETFOREGROUND);
}

/* The same rules as the NT Setup's own (realsys.c): a 32-bit program on a
   64-bit processor has to ask for the processor behind its view. */
static enum launch_arch view_processor(unsigned major)
{
    typedef void (WINAPI *info_query)(SYSTEM_INFO *);
    typedef BOOL (WINAPI *wow64_query)(HANDLE, BOOL *);
    typedef HANDLE (WINAPI *self_query)(void);
    info_query info_of = (info_query)late("kernel32.dll", "GetSystemInfo");
    wow64_query wow64 = (wow64_query)late("kernel32.dll", "IsWow64Process");
    self_query self = (self_query)late("kernel32.dll", "GetCurrentProcess");
    SYSTEM_INFO info;
    BOOL wow = FALSE;

    if (!info_of)
        return LAUNCH_ARCH_OTHER;
    info_of(&info);
    if (major >= 5 && wow64) {
        if (!self || !wow64(self(), &wow))
            return LAUNCH_ARCH_OTHER;
        if (wow) {
            info_of = (info_query)late("kernel32.dll", "GetNativeSystemInfo");
            if (!info_of)
                return LAUNCH_ARCH_OTHER;
            info_of(&info);
            return info.wProcessorArchitecture == AMD64_ARCH ? LAUNCH_AMD64 : LAUNCH_ARCH_OTHER;
        }
    }
    return info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ? LAUNCH_X86
                                                                      : LAUNCH_ARCH_OTHER;
}

static enum launch_arch processor(unsigned major)
{
    typedef BOOL (WINAPI *machine_query)(HANDLE, USHORT *, USHORT *);
    typedef HANDLE (WINAPI *self_query)(void);
    machine_query machines = (machine_query)late("kernel32.dll", "IsWow64Process2");
    self_query self = (self_query)late("kernel32.dll", "GetCurrentProcess");
    USHORT process, machine;
    enum launch_arch seen = view_processor(major);

    if (!machines || !self)
        return seen;
    return machines(self(), &process, &machine) ? launch_machine(machine, seen) : LAUNCH_ARCH_OTHER;
}

static const char *system_folder(int *nt)
{
    typedef LONG (WINAPI *version_query)(OSVERSIONINFOA *);
    /* Windows 2000 and later: not changed by a compatibility mode, unlike
       GetVersion. No NTDLL on 9x, no such name before 2000. */
    version_query query = (version_query)late("ntdll.dll", "RtlGetVersion");
    OSVERSIONINFOW wide;
    enum launch_platform platform;
    unsigned major, minor;

    wide.dwOSVersionInfoSize = sizeof(wide);
    if (query && query((OSVERSIONINFOA *)&wide) == 0) {
        platform = LAUNCH_NT;
        major = wide.dwMajorVersion;
        minor = wide.dwMinorVersion;
    } else {
        DWORD version = GetVersion();
        major = LOBYTE(LOWORD(version));
        minor = HIBYTE(LOWORD(version));
        platform = !(version & 0x80000000UL) ? LAUNCH_NT : major >= 4 ? LAUNCH_9X : LAUNCH_WIN32S;
    }
    *nt = platform == LAUNCH_NT;
    return launch_folder(platform, major, minor, *nt ? processor(major) : LAUNCH_X86);
}
#endif

/* The path of this program on NT, read as it is and taken only if the code
   page holds it, as the NT Setup's own rule is (realsys.c, path_to_ansi): a
   changed character could name another folder. Returns 0, or the Windows
   error. */
static DWORD nt_path(void)
{
    typedef DWORD (WINAPI *name_query)(HMODULE, LPWSTR, DWORD);
    typedef int (WINAPI *narrow)(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, BOOL *);
    typedef int (WINAPI *widen)(UINT, DWORD, LPCSTR, int, LPWSTR, int);
    name_query name_of = (name_query)late("kernel32.dll", "GetModuleFileNameW");
    narrow to_ansi = (narrow)late("kernel32.dll", "WideCharToMultiByte");
    widen to_wide = (widen)late("kernel32.dll", "MultiByteToWideChar");
    static WCHAR wide[MAX_PATH], check[MAX_PATH];
    DWORD length, i;

    if (!name_of || !to_ansi || !to_wide)
        return ERROR_CALL_NOT_IMPLEMENTED;
    length = name_of(NULL, wide, MAX_PATH);
    if (!length)
        return GetLastError();
    if (length >= MAX_PATH)
        return ERROR_FILENAME_EXCED_RANGE;
    wide[length] = 0;
    if (!to_ansi(CP_ACP, 0, wide, -1, directory, sizeof(directory), NULL, NULL) ||
        !to_wide(CP_ACP, 0, directory, -1, check, MAX_PATH))
        return ERROR_NO_UNICODE_TRANSLATION;
    for (i = 0; wide[i] == check[i]; ++i)
        if (!wide[i])
            return 0;
    return ERROR_NO_UNICODE_TRANSLATION;
}

/* The folder of this program, with its backslash. CharNextA steps over a
   two-byte character, whose second byte may be a backslash's. Returns 0, or
   the Windows error. */
static DWORD own_folder(int nt)
{
    typedef LPSTR (WINAPI *next_char)(LPCSTR);
    HMODULE user;
    next_char next;
    DWORD length, error;
    char *p, *after = NULL;

    user = LoadLibraryA("user32.dll");
    if (!user)
        return GetLastError();
    next = (next_char)GetProcAddress(user, "CharNextA");
    if (!next)
        return GetLastError();
    if (nt) {
        error = nt_path();
        if (error)
            return error;
    } else {
        length = GetModuleFileNameA(NULL, directory, sizeof(directory));
        if (!length)
            return GetLastError();
        if (length >= sizeof(directory))
            return ERROR_FILENAME_EXCED_RANGE;
    }
    for (p = directory; *p; p = next(p))
        if (*p == '\\')
            after = p + 1;
    if (!after)
        return ERROR_PATH_NOT_FOUND;
    *after = 0;
    return 0;
}

/* A file that is there and does not start is not a missing one. */
static void say_not_started(DWORD error)
{
    static char text[sizeof(NOT_STARTED) + 12];
    char digits[10];
    unsigned n = 0, at;

    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        say(MISSING);
        return;
    }
    for (at = 0; NOT_STARTED[at]; ++at)
        text[at] = NOT_STARTED[at];
    do {
        digits[n++] = (char)('0' + error % 10);
        error /= 10;
    } while (error);
    while (n)
        text[at++] = digits[--n];
    text[at++] = '.';
    text[at] = 0;
    say(text);
}

/* A console program started from here writes into the console of whoever
   started this one, where Windows can attach to it (XP and later). Before
   that it gets a window of its own. Nothing more is done for consoles:
   - cmd at its prompt does not wait for a windowed program; that is
     Windows' rule, and a batch file or "start /wait" does wait.
   - From a prompt that is not elevated on Vista and 7, Windows asks before
     this program runs, and output sent to a file there does not come along.
     The folder's own programs ask for the same level (setup.manifest), so
     starting them directly is no different. */
static BOOL use_callers_console(void)
{
    typedef BOOL (WINAPI *attach_query)(DWORD);
    attach_query attach = (attach_query)late("kernel32.dll", "AttachConsole");

#ifdef LAUNCH_TEST
    /* As on a system that has no AttachConsole. */
    if (GetEnvironmentVariableA("RDC_LAUNCH_NO_ATTACH", NULL, 0))
        return FALSE;
#endif
    return attach && attach((DWORD)-1);    /* ATTACH_PARENT_PROCESS */
}

/* Whether a standard handle was sent elsewhere. With the console attached, a
   character device that is no console, as NUL, is one GetConsoleMode refuses.
   Without one, as on Windows NT 4.0 and 2000, a console's handle reaches
   nothing and a transfer of no bytes through it fails, while a device's
   succeeds. */
static int redirected(HANDLE handle, int input, int nt, BOOL attached)
{
    typedef BOOL (WINAPI *mode_query)(HANDLE, DWORD *);
    mode_query mode_of = (mode_query)late("kernel32.dll", "GetConsoleMode");
    DWORD type = GetFileType(handle), mode, moved;
    char none = 0;

    if (type != FILE_TYPE_CHAR)
        return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
    if (attached)
        return mode_of && !mode_of(handle, &mode);
    return nt && (input ? ReadFile(handle, &none, 0, &moved, NULL)
                        : WriteFile(handle, &none, 0, &moved, NULL));
}

static unsigned run(void)
{
    const char *folder, *tail;
    int built;
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;
    DWORD attributes, code, error;
    unsigned i;
    int nt, console;
    BOOL attached = FALSE;
    const char *given_line = line;
    static const DWORD standard[3] = { STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE };
    HANDLE given[3];

    folder = system_folder(&nt);
    if (!folder) {
        say(UNSUPPORTED);
        return REFUSED;
    }
    tail = nt ? launch_tail_nt(GetCommandLineA()) : launch_tail(GetCommandLineA());
    error = own_folder(nt);
    if (error) {
        say_not_started(error);
        return REFUSED;
    }
    /* A line the NT Setup refuses goes to the windowed SETUP.EXE, which says
       so in a window: a console of RDCHCMD.EXE's own would close at once. */
    console = nt && !launch_unnamed(GetCommandLineA()) && launch_console(GetCommandLineA()) &&
              setup_parse_args(GetCommandLineA(),
                               /* "nt3-4", "nt-x86" or "nt-x64". */
                               folder[2] == '3' ? SETUP_NT34 :
                               folder[4] == '8' ? SETUP_NT_X86 : SETUP_NT_X64,
                               1, &parsed);
    built = launch_command(directory, folder, console ? "RDCHCMD.EXE" : "SETUP.EXE",
                           tail, program, sizeof(program), line, sizeof(line));
    if (!built || (built == 2 && !nt)) {
        /* The path or the line does not fit. */
        say_not_started(ERROR_FILENAME_EXCED_RANGE);
        return REFUSED;
    }
    attributes = GetFileAttributesA(program);
    if (attributes == (DWORD)-1) {
        say_not_started(GetLastError());
        return REFUSED;
    }
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
        say(MISSING);
        return REFUSED;
    }
    /* Read before attaching: on Windows XP to 7 AttachConsole puts the
       console's handles in place of ones sent to a file or a pipe. */
    for (i = 0; i < 3; ++i)
        given[i] = GetStdHandle(standard[i]);
    if (console)
        attached = use_callers_console();
    for (i = 0; i < sizeof(startup); ++i)
        ((volatile char *)&startup)[i] = 0;
    startup.cb = sizeof(startup);
    /* Output sent to a file or a pipe stays there: RDCHCMD.EXE would
       otherwise write into a console of its own. */
    if (redirected(given[0], 1, nt, attached) || redirected(given[1], 0, nt, attached) ||
        redirected(given[2], 0, nt, attached)) {
        for (i = 0; i < 3; ++i)
            if (!redirected(given[i], !i, nt, attached))
                given[i] = GetStdHandle(standard[i]);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = given[0];
        startup.hStdOutput = given[1];
        startup.hStdError = given[2];
    }
    /* The current folder stays the caller's, so that a relative /log path
       means what was typed. Both Setups find their files by their own path. */
    /* NT takes the application name: NT 3.1 does not find a program named by
       a quoted path in the command line alone. 9x takes the line alone, whose
       first word is that quoted path. */
    /* A line near Windows' limit can pass it with the longer path in front;
       NT has the program's name apart and takes the line as it came. */
    /* An empty name stays empty, so that the Setup refuses it. */
    if (built == 2 || (nt && launch_unnamed(GetCommandLineA())))
        given_line = GetCommandLineA();
    if (!CreateProcessA(nt ? program : NULL, (char *)given_line, NULL, NULL, TRUE, 0, NULL, NULL, &startup,
                        &process)) {
        say_not_started(GetLastError());
        return REFUSED;
    }
    CloseHandle(process.hThread);
    if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(process.hProcess, &code))
        code = REFUSED;
    CloseHandle(process.hProcess);
    return code;
}

void __stdcall RdcLaunchEntry(void)
{
    ExitProcess(run());
}
