; SPDX-License-Identifier: GPL-2.0-or-later
;
; RDCUPAD.VXD (record 0037, section 5): the DDB, the control procedure and
; the routines registered with VJOYD. The work is in pad95.c. Everything is
; in locked segments, as VJOYD polls at interrupt time.
        bits 32

extern _Pad95Reset
extern _Pad95Table
extern _Pad95JoyId
extern _Pad95Poll
extern _Pad95Caps

%define VJOYD_REGISTER          04490000h       ; VJOYD (0449h), service 0
%define SYS_DYNAMIC_DEVICE_INIT 1Bh
%define SYS_DYNAMIC_DEVICE_EXIT 1Ch
%define PAD95_MSG               70000837h       ; XP_95_MSG of rdcupv95.h
%define CR_SUCCESS              0
%define CR_DEFAULT              1
%define CONFIG_START            1
%define CONFIG_REMOVE           4

segment _LTEXT public class=CODE use32 align=16
segment _LDATA public class=CODE use32 align=16

segment _LDATA
global PAD95_DDB
PAD95_DDB:
        dd 0                    ; next
        dw 0400h                ; SDK version: Windows 95 layout
        dw 0                    ; no device id: found by name
        db 1, 0                 ; version
        dw 0                    ; flags
        db 'RDCUPAD '           ; the name rdcupv95.c looks up
        dd 80000000h            ; undefined init order
        dd Control
        dd 0, 0                 ; V86 and PM API
        dd 0, 0                 ; API CS:IP
        dd 0                    ; reference data
        dd 0, 0                 ; no services
        dd 0                    ; no Win32 services
        dd 0x50726576           ; 'Prev'
        dd 80                   ; DDB size
        dd 0x52737631, 0x52737632, 0x52737633

segment _LTEXT

; EAX = message; the private one has the table in ESI.
Control:
        cmp eax, SYS_DYNAMIC_DEVICE_INIT
        je DeviceInit
        cmp eax, PAD95_MSG
        je TableMessage
        clc                     ; nothing to undo at exit: VJOYD unloads
        ret                     ; us and keeps no pointer of ours

DeviceInit:
        pushad
        cld
        call _Pad95Reset
        mov eax, PollRoutine
        mov ebx, ConfigRoutine
        mov ecx, CapsRoutine
        mov edx, JoyIdRoutine
        int 20h
        dd VJOYD_REGISTER
        popad
        clc
        ret

TableMessage:
        pushad
        pushfd
        cli
        cld
        push esi
        call _Pad95Table
        add esp, 4
        popfd
        popad
        clc
        ret

; int __stdcall (int type, JOYOEMPOLLDATA *)
PollRoutine:
        pushfd
        cli
        cld
        push dword [esp+12]
        push dword [esp+12]
        call _Pad95Poll
        add esp, 8
        popfd
        ret 8

; int __stdcall (int joyid, JOYOEMHWCAPS *)
CapsRoutine:
        pushfd
        cli
        cld
        push dword [esp+12]
        push dword [esp+12]
        call _Pad95Caps
        add esp, 8
        popfd
        ret 8

; int __stdcall (int joyid, BOOL inuse)
JoyIdRoutine:
        pushfd
        cli
        cld
        push dword [esp+12]
        push dword [esp+12]
        call _Pad95JoyId
        add esp, 8
        popfd
        ret 8

; CONFIGMG handler (cdecl): there are no resources to take, so start, stop,
; test and remove succeed; every other function gets the default.
ConfigRoutine:
        mov eax, [esp+4]
        sub eax, CONFIG_START
        cmp eax, CONFIG_REMOVE - CONFIG_START
        mov eax, CR_DEFAULT
        ja .done
        mov eax, CR_SUCCESS
.done:  ret
