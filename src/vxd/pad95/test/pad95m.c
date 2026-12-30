/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Host test of the control procedure of RDCUPAD.VXD (pad95.asm), linked
 * here as a Win32 object and called through the DDB as the VMM calls it: the
 * two private messages reach their functions with what the sender put in the
 * registers (record 0037, sections 5 and 8.4).
 */
#include <stdio.h>
#include "rdcupv95.h"
#include "rdcuphpt.h"

extern unsigned char PAD95_DDB[];
#pragma aux PAD95_DDB "PAD95_DDB";

/* What pad95.asm calls; only the tables are reached from the messages. */
static const void *gotTable, *gotHid;
static XU32 gotBytes;
static int tables, hids;

void Pad95Table(const XP_BRIDGE *br) { gotTable = br; tables++; }
void Pad95HidTable(const XU8 *table, XU32 bytes) { gotHid = table; gotBytes = bytes; hids++; }
void Pad95Reset(void) { }
int Pad95JoyId(XU32 id, int used) { (void)id; (void)used; return 0; }
int Pad95Poll(int type, void *pd) { (void)type; (void)pd; return 0; }
int Pad95Caps(XU32 id, void *caps) { (void)id; (void)caps; return 0; }

/* The control procedure with EAX = message, ESI = table, EDX = bytes; its
 * carry flag, and whether the other registers came back. */
extern unsigned Send(void *proc, XU32 message, const void *table, XU32 bytes);
#pragma aux Send = \
    "push ebp" \
    "push ebx" \
    "push edi" \
    "mov ebx, 11111111h" \
    "mov edi, 22222222h" \
    "mov ebp, 33333333h" \
    "push ecx" \
    "push eax" \
    "push esi" \
    "push edx" \
    "mov ecx, 44444444h" \
    "call dword ptr [esp+12]" \
    "setc byte ptr [esp+12]" \
    "cmp edx, [esp]" \
    "jne bad" \
    "cmp esi, [esp+4]" \
    "jne bad" \
    "cmp eax, [esp+8]" \
    "jne bad" \
    "cmp ecx, 44444444h" \
    "jne bad" \
    "cmp ebx, 11111111h" \
    "jne bad" \
    "cmp edi, 22222222h" \
    "jne bad" \
    "cmp ebp, 33333333h" \
    "movzx ecx, byte ptr [esp+12]" \
    "je done" \
    "bad:" \
    "mov ecx, 2" \
    "done:" \
    "add esp, 16" \
    "pop edi" \
    "pop ebx" \
    "pop ebp" \
    parm [ecx] [eax] [esi] [edx] value [ecx] modify [eax edx esi];

/* The number the other repository sends. */
#if XP_95_HIDMSG != 0x70000838UL
#error XP_95_HIDMSG
#endif

static int bad, run;

#define CHECK(c) do { run++; if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    static const unsigned char a[4], b[4];
    void *control = *(void **)(PAD95_DDB + 24);

    CHECK(Send(control, XP_95_MSG, a, 7) == 0);
    CHECK(tables == 1 && gotTable == a && !hids);
    CHECK(Send(control, XP_95_HIDMSG, b, 272) == 0);
    CHECK(hids == 1 && gotHid == b && gotBytes == 272 && tables == 1);
    CHECK(Send(control, XP_95_HIDMSG + 1, a, 1) == 0 && hids == 1 && tables == 1);
    printf("pad95m: %d checks, %d failed\n", run, bad);
    return bad != 0;
}
