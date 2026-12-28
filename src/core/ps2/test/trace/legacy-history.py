#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile the legacy WDM hook and logger against a small port-free model."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[5]
SOURCE = ROOT / "src/nt/ps2/wdmps2.c"

STUBS = r"""
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#define NTAPI
#define TRUE 1
#define FALSE 0
#define RING 4
#define MOUSE_RESETTING 2
#define LOG_DBG 3
#define LOG_INFO 2
#define LOG_ERR 1
typedef unsigned char UCHAR, BOOLEAN, *PUCHAR, *PBOOLEAN;
typedef unsigned int ULONG;
typedef int LONG, *PLONG;
typedef void *PVOID, *PMOUSE_INPUT_DATA, *PKINTERRUPT;
typedef int WDM_EXT, CONNECT_DATA, KSPIN_LOCK, KDPC, KTIMER;
#define WH_PENDING 3
#define WH_NOT_READY -9
typedef struct {
    char Info[20], Name[20];
    struct { int status; UCHAR reply_missing, reset_failed, route_uncertain; } Probe;
} PS2PAD;
typedef BOOLEAN (*I8042_MOUSE_ISR)(PVOID, PMOUSE_INPUT_DATA, PVOID, UCHAR,
                                  PUCHAR, PBOOLEAN, PLONG, PLONG);
#define WH_OK 0
#define WH_NACK -1
#define WH_TIMEOUT -2
#define WH_INVALID -3
#define PS2PAD_NONE 0
typedef int wh_s32;
typedef ULONG wh_u32;
typedef UCHAR wh_u8;
typedef struct {
    void *Ctx;
    BOOLEAN (*Send)(void *, UCHAR);
    int (*Read)(void *, ULONG);
} PS2PAD_IO;
typedef struct { int ack, bat, id; UCHAR device_id; } WH_PS2_RESET;
typedef void (*PTP_OUT)(void *, UCHAR, LONG, LONG, short, short);
typedef short SHORT;
static ULONG clock_ms, stalled, writes;
static const UCHAR *reply;
static unsigned remaining;
static UCHAR last_write, first_write;
static UCHAR read_port(unsigned port)
{
    if (port == 0x64) return remaining ? 0x21 : 0;
    return remaining ? (--remaining, *reply++) : 0;
}
static void write_port(unsigned port, UCHAR byte)
{
    if (port == 0x60) {
        if (!writes++) first_write = byte;
        last_write = byte;
    }
}
#define READ_PORT_UCHAR(port) read_port((unsigned long)(port))
#define WRITE_PORT_UCHAR(port, byte) write_port((unsigned long)(port), byte)
#define InterlockedExchange(ptr, value) (*(ptr) = (value))
static void KeStallExecutionProcessor(ULONG us) { stalled += us; }
static ULONG OsTimeMs(void) { return 0; }
static ULONG Ps2NtWireMs(void) { return clock_ms; }
static void KeInsertQueueDpc(KDPC *d, PVOID a, PVOID b) { (void)d; (void)a; (void)b; }
static void KeSynchronizeExecution(PKINTERRUPT i, BOOLEAN (*f)(PVOID), PVOID c)
{ (void)i; (void)f; (void)c; }
#define UsbFormat snprintf
static int UsbDebugLevel = LOG_DBG;
static char debug[160];
static void UsbLog(ULONG level, const char *fmt, ...)
{
    va_list args;
    if (level != LOG_DBG) return;
    va_start(args, fmt);
    vsnprintf(debug, sizeof(debug), fmt, args);
    va_end(args);
}
"""

MODEL = r"""
static void Ps2PadStarted(PS2PAD *pad, const PS2PAD_IO *io) { (void)pad; (void)io; }
static int Ps2PadDetectSynchronized(PS2PAD *pad, const PS2PAD_IO *io, PTP_OUT out, void *ctx)
{
    WH_PS2_RESET reset;
    (void)out; (void)ctx;
    pad->Probe.reset_failed = wh_ps2_reset(io, &reset) != WH_OK;
    return PS2PAD_NONE;
}
"""

TEST = r"""
static void Out(void *ctx, UCHAR b, LONG x, LONG y, SHORT wheel, SHORT pan)
{ (void)ctx; (void)b; (void)x; (void)y; (void)wheel; (void)pan; }

static int reset_case(UCHAR bat, unsigned nested_bytes, ULONG budget, const char *name)
{
    UCHAR script[] = {0xFA, 0, 0xFA, 0x20, 2, 100, 0xFA, 0xAA, 0, 0xFA, bat};
    static const UCHAR recovery[] = {0xFA, 0xFA, 0xAA, 0, 0xFA, 0xFA, 0xFA, 0xFA, 0xFA};
    PFLT filter = {0};
    BOOLEAN pass = TRUE;

    F = &filter;
    reply = script;
    remaining = 9 + nested_bytes;
    writes = stalled = clock_ms = 0;
    Detect(NULL);
    if (remaining || writes != 4 || last_write != 0xFF || stalled != budget || !F->Pending) {
        fprintf(stderr, "FAIL legacy %s: %u writes, %u us of stall, pending %d\n",
                name, writes, stalled, (int)F->Pending);
        return 1;
    }
    if (bat == 0x00 || bat == 0xAA) {
        clock_ms = 499;
        Detect(NULL);
        if (writes != 4) {
            fprintf(stderr, "FAIL legacy %s: command sent before reset debt settled\n", name);
            return 1;
        }
        /* Source-qualified late reset bytes cannot reach the owner's decoder. */
        UCHAR byte = 0xAA;
        if (bat == 0x00) IsrHook(NULL, NULL, NULL, 0x20, &byte, &pass, NULL, NULL);
        byte = 0;
        pass = TRUE;
        IsrHook(NULL, NULL, NULL, 0x20, &byte, &pass, NULL, NULL);
        if (pass) return 1;
    }
    clock_ms = 3000;
    reply = recovery;
    remaining = sizeof(recovery);
    writes = 0;
    Detect(NULL);
    if (writes != 7 || first_write != 0xF6 || last_write != 0xF4) {
        fprintf(stderr, "FAIL legacy %s: owner setup did not resume after quiet recovery\n", name);
        return 1;
    }
    return 0;
}

static void hook(UCHAR status, UCHAR byte, PLONG state)
{
    BOOLEAN pass = TRUE;
    IsrHook(NULL, NULL, NULL, status, &byte, &pass, state, NULL);
}

int main(void)
{
    PFLT filter = {0};
    LONG resetting = MOUSE_RESETTING;

    F = &filter;
    hook(0x20, 0xFA, &resetting);
    hook(0, 0x9E, NULL);
    F->Native = TRUE;
    hook(0, 0x31, NULL);
    hook(0x20, 0x08, NULL);
    F->Tail = (F->Head + 1) % RING;
    hook(0x20, 0x73, NULL);
    F->LogDue = TRUE;
    WdmPs2Service();
    assert(F->Head == 2 && F->Ring[0] == 0x31 && F->Ring[1] == 0x08);
    if (strcmp(debug, "ps2 filter: 1 admitted AUX bytes\n")) {
        fprintf(stderr, "FAIL D-PS-57 legacy debug output contains only an admitted AUX count\n");
        return 1;
    }
    return reset_case(0x00, 1, 2500000, "silent BAT") |
           reset_case(0xFC, 2, 0, "bad BAT") |
           reset_case(0xAA, 2, 200000, "missing ID");
}
"""

if __name__ == "__main__":
    out = Path(sys.argv[1]).resolve()
    source = SOURCE.read_text(encoding="ascii")
    state = source[source.index("typedef struct _PFLT {"):source.index("/* polled access")]
    transport = source[source.index("static BOOLEAN WaitIn("):
                       source.index("/* data path")]
    transport = transport[:transport.rfind("/* ---")]
    mouse = (ROOT / "src/core/ps2/mouse.c").read_text(encoding="ascii")
    reset = mouse[mouse.index("wh_s32 wh_ps2_send("):mouse.index("#if !defined(PS2_DOS9X)")]
    hooks = source[source.index("static BOOLEAN NTAPI IsrHook("):
                   source.index("/* the filter device")]
    fixture = out / "legacy-history.c"
    program = out / "legacy-history"
    fixture.write_text(STUBS + reset + MODEL + state + transport + hooks + TEST, encoding="ascii")
    subprocess.run(["gcc", "-std=c99", str(fixture), "-o", str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
