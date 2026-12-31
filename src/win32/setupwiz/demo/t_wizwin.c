/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Drives the window by its keys on a desktop of its own, which nobody sees, and
 * checks what each call of the engine is told. */
#include <stdio.h>
#include <string.h>
#include "pretend.h"
#include "../../../include/rdchver.h"

static unsigned checks, faults;
static const char *part = "";

#define CHECK(x) (++checks, (x) ? 0 : (++faults, printf("%s, line %d: %s\n", part, __LINE__, #x)))

/* What the hand does, in order: '\n' Enter, '\t' Tab, '^' Esc, ' ' Space, 'U' and
 * 'D' up and down, 'E' End, '&x' Alt+x, '!' the close button, '"text"' typed
 * into the field, '.' a pause. */
static const char *volatile hand;
static HANDLE begin, ended;

static HWND front(void)
{
    HWND box = FindWindowA("RdcSetupBox", NULL);

    return box ? box : wiz_window();
}

/* The next window of a class; Windows NT 3.1 has no FindWindowEx. */
static HWND next_of(HWND parent, HWND after, const char *class_name)
{
    char name[40];
    HWND w = after ? GetWindow(after, GW_HWNDNEXT) : GetWindow(parent ? parent : GetDesktopWindow(), GW_CHILD);

    for (; w; w = GetWindow(w, GW_HWNDNEXT))
        if (GetClassNameA(w, name, sizeof(name)) && !lstrcmpiA(name, class_name)) break;
    return w;
}

/* Which window took each key: W Setup's, B a box, L the open list. Shown when no answer comes. */
static char took[400];

static void key(WPARAM code)
{
    HWND w = front(), list;
    int n;
    DWORD thread = GetWindowThreadProcessId(w, NULL);

    /* An open list has the keyboard then. A closed one is gone. In a session without a screen no window counts as visible. */
    for (list = NULL; (list = next_of(NULL, list, "ListBox")) != NULL; )
        if (GetWindowThreadProcessId(list, NULL) == thread) w = list;
    n = lstrlenA(took);
    if (n < (int)sizeof(took) - 1)
        took[n] = (char)(!w ? '-' : FindWindowA("RdcSetupBox", NULL) == w ? 'B' : w == wiz_window() ? 'W' : 'L');
    SendMessageA(w, WM_KEYDOWN, code, 0);
}

static DWORD WINAPI hands(LPVOID unused)
{
    const char *s;
    char text[200];
    int n;

    (void)unused;
    for (;;) {
        if (WaitForSingleObject(begin, hand ? 30000 : INFINITE) == WAIT_TIMEOUT) {
            printf("%s: no answer to \"%s\"; the keys went to %s\n", part, hand, took);
            ExitProcess(1);
        }
        /* The page has to be there: a slow PC needs its time. */
        Sleep(800);
        SendMessageA(front(), WM_NULL, 0, 0);
        for (s = hand; *s; ++s) {
            switch (*s) {
            case '\n': key(VK_RETURN); break;
            case '\t': key(VK_TAB); break;
            case '^': key(VK_ESCAPE); break;
            case ' ': key(VK_SPACE); break;
            case 'U': key(VK_UP); break;
            case 'D': key(VK_DOWN); break;
            case 'E': key(VK_END); break;
            case '&': SendMessageA(front(), WM_SYSCHAR, (WPARAM)*++s, 0); break;
            case '!': SendMessageA(front(), WM_CLOSE, 0, 0); break;
            case '.': Sleep(400); break;
            case '"':
                for (n = 0, ++s; *s && *s != '"'; ++s) text[n++] = *s;
                text[n] = 0;
                SendMessageA(next_of(front(), NULL, "Edit"), WM_SETTEXT, 0, (LPARAM)text);
                break;
            }
            Sleep(40);
        }
        SetEvent(ended);
    }
}

/* The keys for the next call; those of the last one are all pressed. */
static void with(const char *keys)
{
    WaitForSingleObject(ended, 30000);
    hand = keys;
    memset(took, 0, sizeof(took));
    ResetEvent(ended);
    SetEvent(begin);
}

static struct wiz_devices d;
static struct wiz_state s;
static struct wiz_folder f;
static struct wiz_plan p;
static struct wiz_result r;
static struct wiz_stop x;
static int judged, verdict, ticks;

static int judge(struct wiz_folder *folder, const char *path)
{
    (void)folder;
    ++judged;
    if (!strcmp(path, "D:\\GOOD") || !strcmp(path, "C:\\RDCHID")) return WD_GOOD;
    return verdict;
}

static void ticked(struct wiz_devices *all, unsigned n)
{
    ++ticks;
    /* The second row goes with the first. */
    if (n == 0) all->row[1].on = all->row[0].on;
}

static void port(struct wiz_devices *all)
{
    all->port_state = (BYTE)(all->port == 0 ? WQ_CLOSED : WQ_GOOD);
}

static void first(void)
{
    memset(&s, 0, sizeof(s));
    s.was = WW_NOTHING;
    with("\n");
    CHECK(wiz_start(&s) == WA_NEXT && s.task == WT_INSTALL);
}

static void fresh(void)
{
    static const BYTE kind[] = { WK_PS2, WK_SCREEN, WK_GAMEPAD, WK_SERIAL, WK_TOUCHPAD };
    int i;

    first();
    memset(&d, 0, sizeof(d));
    d.rows = 5;
    for (i = 0; i < 5; ++i) {
        d.row[i].kind = kind[i];
        d.row[i].found = (BYTE)(i < 3 ? WF_FOUND : i == 3 ? WF_BLIND : WF_MISSING);
    }
    d.ports = 3;
    strcpy(d.port_name[0], "COM1");
    strcpy(d.port_name[1], "COM2");
    strcpy(d.port_name[2], "COM3");
    d.port_chosen = port;
}

static void starts(void)
{
    part = "start";
    first();
    with("^");
    CHECK(wiz_start(&s) == WA_CANCEL);
    s.was = WW_SAME;
    s.task = WT_UPDATE;                 /* not offered: the first choice counts */
    with("\n");
    CHECK(wiz_start(&s) == WA_NEXT && s.task == WT_CHANGE);
    with("DD\n");
    CHECK(wiz_start(&s) == WA_NEXT && s.task == WT_REMOVE);
    s.no_repair = 1;
    s.task = WT_CHANGE;
    with("D\n");
    CHECK(wiz_start(&s) == WA_NEXT && s.task == WT_REMOVE);
    s.no_repair = 0;
    with("&r!.\n.^.&s");                /* the question: Go on, then Stop Setup */
    CHECK(wiz_start(&s) == WA_CANCEL);
}

static void lists(void)
{
    part = "devices";
    fresh();
    with("\n\n.&n. \n");                /* Next is grey until something is ticked */
    CHECK(wiz_choose(&d) == WA_NEXT && d.row[0].on && !d.row[1].on);
    with("&b");
    CHECK(wiz_choose(&d) == WA_BACK && d.row[0].on);
    with("&l");
    CHECK(wiz_choose(&d) == WA_LOOK);
    d.row[2].apart = 1;
    with("&s\n");
    CHECK(wiz_choose(&d) == WA_NEXT && d.row[1].on && !d.row[2].on && !d.row[3].on);
    fresh();
    d.ticked = ticked;
    with(" \n");
    CHECK(wiz_choose(&d) == WA_NEXT && d.row[0].on && d.row[1].on && ticks == 1);
    fresh();
    d.row[0].locked = 1;
    with(" D \n");
    CHECK(wiz_choose(&d) == WA_NEXT && !d.row[0].on && d.row[1].on);
    fresh();
    with("E D \n^.&s");                  /* the closed group opens; what is missing takes no tick */
    CHECK(wiz_choose(&d) == WA_CANCEL && !d.row[4].on);
    fresh();
    with("DDDD \n&pD\n");               /* the port is refused, the next one is not */
    CHECK(wiz_choose(&d) == WA_NEXT && d.row[3].on && d.port == 1);
    with("&c .DD\n.\n");                /* chosen in the open list */
    CHECK(wiz_choose(&d) == WA_NEXT && d.controller == 2);
    with("&c .D^.\n");
    CHECK(wiz_choose(&d) == WA_NEXT && d.controller == 2);
    with("&s!.^!.&g!.&s");
    CHECK(wiz_choose(&d) == WA_CANCEL);
    fresh();
    with("&d.^.&s\n");                   /* Details closes alone */
    CHECK(wiz_choose(&d) == WA_NEXT && d.row[0].on);
}

static void folders(void)
{
    part = "folder";
    memset(&f, 0, sizeof(f));
    strcpy(f.path, "C:\\RDCHID");
    strcpy(f.suggested, "C:\\RDCHID");
    f.judge = judge;
    with("\n");
    CHECK(wiz_folder(&f) == WA_NEXT && judged == 1);
    verdict = WD_HELD;
    with("\"D:\\BAD\"\n.\n\n&n.\"D:\\GOOD\"\n");
    CHECK(wiz_folder(&f) == WA_NEXT && judged == 3 && !strcmp(f.path, "D:\\GOOD"));
    with("\"D:\\BAD\"\n.&u.&n");
    CHECK(wiz_folder(&f) == WA_NEXT && !strcmp(f.path, "C:\\RDCHID"));
    verdict = WD_SHARED;
    with("\"D:\\BAD\"\n.&n.&i&n");
    CHECK(wiz_folder(&f) == WA_NEXT && f.risk && !strcmp(f.path, "D:\\BAD"));
    with("\"D:\\BAD2\"&b");             /* another folder takes the word back */
    CHECK(wiz_folder(&f) == WA_BACK && !f.risk);
    if (GetDriveTypeA("C:\\") != DRIVE_FIXED || GetFileAttributesA("C:\\RDCNONE") != (DWORD)-1) {
        printf("SKIP the folder list: it needs a fixed disk C without a folder RDCNONE\n");
        return;
    }
    strcpy(f.path, "C:\\RDCNONE");
    with("&r.\"NEWONE\".^.&b");         /* Browse left again changes nothing */
    CHECK(wiz_folder(&f) == WA_BACK && !strcmp(f.path, "C:\\RDCNONE"));
    with("&r.\"NEWONE\".\t\n.&b");
    CHECK(wiz_folder(&f) == WA_BACK && !strcmp(f.path, "C:\\NEWONE"));
    strcpy(f.path, "C:\\RDCNONE\\TWO\\THREE");
    with("&r.\t\n.&b");                /* several new folders stay */
    CHECK(wiz_folder(&f) == WA_BACK && !strcmp(f.path, "C:\\RDCNONE\\TWO\\THREE"));
}

static void plans(void)
{
    part = "check";
    memset(&p, 0, sizeof(p));
    p.can_back = 1;
    p.items = 1;
    p.details = "one\r\ntwo\r\n";
    with("&d.^.&i");
    CHECK(wiz_check(&p) == WA_NEXT);
    p.notes = WN_ASK_MAKER | WN_ASK_SPARE;
    with("&i\n.&k\n.&i.&r&i");
    CHECK(wiz_check(&p) == WA_NEXT);
    with("&i.&b");                      /* agreed to once is not agreed to twice */
    CHECK(wiz_check(&p) == WA_BACK);
    p.notes = 0;
    p.task = WT_REMOVE;
    with("&s.\n.&s");                   /* Enter is Cancel; it asks, as the box was ticked */
    CHECK(wiz_check(&p) == WA_CANCEL && p.purge);
    with("&m");
    CHECK(wiz_check(&p) == WA_NEXT);
    p.notes = WN_ASK_SPARE;             /* a removal asks for the word as well */
    with("&m.&k.&m");
    CHECK(wiz_check(&p) == WA_NEXT);
    p.nothing = 1;
    with("\n");
    CHECK(wiz_check(&p) == WA_CANCEL);
}

static void ends(void)
{
    part = "progress";
    with("");
    wiz_work(WT_INSTALL, 63);
    wiz_step(WZ_DRIVERS, WK_SCREEN, 0);
    wiz_windows_asks(1);
    with("^!\n&c.");
    WaitForSingleObject(ended, 5000);
    CHECK(IsWindow(wiz_window()) && !FindWindowA("RdcSetupBox", NULL));

    part = "changed";
    with(".\n");
    wiz_changed();
    CHECK(!FindWindowA("RdcSetupBox", NULL) && IsWindowEnabled(wiz_window()));

    part = "finish";
    memset(&r, 0, sizeof(r));
    r.restart = 1;
    with("\n");
    CHECK(wiz_finish(&r) == WA_RESTART);
    with("^");
    CHECK(wiz_finish(&r) == WA_CANCEL);
    with("D\n");
    CHECK(wiz_finish(&r) == WA_CANCEL);
    r.restart_later = 1;
    with("\n");
    CHECK(wiz_finish(&r) == WA_CANCEL);
    with("&n\n");
    CHECK(wiz_finish(&r) == WA_RESTART);
    r.can_open = 1;
    with("&o&c");
    CHECK(wiz_finish(&r) == WA_CANCEL && r.open);

    part = "stop";
    memset(&x, 0, sizeof(x));
    with("\n");
    CHECK(wiz_stop(&x) == WA_CANCEL);
    x.again = 1;
    with("\n");
    CHECK(wiz_stop(&x) == WA_RETRY);
    x.restart = 1;
    with("&r");
    CHECK(wiz_stop(&x) == WA_RESTART);

    part = "pointer";
    with("\n");
    CHECK(wiz_pointer(WY_AGAIN) == WA_RESTART);
    with("&m");
    CHECK(wiz_pointer(WY_AGAIN) == WA_REMOVE);
    with("\n");
    CHECK(wiz_pointer(WY_NOT_BACK) == WA_REMOVE);
    with("^");
    CHECK(wiz_pointer(WY_GIVEN_BACK) == WA_CANCEL);
}

int main(int count, char **argument)
{
    STARTUPINFOA start;
    PROCESS_INFORMATION process;
    char command[400];
    HDESK desk;
    HDESK (WINAPI *create)(LPCSTR, LPCSTR, DEVMODEA *, DWORD, ACCESS_MASK, SECURITY_ATTRIBUTES *);
    BOOL (WINAPI *leave)(HDESK);
    DWORD id, code = 1;

    if (count < 2) {
        /* Windows NT 3.1 and 95 have no such calls; there the test is started with "run". */
        *(FARPROC *)&create = GetProcAddress(GetModuleHandleA("USER32.DLL"), "CreateDesktopA");
        *(FARPROC *)&leave = GetProcAddress(GetModuleHandleA("USER32.DLL"), "CloseDesktop");
        if (!create || !leave) return 1;
        desk = create("RdcSetupTest", NULL, NULL, 0, GENERIC_ALL, NULL);
        if (!desk) return 1;
        memset(&start, 0, sizeof(start));
        start.cb = sizeof(start);
        start.lpDesktop = "RdcSetupTest";
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        sprintf(command, "\"%s\" run", argument[0]);
        if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &start, &process)) return 1;
        if (WaitForSingleObject(process.hProcess, 400000) != WAIT_OBJECT_0) {
            printf("the window did not answer\n");
            TerminateProcess(process.hProcess, 1);
        }
        GetExitCodeProcess(process.hProcess, &code);
        leave(desk);
        return (int)code;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    begin = CreateEventA(NULL, FALSE, FALSE, NULL);
    ended = CreateEventA(NULL, TRUE, TRUE, NULL);
    CreateThread(NULL, 0, hands, NULL, 0, &id);
    if (!wiz_open("RDC WinHID Setup " RDCH_PRODUCT_VERSION)) return 1;
    starts();
    lists();
    folders();
    plans();
    ends();
    wiz_close();
    part = "opened again";
    CHECK(wiz_open("RDC WinHID Setup " RDCH_PRODUCT_VERSION));
    memset(&s, 0, sizeof(s));
    with("\n");
    CHECK(wiz_start(&s) == WA_NEXT);
    wiz_close();
    printf("%u checks, %u faults\n", checks, faults);
    return faults != 0;
}
