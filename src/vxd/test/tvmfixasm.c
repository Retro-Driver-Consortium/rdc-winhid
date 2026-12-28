/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Record 0039: the assembled hook (vmfix.asm with VMFIX_TEST) over a stand-in
   for VMM: what the service gets, what the caller keeps, and that interrupts
   are asked off on VMOUSE's path alone. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint32_t u32;
u32 vmfix_ret;                                  /* vmfix.c's, here the test's */
extern int vmfix_hook(void), vmfix_unhook(void), vmfix_probe(void);
extern void vmfix_entry(void);

static int failed, checks;
#define CHECK(x) do { checks++; if (!(x)) { failed++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

u32 seen_esi, seen_ebx, seen_edx, seen_calls, offs, service_id, service_hooks, fail_hook;
u32 f_ret, f_node, f_handle, f_data, f_calls;
static u32 answer;
/* The probe's VMM: the node it makes, and what may differ in it. */
u32 node[4], no_event, bad_proc, bad_data, bad_mark, keep_mark, queued, cancelled;
u32 q_eax, q_ecx, q_edx, cancel_esi;

u32 vmfix_filter(u32 ret, const u32 *node, u32 handle, u32 data)
{
    f_calls++;
    f_ret = ret; f_node = (u32)(uintptr_t)node; f_handle = handle; f_data = data;
    return answer;
}

/* VMM: the cancel service; CF of the hook services; cli. */
__asm__(
    ".text\n"
    "service: movl %esi,seen_esi; movl %ebx,seen_ebx; movl %edx,seen_edx; incl seen_calls; ret\n"
    ".globl test_cli\n"
    "test_cli: incl offs; ret\n"
    ".globl test_service\n"
    "test_service: cmpl $0x10001,4(%esp); jne 1f; movl $0x1234,%ebx; ret\n"
    "1: cmpl $0x10014,4(%esp); jne 4f; incl queued; movl %eax,q_eax; movl %ecx,q_ecx; movl %edx,q_edx;\n"
    "  cmpl $0,no_event; je 2f; xorl %esi,%esi; ret\n"
    "2: movl %esi,%eax; addl bad_proc,%eax; movl %eax,node; movl %edx,%eax; addl bad_data,%eax; movl %eax,node+4;\n"
    "  movl bad_mark,%eax; movl %eax,node+8; movl $node,%esi; ret\n"
    "4: cmpl $0x1015b,4(%esp); jne 5f; incl cancelled; movl %esi,cancel_esi;\n"
    "  cmpl $0,keep_mark; jne 3f; orl $0x80000000,node+8; 3: xorl %esi,%esi; ret\n"
    "5: movl 4(%esp),%ecx; movl %ecx,service_id; incl service_hooks;\n"
    "  cmpl $0x10090,%ecx; jne 6f; movl $service,vmfix_next\n"
    "6: cmpl $1,fail_hook; cmc; ret\n"
    /* u32 call_cancel(u32 *regs): eax ebx ecx edx esi edi, then flags out */
    ".globl call_cancel\n"
    "call_cancel: pushl %ebp; movl %esp,%ebp; pushl %ebx; pushl %esi; pushl %edi;\n"
    "  movl 8(%ebp),%edi; movl 0(%edi),%eax; movl 4(%edi),%ebx; movl 8(%edi),%ecx;\n"
    "  movl 12(%edi),%edx; movl 16(%edi),%esi; stc; call vmfix_entry\n"
    ".globl after_call\n"
    "after_call: movl 8(%ebp),%edi; movl %eax,0(%edi); movl %ebx,4(%edi); movl %ecx,8(%edi);\n"
    "  movl %edx,12(%edi); movl %esi,16(%edi); setc %al; movzbl %al,%eax;\n"
    "  popl %edi; popl %esi; popl %ebx; popl %ebp; ret\n");
extern u32 call_cancel(u32 *regs);
extern char after_call[];
extern u32 vmfix_next;

int main(void)
{
    u32 r[5], carry;

    fail_hook = 1;
    CHECK(!vmfix_hook());
    fail_hook = 0;
    CHECK(vmfix_hook() && service_id == 0x10090);
    {   /* HOOK_PROC: jmp short over jmp [next], which VMM looks for */
        const unsigned char *h = (const unsigned char *)(uintptr_t)vmfix_entry - 8;
        u32 at;
        memcpy(&at, h + 4, 4);
        CHECK(h[0] == 0xEB && h[1] == 0x06 && h[2] == 0xFF && h[3] == 0x25 &&
              at == (u32)(uintptr_t)&vmfix_next);
    }

    vmfix_ret = (u32)(uintptr_t)after_call;
    r[0] = 1; r[1] = 2; r[2] = 3; r[3] = 4; r[4] = 0x5000;
    answer = 0;
    carry = call_cancel(r);
    CHECK(f_calls == 1 && f_ret == vmfix_ret && f_node == 0x5000 && f_handle == 0x5000 && f_data == 4);
    CHECK(seen_calls == 1 && seen_esi == 0 && seen_ebx == 2 && seen_edx == 4);
    CHECK(offs == 1 && carry == 1);
    CHECK(r[0] == 1 && r[1] == 2 && r[2] == 3 && r[3] == 4 && r[4] == 0);

    r[4] = 0x6000; answer = 0x6000;
    call_cancel(r);
    CHECK(seen_calls == 2 && seen_esi == 0x6000 && offs == 2);

    vmfix_ret++;                                /* another caller */
    r[4] = 0x7000; answer = 0;
    carry = call_cancel(r);
    CHECK(f_calls == 2 && seen_calls == 3 && seen_esi == 0x7000 && offs == 2 && carry == 1);
    CHECK(r[0] == 1 && r[1] == 2 && r[2] == 3 && r[3] == 4 && r[4] == 0x7000);

    CHECK(vmfix_unhook() && service_id == 0x1011C);

    offs = 0;
    CHECK(vmfix_probe());
    CHECK(queued == 1 && cancelled == 1 && offs == 1 && cancel_esi == (u32)(uintptr_t)node);
    CHECK(q_eax == 0x400000 && q_ecx == 9 && q_edx == 0x564D4678);
    no_event = 1;
    CHECK(!vmfix_probe() && cancelled == 1);
    no_event = 0;
    bad_proc = 4;                                   /* and it is cancelled all the same */
    CHECK(!vmfix_probe() && cancelled == 2);
    bad_proc = 0; bad_data = 4;
    CHECK(!vmfix_probe() && cancelled == 3);
    bad_data = 0; bad_mark = 0x80000000;
    CHECK(!vmfix_probe() && cancelled == 4);
    bad_mark = 0; keep_mark = 1;
    CHECK(!vmfix_probe() && cancelled == 5);
    keep_mark = 0;
    CHECK(vmfix_probe());
    printf("vmfix asm: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
