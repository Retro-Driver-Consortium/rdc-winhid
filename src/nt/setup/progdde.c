/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "progdde.h"
#include <dde.h>

#ifndef PROGMAN_CLASS
#define PROGMAN_CLASS "Progman"
#endif
#ifndef CONNECT_WAIT
#define CONNECT_WAIT PROGDDE_CONNECT_WAIT
#endif
/* One question to a busy Program Manager; it is asked again until
 * CONNECT_WAIT is over. */
#define CONNECT_STEP 10000
#define END_WAIT 1000
#define ANSWER_TEXT 65536UL

static const char class_name[] = "RdcHidSetupDde";
static HWND client;
/* The other end; NULL before it answered and after it ended. */
static HWND partner;
static int connecting, ended, timed_out;
static UINT last_error;
/* Answers to questions that were given up: they come first, in their order. */
static unsigned owed;
/* The macros among them, and that of the question now. */
static HGLOBAL late[8], macro;
/* The item asked for now: its answer names it. */
static ATOM asked;
/* What wait_answer looks for, and what came. */
static struct {
    int wanted;                 /* 0, WM_DDE_ACK of an execute, or WM_DDE_DATA */
    int came;                   /* 1 yes, -1 refused */
    HANDLE data;                /* the reply's text, ours */
} answer;

int progdde_timed_out(void)
{
    return timed_out;
}

static HANDLE keep_data(HANDLE memory, int *acknowledge)
{
    DDEDATA *d = GlobalLock(memory);
    DWORD size = (DWORD)GlobalSize(memory), head = (DWORD)((BYTE *)d->Value - (BYTE *)d), i;
    HANDLE copy = NULL;
    int release = 0;
    *acknowledge = 0;
    if (!d)
        return NULL;
    if (size > head && size - head <= ANSWER_TEXT) {
        *acknowledge = d->fAckReq != 0;
        release = d->fRelease != 0;
        if (d->cfFormat == CF_TEXT) {
            copy = GlobalAlloc(GPTR, size - head + 1);
            for (i = 0; copy && i < size - head; ++i)
                ((BYTE *)copy)[i] = d->Value[i];
        }
    }
    GlobalUnlock(memory);
    if (release)
        GlobalFree(memory);
    return copy;
}

static LRESULT CALLBACK client_proc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    HWND from = (HWND)w;
#ifdef _WIN64
    UINT_PTR low = 0, high = 0;
#else
    UINT low = 0, high = 0;
#endif
    int good, asks;
    switch (message) {
    case WM_DDE_ACK:
        if (InSendMessage()) {
            /* The answer to WM_DDE_INITIATE; its atoms are ours to drop. */
            if (LOWORD(l))
                GlobalDeleteAtom(LOWORD(l));
            if (HIWORD(l))
                GlobalDeleteAtom(HIWORD(l));
            if (connecting && !partner)
                partner = from;
            else
                PostMessageA(from, WM_DDE_TERMINATE, (WPARAM)window, 0);
            return 0;
        }
        if (!UnpackDDElParam(message, l, &low, &high))
            return 0;
        FreeDDElParam(message, l);
        good = (low & 0x8000) != 0;
        if (from != partner)
            return 0;
        if (owed && !(answer.wanted == WM_DDE_ACK && high && (HGLOBAL)high == macro) &&
            !(answer.wanted == WM_DDE_DATA && high && (ATOM)high == asked)) {
            /* What came with it is left, unless it is known: a text or an
             * atom. */
            unsigned i;
            for (i = 0; i < sizeof(late) / sizeof(late[0]); ++i)
                if (high && late[i] == (HGLOBAL)high) {
                    GlobalFree(late[i]);
                    late[i] = NULL;
                    break;
                }
            --owed;
            return 0;
        }
        /* This one names its question: what was owed before it does not come. */
        owed = 0;
        if (answer.wanted == WM_DDE_ACK) {
            if (high)
                GlobalFree((HANDLE)high);
            answer.came = good ? 1 : -1;
        } else if (answer.wanted == WM_DDE_DATA) {
            /* No to a request; its item's atom comes back. */
            if (high)
                GlobalDeleteAtom((ATOM)high);
            answer.came = -1;
        }
        return 0;
    case WM_DDE_DATA:
        if (!UnpackDDElParam(message, l, &low, &high))
            return 0;
        FreeDDElParam(message, l);
        asks = 0;
        if (from == partner && owed && (ATOM)high != asked) {
            --owed;
            if (low)
                GlobalFree((HANDLE)low);
        } else if (from == partner && answer.wanted == WM_DDE_DATA && !answer.came && low) {
            owed = 0;
            answer.data = keep_data((HANDLE)low, &asks);
            answer.came = answer.data ? 1 : -1;
        } else if (low)
            GlobalFree((HANDLE)low);
        if (asks)
            /* The atom goes back with it. */
            PostMessageA(from, WM_DDE_ACK, (WPARAM)window, PackDDElParam(WM_DDE_ACK, 0x8000, high));
        else if (high)
            GlobalDeleteAtom((ATOM)high);
        return 0;
    case WM_DDE_TERMINATE:
        if (from == partner) {
            ended = 1;
            if (answer.wanted && !answer.came)
                answer.came = -1;
        }
        return 0;
    }
    return DefWindowProcA(window, message, w, l);
}

/* Lets the window work until *done is set or the time is over. */
static int wait_for(const volatile int *done, DWORD limit)
{
    DWORD began = GetTickCount(), gone;
    MSG message;
    while (!*done) {
        while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
            /* The quit is for the program's own loop. */
            if (message.message == WM_QUIT) {
                PostQuitMessage((int)message.wParam);
                return *done != 0;
            }
            TranslateMessage(&message);
            DispatchMessageA(&message);
        }
        gone = GetTickCount() - began;
        if (*done || gone >= limit)
            break;
        (void)MsgWaitForMultipleObjects(0, NULL, FALSE, limit - gone, QS_ALLINPUT);
    }
    return *done != 0;
}

static UINT WINAPI start(LPDWORD instance, PFNCALLBACK callback, DWORD flags, DWORD unused)
{
    WNDCLASSA c;
    BYTE *b = (BYTE *)&c;
    unsigned i;
    (void)callback; (void)flags; (void)unused;
    for (i = 0; i < sizeof(c); ++i)
        b[i] = 0;
    c.lpfnWndProc = client_proc;
    c.hInstance = GetModuleHandleA(NULL);
    c.lpszClassName = class_name;
    (void)RegisterClassA(&c);           /* it stays for the next one */
    client = CreateWindowExA(0, class_name, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
    partner = NULL;
    *instance = 1;
    return client ? DMLERR_NO_ERROR : DMLERR_SYS_ERROR;
}

static BOOL WINAPI finish(DWORD instance)
{
    (void)instance;
    if (client)
        DestroyWindow(client);
    client = NULL;
    return TRUE;
}

static HSZ WINAPI string(DWORD instance, LPCSTR text, int page)
{
    (void)instance; (void)page;
    return (HSZ)(UINT_PTR)GlobalAddAtomA(text);
}

static BOOL WINAPI free_string(DWORD instance, HSZ name)
{
    (void)instance;
    GlobalDeleteAtom((ATOM)(UINT_PTR)name);
    return TRUE;
}

static HCONV WINAPI connect_window(DWORD instance, HSZ service, HSZ topic, PCONVCONTEXT context)
{
#ifdef _WIN64
    DWORD_PTR answered;
#else
    DWORD answered;
#endif
    DWORD began = GetTickCount(), gone;
    HWND window = FindWindowA(PROGMAN_CLASS, NULL);
    (void)instance; (void)context;
    timed_out = 0;
    if (!window || !client)
        return 0;
    connecting = 1;
    partner = NULL;
    ended = 0;
    owed = 0;
    for (gone = 0; gone < sizeof(late) / sizeof(late[0]); ++gone)
        late[gone] = NULL;
    /* It answers inside this message. One that came too late for one question
     * can still answer it during the next. */
    while (!partner && (gone = GetTickCount() - began) < CONNECT_WAIT && IsWindow(window)) {
        DWORD step = CONNECT_WAIT - gone < CONNECT_STEP ? CONNECT_WAIT - gone : CONNECT_STEP;
        if (SendMessageTimeoutA(window, WM_DDE_INITIATE, (WPARAM)client,
                                MAKELPARAM((ATOM)(UINT_PTR)service, (ATOM)(UINT_PTR)topic),
                                SMTO_NORMAL, step, &answered))
            break;
    }
    connecting = 0;
    if (!partner) {
        timed_out = GetTickCount() - began >= CONNECT_WAIT;
        return 0;
    }
    return (HCONV)partner;
}

static BOOL WINAPI disconnect(HCONV conversation)
{
    (void)conversation;
    if (partner && IsWindow(partner)) {
        if (ended)
            PostMessageA(partner, WM_DDE_TERMINATE, (WPARAM)client, 0);
        else if (PostMessageA(partner, WM_DDE_TERMINATE, (WPARAM)client, 0))
            (void)wait_for(&ended, END_WAIT);
    }
    partner = NULL;
    return TRUE;
}

static UINT WINAPI query(HCONV conversation, DWORD id, PCONVINFO info)
{
    (void)conversation; (void)id;
    info->hwndPartner = partner;
    return partner != NULL;
}

static HDDEDATA WINAPI transact_window(LPBYTE data, DWORD size, HCONV conversation, HSZ item,
                                       UINT format, UINT type, DWORD limit, LPDWORD result)
{
    HGLOBAL memory = NULL;
    ATOM atom = 0;
    char name[256];
    BYTE *to;
    DWORD i;
    BOOL sent;
    (void)conversation; (void)result;
    last_error = DMLERR_NO_CONV_ESTABLISHED;
    if (!partner || ended || !IsWindow(partner))
        return NULL;
    answer.came = 0;
    answer.data = NULL;
    if (type == XTYP_EXECUTE) {
        memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, size);
        to = memory ? GlobalLock(memory) : NULL;
        if (!to) {
            if (memory)
                GlobalFree(memory);
            last_error = DMLERR_MEMORY_ERROR;
            return NULL;
        }
        for (i = 0; i < size; ++i)
            to[i] = data[i];
        GlobalUnlock(memory);
        answer.wanted = WM_DDE_ACK;
        macro = memory;
        sent = PostMessageA(partner, WM_DDE_EXECUTE, (WPARAM)client, (LPARAM)memory);
        if (!sent)
            GlobalFree(memory);
    } else {
        /* The other end drops the atom that goes with the question. */
        if (GlobalGetAtomNameA((ATOM)(UINT_PTR)item, name, sizeof(name)))
            atom = GlobalAddAtomA(name);
        answer.wanted = WM_DDE_DATA;
        asked = atom;
        sent = atom && PostMessageA(partner, WM_DDE_REQUEST, (WPARAM)client, MAKELPARAM(format, atom));
        if (!sent && atom)
            GlobalDeleteAtom(atom);
    }
    if (!sent) {
        answer.wanted = 0;
        last_error = DMLERR_POSTMSG_FAILED;
        return NULL;
    }
    if (!wait_for(&answer.came, limit)) {
        ++owed;
        for (i = 0; memory && i < sizeof(late) / sizeof(late[0]); ++i)
            if (!late[i]) {
                late[i] = memory;
                break;
            }
    }
    macro = NULL;
    asked = 0;
    answer.wanted = 0;
    if (answer.came == 1) {
        last_error = DMLERR_NO_ERROR;
        return type == XTYP_EXECUTE ? (HDDEDATA)TRUE : (HDDEDATA)answer.data;
    }
    last_error = answer.came && !ended ? DMLERR_NOTPROCESSED :
                 type == XTYP_EXECUTE ? DMLERR_EXECACKTIMEOUT : DMLERR_DATAACKTIMEOUT;
    return NULL;
}

static DWORD WINAPI get_data(HDDEDATA from, LPBYTE to, DWORD size, DWORD offset)
{
    const char *text = (const char *)from;
    DWORD length = (DWORD)lstrlenA(text) + 1, i;
    if (!to)
        return length;
    for (i = 0; i < size && offset + i < length; ++i)
        to[i] = (BYTE)text[offset + i];
    return i;
}

static BOOL WINAPI free_data(HDDEDATA data)
{
    return !GlobalFree((HGLOBAL)data);
}

static UINT WINAPI get_error(DWORD instance)
{
    (void)instance;
    return last_error;
}

void *progdde_resolve(const char *name)
{
    static const struct { const char *name; void *function; } table[] = {
        { "DdeInitializeA", (void *)start }, { "DdeUninitialize", (void *)finish },
        { "DdeCreateStringHandleA", (void *)string }, { "DdeFreeStringHandle", (void *)free_string },
        { "DdeConnect", (void *)connect_window }, { "DdeDisconnect", (void *)disconnect },
        { "DdeClientTransaction", (void *)transact_window }, { "DdeGetData", (void *)get_data },
        { "DdeFreeDataHandle", (void *)free_data }, { "DdeQueryConvInfo", (void *)query },
        { "DdeGetLastError", (void *)get_error }
    };
    unsigned i;
    for (i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
        if (!lstrcmpA(table[i].name, name))
            return table[i].function;
    return NULL;
}
