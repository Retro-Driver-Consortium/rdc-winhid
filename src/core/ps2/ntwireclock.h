/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PS2_NTWIRECLOCK_H
#define RDC_PS2_NTWIRECLOCK_H

/* Sample interrupt ticks without taking the platform's elapsed-time lock.
 * Divide before multiplying. Each high word adds 429496 whole groups of
 * 10000 ticks and a 7296-tick remainder. The result wraps in milliseconds.
 */
#ifndef PS2_NT_CLOCK_TEST
static ULONG Ps2NtTickIncrement;
#endif

static void Ps2NtClockInit(void)
{
#ifndef PS2_NT_CLOCK_TEST
    Ps2NtTickIncrement = KeQueryTimeIncrement();
#endif
}

static ULONG Ps2NtWireMs(void)
{
#ifdef PS2_NT_CLOCK_TEST
    return OsTimeMs() + (PS2_NT_CLOCK_TEST + 0);     /* the test's distance of the two clocks */
#else
    LARGE_INTEGER ticks;
    ULONG whole, rest, high, increment;

    KeQueryTickCount(&ticks);
    high = (ULONG)ticks.HighPart;
    whole = high * 429496UL + ticks.LowPart / 10000;
    rest = high * 7296UL + ticks.LowPart % 10000;
    whole += rest / 10000;
    rest %= 10000;
    increment = Ps2NtTickIncrement;
    return whole * increment + rest * (increment / 10000) +
           rest * (increment % 10000) / 10000;
#endif
}
#endif
