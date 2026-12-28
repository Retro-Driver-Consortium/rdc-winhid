/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef TMONDISPATCH_H
#define TMONDISPATCH_H

/* Keep the NT DDK and Win32 headers in separate translation units. */
void MonTestCheck(int ok, const char *what);
long MonTestOpen(unsigned file, int write);
long MonTestClose(unsigned file, int cleanup);
long MonTestIoctl(unsigned file, unsigned slot, unsigned long access, unsigned long code,
                  const void *in, unsigned long inBytes, unsigned long outBytes);
long MonTestResult(unsigned slot, void *out, unsigned long *got);
void MonTestPs2Zoom(short detents);
void MonTestAdvance(unsigned long elapsed);
unsigned short MonTestButtons(unsigned short flags);
void MonTestRun(void);

#endif
