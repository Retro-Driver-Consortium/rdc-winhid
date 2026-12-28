/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * JOYPROBE.EXE: what a program sees of the joysticks on Windows NT 3.1 to
 * 4.0 (record 0037). No C runtime, subsystem 3.10. joyGetPosEx is looked
 * up, since NT 3.1 and 3.50 do not export it.
 *
 *   JOYPROBE seconds file
 *
 * For joystick ids 0 and 1 it samples about every 10 ms and writes, per id,
 * the capabilities and what was seen: buttons, each axis's ends, the point
 * of view values.
 */
#define WINVER 0x0400
#include <windows.h>
#include <mmsystem.h>

typedef MMRESULT (WINAPI *POSEX)(UINT, LPJOYINFOEX);

typedef struct SEEN {
    DWORD samples, errors, lastError, buttons;
    DWORD lo[6], hi[6];
    DWORD pov[8];
    DWORD povs;
} SEEN;

static SEEN Seen[2];
static HANDLE Out;
static char Text[1100];

static void Line(void)
{
    DWORD n;

    lstrcatA(Text, "\r\n");
    WriteFile(Out, Text, lstrlenA(Text), &n, NULL);
}

static void Axis(SEEN *s, int i, DWORD v)
{
    if (v < s->lo[i])
        s->lo[i] = v;
    if (v > s->hi[i])
        s->hi[i] = v;
}

static void Sample(UINT id, POSEX ex)
{
    SEEN *s = &Seen[id];
    JOYINFOEX x;
    JOYINFO j;
    MMRESULT rc;
    DWORD i;

    if (ex) {
        x.dwSize = sizeof(x);
        x.dwFlags = JOY_RETURNALL;
        rc = ex(id, &x);
    } else {
        rc = joyGetPos(id, &j);
    }
    if (rc != JOYERR_NOERROR) {
        s->errors++;
        s->lastError = rc;
        return;
    }
    s->samples++;
    if (!ex) {
        s->buttons |= j.wButtons;
        Axis(s, 0, j.wXpos);
        Axis(s, 1, j.wYpos);
        Axis(s, 2, j.wZpos);
        return;
    }
    s->buttons |= x.dwButtons;
    Axis(s, 0, x.dwXpos);
    Axis(s, 1, x.dwYpos);
    Axis(s, 2, x.dwZpos);
    Axis(s, 3, x.dwRpos);
    Axis(s, 4, x.dwUpos);
    Axis(s, 5, x.dwVpos);
    for (i = 0; i < s->povs; i++)
        if (s->pov[i] == x.dwPOV)
            return;
    if (s->povs < 8)
        s->pov[s->povs++] = x.dwPOV;
}

static const char *Word(const char *p, char *out, int cap)
{
    int n = 0;

    while (*p == ' ')
        p++;
    while (*p && *p != ' ') {
        if (n < cap - 1)
            out[n++] = *p;
        p++;
    }
    out[n] = 0;
    return p;
}

void __cdecl JoyEntry(void)
{
    const char *p = GetCommandLineA();
    char word[MAX_PATH], path[MAX_PATH];
    DWORD seconds = 0, start, i, k;
    HMODULE winmm = GetModuleHandleA("winmm.dll");
    POSEX ex = (POSEX)GetProcAddress(winmm, "joyGetPosEx");
    JOYCAPSA caps;
    MMRESULT rc;
    UINT id;

    p = Word(p, word, sizeof(word));            /* the program */
    p = Word(p, word, sizeof(word));
    for (i = 0; word[i] >= '0' && word[i] <= '9'; i++)
        seconds = seconds * 10 + (word[i] - '0');
    Word(p, path, sizeof(path));
    Out = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (Out == INVALID_HANDLE_VALUE || !seconds)
        ExitProcess(2);
    for (id = 0; id < 2; id++)
        for (i = 0; i < 6; i++)
            Seen[id].lo[i] = 0xFFFFFFFF;
    start = GetTickCount();
    while (GetTickCount() - start < seconds * 1000) {
        Sample(0, ex);
        Sample(1, ex);
        Sleep(10);
    }
    wsprintfA(Text, "JOY devs %u ex %u", joyGetNumDevs(), ex != NULL);
    Line();
    for (id = 0; id < 2; id++) {
        SEEN *s = &Seen[id];

        for (i = 0; i < sizeof(caps); i++)
            ((volatile char *)&caps)[i] = 0;
        /* Windows NT 3.x's ANSI call converts the old fields alone and copies
         * what is asked for past them from its stack. */
        rc = joyGetDevCapsA(id, &caps, LOBYTE(GetVersion()) >= 4 ? sizeof(caps)
                            : (UINT)(DWORD)&((JOYCAPSA *)0)->wRmin);
        wsprintfA(Text, "JOY caps %u rc %u name \"%s\" x %u %u buttons %u caps %04x axes %u",
                  id, rc, rc ? "" : caps.szPname, caps.wXmin, caps.wXmax, caps.wNumButtons,
                  caps.wCaps, caps.wNumAxes);
        Line();
        wsprintfA(Text, "JOY seen %u samples %u errors %u last %u buttons %08x povs %u",
                  id, s->samples, s->errors, s->lastError, s->buttons, s->povs);
        for (k = 0; k < s->povs; k++)
            wsprintfA(Text + lstrlenA(Text), " %u", s->pov[k]);
        Line();
        for (i = 0; i < 6; i++) {
            wsprintfA(Text, "JOY axis %u %u %u %u", id, i, s->samples ? s->lo[i] : 0, s->hi[i]);
            Line();
        }
    }
    CloseHandle(Out);
    ExitProcess(0);
}
