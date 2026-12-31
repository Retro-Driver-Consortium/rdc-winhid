/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The conversation with Program Manager's window, against a window of this
 * test's own on a thread of its own. */
#include <stdio.h>
#include <string.h>
#define PROGMAN_CLASS "RdcFakeProgman"
#define CONNECT_WAIT 1500
#include "../progdde.c"

static HWND server;
static HANDLE ready;
static int silent, refuse, skip, busy, never_connects, ack_data, quits;
static unsigned executes, terminates, broadcasts;
static char ran[512];

static void reply_data(HWND to, ATOM item, const char *text)
{
    HANDLE memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, sizeof(DDEDATA) + strlen(text) + 1);
    DDEDATA *d = GlobalLock(memory);
    memset(d, 0, sizeof(*d));
    d->fRelease = !ack_data;
    d->fAckReq = ack_data != 0;
    d->cfFormat = CF_TEXT;
    strcpy((char *)d->Value, text);
    GlobalUnlock(memory);
    PostMessageA(to, WM_DDE_DATA, (WPARAM)server, PackDDElParam(WM_DDE_DATA, (UINT_PTR)memory, item));
}

static LRESULT CALLBACK server_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    char name[64];
    const char *text;
    switch (m) {
    case WM_DDE_INITIATE:
        if (never_connects)
            Sleep(CONNECT_WAIT + 500);
        else
            SendMessageA((HWND)wp, WM_DDE_ACK, (WPARAM)w, MAKELPARAM(GlobalAddAtomA("PROGMAN"), GlobalAddAtomA("PROGMAN")));
        return 0;
    case WM_DDE_EXECUTE:
        ++executes;
        text = GlobalLock((HANDLE)lp);
        strcat(ran, text);
        GlobalUnlock((HANDLE)lp);
        if (busy)
            Sleep(400);
        if (quits) {
            PostMessageA((HWND)wp, WM_DDE_TERMINATE, (WPARAM)w, 0);
            return 0;
        }
        if (!silent)
            PostMessageA((HWND)wp, WM_DDE_ACK, (WPARAM)w, PackDDElParam(WM_DDE_ACK, refuse ? 0 : 0x8000, (UINT_PTR)lp));
        return 0;
    case WM_DDE_REQUEST:
        GlobalGetAtomNameA(HIWORD(lp), name, sizeof(name));
        if (busy)
            Sleep(400);
        if (skip)
            PostMessageA((HWND)wp, WM_DDE_ACK, (WPARAM)w, PackDDElParam(WM_DDE_ACK, 0, HIWORD(lp)));
        else {
            strcat(name, " row\r\n");
            reply_data((HWND)wp, HIWORD(lp), name);
        }
        return 0;
    case WM_DDE_TERMINATE:
        ++terminates;
        PostMessageA((HWND)wp, WM_DDE_TERMINATE, (WPARAM)w, 0);
        return 0;
    case WM_DDE_ACK:
        if (!InSendMessage())
            FreeDDElParam(m, lp);
        return 0;
    }
    return DefWindowProcA(w, m, wp, lp);
}

/* Another program's window, which no question of ours may reach. */
static LRESULT CALLBACK other_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    broadcasts += m == WM_DDE_INITIATE;
    return DefWindowProcA(w, m, wp, lp);
}

static DWORD WINAPI serve(LPVOID unused)
{
    WNDCLASSA c;
    MSG m;
    (void)unused;
    memset(&c, 0, sizeof(c));
    c.lpfnWndProc = server_proc;
    c.hInstance = GetModuleHandleA(NULL);
    c.lpszClassName = PROGMAN_CLASS;
    RegisterClassA(&c);
    c.lpfnWndProc = other_proc;
    c.lpszClassName = "RdcOtherProgram";
    RegisterClassA(&c);
    CreateWindowExA(0, "RdcOtherProgram", "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
    server = CreateWindowExA(0, PROGMAN_CLASS, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
    SetEvent(ready);
    while (GetMessageA(&m, NULL, 0, 0) > 0)
        DispatchMessageA(&m);
    return 0;
}

static unsigned failures;
#define CHECK(x) do { if (!(x)) { ++failures; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static HDDEDATA run(HCONV c, const char *macro, DWORD limit)
{
    return transact_window((BYTE *)macro, (DWORD)strlen(macro) + 1, c, 0, 0, XTYP_EXECUTE, limit, NULL);
}

static int asks(HCONV c, const char *item, char *out, DWORD limit)
{
    HSZ name = string(1, item, CP_WINANSI);
    HDDEDATA d = transact_window(NULL, 0, c, name, CF_TEXT, XTYP_REQUEST, limit, NULL);
    free_string(1, name);
    out[0] = 0;
    if (!d)
        return 0;
    CHECK(get_data(d, NULL, 0, 0) == strlen((char *)d) + 1);
    get_data(d, (BYTE *)out, 64, 0);
    free_data(d);
    return 1;
}

static HCONV open_it(DWORD *instance)
{
    HSZ name;
    HCONV c;
    CHECK(start(instance, NULL, 0, 0) == DMLERR_NO_ERROR);
    name = string(*instance, "PROGMAN", CP_WINANSI);
    c = connect_window(*instance, name, name, NULL);
    free_string(*instance, name);
    return c;
}

int main(void)
{
    static const char macro[] = "[CreateGroup(\"A\")]";
    DWORD instance = 0, id, began;
    CONVINFO info;
    char text[64];
    HCONV c;

    CHECK(!progdde_resolve("DdeNameService") && progdde_resolve("DdeConnect") == (void *)connect_window);
    c = open_it(&instance);
    CHECK(!c && !timed_out);            /* no Program Manager */
    finish(instance);

    ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, serve, NULL, 0, &id));
    WaitForSingleObject(ready, 5000);
    c = open_it(&instance);
    CHECK(c && query(c, 0, &info) && info.hwndPartner == server && !broadcasts);

    CHECK(run(c, macro, 2000) && !strcmp(ran, macro));
    refuse = 1;
    CHECK(!run(c, "[X]", 2000) && get_error(1) == DMLERR_NOTPROCESSED);
    refuse = 0;
    CHECK(asks(c, "Groups", text, 2000) && !strcmp(text, "Groups row\r\n"));
    ack_data = 1;
    CHECK(asks(c, "Main", text, 2000) && !strcmp(text, "Main row\r\n"));
    ack_data = 0;
    skip = 1;
    CHECK(!asks(c, "None", text, 2000) && get_error(1) == DMLERR_NOTPROCESSED);
    skip = 0;

    /* A late answer is not taken for that of the next question. */
    busy = refuse = 1;
    CHECK(!run(c, "[Late]", 100) && get_error(1) == DMLERR_EXECACKTIMEOUT);
    refuse = busy = 0;
    Sleep(600);
    CHECK(run(c, "[Next]", 2000));
    busy = 1;
    CHECK(!asks(c, "LateRow", text, 100) && get_error(1) == DMLERR_DATAACKTIMEOUT);
    busy = 0;
    CHECK(asks(c, "Fresh", text, 2000) && !strcmp(text, "Fresh row\r\n"));

    silent = 1;
    began = GetTickCount();
    CHECK(!run(c, "[Silent]", 300) && get_error(1) == DMLERR_EXECACKTIMEOUT && GetTickCount() - began < 1500);
    silent = 0;
    /* A question it never answers does not spoil the next ones. */
    CHECK(run(c, "[Again]", 1000));
    silent = 1;
    CHECK(!run(c, "[Silent]", 100));
    silent = 0;
    CHECK(asks(c, "Still", text, 1000) && !strcmp(text, "Still row\r\n"));
    disconnect(c);
    finish(instance);
    CHECK(terminates == 1);

    /* Program Manager ends the conversation in the middle. */
    c = open_it(&instance);
    quits = 1;
    began = GetTickCount();
    CHECK(c && !run(c, "[Bye]", 5000) && GetTickCount() - began < 2000);
    quits = 0;
    CHECK(!run(c, "[After]", 5000) && !strstr(ran, "[After]"));
    disconnect(c);
    finish(instance);

    /* One that does not answer at all is given up in time. */
    never_connects = 1;
    began = GetTickCount();
    c = open_it(&instance);
    CHECK(!c && progdde_timed_out() && GetTickCount() - began < 4000);
    finish(instance);
    never_connects = 0;
    Sleep(CONNECT_WAIT + 1000);
    c = open_it(&instance);
    CHECK(c && !progdde_timed_out());
    disconnect(c);
    finish(instance);
    CHECK(!broadcasts);
    printf("Program Manager conversation: %u failures\n", failures);
    return failures != 0;
}
