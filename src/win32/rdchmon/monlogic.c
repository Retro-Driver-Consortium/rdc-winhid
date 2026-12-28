/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monlogic.h"
#include "../../include/rdchctl.h"

static char Upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static int Same(const char *a, const char *end, const char *b, const char *bend)
{
    while (a != end && b != bend && Upper(*a) == Upper(*b)) {
        a++;
        b++;
    }
    return a == end && b == bend;
}

static const char *End(const char *s)
{
    while (*s) s++;
    return s;
}

static int Name(const char *a, const char *end, const char *b)
{
    return Same(a, end, b, End(b));
}

static unsigned Hex(char c)
{
    c = Upper(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 16;
}

/* USBWIN 1.3's key names and virtual-key values. */
static int MainKey(const char *t, const char *end, KEYS *keys)
{
    static const struct { const char *Name; unsigned char Vk, Ext; } names[] = {
        { "Left", 0x25, 1 }, { "Right", 0x27, 1 }, { "Up", 0x26, 1 }, { "Down", 0x28, 1 },
        { "Backspace", 0x08, 0 }, { "Back", 0x08, 0 }, { "Tab", 0x09, 0 }, { "Enter", 0x0D, 0 },
        { "Return", 0x0D, 0 }, { "Esc", 0x1B, 0 }, { "Escape", 0x1B, 0 }, { "Space", 0x20, 0 },
        { "PageUp", 0x21, 1 }, { "PgUp", 0x21, 1 }, { "PageDown", 0x22, 1 }, { "PgDn", 0x22, 1 },
        { "End", 0x23, 1 }, { "Home", 0x24, 1 }, { "Insert", 0x2D, 1 }, { "Delete", 0x2E, 1 },
        { "Del", 0x2E, 1 }, { "BrowserBack", 0xA6, 1 }, { "BrowserForward", 0xA7, 1 }
    };
    unsigned i, value;
    char c = Upper(*t);
    int n = (int)(end - t);

    if (n == 1 && ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
        keys->Vk = (unsigned char)c;
        return 1;
    }
    if (c == 'F' && n >= 2 && n <= 3 && t[1] >= '1' && t[1] <= '9') {
        value = t[1] - '0';
        if (n == 3) {
            if (t[2] < '0' || t[2] > '9') return 0;
            value = value * 10 + t[2] - '0';
        }
        if (value > 24) return 0;
        keys->Vk = (unsigned char)(0x6F + value);
        return 1;
    }
    if (n >= 3 && n <= 4 && c == '0' && Upper(t[1]) == 'X') {
        value = 0;
        for (i = 2; t + i < end; i++) {
            unsigned digit = Hex(t[i]);
            if (digit == 16) return 0;
            value = value * 16 + digit;
        }
        keys->Vk = (unsigned char)value;
        return value != 0;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (Name(t, end, names[i].Name)) {
            keys->Vk = names[i].Vk;
            keys->Ext = names[i].Ext;
            return 1;
        }
    }
    return 0;
}

void ParseKeys(const char *text, KEYS *keys)
{
    KEYS parsed;
    int count = 0;

    keys->Mods = keys->Vk = keys->Ext = 0;
    parsed.Mods = parsed.Vk = parsed.Ext = 0;
    for (;;) {
        const char *start;
        unsigned char mod = 0;
        while (*text == ' ') text++;
        start = text;
        while (*text && *text != '+' && *text != ' ') text++;
        if (start == text || ++count > 4) return;
        if (Name(start, text, "Ctrl") || Name(start, text, "Control")) mod = 1;
        else if (Name(start, text, "Alt")) mod = 2;
        else if (Name(start, text, "Shift")) mod = 4;
        else if (Name(start, text, "Win")) mod = 8;
        if (mod) {
            if (parsed.Mods & mod) return;
            parsed.Mods |= mod;
        } else if (parsed.Vk || !MainKey(start, text, &parsed)) {
            return;
        }
        while (*text == ' ') text++;
        if (!*text) break;
        if (*text++ != '+') return;
    }
    if (parsed.Vk) *keys = parsed;
}

static const char *Base(const char *s, const char *end)
{
    const char *base = s;
    for (; s != end; s++) {
        if (*s == '/' || *s == '\\' || *s == ':') base = s + 1;
    }
    return base;
}

static const char *WithoutExe(const char *s, const char *end)
{
    if (end - s >= 4 && Name(end - 4, end, ".exe")) return end - 4;
    return end;
}

int NoAutoScrollMatch(const char *list, const char *image)
{
    const char *imageEnd = End(image);
    image = Base(image, imageEnd);
    imageEnd = WithoutExe(image, imageEnd);
    if (image == imageEnd) return 0;
    while (*list) {
        const char *start = list;
        const char *end;
        while (*list && *list != ';') list++;
        end = list;
        if (*list) list++;
        while (start != end && (*start == ' ' || *start == '\t')) start++;
        while (start != end && (end[-1] == ' ' || end[-1] == '\t')) end--;
        start = Base(start, end);
        if (Same(start, WithoutExe(start, end), image, imageEnd)) return 1;
    }
    return 0;
}

unsigned MonFeatures(unsigned major, unsigned minor, unsigned servicePack)
{
    (void)minor;
    if (major < 4 || (major == 4 && servicePack < 3))
        return MON_VERTICAL | MON_HORIZONTAL | MON_TIMER | MON_XBUTTONS_DEFAULT;
    if (major == 4) return MON_HORIZONTAL | MON_HOOK | MON_TIMER | MON_XBUTTONS_DEFAULT;
    if (major == 5) return MON_HORIZONTAL | MON_HOOK | MON_TIMER;
    return MON_HOOK;
}

unsigned long ClampSetting(unsigned long value, unsigned long min, unsigned long max)
{
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

int AsWithTarget(unsigned mode, int verticalBar, int horizontalBar)
{
    return mode == 1 || (mode == 2 && (verticalBar || horizontalBar));
}

long AsSpeedOf(long distance, unsigned percent)
{
    long a, v;
    if (distance >= -AS_DEAD && distance <= AS_DEAD) return 0;
    /* This bound already saturates the curve at the minimum speed (10%). */
    if (distance < -3000) distance = -3000;
    if (distance > 3000) distance = 3000;
    a = (distance < 0 ? -distance : distance) - AS_DEAD;
    v = (a / 4 + a * a / 300 + 1) * (long)percent / 100;
    if (v > 2000) v = 2000;
    return distance < 0 ? -v : v;
}

unsigned MonWheelBytes(unsigned long caps, int canInject)
{
    return canInject && (caps & RDCHCAP_WHEEL_ZOOM) ? 12 : 8;
}

/* Keep watching after a missed break until the next attempt replaces the hook. */
enum { HOOK_OFF, HOOK_ON, HOOK_RENEW };

int MonZoomSwallow(const MON_ZOOM *zoom, int tagged, int up)
{
    return tagged && up && zoom->Other;
}

void MonZoomKey(MON_ZOOM *zoom, int tagged, int up)
{
    if (up) {
        zoom->Own = 0;
        if (!tagged) zoom->Other = 0;
    } else if (tagged) {
        zoom->Own = 1;
    } else {
        zoom->Other = 1;
    }
}

static void RemoveZoomHook(MON_ZOOM *zoom, MON_INJECT inject, void *context)
{
    if (zoom->Hook) {
        inject(context, MON_HOOK_REMOVE, 0);
        zoom->Hook = HOOK_OFF;
    }
}

int MonZoomDetent(MON_ZOOM *zoom, MON_INJECT inject, void *context,
                   long detents, unsigned long now)
{
    if (!inject || !detents) return 0;
    /* Windows may already have applied a break we did not see. */
    if (zoom->Own && zoom->Hook != HOOK_ON) return 0;
    if (!zoom->Own) {
        if (!zoom->Hook) {
            if (!inject(context, MON_HOOK_INSTALL, 0)) return 0;
            zoom->Hook = HOOK_ON;
        }
        if (!inject(context, MON_CTRL_SAMPLE, 0)) {
            zoom->Other = 0;
            inject(context, MON_CTRL_DOWN, 0);
            if (!zoom->Own) {
                RemoveZoomHook(zoom, inject, context);
                return 1;
            }
        }
    }
    zoom->Last = now;
    if (!inject(context, MON_ZOOM_WHEEL, detents))
        MonZoomRelease(zoom, inject, context, now);
    else if (!zoom->Own)
        RemoveZoomHook(zoom, inject, context);
    return 1;
}

int MonZoomRelease(MON_ZOOM *zoom, MON_INJECT inject, void *context, unsigned long now)
{
    if (zoom->Own && zoom->Hook != HOOK_ON) {
        if (now - zoom->Last < MON_ZOOM_DELAY) return 0;
        /* A slow hook can disappear. Keep Other across the replacement. */
        RemoveZoomHook(zoom, inject, context);
        if (inject(context, MON_HOOK_INSTALL, 0)) zoom->Hook = HOOK_ON;
    }
    if (zoom->Own) {
        if (inject(context, MON_CTRL_UP, 0) && !zoom->Hook) zoom->Own = 0;
        if (zoom->Own && zoom->Hook) zoom->Hook = HOOK_RENEW;
    }
    if (zoom->Own) zoom->Last = now;
    else RemoveZoomHook(zoom, inject, context);
    return 1;
}

int MonZoomExpire(MON_ZOOM *zoom, MON_INJECT inject, void *context, unsigned long now)
{
    if (now - zoom->Last < MON_ZOOM_DELAY) return 0;
    return MonZoomRelease(zoom, inject, context, now);
}
