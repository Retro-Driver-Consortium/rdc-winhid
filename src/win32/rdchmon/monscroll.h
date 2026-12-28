/* SPDX-License-Identifier: GPL-2.0-or-later */
/* monscroll.h - scroll messages for a window whose program knows no wheel. Shared by the two
   programs named RDCHMON.EXE: rdchmon.c (Windows NT) and mon9x.c (Windows 95). */
#ifndef RDCHMON_SCROLL_H
#define RDCHMON_SCROLL_H

/* The window with the keyboard focus, else the foreground window. */
static HWND FocusStart(void)
{
    HWND foreground = GetForegroundWindow();
    HWND focus = NULL;

    if (foreground) {
        DWORD caller = GetCurrentThreadId();
        DWORD owner = GetWindowThreadProcessId(foreground, NULL);
        /* GetFocus reports only the calling queue on older systems. */
        if (caller == owner) focus = GetFocus();
        else if (owner && AttachThreadInput(caller, owner, TRUE)) {
            focus = GetFocus();
            AttachThreadInput(caller, owner, FALSE);
        }
    }
    return focus ? focus : foreground;
}

static BOOL IsClass(HWND Wnd, const char *Name)
{
    char cls[64];
    int i;

    if (GetClassNameA(Wnd, cls, sizeof(cls)) == 0) {
        return FALSE;
    }
    for (i = 0; Name[i] && cls[i]; i++) {
        char a = cls[i];
        char b = Name[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (b >= 'a' && b <= 'z') b = (char)(b - 32);
        if (a != b) {
            return FALSE;
        }
    }
    return Name[i] == 0 && cls[i] == 0;
}

typedef struct _FIND_SB {
    HWND Found;
    BOOL Vert;
} FIND_SB;

static BOOL CALLBACK FindBar(HWND Child, LPARAM Param)
{
    FIND_SB *f = (FIND_SB *)Param;

    if (IsClass(Child, "ScrollBar") && ((GetWindowLongA(Child, GWL_STYLE) & SBS_VERT) != 0) == f->Vert &&
        IsWindowVisible(Child)) {
        f->Found = Child;
        return FALSE;
    }
    return TRUE;
}

/* The active child of an MDI client. A program that hangs is not asked again for a while, or
   each detent would cost the whole wait. */
static HWND ActiveChild(HWND Client)
{
    static HWND Silent;
    static DWORD Since;
    DWORD act = 0;

    if (Client == Silent && GetTickCount() - Since < 5000) return NULL;
    Silent = NULL;
    if (SendMessageTimeoutA(Client, WM_MDIGETACTIVE, 0, 0, SMTO_ABORTIFHUNG, 500, &act)) return (HWND)act;
    Silent = Client;
    Since = GetTickCount();
    return NULL;
}

/* Finds the window that should receive WM_VSCROLL (Vert) or WM_HSCROLL, and the
   scroll bar control if any */
static HWND FindTargetDir(HWND Start, HWND *Bar, BOOL Vert)
{
    LONG want = Vert ? WS_VSCROLL : WS_HSCROLL;
    HWND w;

    *Bar = NULL;
    for (w = Start; w != NULL; w = GetParent(w)) {
        LONG style = GetWindowLongA(w, GWL_STYLE);
        if (IsClass(w, "MDIClient")) {
            HWND act = ActiveChild(w);
            if (act != NULL && (GetWindowLongA(act, GWL_STYLE) & want)) {
                return act;
            }
        }
        if (IsClass(w, "ScrollBar") && ((style & SBS_VERT) != 0) == Vert) {
            *Bar = w;
            return GetParent(w);
        }
        if (style & want) {
            return w;
        }
        {
            FIND_SB f;
            f.Found = NULL;
            f.Vert = Vert;
            EnumChildWindows(w, FindBar, (LPARAM)&f);
            if (f.Found != NULL) {
                *Bar = f.Found;
                return GetParent(f.Found);
            }
        }
    }
    return NULL;
}

/* Delta detents of Lines lines each, up or right with a positive Delta. */
static void PostScroll(HWND Start, LONG Delta, BOOL Vertical, DWORD Lines)
{
    HWND bar, target;
    DWORD n;
    WPARAM code;
    UINT msg = Vertical ? WM_VSCROLL : WM_HSCROLL;

    if (!Start || !Lines) return;
    target = FindTargetDir(Start, &bar, Vertical);
    if (!target) return;
    if (Vertical) code = Delta > 0 ? SB_LINEUP : SB_LINEDOWN;
    else code = Delta > 0 ? SB_LINERIGHT : SB_LINELEFT;
    if (Delta > 200) Delta = 200;
    if (Delta < -200) Delta = -200;
    n = (DWORD)(Delta < 0 ? -Delta : Delta) * Lines;
    if (n > 200) n = 200;
    while (n--) PostMessageA(target, msg, code, (LPARAM)bar);
    PostMessageA(target, msg, SB_ENDSCROLL, (LPARAM)bar);
}

#endif
