/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "calui.h"

static WNDPROC procedure;
static LONG window_data;
static unsigned registrations, creations, destructions;
static int fail_registration = 1, fail_creation, live, enter, bogus_size, stalled;
static LPARAM pending_change;
static unsigned sleeps;
static const char *registered_class;
static unsigned screen_width = 640, screen_height = 480, orientation, enumerations;
static int dc_width, dc_height;
static WPARAM key_vk = VK_RETURN;
static HWND const fake_window = (HWND)1;

struct cf_app app;

void cf_zero(void *data, unsigned size) { memset(data, 0, size); }

static ATOM register_class(const WNDCLASSA *wc)
{
    ++registrations;
    if (fail_registration || (registered_class && !strcmp(registered_class, wc->lpszClassName))) {
        SetLastError(ERROR_SUCCESS);
        return 0;
    }
    registered_class = wc->lpszClassName;
    procedure = wc->lpfnWndProc;
    return 1;
}

static HWND create_window(DWORD ex, LPCSTR name, LPCSTR title, DWORD style,
                          int x, int y, int width, int height, HWND parent,
                          HMENU menu, HINSTANCE instance, LPVOID view)
{
    (void)ex; (void)title; (void)style; (void)x; (void)y;
    (void)width; (void)height; (void)parent; (void)menu; (void)instance;
    ++creations;
    if (fail_creation || live || !registered_class || strcmp(registered_class, name))
        return NULL;
    live = 1;
    window_data = (LONG)view;
    enter = 1;
    return fake_window;
}

static BOOL destroy_window(HWND window)
{
    if (window != fake_window || !live) return FALSE;
    ++destructions;
    live = 0;
    window_data = 0;
    return TRUE;
}

/* Hot keys, and which window has the keyboard. */
static HWND const other_window = (HWND)3;
static HWND front = (HWND)1;
static unsigned hot, hot_seen, behind;
static int refused, granted, no_hot, hot_taken;
static unsigned held, held_esc, waited_at_add;
static unsigned sleeps_now(void);
static SHORT WINAPI key_state(int vk)
{
    if (vk == VK_RETURN && held) {
        --held;
        return (SHORT)0x8000;
    }
    if (vk == VK_ESCAPE && held_esc) return (SHORT)0x8000;
    return 0;
}
static BOOL WINAPI add_hot(HWND window, int id, UINT mods, UINT vk)
{
    if (hot_taken || window != fake_window || mods || (hot & id) ||
        vk != (UINT)(id == 1 ? VK_RETURN : VK_ESCAPE)) return FALSE;
    hot |= id;
    hot_seen |= id;
    waited_at_add = sleeps_now();
    return TRUE;
}
static BOOL WINAPI drop_hot(HWND window, int id)
{
    if (window != fake_window || !(hot & id)) return FALSE;
    hot &= ~id;
    return TRUE;
}

static BOOL peek_message(MSG *msg, HWND window, UINT low, UINT high, UINT remove)
{
    (void)window; (void)low; (void)high; (void)remove;
    if (pending_change) {
        msg->message = 0x007e; /* WM_DISPLAYCHANGE */
        msg->wParam = 8;
        msg->lParam = pending_change;
        pending_change = 0;
        return TRUE;
    }
    if (!enter) return FALSE;
    enter = 0;
    if ((key_vk == VK_RETURN && (hot & 1)) || (key_vk == VK_ESCAPE && (hot & 2))) {
        granted = 1;
        msg->message = 0x0312; /* WM_HOTKEY */
        msg->wParam = key_vk == VK_RETURN ? 1 : 2;
        msg->lParam = 0;
        return TRUE;
    }
    if (front != fake_window) {
        ++behind;
        return FALSE;
    }
    msg->message = WM_KEYDOWN;
    msg->wParam = key_vk;
    msg->lParam = 0;
    return TRUE;
}

static LRESULT dispatch_message(const MSG *msg)
{
    return procedure(fake_window, msg->message, msg->wParam, msg->lParam);
}

static LONG window_long(HWND window, int index)
{
    (void)window; (void)index;
    return window_data;
}

static BOOL WINAPI enum_display(LPCSTR device, DWORD mode, DEVMODEA *dm)
{
    if (device || mode != (DWORD)-1) return FALSE;
    ++enumerations;
    if (bogus_size) {
        /* What a Windows 95 guest on standard VGA returned: success, both
           size bits, and a size unrelated to the 640x480 screen. */
        dm->dmFields = 0x001c0080UL;
        dm->dmPelsWidth = 204;
        dm->dmPelsHeight = 16033;
        rdch_put32((BYTE *)&dm->dmFields + 12, orientation);
        return TRUE;
    }
    dm->dmFields = 0x00000080UL; /* DM_DISPLAYORIENTATION */
    rdch_put32((BYTE *)&dm->dmFields + 12, orientation);
    return TRUE;
}

static FARPROC optional_api(HMODULE module, LPCSTR name)
{
    (void)module;
    if (!strcmp(name, "RegisterHotKey")) return no_hot ? NULL : (FARPROC)add_hot;
    if (!strcmp(name, "UnregisterHotKey")) return no_hot ? NULL : (FARPROC)drop_hot;
    return !strcmp(name, "EnumDisplaySettingsA") ? (FARPROC)enum_display : NULL;
}

/* A screen DC exists only when a fixture gives it a size. */
static HDC screen_dc(HWND window) { (void)window; return dc_width ? (HDC)2 : NULL; }
static int device_caps(HDC dc, int index)
{
    if (dc != (HDC)2) return 0;
    return index == HORZRES ? dc_width : index == VERTRES ? dc_height : 0;
}
static int release_dc(HWND window, HDC dc) { (void)window; return dc == (HDC)2; }
/* Stands in for a prompt that would otherwise wait for a key forever. */
static void fake_sleep(DWORD ms)
{
    (void)ms;
    if (++sleeps < 50 || !window_data) return;
    stalled = 1;
    ((struct cal_window *)window_data)->key = CAL_KEY_CANCEL;
}
static int screen_size(int index) { return index == SM_CXSCREEN ? screen_width : screen_height; }
/* What the client asked for. */
static unsigned lowers;
static unsigned fronts, raises, focuses;
static UINT raise_flags;
static HWND raise_after;
static DWORD ticks = 1000;
static BOOL foreground(HWND window)
{
    ++fronts;
    if (refused && !granted) return FALSE;
    front = window;
    return TRUE;
}
static HWND current_front(void) { return front; }
static BOOL window_pos(HWND window, HWND after, int x, int y, int width, int height, UINT flags)
{
    (void)x; (void)y; (void)width; (void)height;
    if (window != fake_window) return FALSE;
    if (after == HWND_NOTOPMOST) {
        ++lowers;
        return TRUE;
    }
    ++raises;
    raise_after = after;
    raise_flags = flags;
    return TRUE;
}
static HWND set_focus(HWND window) { if (window == fake_window) ++focuses; return NULL; }
static DWORD tick_count(void) { return ticks; }
static BOOL invalidate(HWND window, const RECT *rect, BOOL erase)
{
    (void)window; (void)rect; (void)erase;
    return TRUE;
}

static unsigned sleeps_now(void) { return sleeps; }

#define GetAsyncKeyState key_state
#define RegisterClassA register_class
#define CreateWindowExA create_window
#define DestroyWindow destroy_window
#define PeekMessageA peek_message
#define DispatchMessageA dispatch_message
#define GetWindowLongA window_long
#define GetProcAddress optional_api
#define GetDC screen_dc
#define GetDeviceCaps device_caps
#define ReleaseDC release_dc
#define GetSystemMetrics screen_size
#define SetForegroundWindow foreground
#define GetForegroundWindow current_front
#define SetWindowPos window_pos
#define SetFocus set_focus
#define GetTickCount tick_count
#define InvalidateRect invalidate
#define Sleep fake_sleep
#include "calui-under-test.c"

/* Keep failures on the console, including in the altered build. */
#define CHECK(test) do { if (!(test)) { puts("FAIL: " #test); return 1; } } while (0)

static int geometry_change_latched(unsigned width, unsigned height, unsigned angle)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    int latched;

    if (!cal_window_open(&view, &ui, &clock)) return 0;
    screen_width = width;
    screen_height = height;
    orientation = angle;
    /* The notification names the recorded size; only the sample differs. */
    procedure(fake_window, CAL_DISPLAY_CHANGE, 4, MAKELONG(640, 480));

    /* Restore the geometry before the session checks the window again. */
    screen_width = 640;
    screen_height = 480;
    orientation = 0;
    procedure(fake_window, CAL_DISPLAY_CHANGE, 4, MAKELONG(640, 480));
    latched = view.changed && ui.display_changed(ui.ctx);
    cal_window_close(&view);
    return latched;
}

/* The mode is already back at the recorded size when the handler runs. */
static int notified_change_latched(unsigned width, unsigned height)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    int latched;

    if (!cal_window_open(&view, &ui, &clock)) return 0;
    procedure(fake_window, CAL_DISPLAY_CHANGE, 8, MAKELONG(width, height));
    latched = view.changed && ui.display_changed(ui.ctx);
    cal_window_close(&view);
    return latched;
}

/* A start or retry prompt is waiting with no key when the mode changes. */
static int prompt_closed_by_change(int retry)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    enum cal_key key;
    int latched;

    if (!cal_window_open(&view, &ui, &clock)) return 0;
    enter = 0;
    stalled = 0;
    sleeps = 0;
    pending_change = MAKELONG(800, 600);
    key = cal_window_ready(&view, retry);
    latched = view.changed;
    cal_window_close(&view);
    return key == CAL_KEY_CANCEL && latched && !stalled;
}

/* The mode changed after open and no notification has arrived yet. */
static int prompt_closed_by_sample(int retry)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    enum cal_key key;
    int latched;

    if (!cal_window_open(&view, &ui, &clock)) return 0;
    enter = 0;
    stalled = 0;
    sleeps = 0;
    screen_width = 800;
    key = cal_window_ready(&view, retry);
    screen_width = 640;
    latched = view.changed;
    cal_window_close(&view);
    return key == CAL_KEY_CANCEL && latched && !stalled;
}

/* An ordinary answer to a prompt, with the geometry unchanged. A key the
   prompt does not take leaves it waiting until the fake wait limit. */
static int prompt_answer(int retry, WPARAM vk, enum cal_key expected, int waits)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    enum cal_key key;
    int latched;

    if (!cal_window_open(&view, &ui, &clock)) return 0;
    stalled = 0;
    sleeps = 0;
    key_vk = vk;
    key = cal_window_ready(&view, retry);
    key_vk = VK_RETURN;
    latched = view.changed;
    cal_window_close(&view);
    return key == expected && !latched && stalled == waits;
}

/* A taskbar or a balloon can be drawn over the targets without taking the
 * front, and another window can take it. */
static int keeps_front(void)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    const UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;

    front = fake_window;
    CHECK(cal_window_open(&view, &ui, &clock));
    enter = 0;
    fronts = raises = lowers = 0;
    /* At the start prompt the window is kept above, and the keyboard stays
     * where the user put it. */
    front = other_window;
    view.fronted = ticks;
    ticks += 249;
    ui.poll_key(ui.ctx);
    CHECK(raises == 0 && lowers == 0);
    ticks += 1;
    ui.poll_key(ui.ctx);
    CHECK(raises == 1 && lowers == 1 && raise_after == HWND_TOPMOST && raise_flags == keep);
    CHECK(fronts == 0);
    front = fake_window;
    ticks += 250;
    ui.poll_key(ui.ctx);
    CHECK(raises == 2 && lowers == 1);
    front = other_window;
    view.retry = 1;
    ticks += 500;
    ui.poll_key(ui.ctx);
    CHECK(raises == 2 && lowers == 1);
    view.retry = 0;
    front = fake_window;
    raises = lowers = 0;
    ui.show_target(ui.ctx, 0, (enum cal_target_state)0);
    view.fronted = ticks;
    ui.poll_key(ui.ctx);
    CHECK(!raises && !fronts);
    ticks += 500;
    ui.poll_key(ui.ctx);
    CHECK(raises == 1 && raise_after == HWND_TOPMOST && raise_flags == keep);
    CHECK(!fronts);
    front = other_window;
    ticks += 499;
    ui.poll_key(ui.ctx);
    CHECK(raises == 1 && !fronts);
    ticks += 1;
    ui.poll_key(ui.ctx);
    CHECK(raises == 2 && fronts == 1 && front == fake_window);
    front = NULL;
    ticks += 500;
    ui.poll_key(ui.ctx);
    CHECK(fronts == 2);
    cal_window_close(&view);
    return 0;
}

/* Started from the background the window may have no keyboard: a click or a
 * touch on it asks for it. */
static int click_takes_keyboard(void)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;

    CHECK(cal_window_open(&view, &ui, &clock));
    front = other_window;
    fronts = focuses = 0;
    procedure(fake_window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(10, 10));
    CHECK(fronts == 1 && focuses == 1 && front == fake_window);
    cal_window_close(&view);
    return 0;
}

/* One start prompt that was refused the front; the key is pressed. */
static enum cal_key start_refused(WPARAM vk, int *front_taken, int *waited)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    enum cal_key key;

    refused = 1;
    granted = 0;
    front = other_window;
    hot_seen = behind = sleeps = 0;
    stalled = 0;
    if (!cal_window_open(&view, &ui, &clock)) return CAL_KEY_NONE;
    key_vk = vk;
    key = cal_window_ready(&view, 0);
    key_vk = VK_RETURN;
    *front_taken = front == fake_window;
    *waited = stalled;
    cal_window_close(&view);
    refused = 0;
    front = fake_window;
    return key;
}

static int hot_key_starts(void)
{
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;
    const char *choices[] = { "First", "Second" };
    int taken, waited;

    CHECK(start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_ACCEPT);
    CHECK(taken && !waited && !behind && hot_seen == 3);
    CHECK(hot == 0);
    CHECK(start_refused(VK_ESCAPE, &taken, &waited) == CAL_KEY_CANCEL);
    CHECK(taken && !waited && !behind && !hot);
    /* A key another program holds, or no function: as before. */
    hot_taken = 1;
    CHECK(start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_CANCEL);
    CHECK(waited && behind == 1 && !hot_seen);
    hot_taken = 0;
    no_hot = 1;
    CHECK(start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_CANCEL);
    CHECK(waited && !hot_seen);
    no_hot = 0;
    /* A display change ends the prompt and its hot keys. */
    CHECK(prompt_closed_by_change(0) && !hot);
    /* An Enter still held registers nothing until it is let go. */
    held = 3;
    CHECK(cal_window_open(&view, &ui, &clock));
    enter = 0;
    sleeps = stalled = waited_at_add = 0;
    cal_window_ready(&view, 0);
    CHECK(waited_at_add == 3 && !hot);
    cal_window_close(&view);
    /* A held Esc does not keep Enter from being registered. */
    held_esc = 1;
    CHECK(start_refused(VK_RETURN, &taken, &waited) == CAL_KEY_ACCEPT);
    CHECK(hot_seen == 1 && !waited);
    held_esc = 0;
    /* The retry prompt and the chooser register none. */
    hot_seen = 0;
    CHECK(prompt_answer(1, 'R', CAL_KEY_RETRY, 0));
    CHECK(cal_window_choose("Choose", choices, 2) == 0);
    CHECK(!hot_seen);
    /* One still queued after the prompt has gone is not a key. */
    CHECK(cal_window_open(&view, &ui, &clock));
    enter = 0;
    view.starting = 1;
    procedure(fake_window, 0x0312, 1, 0);
    CHECK(view.key == CAL_KEY_NONE);
    cal_window_close(&view);
    return 0;
}

int main(void)
{
    const char *choices[] = { "First", "Second" };
    struct cal_window view;
    struct cal_ui ui;
    struct cal_clock clock;

    CHECK(!cal_window_open(&view, &ui, &clock));
    CHECK(registrations == 1 && creations == 0);

    fail_registration = 0;
    CHECK(cal_window_choose("Choose", choices, 2) == 0);
    CHECK(!live && creations == 1 && destructions == 1);
    CHECK(cal_window_open(&view, &ui, &clock));
    CHECK(view.handle == fake_window && view.width == 640 && view.height == 480);
    cal_window_close(&view);

    fail_creation = 1;
    CHECK(!cal_window_open(&view, &ui, &clock));
    CHECK(!live && !view.handle);
    fail_creation = 0;
    CHECK(cal_window_open(&view, &ui, &clock));
    cal_window_close(&view);
    CHECK(registrations == 2 && creations == 4 && destructions == 3);
    puts("PASS calibration chooser and capture share one successful registration");

    CHECK(cal_window_open(&view, &ui, &clock));
    CHECK(view.rotation == 0);
    procedure(fake_window, CAL_DISPLAY_CHANGE, 8, MAKELONG(640, 480));
    CHECK(!view.changed && !ui.display_changed(ui.ctx));
    cal_window_close(&view);

    CHECK(geometry_change_latched(800, 480, 0));
    CHECK(geometry_change_latched(640, 600, 0));
    CHECK(geometry_change_latched(640, 480, 2));
    puts("PASS same geometry continues and width, height or rotation changes latch");

    CHECK(!notified_change_latched(640, 480));
    CHECK(!notified_change_latched(0, 0));
    CHECK(notified_change_latched(800, 480));
    CHECK(notified_change_latched(640, 600));
    CHECK(notified_change_latched(0, 600));
    CHECK(notified_change_latched(800, 0));
    puts("PASS a notified size change latches after the mode returns");

    CHECK(prompt_closed_by_change(0));
    CHECK(prompt_closed_by_change(1));
    puts("PASS a latched display change closes the start and retry prompts");

    CHECK(prompt_closed_by_sample(0));
    CHECK(prompt_closed_by_sample(1));
    puts("PASS a sampled display change closes the start and retry prompts without a notification");

    CHECK(prompt_answer(0, VK_RETURN, CAL_KEY_ACCEPT, 0));
    CHECK(prompt_answer(0, VK_ESCAPE, CAL_KEY_CANCEL, 0));
    CHECK(prompt_answer(1, 'R', CAL_KEY_RETRY, 0));
    CHECK(prompt_answer(1, VK_ESCAPE, CAL_KEY_CANCEL, 0));
    CHECK(prompt_answer(1, VK_RETURN, CAL_KEY_CANCEL, 1));
    puts("PASS start takes Enter and Esc, retry takes R and Esc and ignores Enter");

    if (keeps_front()) return 1;
    puts("PASS the targets stay on top and take the front back, at most twice a second");
    if (click_takes_keyboard()) return 1;
    puts("PASS a click or a touch gives the window the keyboard");

    if (hot_key_starts()) return 1;
    puts("PASS Enter and Esc start or end a window that was refused the front");

    bogus_size = 1;
    app.vxd = 1;
    app.os.dwMajorVersion = 4;
    app.os.dwMinorVersion = 0;
    enumerations = 0;
    CHECK(cal_window_open(&view, &ui, &clock));
    CHECK(view.width == 640 && view.height == 480 && view.rotation == RDCH_CAL_UNBOUND);
    CHECK(enumerations == 0);
    procedure(fake_window, CAL_DISPLAY_CHANGE, 8, MAKELONG(640, 480));
    CHECK(!view.changed && !ui.display_changed(ui.ctx));
    cal_window_close(&view);
    CHECK(geometry_change_latched(800, 480, 0));
    puts("PASS Windows 95 keeps the DC or metric size over a bogus enumerated size");

    app.os.dwMinorVersion = 10;
    orientation = 1;
    CHECK(cal_window_open(&view, &ui, &clock));
    CHECK(view.width == 640 && view.height == 480 && view.rotation == 90 && enumerations != 0);
    cal_window_close(&view);
    orientation = 0;
    cf_zero(&app, sizeof app);
    bogus_size = 0;
    puts("PASS other systems keep the DC or metric size and read the enumerated rotation");

    /* The DC size differs from both the metrics and the enumerated size. */
    bogus_size = 1;
    app.vxd = 1;
    app.os.dwMajorVersion = 4;
    app.os.dwMinorVersion = 10;
    dc_width = 1024;
    dc_height = 768;
    enumerations = 0;
    CHECK(cal_window_open(&view, &ui, &clock));
    CHECK(view.width == 1024 && view.height == 768 && enumerations != 0);
    procedure(fake_window, CAL_DISPLAY_CHANGE, 8, MAKELONG(1024, 768));
    CHECK(!view.changed && !ui.display_changed(ui.ctx));
    cal_window_close(&view);
    dc_width = dc_height = 0;
    cf_zero(&app, sizeof app);
    bogus_size = 0;
    puts("PASS the screen DC size is used over the metrics and the enumerated size");
    return 0;
}
