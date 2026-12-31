/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The sound of a touch (record 0049, section 10), for the status program and
 * the settings window's Play. A beep of the speaker takes its whole length, so
 * it has a thread of its own; while it sounds no second one is taken. */
#ifndef RDCH_TOUCHSOUND_H
#define RDCH_TOUCHSOUND_H

static volatile LONG touch_beeping;
static DWORD touch_pitch, touch_length;

static DWORD WINAPI touch_beep(void *context)
{
    (void)context;
    Beep(touch_pitch, touch_length);
    InterlockedExchange((LONG *)&touch_beeping, 0);
    return 0;
}

static void touch_sound(DWORD kind, DWORD pitch, DWORD length, int nine_x)
{
    static const UINT system[] = {
        MB_OK, MB_ICONASTERISK, MB_ICONEXCLAMATION, MB_ICONQUESTION, MB_ICONHAND
    };
    HANDLE thread;
    DWORD id;

    if (kind) {
        MessageBeep(system[kind <= 5 ? kind - 1 : 0]);
        return;
    }
    /* Beep has no pitch and no length on 95, 98 and Me. */
    if (nine_x) {
        MessageBeep((UINT)-1);
        return;
    }
    if (InterlockedExchange((LONG *)&touch_beeping, 1)) return;
    touch_pitch = pitch;
    touch_length = length;
    thread = CreateThread(NULL, 0, touch_beep, NULL, 0, &id);
    if (thread) CloseHandle(thread);
    else InterlockedExchange((LONG *)&touch_beeping, 0);
}

#endif
