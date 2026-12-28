/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "../monlogic.h"

static int failures;

static void Check(const char *name, int ok)
{
    if (!ok) {
        printf("FAIL %s\n", name);
        failures++;
    }
}

static void CheckKeys(const char *text, int mods, int vk, int ext)
{
    KEYS keys;
    ParseKeys(text, &keys);
    Check(text[0] ? text : "empty keys",
          keys.Mods == mods && keys.Vk == vk && keys.Ext == ext);
}

static void CheckVersion(const char *name, unsigned major, unsigned minor, unsigned sp,
                         unsigned expected, int xButtons)
{
    unsigned features = MonFeatures(major, minor, sp);
    if ((features & ~MON_XBUTTONS_DEFAULT) != expected) {
        printf("FAIL %s features\n", name);
        failures++;
    }
    if (((features & MON_XBUTTONS_DEFAULT) != 0) != xButtons) {
        printf("FAIL %s XButtons default\n", name);
        failures++;
    }
}

enum { DELIVER, REFUSE, DROP };

typedef struct {
    MON_ZOOM Zoom;
    char Trace[32];
    unsigned Count;
    int Hook, NoHook, Left, Right;
    int Make, Break, ForeignBeforeMake, FailWheel;
} ZOOM_MODEL;

static int Key(ZOOM_MODEL *model, int right, int tagged, int up)
{
    if (right) {
        model->Right = !up;
    } else {
        if (model->Hook) {
            int swallow = MonZoomSwallow(&model->Zoom, tagged, up);
            MonZoomKey(&model->Zoom, tagged, up);
            if (swallow) return 0;
        }
        model->Left = !up;
    }
    return 1;
}

static int Inject(void *context, int action, long detents)
{
    ZOOM_MODEL *m = context;
    int delivery;

    if (m->Count >= sizeof(m->Trace) - 1) return 0;
    switch (action) {
    case MON_HOOK_INSTALL:
        m->Trace[m->Count++] = 'I';
        return m->Hook = !m->NoHook;
    case MON_HOOK_REMOVE:
        m->Trace[m->Count++] = 'R';
        m->Hook = 0;
        return 1;
    case MON_CTRL_SAMPLE:
        m->Trace[m->Count++] = 'S';
        Check("sample runs with hook installed", m->Hook);
        return m->Left || m->Right;
    case MON_ZOOM_WHEEL:
        m->Trace[m->Count++] = 'W';
        Check("zoom wheel sees Ctrl down and the original count",
              (m->Left || m->Right) && detents == -2);
        return !m->FailWheel;
    case MON_CTRL_DOWN:
    case MON_CTRL_UP:
        m->Trace[m->Count++] = action == MON_CTRL_DOWN ? 'M' : 'B';
        delivery = action == MON_CTRL_DOWN ? m->Make : m->Break;
        if (delivery == REFUSE) return 0;
        if (delivery == DELIVER) {
            if (action == MON_CTRL_DOWN && m->ForeignBeforeMake) Key(m, 0, 0, 0);
            Key(m, 0, 1, action == MON_CTRL_UP);
        }
        return 1;
    }
    return 0;
}

static void Detent(ZOOM_MODEL *m, unsigned long now)
{
    MonZoomDetent(&m->Zoom, Inject, m, -2, now);
}

static void End(ZOOM_MODEL *m)
{
    MonZoomRelease(&m->Zoom, Inject, m, m->Zoom.Last);
}

static void Expire(ZOOM_MODEL *m, unsigned long now)
{
    MonZoomExpire(&m->Zoom, Inject, m, now);
}

static int Idle(const ZOOM_MODEL *m)
{
    return !m->Zoom.Own && !m->Zoom.Hook && !m->Hook;
}

static void CheckZoom(void)
{
    ZOOM_MODEL m = { 0 };
    int right;

    MonZoomDetent(&m.Zoom, NULL, &m, -2, 0);
    MonZoomDetent(&m.Zoom, Inject, &m, 0, 0);
    End(&m);
    Check("disabled or zero zoom sends no input", !m.Count);

    for (right = 0; right <= 1; right++) {
        memset(&m, 0, sizeof(m));
        Key(&m, right, 0, 0);
        Detent(&m, 0);
        Check("Ctrl held before burst sends wheel alone and removes hook",
              !strcmp(m.Trace, "ISWR") && Idle(&m) && (m.Left || m.Right));
        End(&m);
        Check("cleanup does not break Ctrl held before burst", !strcmp(m.Trace, "ISWR"));
    }

    memset(&m, 0, sizeof(m));
    Detent(&m, 50);
    Check("physical make passes while the helper holds Ctrl", Key(&m, 0, 0, 0));
    Detent(&m, 90);
    Expire(&m, 239);
    Check("zoom keeps Ctrl for 150 ms from the last detent", !strcmp(m.Trace, "ISMWW"));
    Expire(&m, 240);
    Check("user Left Ctrl stays down at burst end",
          !strcmp(m.Trace, "ISMWWBR") && Idle(&m) && m.Left && m.Zoom.Other);
    Key(&m, 0, 0, 1);
    Check("the user's break releases Left Ctrl", !m.Left);
    Detent(&m, 300);
    End(&m);
    Check("fresh make clears the old holder state",
          !strcmp(m.Trace, "ISMWWBRISMWBR") && Idle(&m) && !m.Left && !m.Zoom.Other);

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    Key(&m, 0, 0, 0);
    Key(&m, 0, 0, 1);
    Check("unrelated break passes and clears both owners",
          !m.Left && !m.Zoom.Own && !m.Zoom.Other && m.Hook);
    Detent(&m, 50);
    Expire(&m, 200);
    Check("next detent makes again without a stray break",
          !strcmp(m.Trace, "ISMWSMWBR") && Idle(&m) && !m.Left);

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    Key(&m, 0, 0, 1);
    Expire(&m, 150);
    Check("expiry removes the hook after somebody else broke Ctrl",
          !strcmp(m.Trace, "ISMWR") && Idle(&m) && !m.Left);

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    Key(&m, 0, 0, 0); /* Left Ctrl from the layout's AltGr chord. */
    End(&m);
    Check("AltGr during burst keeps Left Ctrl down",
          !strcmp(m.Trace, "ISMWBR") && Idle(&m) && m.Left);
    Key(&m, 0, 0, 1);
    Check("release of AltGr clears Left Ctrl", !m.Left);

    memset(&m, 0, sizeof(m));
    m.ForeignBeforeMake = 1;
    Detent(&m, 0);
    End(&m);
    Check("AltGr Left Ctrl around the make is passed and stays down",
          !strcmp(m.Trace, "ISMWBR") && Idle(&m) && m.Left && m.Zoom.Other);

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    Key(&m, 1, 0, 0);
    End(&m);
    Check("Right Ctrl during burst passes and Left Ctrl gets its break",
          !strcmp(m.Trace, "ISMWBR") && Idle(&m) && !m.Left && m.Right);

    memset(&m, 0, sizeof(m));
    m.Make = DROP;
    Detent(&m, 0);
    Check("unseen make removes the hook without owning Ctrl", Idle(&m));
    End(&m);
    Check("unseen make sends neither wheel nor break",
          !strcmp(m.Trace, "ISMR") && !m.Left);

    memset(&m, 0, sizeof(m));
    m.Make = REFUSE;
    Detent(&m, 0);
    End(&m);
    Check("refused make sends neither wheel nor break",
          !strcmp(m.Trace, "ISMR") && Idle(&m) && !m.Left);

    memset(&m, 0, sizeof(m));
    m.NoHook = 1;
    Detent(&m, 0);
    Check("no hook drops the detent before sampling or injecting",
          !strcmp(m.Trace, "I") && Idle(&m) && !m.Left);

    memset(&m, 0, sizeof(m));
    m.FailWheel = 1;
    Detent(&m, 0);
    Check("refused wheel releases Ctrl", !strcmp(m.Trace, "ISMWBR") && Idle(&m) && !m.Left);
}

static void CheckZoomRetry(void)
{
    ZOOM_MODEL m = { 0 };
    int delivery;

    for (delivery = REFUSE; delivery <= DROP; delivery++) {
        memset(&m, 0, sizeof(m));
        Detent(&m, 0);
        m.Break = delivery;
        Expire(&m, 150);
        Check("refused or dropped break leaves Ctrl owed",
              !strcmp(m.Trace, "ISMWB") && m.Left && m.Hook && m.Zoom.Own);
        Key(&m, 0, 0, 0);
        m.Break = DELIVER;
        MonZoomRelease(&m.Zoom, Inject, &m, 200);
        Check("another cleanup cannot rush a pending release", !strcmp(m.Trace, "ISMWB"));
        Expire(&m, 299);
        Check("the timer waits 150 ms after a missed break", !strcmp(m.Trace, "ISMWB"));
        Expire(&m, 300);
        Check("retry renews the hook and remembers the other holder",
              !strcmp(m.Trace, "ISMWBRIBR") && Idle(&m) && m.Left);
        End(&m);
        Check("cleanup never breaks Ctrl twice", !strcmp(m.Trace, "ISMWBRIBR"));
        Key(&m, 0, 0, 1);
        Check("the holder releases Ctrl after a retry", !m.Left);
    }

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    m.Hook = 0;
    Expire(&m, 150);
    Check("break with a vanished hook stays owed even when delivered",
          !strcmp(m.Trace, "ISMWB") && !m.Left && m.Zoom.Own);
    Detent(&m, 299);
    Check("detent awaiting hook renewal sends nothing and keeps the break deadline",
          !strcmp(m.Trace, "ISMWB") && !m.Left && m.Zoom.Own && m.Zoom.Last == 150);
    Expire(&m, 300);
    Check("break after a vanished hook renews it first",
          !strcmp(m.Trace, "ISMWBRIBR") && Idle(&m) && !m.Left);

    memset(&m, 0, sizeof(m));
    Detent(&m, 0);
    m.Break = REFUSE;
    Expire(&m, 150);
    m.NoHook = 1;
    Expire(&m, 300);
    Check("failed reinstall and refused break stay owed",
          !strcmp(m.Trace, "ISMWBRIB") && m.Left && !m.Hook && m.Zoom.Own);
    Detent(&m, 449);
    Check("detent while reinstall has failed sends nothing and keeps the break deadline",
          !strcmp(m.Trace, "ISMWBRIB") && m.Left && m.Zoom.Own && m.Zoom.Last == 300);
    m.Break = DELIVER;
    Expire(&m, 450);
    Check("successful break clears ownership when reinstall fails",
          !strcmp(m.Trace, "ISMWBRIBIB") && Idle(&m) && !m.Left);
}

int main(void)
{
    CheckKeys("Alt+Left", 2, 0x25, 1);
    CheckKeys("Alt+Right", 2, 0x27, 1);
    CheckKeys("Ctrl+Shift+Alt+F24", 7, 0x87, 0);
    CheckKeys("Alt+Bogus+Left", 0, 0, 0);
    CheckKeys("Ctrl+Alt+Shift+Win+Left", 0, 0, 0);
    CheckKeys("", 0, 0, 0);
    CheckKeys("Alt+0xG4", 0, 0, 0);

    Check("list basename", NoAutoScrollMatch("other; notepad ;foo.exe",
                                            "C:\\WINNT\\NotePad.EXE"));
    Check("list path and extension", NoAutoScrollMatch("C:/Apps/Viewer.exe", "viewer"));
    Check("list distinct name", !NoAutoScrollMatch("notepad2;note", "NOTEPAD.EXE"));
    Check("list distinct extension", !NoAutoScrollMatch("viewer.com", "viewer.exe"));
    Check("empty list", !NoAutoScrollMatch("", "viewer.exe"));

    CheckVersion("NT 3.1", 3, 10, 0, 11, 1);
    CheckVersion("NT 3.5", 3, 50, 0, 11, 1);
    CheckVersion("NT 3.51", 3, 51, 0, 11, 1);
    CheckVersion("NT 4 SP2", 4, 0, 2, 11, 1);
    CheckVersion("NT 4 SP3", 4, 0, 3, 14, 1);
    CheckVersion("2000", 5, 0, 0, 14, 0);
    CheckVersion("XP", 5, 1, 0, 14, 0);
    CheckVersion("Vista", 6, 0, 0, 4, 0);
    CheckVersion("7", 6, 1, 0, 4, 0);

    Check("middle click with a bar", !AsWithTarget(0, 1, 0));
    Check("middle click without bars", !AsWithTarget(0, 0, 0));
    Check("autoscroll with a bar", AsWithTarget(1, 1, 0));
    Check("autoscroll without bars", AsWithTarget(1, 0, 0));
    Check("conditional autoscroll with a vertical bar", AsWithTarget(2, 1, 0));
    Check("conditional autoscroll with a horizontal bar", AsWithTarget(2, 0, 1));
    Check("conditional autoscroll without bars gives a middle click", !AsWithTarget(2, 0, 0));

    Check("wheel lines below range", ClampSetting(0, 1, 50) == 1);
    Check("wheel lines at minimum", ClampSetting(1, 1, 50) == 1);
    Check("wheel lines within range", ClampSetting(3, 1, 50) == 3);
    Check("wheel lines at maximum", ClampSetting(50, 1, 50) == 50);
    Check("wheel lines above range", ClampSetting(51, 1, 50) == 50);
    Check("autoscroll speed below range", ClampSetting(9, 10, 1000) == 10);
    Check("autoscroll speed at minimum", ClampSetting(10, 10, 1000) == 10);
    Check("autoscroll speed within range", ClampSetting(100, 10, 1000) == 100);
    Check("autoscroll speed at maximum", ClampSetting(1000, 10, 1000) == 1000);
    Check("autoscroll speed above range", ClampSetting(0xffffffffUL, 10, 1000) == 1000);

    Check("speed dead zone", AsSpeedOf(-10, 100) == 0 && AsSpeedOf(10, 100) == 0);
    Check("speed curve", AsSpeedOf(40, 100) == 11 && AsSpeedOf(-40, 100) == -11);
    Check("speed percent", AsSpeedOf(40, 200) == 22);
    Check("speed cap", AsSpeedOf(-32768, 1000) == -2000);
    Check("old wheel answer", MonWheelBytes(0, 1) == 8);
    Check("zoom wheel answer", MonWheelBytes(0x00100000UL, 1) == 12);
    Check("zoom needs input API", MonWheelBytes(0x00100000UL, 0) == 8);
    CheckZoom();
    CheckZoomRetry();
    printf("rdchmon logic: %d failures\n", failures);
    printf("RESULT tmonlogic %s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
