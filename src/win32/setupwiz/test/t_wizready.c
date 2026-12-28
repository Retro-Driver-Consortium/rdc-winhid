/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of the wizard's Devices page: "Next >" waits for a tick.  The
 * window is the real one; a second thread uses it. */
#include <windows.h>
#include <stdio.h>
#include "hidden.h"

/* "Cancel Setup?" after a tick: answered here. */
static int boxes;
static int fake_box(HWND owner, LPCSTR text, LPCSTR title, UINT type)
{
    (void)owner; (void)text; (void)title; (void)type;
    ++boxes;
    return IDYES;
}
#define MessageBoxA fake_box
#include "../setupwiz.c"

#define SERIAL 211

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", what);
    }
}

static int ticks[2], usable = 1;

static void init(HWND dialog, void *context)
{
    (void)context;
    CheckDlgButton(dialog, SERIAL, 0);
    ShowWindow(GetDlgItem(dialog, SERIAL), usable ? SW_SHOW : SW_HIDE);
}

static void command(HWND dialog, int id, int code, void *context)
{
    (void)dialog; (void)id; (void)code; (void)context;
}

static unsigned rows(void *context, struct setupwiz_row *row, unsigned most)
{
    unsigned i;
    (void)context; (void)most;
    for (i = 0; i < 2; ++i) {
        ZeroMemory(&row[i], sizeof(row[i]));
        lstrcpyA(row[i].name, "Device");
        row[i].on = ticks[i];
        row[i].enabled = usable;
    }
    return 2;
}

static void toggle(void *context, unsigned row, int on)
{
    (void)context;
    ticks[row] = on;
}

static int changed(HWND dialog, void *context)
{
    (void)dialog; (void)context;
    return 0;
}

static void click(int id)
{
    SendDlgItemMessageA(wiz.window, id, BM_CLICK, 0, 0);
}

static int next_on(void)
{
    return IsWindowEnabled(GetDlgItem(wiz.window, IDOK)) != 0;
}

/* Enter as Windows before 4.0 delivers it: the default id, enabled or not. */
static void enter(void)
{
    SendMessageA(wiz.window, WM_COMMAND, IDOK, 0);
}

static HWND focus(void)
{
    DWORD wizard = GetWindowThreadProcessId(wiz.window, NULL);
    HWND at;

    AttachThreadInput(GetCurrentThreadId(), wizard, TRUE);
    at = GetFocus();
    AttachThreadInput(GetCurrentThreadId(), wizard, FALSE);
    return at;
}

/* The key itself, through the window's message loop. */
static void press_enter(void)
{
    PostMessageA(focus(), WM_KEYDOWN, VK_RETURN, 0);
    Sleep(200);
}

static void reach(int page)
{
    while (!wiz.window || wiz.flow.page != page)
        Sleep(10);
    Sleep(100);
}

static DWORD WINAPI user(LPVOID unused)
{
    (void)unused;
    reach(WIZ_WELCOME);
    check(next_on(), "Next on the Welcome page");
    enter();
    reach(WIZ_DEVICES);
    check(!next_on(), "nothing ticked: Next is greyed");
    enter();
    check(wiz.flow.page == WIZ_DEVICES, "Enter on a greyed Next stays");
    check(focus() == GetDlgItem(wiz.window, IDC_WIZ_ROW), "the focus is on the first row");
    press_enter();
    check(wiz.flow.page == WIZ_DEVICES, "the Enter key on a row stays");
    click(IDC_WIZ_ROW + 1);
    check(next_on(), "one row ticked");
    click(IDC_WIZ_ROW);
    click(IDC_WIZ_ROW + 1);
    check(next_on(), "another row still ticked");
    click(IDC_WIZ_ROW);
    check(!next_on(), "the last row unticked");
    click(SERIAL);
    check(next_on(), "the serial box alone");
    click(SERIAL);
    check(!next_on(), "the serial box unticked");
    click(IDC_WIZ_BACK);
    check(wiz.flow.page == WIZ_WELCOME && next_on(), "Back: Next on the other page");
    enter();
    reach(WIZ_DEVICES);
    check(!next_on(), "greyed again");
    click(IDCANCEL);
    /* The second request: no row can be ticked. */
    reach(WIZ_DEVICES);
    check(!next_on(), "no row to tick: Next is greyed");
    check(focus() == GetDlgItem(wiz.window, IDCANCEL), "the focus is on Cancel");
    enter();
    check(wiz.flow.page == WIZ_DEVICES, "and Enter stays");
    click(IDCANCEL);
    return 0;
}

int main(int argc, char **argv)
{
    static struct setupwiz_devices devices;
    static struct setupwiz_request request;
    DWORD id;
    HANDLE thread;
    int outer = hidden_run(argc);

    (void)argv;
    if (outer >= 0)
        return outer;
    devices.init = init;
    devices.command = command;
    devices.rows = rows;
    devices.toggle = toggle;
    devices.changed = changed;
    devices.serial_box = SERIAL;
    request.kind = SETUPWIZ_CHOOSE;
    request.title = "t_wizready";
    request.text = "";
    request.devices = &devices;
    thread = CreateThread(NULL, 0, user, NULL, 0, &id);
    check(setupwiz_show(&request) == SETUPWIZ_CANCEL, "Cancel ends the first page");
    usable = 0;
    check(setupwiz_show(&request) == SETUPWIZ_CANCEL, "Cancel ends the second");
    check(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0, "the user thread ended");
    setupwiz_close();
    check(boxes == 2, "Cancel asks once something was ticked");
    printf(failures ? "wizready: %d failures\n" : "wizready: passed\n", failures);
    return failures != 0;
}
