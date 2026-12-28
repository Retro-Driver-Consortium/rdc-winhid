/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tvmwtools.c - src/nt/vmwhost.c: no access to the VMware backdoor where the
 * service of VMware Tools' mouse driver exists. Built as the amd64 form, whose
 * two instruction sequences are functions that this file counts.
 */
#include <stdio.h>
#include <wchar.h>
#include "ntdrv.h"
#include "wh_transport.h"

static NTSTATUS Answer;
static int Ins, Closed, NameOk, Fails;

NTSTATUS ZwOpenKey(HANDLE *Key, unsigned long Access, OBJECT_ATTRIBUTES *A)
{
    (void)Access;
    {
        static const wchar_t want[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\vmmouse";
        const wchar_t *got = A->Name->Buffer;
        int i = 0;

        /* two-byte characters: the C library's compare takes four */
        while (want[i] && got[i] == want[i]) i++;
        NameOk = got[i] == want[i];
    }
    *Key = &Answer;
    return Answer;
}
NTSTATUS ZwClose(HANDLE Key) { (void)Key; Closed++; return 0; }
int VmwCpuid(wh_u32 sig[3]) { (void)sig; return 0; }
void VmwIn(wh_u32 regs[WH_VMW_REGS]) { (void)regs; Ins++; }

void VmwHostStart(void);

static void start(NTSTATUS answer, int reaches, const char *what)
{
    wh_u32 regs[WH_VMW_REGS] = { 0 };
    int ok;

    Answer = answer;
    Ins = 0;
    VmwHostStart();
    ok = (wh_vmw_backdoor(regs) == WH_OK) == reaches && Ins == reaches && NameOk;
    if (!ok) Fails++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

int main(void)
{
    start(STATUS_OBJECT_NAME_NOT_FOUND, 1, "tools: without the service the port is reached");
    start(0, 0, "tools: with the service no access reaches the port");
    if (Closed != 1) { Fails++; printf("FAIL tools: the key is closed\n"); }
    start(STATUS_OBJECT_NAME_NOT_FOUND, 1, "tools: the next start decides anew");
    start(-3, 0, "tools: an answer that says nothing keeps the port closed");
    printf("%d failure(s)\n", Fails);
    return Fails != 0;
}
