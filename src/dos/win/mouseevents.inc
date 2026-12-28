; SPDX-License-Identifier: GPL-2.0-or-later
%ifndef POINTER_LEVELS_DEFINED
%define POINTER_LEVELS_DEFINED
%define POINTER_VXD 1
%define POINTER_BIOS 2
%define POINTER_DISABLE 3

; Called with interrupts off so an IRQ cannot replace one route's level
; between combining the sources and updating the delivered level.
%macro merge_pointer_levels 0
        cmp ch, POINTER_VXD
        jne %%bios
        mov [vxd_buttons], cl
        or cl, [bios_buttons]
        jmp %%done
%%bios: cmp ch, POINTER_BIOS
        jne %%disable
        mov [bios_buttons], cl
        or cl, [vxd_buttons]
        jmp %%done
%%disable:
        cmp ch, POINTER_DISABLE
        jne %%done
        mov byte [bios_buttons], 0
        mov byte [vxd_buttons], 0
        xor cl, cl
%%done:
%endmacro
%define PENDING_CAPACITY 64
%define PENDING_BACK 1
%define PENDING_FORWARD 2
%define PENDING_MESSAGE 3
%define PENDING_TILT 4

%macro pending_storage 0
pending_q       times PENDING_CAPACITY db 0
pending_param   times PENDING_CAPACITY dw 0
pending_window  times PENDING_CAPACITY dw 0
pending_head    db 0
pending_n       db 0
pending_busy    db 0
pending_drops   dd 0
%endmacro
%endif

%ifndef POINTER_LEVELS_ONLY
deliver_vxd_pointer:
        mov ch, POINTER_VXD
        jmp deliver_pointer
deliver_bios_pointer:
        mov ch, POINTER_BIOS
        jmp deliver_pointer
deliver_disable_pointer:
        mov ch, POINTER_DISABLE
        jmp deliver_pointer

; AX status, BX/CX coordinates. USER can queue a combined button change
; at the old pointer position, so commit the movement separately first.
emit_mouse_events:
        mov dx, ax
        and dx, ~(SF_MOVEMENT | SF_ABSOLUTE)
        jz send_mouse_event
        test ax, SF_MOVEMENT
        jz send_mouse_event
        push dx
        and ax, SF_MOVEMENT | SF_ABSOLUTE
        call send_mouse_event
        pop ax
        xor bx, bx
        xor cx, cx
        jmp send_mouse_event

%ifdef PKG_HID
; Called with interrupts off. AL is the type, CX is the window, DX is wParam.
push_pending:
        push ebx
        movzx ebx, byte [pending_n]
        add bl, [pending_head]
        cmp byte [pending_n], 0
        jz .append
        cmp al, PENDING_MESSAGE
        je .tail
        cmp al, PENDING_TILT
        jne .append
.tail:
        push esi
        dec bl
        and bl, PENDING_CAPACITY - 1
        mov esi, ebx
        cmp [pending_window+ebx*2], cx
        jne .next
        cmp [pending_q+ebx], al
        je .merge
        ; Only the other axis may be passed to reach a matching entry.
        cmp byte [pending_q+ebx], PENDING_MESSAGE
        je .previous
        cmp byte [pending_q+ebx], PENDING_TILT
        jne .next
.previous:
        cmp byte [pending_n], 2
        jb .next
        dec bl
        and bl, PENDING_CAPACITY - 1
        cmp [pending_q+ebx], al
        jne .next
        cmp [pending_window+ebx*2], cx
        jne .next
.merge:
        push dx
        add dx, [pending_param+ebx*2]
        jo .split
        cmp dx, 8000h
        je .split
        test dx, dx
        jnz .store
        cmp ebx, esi
        jne .store
        dec byte [pending_n]
        jmp .merged
.store: mov [pending_param+ebx*2], dx
.merged:
        pop dx
        pop esi
        pop ebx
        ret
.split: pop dx
.next:  lea ebx, [esi+1]
        pop esi
.append:
        cmp byte [pending_n], PENDING_CAPACITY
        jae .full
        and bl, PENDING_CAPACITY - 1
        mov [pending_q+ebx], al
        shl bx, 1
        mov [pending_param+ebx], dx
        mov [pending_window+ebx], cx
        inc byte [pending_n]
        pop ebx
        ret
.full:  inc dword [pending_drops]       ; drop the newest entry
        pop ebx
        ret

; Called with interrupts off. AL is zero when there is no work.
take_pending:
        push ebx
        xor al, al
        cmp byte [pending_n], 0
        je .x
        movzx ebx, byte [pending_head]
        mov al, [pending_q+ebx]
        shl bx, 1
        mov dx, [pending_param+ebx]
        mov cx, [pending_window+ebx]
        inc byte [pending_head]
        and byte [pending_head], PENDING_CAPACITY - 1
        dec byte [pending_n]
.x:     pop ebx
        ret
%endif
%endif
