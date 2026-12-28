/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Guest probe of the hosted NT touch reading (README.md). A Win32 GUI image
 * for subsystem 3.10 with no C runtime and only NT 3.1 imports. It runs one
 * phase script from the medium and writes every reading to COM1 as
 * "HNT <verb> ...". The host answers the touch-wait and plug-wait lines by
 * QMP; the probe never waits on the host for more than the script says. */
#include <windows.h>

#define OUTMAX 1024
#define CTL_NAME "\\\\.\\RdcTouch"
/* src/include/rdchctl.h; test_judge.py checks these against the header. */
#define HNT_GET_VERSION 0x8d422000UL
#define HNT_STATUS      0x8d422050UL
#define HNT_STATUS_MAX  784
#define HNT_EVENTS      96

static HANDLE com = INVALID_HANDLE_VALUE;
static char line[OUTMAX + 8];
static char text[OUTMAX];
static char windir[MAX_PATH], sysdir[MAX_PATH];
static char drive[4] = "D:";
static char path1[MAX_PATH * 2], path2[MAX_PATH * 2];
static BYTE buf[65536];
static char script_text[32768];
static int failures;
static HWND win;

/* ---------- output ---------- */
static void emit(const char *s)
{
    DWORD n;
    if (com == INVALID_HANDLE_VALUE) return;
    WriteFile(com, "HNT ", 4, &n, NULL);
    WriteFile(com, s, (DWORD)lstrlenA(s), &n, NULL);
    WriteFile(com, "\r\n", 2, &n, NULL);
}

static void put(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    wvsprintfA(line, fmt, ap);
    va_end(ap);
    emit(line);
}

/* Printable text with a cap; other bytes become \xNN. */
static void safe_copy(char *out, int cap, const BYTE *in, int len)
{
    static const char hex[] = "0123456789ABCDEF";
    int o = 0, i;
    for (i = 0; i < len && o < cap - 5; ++i) {
        BYTE c = in[i];
        if (c >= 32 && c < 127 && c != '\\') out[o++] = (char)c;
        else { out[o++] = '\\'; out[o++] = 'x'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
    }
    out[o] = 0;
}

static void zero(void *p, DWORD n)
{
    BYTE *b = (BYTE *)p;
    while (n--) *b++ = 0;
}

static DWORD get16(const BYTE *p) { return p[0] | ((DWORD)p[1] << 8); }
static DWORD get32(const BYTE *p) { return get16(p) | (get16(p + 2) << 16); }

/* ---------- SHA-256 ---------- */
static const DWORD K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
struct sha { DWORD h[8]; BYTE b[64]; DWORD n, lo, hi; };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(struct sha *s, const BYTE *p)
{
    DWORD w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; ++i)
        w[i] = ((DWORD)p[i*4] << 24) | ((DWORD)p[i*4+1] << 16) | ((DWORD)p[i*4+2] << 8) | p[i*4+3];
    for (; i < 64; ++i)
        w[i] = (ROR(w[i-2],17) ^ ROR(w[i-2],19) ^ (w[i-2] >> 10)) + w[i-7] +
               (ROR(w[i-15],7) ^ ROR(w[i-15],18) ^ (w[i-15] >> 3)) + w[i-16];
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; ++i) {
        t1 = h + (ROR(e,6) ^ ROR(e,11) ^ ROR(e,25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a,2) ^ ROR(a,13) ^ ROR(a,22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
    s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
static void sha_init(struct sha *s)
{
    static const DWORD iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    int i;
    for (i = 0; i < 8; ++i) s->h[i] = iv[i];
    s->n = s->lo = s->hi = 0;
}
static void sha_add(struct sha *s, const BYTE *p, DWORD len)
{
    while (len--) {
        s->b[s->n++] = *p++;
        if (++s->lo == 0) ++s->hi;
        if (s->n == 64) { sha_block(s, s->b); s->n = 0; }
    }
}
static void sha_hex(struct sha *s, char *out)
{
    static const char hex[] = "0123456789abcdef";
    DWORD hi = (s->hi << 3) | (s->lo >> 29), lo = s->lo << 3;
    BYTE pad = 0x80, nil = 0, len[8];
    int i;
    sha_add(s, &pad, 1);
    while (s->n != 56) sha_add(s, &nil, 1);
    for (i = 0; i < 4; ++i) { len[i] = (BYTE)(hi >> (24 - i*8)); len[4+i] = (BYTE)(lo >> (24 - i*8)); }
    for (i = 0; i < 8; ++i) s->b[s->n++] = len[i];
    sha_block(s, s->b);
    for (i = 0; i < 32; ++i) {
        BYTE v = (BYTE)(s->h[i/4] >> (24 - (i%4)*8));
        out[i*2] = hex[v >> 4]; out[i*2+1] = hex[v & 15];
    }
    out[64] = 0;
}

/* ---------- helpers ---------- */
static const char *next_arg(const char *p, char *out, int cap)
{
    int n = 0, q = 0;
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p) { out[0] = 0; return NULL; }
    while (*p && (q || (*p != ' ' && *p != '\t'))) {
        if (*p == '"') { q = !q; ++p; continue; }
        if (n < cap - 1) out[n++] = *p;
        ++p;
    }
    out[n] = 0;
    return p;
}

static const char *rest_of(const char *p)
{
    if (!p) return "";
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

static int to_int(const char *p)
{
    int v = 0, neg = 0;
    if (*p == '-') { neg = 1; ++p; }
    while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    return neg ? -v : v;
}

/* %M% is the medium drive, %W% the Windows directory, %S% System32. */
static void expand(const char *in, char *out)
{
    char *o = out;
    while (*in && o - out < MAX_PATH * 2 - MAX_PATH - 4) {
        if (in[0] == '%' && in[2] == '%' && (in[1] == 'M' || in[1] == 'W' || in[1] == 'S')) {
            lstrcpyA(o, in[1] == 'M' ? drive : in[1] == 'W' ? windir : sysdir);
            o += lstrlenA(o);
            in += 3;
        } else {
            *o++ = *in++;
        }
    }
    *o = 0;
}

/* Keeps the probe's window answering while it waits. */
static void pump(DWORD ms)
{
    DWORD start = GetTickCount();
    MSG msg;
    do {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (GetTickCount() - start >= ms) break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
    } while (GetTickCount() - start < ms);
}

/* ---------- touch window ---------- */
static struct { int kind, x, y, held; DWORD at; } events[HNT_EVENTS];
static int event_count, moves, held_moves, downs, ups;
static DWORD last_at;
static int recording;

static void record(int kind, LPARAM l, WPARAM w)
{
    int x = (short)LOWORD(l), y = (short)HIWORD(l);
    if (!recording) return;
    if (kind == 'M') {
        ++moves;
        if (w & MK_LBUTTON) ++held_moves;
    }
    last_at = GetTickCount();
    if (kind == 'D') ++downs;
    if (kind == 'U') ++ups;
    /* Moves leave room for the button messages that follow them. */
    if (event_count < (kind == 'M' ? HNT_EVENTS - 16 : HNT_EVENTS)) {
        events[event_count].kind = kind;
        events[event_count].x = x;
        events[event_count].y = y;
        events[event_count].held = (w & MK_LBUTTON) != 0;
        events[event_count].at = GetTickCount();
        ++event_count;
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_LBUTTONDOWN: record('D', l, w | MK_LBUTTON); return 0;
    case WM_LBUTTONUP: record('U', l, w); return 0;
    case WM_RBUTTONDOWN: record('R', l, w); return 0;
    case WM_MOUSEMOVE: record('M', l, w); return 0;
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, (HBRUSH)GetStockObject(WHITE_BRUSH));
        return 1;
    }
    }
    return DefWindowProcA(h, m, w, l);
}

static void make_window(HINSTANCE inst)
{
    WNDCLASSA wc;
    zero(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.lpszClassName = "HntProbe";
    RegisterClassA(&wc);
    win = CreateWindowExA(WS_EX_TOPMOST, "HntProbe", "HNT probe", WS_POPUP, 0, 0,
                          GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                          NULL, NULL, inst, NULL);
}

/* touch NAME SECONDS: the window in front, the cursor parked in the middle
 * of the screen (no touch starts or ends there), "touch-wait NAME" for the host,
 * then every button message and the moves until the button has been up for
 * one second or the time is over. Coordinates are the screen's (the window
 * covers it from 0,0). */
static void touch(const char *p)
{
    char name[32], secs[16];
    POINT before, after;
    DWORD start, limit;
    int i;
    p = next_arg(p, name, sizeof(name));
    next_arg(rest_of(p), secs, sizeof(secs));
    limit = (DWORD)to_int(secs) * 1000;
    if (!win) { put("touch %s no-window", name); failures = 1; return; }
    ShowWindow(win, SW_SHOW);
    SetWindowPos(win, HWND_TOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                 GetSystemMetrics(SM_CYSCREEN), SWP_SHOWWINDOW);
    SetForegroundWindow(win);
    UpdateWindow(win);
    pump(1500);
    if (!SetCursorPos(GetSystemMetrics(SM_CXSCREEN) / 2, GetSystemMetrics(SM_CYSCREEN) / 2)) {
        put("touch %s park-error=%lu", name, GetLastError());
        failures = 1;
        ShowWindow(win, SW_HIDE);
        return;
    }
    pump(500);
    if (!GetCursorPos(&before)) {
        put("touch %s cursor-error=%lu", name, GetLastError());
        failures = 1;
        ShowWindow(win, SW_HIDE);
        return;
    }
    event_count = moves = held_moves = downs = ups = 0;
    recording = 1;
    put("touch-wait %s cursor=%ld,%ld screen=%d,%d", name, before.x, before.y,
        GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    start = GetTickCount();
    while (GetTickCount() - start < limit) {
        pump(100);
        /* Done once every press has been let go and one second is quiet. */
        if (ups && ups >= downs && GetTickCount() - last_at >= 1000) break;
    }
    recording = 0;
    if (!GetCursorPos(&after)) {
        put("touch %s cursor-error=%lu", name, GetLastError());
        failures = 1;
        ShowWindow(win, SW_HIDE);
        return;
    }
    for (i = 0; i < event_count; ++i)
        put("ev %s %c %d %d held=%d t=%lu", name, events[i].kind, events[i].x, events[i].y,
            events[i].held, events[i].at - start);
    put("touch %s done events=%d downs=%d ups=%d moves=%d held_moves=%d cursor=%ld,%ld ms=%lu", name,
        event_count, downs, ups, moves, held_moves, after.x, after.y, GetTickCount() - start);
    ShowWindow(win, SW_HIDE);
    pump(300);
}

/* ---------- registry ---------- */
static const char *type_name(DWORD t)
{
    switch (t) {
    case REG_SZ: return "sz";
    case REG_EXPAND_SZ: return "expand";
    case REG_MULTI_SZ: return "multi";
    case REG_DWORD: return "dword";
    case REG_BINARY: return "binary";
    }
    return "other";
}

static void reg_values(HKEY key, const char *path)
{
    static char name[256];
    DWORD i, namesize, size, type, j;
    for (i = 0;; ++i) {
        namesize = sizeof(name);
        size = sizeof(buf) - 2;
        if (RegEnumValueA(key, i, name, &namesize, NULL, &type, buf, &size) != ERROR_SUCCESS) break;
        buf[size] = buf[size + 1] = 0;
        if (type == REG_DWORD && size == 4) {
            put("reg %s|%s dword %lu", path, name[0] ? name : "@", get32(buf));
        } else if (type == REG_SZ || type == REG_EXPAND_SZ) {
            safe_copy(text, 700, buf, lstrlenA((char *)buf));
            put("reg %s|%s %s %s", path, name[0] ? name : "@", type_name(type), text);
        } else if (type == REG_MULTI_SZ) {
            for (j = 0; j + 1 < size; ++j) if (!buf[j]) buf[j] = '|';
            j = (DWORD)lstrlenA((char *)buf);
            while (j && buf[j - 1] == '|') buf[--j] = 0;
            safe_copy(text, 700, buf, (int)j);
            put("reg %s|%s multi %s", path, name, text);
        } else {
            static const char hex[] = "0123456789abcdef";
            DWORD n = size > 64 ? 64 : size;
            for (j = 0; j < n; ++j) { text[j*2] = hex[buf[j] >> 4]; text[j*2+1] = hex[buf[j] & 15]; }
            text[n * 2] = 0;
            put("reg %s|%s %s size=%lu %s", path, name, type_name(type), size, text);
        }
    }
}

/* depth 4 and more: the key's values alone (regvals). */
static void reg_dump_key(const char *path, int depth)
{
    HKEY key;
    LONG e = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key);
    DWORD i;
    char sub[256], child[MAX_PATH * 2];
    if (e != ERROR_SUCCESS) { put("reg %s absent %ld", path, e); return; }
    put("reg %s key", path);
    reg_values(key, path);
    for (i = 0; depth < 4; ++i) {
        if (RegEnumKeyA(key, i, sub, sizeof(sub)) != ERROR_SUCCESS) break;
        if (lstrlenA(path) + lstrlenA(sub) + 2 >= (int)sizeof(child)) continue;
        lstrcpyA(child, path);
        lstrcatA(child, "\\");
        lstrcatA(child, sub);
        reg_dump_key(child, depth + 1);
    }
    RegCloseKey(key);
}

/* regsz|regdword|regmulti KEY NAME VALUE: HKLM; a multi value's items are
 * separated by '|'. Each write is read back by the next regdump. */
static void reg_write(const char *verb, const char *p)
{
    char key[MAX_PATH], name[128], value[512];
    HKEY k;
    DWORD disp, d, n;
    LONG e;
    p = next_arg(p, key, sizeof(key));
    p = p ? next_arg(p, name, sizeof(name)) : NULL;
    if (!p) { put("%s usage", verb); failures = 1; return; }
    next_arg(rest_of(p), value, sizeof(value));
    e = RegCreateKeyExA(HKEY_LOCAL_MACHINE, key, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE, NULL, &k, &disp);
    if (e != ERROR_SUCCESS) { put("%s %s|%s error=%ld", verb, key, name, e); failures = 1; return; }
    if (!lstrcmpiA(verb, "regdword")) {
        d = (DWORD)to_int(value);
        e = RegSetValueExA(k, name, 0, REG_DWORD, (BYTE *)&d, 4);
    } else if (!lstrcmpiA(verb, "regmulti")) {
        lstrcpyA((char *)buf, value);
        n = (DWORD)lstrlenA(value);
        for (d = 0; d < n; ++d) if (buf[d] == '|') buf[d] = 0;
        buf[n] = 0;
        buf[n + 1] = 0;
        e = RegSetValueExA(k, name, 0, REG_MULTI_SZ, buf, n + 2);
    } else {
        e = RegSetValueExA(k, name, 0, REG_SZ, (BYTE *)value, (DWORD)lstrlenA(value) + 1);
    }
    RegFlushKey(k);
    RegCloseKey(k);
    put("%s %s|%s %s", verb, key, name, e == ERROR_SUCCESS ? "ok" : "fail");
    if (e != ERROR_SUCCESS) failures = 1;
}

/* ---------- files and programs ---------- */
static void file_reading(const char *p)
{
    char name[MAX_PATH];
    struct sha s;
    HANDLE h;
    DWORD got, total = 0;
    next_arg(p, name, sizeof(name));
    expand(name, path1);
    h = CreateFileA(path1, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { put("file %s absent %lu", path1, GetLastError()); return; }
    sha_init(&s);
    while (ReadFile(h, buf, sizeof(buf), &got, NULL) && got) { sha_add(&s, buf, got); total += got; }
    CloseHandle(h);
    sha_hex(&s, text);
    put("file %s size=%lu sha256=%s", path1, total, text);
}

static void copy_file(const char *p)
{
    char a[MAX_PATH], b[MAX_PATH];
    p = next_arg(p, a, sizeof(a));
    if (!p || !next_arg(p, b, sizeof(b))) { put("copy usage"); failures = 1; return; }
    expand(a, path1);
    expand(b, path2);
    if (CopyFileA(path1, path2, FALSE)) put("copy %s %s ok", path1, path2);
    else { put("copy %s %s error=%lu", path1, path2, GetLastError()); failures = 1; }
}

static void type_file(const char *label, const char *name)
{
    HANDLE h;
    DWORD got = 0, i, start = 0, lines = 0;
    expand(name, path1);
    h = CreateFileA(path1, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { put("type %s %s error=%lu", label, path1, GetLastError()); return; }
    ReadFile(h, buf, sizeof(buf) - 1, &got, NULL);
    CloseHandle(h);
    put("type %s bytes=%lu", label, got);
    for (i = 0; i <= got && lines < 1500; ++i) {
        if (i == got || buf[i] == '\n') {
            DWORD end = i;
            if (end > start && buf[end - 1] == '\r') --end;
            safe_copy(text, 900, buf + start, (int)(end - start));
            if (end > start) { put("out %s %s", label, text); ++lines; }
            start = i + 1;
        }
    }
}

/* run LABEL SECONDS COMMAND...: stdout and stderr to C:\HNT\LABEL.OUT,
 * then its lines and the exit code to COM1. */
static void run_command(const char *p)
{
    char label[32], secs[16], out[MAX_PATH];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa;
    HANDLE f, in;
    DWORD code = 0xFFFFFFFFUL, limit, start;
    int timeout = 0;
    p = next_arg(p, label, sizeof(label));
    p = p ? next_arg(p, secs, sizeof(secs)) : NULL;
    if (!p) { put("run usage"); failures = 1; return; }
    expand(rest_of(p), path2);
    limit = (DWORD)to_int(secs) * 1000;
    CreateDirectoryA("C:\\HNT", NULL);
    wsprintfA(out, "C:\\HNT\\%s.OUT", label);
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    f = CreateFileA(out, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    in = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    zero(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    si.hStdInput = in;
    si.hStdOutput = f;
    si.hStdError = f;
    safe_copy(text, 900, (BYTE *)path2, lstrlenA(path2));
    put("run %s start %s", label, text);
    if (!CreateProcessA(NULL, path2, NULL, NULL, TRUE, 0, NULL, "C:\\HNT", &si, &pi)) {
        put("run %s create-error=%lu", label, GetLastError());
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
        failures = 1;
        return;
    }
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    start = GetTickCount();
    while (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) {
        if (GetTickCount() - start >= limit) { timeout = 1; TerminateProcess(pi.hProcess, 0xFFFFFFFFUL); break; }
        pump(200);
    }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (timeout) put("run %s timeout ms=%lu", label, GetTickCount() - start);
    else put("run %s exit=%lu ms=%lu", label, code, GetTickCount() - start);
    type_file(label, out);
}

/* ---------- service and control device ---------- */
static void service_state(const char *p)
{
    char name[64];
    SC_HANDLE scm, svc;
    SERVICE_STATUS st;
    next_arg(p, name, sizeof(name));
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) { put("svc %s scm-error=%lu", name, GetLastError()); return; }
    svc = OpenServiceA(scm, name, SERVICE_QUERY_STATUS);
    if (!svc) put("svc %s absent %lu", name, GetLastError());
    else {
        if (QueryServiceStatus(svc, &st)) put("svc %s state=%lu", name, st.dwCurrentState);
        else put("svc %s query-error=%lu", name, GetLastError());
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
}

/* 1: the device opened and a started screen row is there; 0: it opened
 * with none; -1: it did not open. Reports the details when label is set. */
static int control(const char *label)
{
    static BYTE status[HNT_STATUS_MAX];
    BYTE version[12];
    DWORD got = 0, count, i, state;
    int started = 0;
    HANDLE h = CreateFileA(CTL_NAME, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        if (label) put("ctl %s open-error=%lu", label, GetLastError());
        return -1;
    }
    if (label) put("ctl %s open ok", label);
    zero(version, sizeof(version));
    if (DeviceIoControl(h, HNT_GET_VERSION, NULL, 0, version, sizeof(version), &got, NULL)) {
        if (label) put("ctl %s version bytes=%lu version=%lx caps=%lx driver=%lu", label, got,
                       get32(version), get32(version + 4), got >= 12 ? get32(version + 8) : 0);
    } else if (label) {
        put("ctl %s version error=%lu", label, GetLastError());
    }
    got = 0;
    if (DeviceIoControl(h, HNT_STATUS, NULL, 0, status, sizeof(status), &got, NULL) && got >= 16) {
        count = get16(status + 10);
        if (label)
            put("ctl %s status bytes=%lu version=%lu header=%lu total=%lu entry=%lu flags=%lx count=%lu revision=%lu",
                label, got, get16(status), get16(status + 2), get16(status + 4), get16(status + 6),
                get16(status + 8), count, get32(status + 12));
        for (i = 0; i < count && 16 + (i + 1) * 24 <= got; ++i) {
            const BYTE *row = status + 16 + i * 24;
            state = get32(row + 12);
            if (get16(row + 8) == 2 && (state & 0x63) == 3) started = 1;
            if (label)
                put("ctl %s row %lu id=%lu generation=%lu kind=%lu state=%lx reason=%lx fit=%u valid=%u caps=%lx",
                    label, i, get32(row), get32(row + 4), get16(row + 8), state, get32(row + 16),
                    row[20], row[21], get16(row + 22));
        }
    } else if (label) {
        put("ctl %s status error=%lu bytes=%lu", label, GetLastError(), got);
    }
    CloseHandle(h);
    return started;
}

/* waitctl present|absent SECONDS LABEL */
static void wait_control(const char *p)
{
    char want[16], secs[16], label[32];
    DWORD start, limit;
    int present, now = -2;
    p = next_arg(p, want, sizeof(want));
    p = p ? next_arg(p, secs, sizeof(secs)) : NULL;
    if (!p || !next_arg(p, label, sizeof(label))) { put("waitctl usage"); failures = 1; return; }
    present = !lstrcmpiA(want, "present");
    limit = (DWORD)to_int(secs) * 1000;
    start = GetTickCount();
    while (GetTickCount() - start < limit) {
        now = control(NULL);
        if (present ? now == 1 : now != 1) {
            put("waitctl %s %s ok ms=%lu state=%d", label, want, GetTickCount() - start, now);
            return;
        }
        pump(500);
    }
    put("waitctl %s %s timeout state=%d", label, want, now);
}

/* ---------- windows ---------- */
static int dialog_count;
static const char *dialog_label;
static BOOL CALLBACK top_window(HWND w, LPARAM l)
{
    char cls[64], title[128];
    (void)l;
    if (w == win || !IsWindowVisible(w)) return TRUE;
    GetClassNameA(w, cls, sizeof(cls));
    if (lstrcmpA(cls, "#32770")) return TRUE;
    title[0] = 0;
    GetWindowTextA(w, title, sizeof(title));
    safe_copy(text, 200, (BYTE *)title, lstrlenA(title));
    put("dialog %s %s", dialog_label, text);
    ++dialog_count;
    return TRUE;
}

static void dialogs(const char *p)
{
    char label[32];
    next_arg(p, label, sizeof(label));
    dialog_label = label;
    dialog_count = 0;
    EnumWindows(top_window, 0);
    put("dialogs %s count=%d", label, dialog_count);
}

static int privilege(const char *name)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;
    int ok = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return 0;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueA(NULL, name, &tp.Privileges[0].Luid)) {
        SetLastError(0);
        ok = AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) && GetLastError() == 0;
    }
    CloseHandle(token);
    return ok;
}

static void power_off(void)
{
    int ok = privilege("SeShutdownPrivilege");
    put("poweroff request privilege=%d failures=%d", ok, failures);
    if (ExitWindowsEx(EWX_SHUTDOWN, 0)) put("poweroff ok");
    else put("poweroff error=%lu", GetLastError());
}

/* ---------- script ---------- */
static void do_verb(const char *verb, const char *p)
{
    char a[64];
    p = rest_of(p);
    if (!lstrcmpiA(verb, "mark")) put("mark %s", p);
    else if (!lstrcmpiA(verb, "info")) {
        put("info version=%lx windir=%s sysdir=%s medium=%s screen=%d,%d", GetVersion(), windir, sysdir,
            drive, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    } else if (!lstrcmpiA(verb, "mkdir")) {
        next_arg(p, a, sizeof(a));
        expand(a, path1);
        CreateDirectoryA(path1, NULL);
        put("mkdir %s", path1);
    } else if (!lstrcmpiA(verb, "copy")) copy_file(p);
    else if (!lstrcmpiA(verb, "file")) file_reading(p);
    else if (!lstrcmpiA(verb, "run")) run_command(p);
    else if (!lstrcmpiA(verb, "type")) {
        p = next_arg(p, a, sizeof(a));
        if (p) type_file(a, rest_of(p));
    } else if (!lstrcmpiA(verb, "regdump")) reg_dump_key(p, 0);
    else if (!lstrcmpiA(verb, "regvals")) reg_dump_key(p, 4);
    else if (!lstrcmpiA(verb, "regsz") || !lstrcmpiA(verb, "regdword") || !lstrcmpiA(verb, "regmulti"))
        reg_write(verb, p);
    else if (!lstrcmpiA(verb, "svc")) service_state(p);
    else if (!lstrcmpiA(verb, "ctl")) { next_arg(p, a, sizeof(a)); control(a); }
    else if (!lstrcmpiA(verb, "waitctl")) wait_control(p);
    else if (!lstrcmpiA(verb, "touch")) touch(p);
    else if (!lstrcmpiA(verb, "plug")) { next_arg(p, a, sizeof(a)); put("plug-wait %s", a); }
    else if (!lstrcmpiA(verb, "dialogs")) dialogs(p);
    else if (!lstrcmpiA(verb, "sleep")) { next_arg(p, a, sizeof(a)); pump((DWORD)to_int(a) * 1000); }
    else if (!lstrcmpiA(verb, "off")) power_off();
    else { put("verb %s unknown", verb); failures = 1; }
}

static void do_script(const char *name)
{
    HANDLE h;
    DWORD got = 0;
    char *p, *e, verb[32];
    static char cmd[1024];
    const char *rest;
    expand(name, path1);
    h = CreateFileA(path1, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { put("script %s error=%lu", path1, GetLastError()); return; }
    ReadFile(h, script_text, sizeof(script_text) - 1, &got, NULL);
    CloseHandle(h);
    script_text[got] = 0;
    put("script %s begin", path1);
    for (p = script_text; *p; p = e) {
        int n, k;
        for (e = p; *e && *e != '\n'; ++e) ;
        n = (int)(e - p);
        if (n && p[n - 1] == '\r') --n;
        if (n > (int)sizeof(cmd) - 1) n = sizeof(cmd) - 1;
        for (k = 0; k < n; ++k) cmd[k] = p[k];
        cmd[n] = 0;
        if (*e) ++e;
        if (!cmd[0] || cmd[0] == '#') continue;
        rest = next_arg(cmd, verb, sizeof(verb));
        if (!lstrcmpiA(verb, "off")) put("end failures=%d", failures);
        do_verb(verb, rest ? rest : "");
    }
    put("script %s finished failures=%d", path1, failures);
}

/* HNTPROBE.EXE <medium drive> <script>: the drive is the one the Run box
 * found the probe on. */
void __cdecl HntEntry(void)
{
    const char *p = GetCommandLineA();
    char a[MAX_PATH];
    p = next_arg(p, a, sizeof(a));
    p = p ? next_arg(p, a, sizeof(a)) : NULL;
    if (p && a[0] && a[1] == ':') { drive[0] = a[0]; drive[1] = ':'; drive[2] = 0; }
    p = p ? next_arg(p, a, sizeof(a)) : NULL;
    GetWindowsDirectoryA(windir, sizeof(windir));
    GetSystemDirectoryA(sysdir, sizeof(sysdir));
    com = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (com == INVALID_HANDLE_VALUE) {
        Sleep(2000);
        com = CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    }
    put("start drive=%s script=%s", drive, p ? a : "-");
    make_window(GetModuleHandleA(NULL));
    if (p) do_script(a);
    else { put("script missing"); failures = 1; }
    pump(2000);
    ExitProcess(failures ? 1 : 0);
}
