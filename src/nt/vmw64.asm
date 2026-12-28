; SPDX-License-Identifier: GPL-2.0-or-later
;
; vmw64.asm - the x64 form of the two instruction sequences of vmwhost.c.

_TEXT   SEGMENT

; int VmwCpuid(wh_u32 sig[3]): every x64 processor has CPUID.
        PUBLIC  VmwCpuid
VmwCpuid PROC FRAME
        push    rbx
        .pushreg rbx
        .endprolog
        mov     r8, rcx
        mov     eax, 1
        cpuid
        test    ecx, 80000000h          ; a hypervisor is present
        jz      none
        mov     eax, 40000000h
        cpuid
        mov     dword ptr [r8], ebx
        mov     dword ptr [r8+4], ecx
        mov     dword ptr [r8+8], edx
        mov     eax, 1
        pop     rbx
        ret
none:
        xor     eax, eax
        pop     rbx
        ret
VmwCpuid ENDP

; void VmwIn(wh_u32 regs[6]): EAX, EBX, ECX, EDX, ESI, EDI in and out.
        PUBLIC  VmwIn
VmwIn   PROC FRAME
        push    rbx
        .pushreg rbx
        push    rsi
        .pushreg rsi
        push    rdi
        .pushreg rdi
        .endprolog
        mov     r8, rcx
        mov     eax, dword ptr [r8]
        mov     ebx, dword ptr [r8+4]
        mov     ecx, dword ptr [r8+8]
        mov     edx, dword ptr [r8+12]
        mov     esi, dword ptr [r8+16]
        mov     edi, dword ptr [r8+20]
        in      eax, dx
        mov     dword ptr [r8], eax
        mov     dword ptr [r8+4], ebx
        mov     dword ptr [r8+8], ecx
        mov     dword ptr [r8+12], edx
        mov     dword ptr [r8+16], esi
        mov     dword ptr [r8+20], edi
        pop     rdi
        pop     rsi
        pop     rbx
        ret
VmwIn   ENDP

_TEXT   ENDS
        END
