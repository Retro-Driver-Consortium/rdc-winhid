/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of wizradio.h: two auto radio buttons in a window, read by
 * IsDialogMessage as the wizard's loop does. */
#include <windows.h>
#include <stdio.h>
#include "../wizradio.h"
#include "hidden.h"

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", what);
    }
}

#define NOW 101
#define LATER 102

static HWND window, now, later;

static void key(UINT message, WPARAM wp, LPARAM lp)
{
    MSG msg;
    ZeroMemory(&msg, sizeof(msg));
    msg.hwnd = GetFocus();
    msg.message = message;
    msg.wParam = wp;
    msg.lParam = lp;
    if (!IsDialogMessageA(window, &msg))
        DispatchMessageA(&msg);
    wiz_key_selects(window, &msg, NOW, LATER, "nl");
}

static void start(void)
{
    SetFocus(now);
    CheckRadioButton(window, NOW, LATER, NOW);
}

static int chosen(void)
{
    return IsDlgButtonChecked(window, LATER) == 1 ? LATER :
           IsDlgButtonChecked(window, NOW) == 1 ? NOW : 0;
}

int main(int argc, char **argv)
{
    int outer = hidden_run(argc);

    (void)argv;
    if (outer >= 0)
        return outer;
    window = CreateWindowExA(0, "STATIC", "t", WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                             NULL, NULL, GetModuleHandleA(NULL), NULL);
    now = CreateWindowExA(0, "BUTTON", "Restart &now",
                          WS_CHILD | WS_VISIBLE | WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON,
                          0, 0, 150, 20, window, (HMENU)NOW, GetModuleHandleA(NULL), NULL);
    later = CreateWindowExA(0, "BUTTON", "Restart &later",
                            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                            0, 20, 150, 20, window, (HMENU)LATER, GetModuleHandleA(NULL), NULL);
    if (!window || !now || !later)
        return 1;
    start();
    key(WM_SYSCHAR, 'l', 0x20260001);
    check(GetFocus() == later && chosen() == LATER, "Alt+L selects what it focuses");
    key(WM_SYSCHAR, 'n', 0x20310001);
    check(GetFocus() == now && chosen() == NOW, "Alt+N selects what it focuses");
    start();
    key(WM_CHAR, 'l', 0x00260001);
    check(GetFocus() == later && chosen() == LATER, "the letter alone, too");
    start();
    SetFocus(later);
    CheckRadioButton(window, NOW, LATER, NOW);
    key(WM_KEYDOWN, VK_SHIFT, 0);
    check(chosen() == NOW, "a key that types nothing changes nothing");
    /* A button pressed, dragged off and released keeps the focus unchosen. */
    key(WM_CHAR, 'x', 0x002d0001);
    check(chosen() == NOW, "another letter changes nothing");
    key(WM_SYSCHAR, 'L', 0x20260001);
    check(chosen() == LATER, "its own letter selects it, in either case");
    DestroyWindow(window);
    printf(failures ? "wizradio: %d failures\n" : "wizradio: passed\n", failures);
    return failures != 0;
}
