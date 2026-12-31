/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "monserial.h"
#include "monsound.h"
#include "montray.h"
#include "../touchsound.h"
#include "../winregdword.h"
#include "rdchset.h"
#ifndef MON_9X
#define MON_9X 0
#endif

#define LOOK_MS 50UL
#define TRY_MS 5000UL
#define SOURCES 3

/* ---- what a look tells ---- */
unsigned mon_sound_look(struct mon_sound_track *t, unsigned source, const rdch_u8 *bytes, DWORD size)
{
    static struct rdch_live_row row;    /* of the one thread that looks */
    struct rdch_live_head head;
    unsigned i, k, heard = 0;

    if (!rdch_live_head(&head, bytes, size) || head.flags & RDCH_LV_F_WITHHELD) return 0;
    for (k = 0; k < t->count; ++k)
        if (t->row[k].source == source) t->row[k].seen = 0;
    for (i = 0; i < head.count; ++i) {
        struct mon_sound_row *r = NULL;

        if (!rdch_live_read(&row, bytes, size, i) ||
            (row.kind != RDCH_LV_KIND_SCREEN && row.kind != RDCH_LV_KIND_PEN)) continue;
        for (k = 0; k < t->count && !r; ++k)
            if (t->row[k].source == source && t->row[k].id == row.id && t->row[k].kind == row.kind)
                r = &t->row[k];
        /* A calibration has it: no counters, and they go on afterwards. */
        if (row.flags & RDCH_LV_S_BUSY) {
            if (r) r->seen = 1;
            continue;
        }
        if (r && r->generation == row.generation && r->period == head.period) {
            if (row.touches != r->touches) heard |= 1;
            if (row.lifts != r->lifts) heard |= 2;
        }
        if (!r) {
            if (t->count == MON_SOUND_ROWS) continue;
            r = &t->row[t->count++];
            r->source = source;
            r->id = row.id;
            r->kind = row.kind;
        }
        r->generation = row.generation;
        r->period = head.period;
        r->touches = row.touches;
        r->lifts = row.lifts;
        r->seen = 1;
    }
    /* One that went away is new when it comes back. */
    for (k = i = 0; k < t->count; ++k)
        if (t->row[k].source != source || t->row[k].seen) t->row[i++] = t->row[k];
    t->count = i;
    return heard;
}

/* ---- the settings ---- */
static volatile DWORD on, off, kind, pitch, length;
static HANDLE thread, wake, ending;
#if !MON_9X
static HANDLE own;              /* around the look at this program's own screen */
static int given_up;
#endif
static int hosted, vxd;

static DWORD setting(HKEY key, const char *name, DWORD missing, DWORD low, DWORD high)
{
    DWORD value = ReadDword(key, name, missing);

    return value < low || value > high ? missing : value;
}

#define WANT(name) \
    setting(key, RDC_SET_##name, RDC_SET_##name##_DEFAULT, RDC_SET_##name##_MIN, RDC_SET_##name##_MAX)

int mon_sound_wanted(HKEY key)
{
    return WANT(TouchSound) || WANT(TouchSoundLift);
}

void mon_sound_setting(HKEY key)
{
    DWORD was = on || off;

    kind = WANT(TouchSoundKind);
    pitch = WANT(TouchSoundPitch);
    length = WANT(TouchSoundLength);
    off = WANT(TouchSoundLift);
    on = WANT(TouchSound);
    if (wake && !was && (on || off)) SetEvent(wake);
}

/* ---- the thread ---- */
static struct {
    HANDLE handle;
    DWORD tried;
} source[SOURCES];

static const char *source_name(unsigned i)
{
#if MON_9X
    return i ? "\\\\.\\RdcTouch" : "\\\\.\\RDCHID";
#else
    static const char *const name[SOURCES] = { "\\\\.\\RDCHIDI", "\\\\.\\RdcTouch", "\\\\.\\RDCTSER" };

    return name[i];
#endif
}

static void drop(unsigned i)
{
    if (source[i].handle == INVALID_HANDLE_VALUE) return;
#if MON_9X
    if (i && hosted) mon_gate_close(source[i].handle);
    else
#endif
    CloseHandle(source[i].handle);
    source[i].handle = INVALID_HANDLE_VALUE;
}

static unsigned look(struct mon_sound_track *track)
{
    static rdch_u8 bytes[RDCH_LV_MAX_BLOCK];
    unsigned i, heard = 0;
    DWORD got, now = GetTickCount();
#if MON_9X
    DWORD error;
    const unsigned count = 2;
#else
    const unsigned count = SOURCES;
#endif

    for (i = 0; i < count; ++i) {
        if (source[i].handle == INVALID_HANDLE_VALUE) {
            if (now - source[i].tried < TRY_MS) continue;
            source[i].tried = now;
#if MON_9X
            if (i && hosted) source[i].handle = mon_gate_open("RdcTouch", &error);
            else
#endif
            source[i].handle = CreateFileA(source_name(i), 0, vxd && !i ? 0 :
                                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (source[i].handle == INVALID_HANDLE_VALUE) continue;
        }
        if (DeviceIoControl(source[i].handle, RDCHCTL_LIVE, NULL, 0, bytes, sizeof(bytes), &got, NULL))
            heard |= mon_sound_look(track, i, bytes, got);
        else
            drop(i);            /* gone, or an older driver: tried again later */
    }
#if !MON_9X
    /* The serial screen of 2000 to 7 is this program's own. */
    /* Not once mon_sound_end has given up waiting for a driver. */
    if (WaitForSingleObject(own, INFINITE) == WAIT_OBJECT_0) {
        if (!given_up) heard |= mon_sound_look(track, SOURCES, bytes, mon_serial_live(bytes, sizeof(bytes)));
        ReleaseMutex(own);
    }
#endif
    return heard;
}

static DWORD WINAPI worker(void *context)
{
    static struct mon_sound_track track;
    HANDLE either[2];
    unsigned i, heard;

    (void)context;
    either[0] = ending;
    either[1] = wake;
    for (i = 0; i < SOURCES; ++i) {
        source[i].handle = INVALID_HANDLE_VALUE;
        source[i].tried = GetTickCount() - TRY_MS;
    }
    while (WaitForMultipleObjects(2, either, FALSE, on || off ? LOOK_MS : INFINITE) != WAIT_OBJECT_0) {
        if (!on && !off) {
            /* The drivers stop collecting by themselves. */
            for (i = 0; i < SOURCES; ++i) drop(i);
            track.count = 0;
            continue;
        }
        heard = look(&track);
        if (WaitForSingleObject(ending, 0) == WAIT_OBJECT_0) break;
        if ((heard & 1 && on) || (heard & 2 && off)) touch_sound(kind, pitch, length, vxd);
    }
    for (i = 0; i < SOURCES; ++i) drop(i);
    return 0;
}

void mon_sound_start(HANDLE stop, int nine_x, int hosted_95)
{
    DWORD id;

    ending = stop;
    vxd = nine_x;
    hosted = hosted_95;
    wake = CreateEventA(NULL, FALSE, FALSE, NULL);
#if !MON_9X
    own = CreateMutexA(NULL, FALSE, NULL);
    if (!own) return;
#endif
    if (wake) thread = CreateThread(NULL, 0, worker, NULL, 0, &id);
    if (thread && (on || off)) SetEvent(wake);
}

/* After stop is set. A driver that does not answer is not waited for. */
void mon_sound_end(void)
{
    if (!thread) return;
    if (WaitForSingleObject(thread, 1000) == WAIT_OBJECT_0) {
        CloseHandle(wake);
        wake = NULL;
    }
#if !MON_9X
    else {
        /* It still waits for a driver. The serial screen goes away next. */
        WaitForSingleObject(own, INFINITE);
        given_up = 1;
        ReleaseMutex(own);
    }
#endif
    CloseHandle(thread);
    thread = NULL;
}
