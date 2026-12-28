/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Host test of wizraise.h: when the wizard moves itself below a box. */
#include <windows.h>
#include <stdio.h>

struct fake { DWORD process, thread; int visible; const char *name; };
/* In z-order, the front one first. */
static struct fake window[4];
static unsigned windows, moves;
static HWND moved, after;
static UINT flags;

#define N(h) ((unsigned)(ULONG)(h) - 1)
#define W(h) (&window[N(h)])
#define H(i) ((HWND)(ULONG)((i) + 1))
static DWORD fake_ids(HWND h, LPDWORD process) { *process = W(h)->process; return W(h)->thread; }
static BOOL fake_visible(HWND h) { return W(h)->visible; }
static HWND fake_next(HWND h, UINT which)
{
    return which == GW_HWNDNEXT && N(h) + 1 < windows ? H(N(h) + 1) : NULL;
}
static int fake_class(HWND h, LPSTR out, int size) { lstrcpynA(out, W(h)->name, size); return lstrlenA(out); }
static BOOL fake_pos(HWND h, HWND behind, int x, int y, int cx, int cy, UINT f)
{
    (void)x; (void)y; (void)cx; (void)cy;
    ++moves;
    moved = h;
    after = behind;
    flags = f;
    return TRUE;
}
static DWORD fake_process(void) { return 10; }
static DWORD fake_thread(void) { return 20; }

#define GetWindowThreadProcessId fake_ids
#define IsWindowVisible fake_visible
#define GetWindow fake_next
#define GetClassNameA fake_class
#define SetWindowPos fake_pos
#define GetCurrentProcessId fake_process
#define GetCurrentThreadId fake_thread
#include "../wizraise.h"

static int failed, ran;
#define CHECK(x) do { ++ran; if (!(x)) { ++failed; printf("line %d: %s\n", __LINE__, #x); } } while (0)

static const struct fake wizard = { 10, 20, 1, "#32770" };
static const struct fake box = { 10, 30, 1, "#32770" };
static const struct fake other = { 11, 40, 1, "Notepad" };

static void run(unsigned at)
{
    moves = 0;
    moved = after = NULL;
    flags = 0;
    wiz_drop_behind_box(H(at));
}

/* The wizard in front of one window. */
static unsigned under(struct fake w)
{
    window[0] = wizard;
    window[1] = w;
    windows = 2;
    run(0);
    return moves;
}

int main(void)
{
    struct fake w;

    CHECK(under(box) == 1 && moved == H(0) && after == H(1));
    CHECK(flags == (SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    w = box; w.process = 11;      CHECK(!under(w));
    w = box; w.thread = 20;       CHECK(!under(w));
    w = box; w.visible = 0;       CHECK(!under(w));
    w = box; w.name = "#327701";  CHECK(!under(w));
    w = box; w.name = "DDEMLMom"; CHECK(!under(w));
    /* Another program's window between them: the wizard goes below the box. */
    window[0] = wizard; window[1] = other; window[2] = box; windows = 3;
    run(0);
    CHECK(moves == 1 && moved == H(0) && after == H(2));
    /* A box already in front: the wizard is never moved up, above another
     * program's window either. */
    window[0] = box; window[1] = other; window[2] = wizard; windows = 3;
    run(2);
    CHECK(!moves);
    printf("wizraise: %d checks, %d failed\n", ran, failed);
    return failed != 0;
}
