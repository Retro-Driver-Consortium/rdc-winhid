; SPDX-License-Identifier: GPL-2.0-or-later
%define PKG_HID 1
segment _TEXT public class=CODE use32
%include "twinevents-constants.inc"
extern _capture_notice
extern _capture_unregister

; int __cdecl capture_mouse_events(unsigned status, unsigned x, unsigned y,
;                                  struct mouse_event *trace)
global _capture_mouse_events
_capture_mouse_events:
        pushad
        mov eax, [esp+36]
        mov ebx, [esp+40]
        mov ecx, [esp+44]
        mov edi, [esp+48]
        xor esi, esi
        call emit_mouse_events
        mov [esp+28], esi
        popad
        ret

%include "mouseevents.inc"

send_mouse_event:
        cmp byte [fixture_delivery], 0
        je .trace
        mov edx, 1000h
        movzx eax, ax
        jmp fixture_notice
.trace:
        mov [edi], ax
        mov [edi+2], bx
        mov [edi+4], cx
        add edi, 6
        inc esi
        ; USER may overwrite the input registers.
        xor eax, eax
        xor ebx, ebx
        xor ecx, ecx
        xor edx, edx
        ret

segment _DATA public class=DATA use32
bios_buttons db 0
vxd_buttons db 0
enabled db 0
enhanced db 1
ps2_waiting db 0
ps2_recovering db 0
ps2vxd db 0
ps2bios db 1
dosmouse db 0
vmd_entry dd 0
bios_flag db 0
bios_stat db 0
fixture_status db 0
bios_x db 0
bios_y db 0
mplex db 0
vxd_entry dd 0
combined db 0
fixture_opcode db 0
fixture_pmode db 0
fixture_active db 0
fixture_version db 0
fixture_disabling db 0
fixture_reporting db 0
fixture_sequence db 0
fixture_vectors db 0
fixture_stack dd 0
fixture_calls:
fixture_probes db 0
fixture_enables db 0
fixture_resets db 0
        db 0
rmregs times 50 db 0
        pending_storage
fixture_delivery db 0
fixture_reported_drops dd 0
last_buttons db 0
absmode db 0
as_on db 0
as_x dw 0
as_y dw 0
wopts db 0
mid_ww db 0
swallow db 0
win4 db 1
event_proc dd 0
hwnd_wheel dw 1
postmsg dd 10000h
keybd_ev dd 10000h

segment _TEXT
global _capture_pointer_level
_capture_pointer_level:
        pushad
        mov [fixture_stack], esp
        mov byte [fixture_delivery], 0
        mov ecx, [esp+36]
        xor edi, edi
        cmp ch, POINTER_VXD
        je .vxd
        cmp ch, POINTER_BIOS
        je .bios
        mov byte [fixture_sequence], 0
        mov al, [ps2bios]
        mov [fixture_active], al
        mov byte [fixture_disabling], 1
        mov dword [fixture_calls], 0
        push es
        call Disable
        pop es
        jmp .done
.vxd:   mov byte [enabled], 1
        call MouseCallback
        jmp .done
.bios:  mov byte [enabled], 1
        mov byte [ps2bios], 1
        mov [fixture_status], cl
        call Irq12
.done:  movzx eax, byte [combined]
        mov [esp+28], eax
        popad
        ret

global _capture_dos_restart
_capture_dos_restart:
        pushad
        mov [fixture_stack], esp
        mov eax, [esp+36]
        mov [fixture_active], al
        mov eax, [esp+40]
        mov [fixture_opcode], al
        mov eax, [esp+44]
        mov [fixture_pmode], al
        mov eax, [esp+48]
        mov [fixture_version], al
        mov eax, [esp+52]
        shl eax, 16
        mov [vxd_entry], eax
        mov byte [enabled], 1
        mov byte [ps2bios], 0
        mov byte [fixture_reporting], 0
        mov byte [fixture_disabling], 0
        mov byte [fixture_sequence], 0
        mov byte [fixture_vectors], 0
        mov dword [fixture_calls], 0
        mov dword [rmregs+10h], -1
        mov dword [rmregs+1Ch], -1
        push es
        call bios_ps2_enable
        mov al, [fixture_active]
        cmp [fixture_vectors], al
        jne fixture_bad_call
        cmp [ps2bios], al
        jne fixture_bad_call
        mov byte [fixture_disabling], 1
        call Disable
        movzx esi, byte [fixture_sequence]
        call Disable
        movzx eax, byte [fixture_sequence]
        cmp eax, esi
        jne fixture_bad_call
        pop es
        cmp byte [dosmouse], 0
        jne fixture_bad_call
        mov eax, [fixture_calls]
        mov [esp+28], eax
        popad
        ret

; Drive the production MouseCallback and notification code on a flat stack.
global _capture_delivery
_capture_delivery:
        pushad
        mov byte [fixture_delivery], 1
        mov eax, [esp+36]
        xor ebx, ebx
        mov ecx, [esp+40]
        mov edx, [esp+44]
        mov esi, [esp+48]
        mov edi, [esp+52]
        call MouseCallback
        movzx eax, ah
        mov [esp+28], eax
        popad
        ret

global _capture_setup
_capture_setup:
        mov byte [enabled], 1
        mov byte [vxd_buttons], 0
        mov byte [bios_buttons], 0
        mov byte [last_buttons], 0
        mov byte [swallow], 0
        mov byte [mid_ww], 0
        mov byte [wopts], WO_XBUTTONS | WO_MIDDLE
        mov al, [esp+4]
        mov [as_on], al
        push dword 10000h              ; nonzero Mouse_Event segment
        call Enable
        ret

global _capture_drops
_capture_drops:
        mov eax, [pending_drops]
        ret

; Disable alone, as a repeated call after the driver is disabled.
global _capture_disable
_capture_disable:
        pushad
        mov [fixture_stack], esp
        push es
        call Disable
        pop es
        popad
        ret

global _capture_head
_capture_head:
        movzx eax, byte [pending_head]
        ret

global _capture_set_busy
_capture_set_busy:
        mov byte [pending_busy], 1
        ret

global _capture_reported_drops
_capture_reported_drops:
        mov eax, [fixture_reported_drops]
        ret

global _capture_window
_capture_window:
        mov ax, [esp+4]
        mov [hwnd_wheel], ax
        ret

fixture_key_event:
        movzx eax, ax
        mov edx, 1001h
        jmp fixture_notice

fixture_post_message:
        movzx eax, word [esp+8]        ; wParam after the two lParam words
        movzx edx, word [esp+10]       ; message
        call fixture_notice
        ret 10

fixture_notice:
        pushad
        push eax
        push edx
        call _capture_notice
        add esp, 8
        popad
        ret

deliver_pointer:
        cmp byte [fixture_delivery], 0
        jne fixture_deliver_pointer
        cmp ch, POINTER_DISABLE
        jne .merge
        mov al, [fixture_active]
        add al, al
        inc al
        add al, [fixture_enables]
        add al, [fixture_resets]
        cmp [fixture_sequence], al
        jne fixture_bad_call
        inc byte [fixture_sequence]
.merge: merge_pointer_levels
        mov [combined], cl
        ret

fixture_bios:
        movzx eax, byte [fixture_status]
        push eax
        push dword 0
        push dword 0
        call BiosCallback
        add esp, 12
        ret 4

unhook74:
unhook08:
hook74:
mbox_register:
        ret

ps2_reset:
        cmp word [vxd_entry+2], 0
        jne fixture_bad_call
        jmp fixture_hardware_release

fixture_unregister:
        cmp ax, 2
        jne fixture_bad_call
        cmp word [vxd_entry+2], 0
        je fixture_bad_call
        cmp di, HID_PM_MOUSE_KEYS
        jne fixture_bad_call
        mov [fixture_reported_drops], ecx
        pushad                          ; a raised call may nest into AX=2
        call _capture_unregister
        popad
fixture_hardware_release:
        mov al, [fixture_active]
        add al, al
        cmp [fixture_sequence], al
        jne fixture_bad_call
        inc byte [fixture_sequence]
        ret

i15:
        cmp byte [fixture_disabling], 0
        je .enable
        inc byte [fixture_sequence]
        cmp byte [fixture_sequence], 1
        jne .clear
        cmp ax, 0C200h
        jne fixture_bad_call
        test bh, bh
        jnz fixture_bad_call
        ret
.clear: cmp byte [fixture_sequence], 2
        jne fixture_bad_call
        cmp ax, 0C207h
        jne fixture_bad_call
        mov ax, es
        or ax, bx
        jnz fixture_bad_call
        ret
.enable:
        cmp ax, 0C200h
        jne .ok
        cmp bh, 1
        jne fixture_bad_call
        mov byte [fixture_reporting], 1
.ok:    clc
        ret

fixture_int11:
        mov al, [fixture_active]
        shl al, 2
        ret

fixture_int2F:
        cmp ax, 1684h
        jne fixture_bad_call
        ret

fixture_vector_query:
        cmp byte [fixture_disabling], 0
        jne fixture_bad_call
        cmp byte [fixture_reporting], 1
        jne fixture_bad_call
        inc byte [fixture_vectors]
        ret

fixture_win_flags:
        mov al, [fixture_pmode]
        ret

fixture_int21:
        cmp byte [fixture_pmode], 0
        jne fixture_bad_call
        cmp ax, 3533h
        jne fixture_bad_call
        call fixture_vector_query
        xor ebx, ebx
        cmp byte [fixture_opcode], 0
        je .null
        push ds
        pop es
        ret
.null:  mov es, bx
        ret

fixture_int31:
        cmp byte [fixture_pmode], 1
        jne fixture_bad_call
        cmp ax, 0200h
        je .vector
        cmp ax, 0002h
        je .segment
        cmp ax, 0300h
        jne fixture_bad_call
        cmp bx, 33h
        jne fixture_bad_call
        test cx, cx
        jnz fixture_bad_call
        cmp edi, rmregs
        jne fixture_bad_call
        mov dx, [rmregs+1Ch]
        mov word [rmregs+1Ch], 0
        mov ecx, 25
        xor ax, ax
        repe scasw
        jne fixture_bad_call
        mov ax, dx
        xor bx, bx
        call fixture_mouse_function
        mov [rmregs+1Ch], ax
        mov [rmregs+10h], bx
        setc byte [rmregs+20h]
        cmp byte [fixture_version], 0FFh
        jne .simulated
        cmp byte [fixture_disabling], 0
        jne .simulated
        mov byte [rmregs+20h], 0      ; carry comes from the host alone
        stc
        ret
.simulated:
        clc
        ret
.vector:
        cmp bl, 33h
        jne fixture_bad_call
        call fixture_vector_query
        xor cx, cx
        xor dx, dx
        cmp byte [fixture_opcode], 0
        je .done
        mov cx, 1234h
.done:  clc
        ret
.segment:
        cmp bx, 1234h
        jne fixture_bad_call
        mov ax, ds
        clc
        ret

fixture_int33:
        cmp byte [fixture_pmode], 0
        jne fixture_bad_call
        test bx, bx
        jnz fixture_bad_call
        test cx, cx
        jnz fixture_bad_call
        test dx, dx
        jnz fixture_bad_call
fixture_mouse_function:
        cmp byte [fixture_disabling], 0
        je .version
        mov dl, [fixture_active]
        add dl, dl
        inc dl
        cmp [fixture_sequence], dl
        jne fixture_bad_call
        inc byte [fixture_sequence]
        cmp ax, 0020h
        je .enable
        test ax, ax
        jnz fixture_bad_call
        inc byte [fixture_resets]
        clc
        ret
.enable:
        inc byte [fixture_enables]
        clc
        ret
.version:
        cmp byte [fixture_vectors], 1
        jne fixture_bad_call
        cmp ax, 0024h
        jne fixture_bad_call
        inc byte [fixture_probes]
        mov bh, [fixture_version]
        cmp bh, 0FDh
        je .unsupported
        ja .failed
        clc
        ret
.unsupported:
        mov ax, 0FFFFh
        clc
        ret
.failed:
        stc
        ret

fixture_bad_call:
        mov esp, [fixture_stack]
        push ds
        pop es
        mov dword [esp+28], -1
        popad
        ret

%include "hidid.inc"
%define HOST_MOUSE_PS2_READY HID_MOUSE_PS2_READY
%include "twinevents-entries.inc"

; Irq12's direct 8042 branch requires I/O privileges.
Irq12Direct:
        jmp fixture_bad_call
