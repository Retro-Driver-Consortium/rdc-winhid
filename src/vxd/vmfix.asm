; SPDX-License-Identifier: GPL-2.0-or-later
; The hook of record 0039, on the service VMOUSE.VXD cancels its report's
; event with: ESI = event handle, EDX = the caller's data.
        bits 32

%ifdef VMFIX_TEST
%macro INTSOFF 0
        call _test_cli
%endmacro
extern _test_cli
extern _test_service
%macro VMMCALL 1
        push dword %1
        call _test_service
        lea esp, [esp+4]
%endmacro
%else
%macro INTSOFF 0
        cli
%endmacro
%macro VMMCALL 1
        int 20h
        dd %1
%endmacro
%endif

VMFIX_SERVICE             equ 0001015Bh ; Cancel_Restricted_Event
SVC_Get_Cur_VM_Handle     equ 00010001h
SVC_Call_Priority_VM_Event equ 00010014h
BOOST                     equ 00400000h ; as VMOUSE queues: never run at once
PEF_FLAGS                 equ 9
COOKIE                    equ 564D4678h
SVC_Hook_Device_Service   equ 00010090h
SVC_Unhook_Device_Service equ 0001011Ch

extern _vmfix_filter
extern _vmfix_ret

%ifdef VMFIX_TEST
section .data
vmfix_next:     dd 0
section .text
%else
segment _LDATA public class=CODE use32 align=16
vmfix_next:     dd 0

segment _LTEXT public class=CODE use32 align=16
%endif

; The HOOK_PROC header of VMM.INC.
        align 4
vmfix_header:
        jmp short _vmfix_entry
        jmp dword [vmfix_next]
global _vmfix_entry
_vmfix_entry:
        pushfd
        push eax
        mov eax, [esp+8]                ; the return address
        cmp eax, [_vmfix_ret]
        pop eax
        jne .other
        INTSOFF                         ; to the end of VMM's claim of the node
        push eax
        push ecx
        push edx
        cld
        push edx                        ; data
        push esi                        ; handle
        push esi                        ; node
        push dword [esp+28]             ; return address
        call _vmfix_filter
        add esp, 16
        mov esi, eax
        pop edx
        pop ecx
        pop eax
        call dword [vmfix_next]
        popfd
        ret
.other: popfd
        jmp dword [vmfix_next]

; int vmfix_hook(void), int vmfix_unhook(void): nonzero on success.
global _vmfix_hook
_vmfix_hook:
        push ebx
        push esi
        push edi
        mov eax, VMFIX_SERVICE
        mov esi, _vmfix_entry
        VMMCALL SVC_Hook_Device_Service ; VMM writes the header's pointer
        jmp short vmfix_result

global _vmfix_unhook
_vmfix_unhook:
        push ebx
        push esi
        push edi
        mov eax, VMFIX_SERVICE
        mov esi, _vmfix_entry
        VMMCALL SVC_Unhook_Device_Service
vmfix_result:
        setnc al
        movzx eax, al
        pop edi
        pop esi
        pop ebx
        ret

; int vmfix_probe(void): one event queued and cancelled as VMOUSE does it.
; Nonzero when its procedure lies at the handle, its data at +4 and the run
; mark at +8. Interrupts are off, so the event cannot run.
global _vmfix_probe
_vmfix_probe:
        push ebx
        push esi
        push edi
        pushfd
        INTSOFF
        xor edi, edi
        VMMCALL SVC_Get_Cur_VM_Handle
        mov eax, BOOST
        mov ecx, PEF_FLAGS
        mov edx, COOKIE
        mov esi, probe_event
        VMMCALL SVC_Call_Priority_VM_Event
        test esi, esi
        jz .done
        xor ecx, ecx
        cmp dword [esi], probe_event
        jne .cancel
        cmp dword [esi+4], COOKIE
        jne .cancel
        test byte [esi+11], 80h
        jnz .cancel
        inc ecx
.cancel:
        push ecx
        push esi
        VMMCALL VMFIX_SERVICE
        pop esi
        pop ecx
        test byte [esi+11], 80h
        jz .done                        ; VMM has not marked it
        mov edi, ecx
.done:  mov eax, edi
        popfd
        pop edi
        pop esi
        pop ebx
        ret

probe_event:
        ret
