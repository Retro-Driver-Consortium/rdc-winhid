/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MONLOGIC_H
#define MONLOGIC_H

typedef struct {
    unsigned char Mods, Vk, Ext;
} KEYS;

#define MON_VERTICAL   1
#define MON_HORIZONTAL 2
#define MON_HOOK       4
#define MON_TIMER      8
#define MON_XBUTTONS_DEFAULT 16
#define AS_DEAD        10

void ParseKeys(const char *text, KEYS *keys);
int NoAutoScrollMatch(const char *list, const char *image);
unsigned MonFeatures(unsigned major, unsigned minor, unsigned servicePack);
unsigned long ClampSetting(unsigned long value, unsigned long min, unsigned long max);
int AsWithTarget(unsigned mode, int verticalBar, int horizontalBar);
long AsSpeedOf(long distance, unsigned percent);

typedef struct {
    int Own, Other, Hook;
    unsigned long Last;
} MON_ZOOM;
typedef int (*MON_INJECT)(void *context, int action, long detents);
#define MON_CTRL_DOWN 1
#define MON_CTRL_UP   2
#define MON_ZOOM_WHEEL 3
#define MON_HOOK_INSTALL 4
#define MON_HOOK_REMOVE  5
#define MON_CTRL_SAMPLE  6
#define MON_ZOOM_DELAY   150

unsigned MonWheelBytes(unsigned long caps, int canInject);
int MonZoomSwallow(const MON_ZOOM *zoom, int tagged, int up);
void MonZoomKey(MON_ZOOM *zoom, int tagged, int up);
/* A dropped detent leaves the existing timer due. */
int MonZoomDetent(MON_ZOOM *zoom, MON_INJECT inject, void *context,
                   long detents, unsigned long now);
int MonZoomRelease(MON_ZOOM *zoom, MON_INJECT inject, void *context, unsigned long now);
int MonZoomExpire(MON_ZOOM *zoom, MON_INJECT inject, void *context, unsigned long now);

#endif
