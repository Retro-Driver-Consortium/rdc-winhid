; winmouse.asm - PLATMOU.DRV: Windows 3.x and 95/98/ME mouse driver for the PS/2 mouse with
; wheel, back / forward buttons and autoscroll support
; OLDWIN: PLATMO12.DRV, the same driver for Windows 1.x/2.x (real mode; linked into
;   WIN100.BIN / WIN200.BIN by PLATINST): no GetWinFlags (Windows 3.0), and USER's
;   PostMessage / keybd_event are not used (no PLATWHL there, keybd_event is Windows 3.0).
;
; 386 enhanced mode (and Windows 95/98/ME): PLAT.386 / PLAT.VXD calls MouseCallback through
;   nested execution with AX = delta X, BX = delta Y, CL = buttons, CH = previous buttons,
;   DX = wheel, SI = tilt. The VxD drives the PS/2 mouse itself (IntelliMouse Explorer: wheel
;   and buttons 4 and 5) unless it was told not to (/NOPS2); then a real PS/2 mouse is driven
;   through the INT 15h pointing device BIOS like the original MOUSE.DRV (no wheel on that path).
; standard and real mode: read the DOS resident's pointer mailbox on each timer tick.
;   The packaged driver leaves the 8042 to RDCHDRV.SYS when it binds to that mailbox.
;   Without a resident, drive the PS/2 mouse directly through the 8042.
; Buttons: bit 0 left, 1 right, 2 middle, 3 back (4th), 4 forward (5th). Wheel and tilt are
;   posted to the window registered with SetWheelWindow (PLATWHL.EXE). Back and forward are
;   typed as Alt+Left / Alt+Right. The middle button goes to Windows 95/98/ME as such, or to
;   PLATWHL when it asked for it (autoscroll); during autoscroll (AutoScroll) the motion moves
;   an offset PLATWHL reads instead of the cursor, and a click ends it.

        bits 16

; A section that must not be interrupted: INTS_OFF ... INTS_BACK. Under
; Windows 95, 98 and Me this code runs without the right to change the
; interrupt flag: POPF leaves interrupts off after CLI. INTS_OFF puts the
; virtual interrupt state (DPMI 0900h) into the IF bit of the flags word it
; saves, and INTS_BACK turns interrupts on or off again as they were.
%macro INTS_OFF 0
        pushf
%ifdef PKG_HID
        push ax
        smsw ax
        test al, 1                      ; real mode: no DPMI, PUSHF is true
        jz %%real
        mov ax, 0900h
        int 31h                         ; AL = 1: interrupts were on
        shl al, 1
        push bp
        mov bp, sp
        and byte [bp+5], 0FDh
        or [bp+5], al
        pop bp
%%real: pop ax
%endif
        cli
%endmacro

; The top of the stack is the word INTS_OFF saved.
%macro INTS_BACK 0
%ifdef PKG_HID
        push bp
        mov bp, sp
        test byte [bp+3], 2
        pop bp
        jz %%off
        popf
        sti
        jmp short %%done
%%off:  popf
        cli
%%done:
%else
        popf
%endif
%endmacro

segment _TEXT public class=CODE use16
segment _DATA public class=DATA use16
group DGROUP _DATA

extern GetModuleHandle
extern GetProcAddress
%ifndef OLDWIN
extern GetWinFlags
%endif

extern GetVersion

%include "platid.inc"
%ifdef PKG_HID
%include "hidid.inc"
; Match RDCHDRV.SYS's INT 2Fh answer and rdchring.h's mailbox latch.
HOST_MX_BX      equ 'RD'
HOST_MX_CX      equ 'CH'
RDCH_MB_UNREAD  equ 80h
RDCH_MB_WHEEL4  equ 1
RDCH_MB_AUXWIN  equ 2
RDCH_MB_REGISTER equ 4
%define HOST_VXD_ID HID_VXD_ID
%define HOST_PM_MOUSE_ASYNC HID_PM_MOUSE_ASYNC
%define HOST_PM_MOUSE_PENDING HID_PM_MOUSE_PENDING
%define HOST_MOUSE_PS2_READY HID_MOUSE_PS2_READY
%else
%define HOST_MX_BX PLAT_MX_BX
%define HOST_MX_CX PLAT_MX_CX
%define HOST_VXD_ID PLAT_VXD_ID
%define HOST_PM_MOUSE_ASYNC PLAT_PM_MOUSE_ASYNC
%define HOST_PM_MOUSE_PENDING PLAT_PM_MOUSE_PENDING
%define HOST_MOUSE_PS2_READY PLAT_MOUSE_PS2_READY
%endif
CBX_MODE         equ 2048                        ; mode byte after the control block
WM_PLATWHL       equ 0400h + 3D3h
WM_PLATTILT      equ 0400h + 3D4h
WM_PLATMBUTTON   equ 0400h + 3D5h                ; wParam 1 middle button pressed, 0 released
WM_PLATASEND     equ 0400h + 3D6h                ; a click ended autoscroll

SF_MOVEMENT     equ 0001h
SF_B1_DOWN      equ 0002h
SF_B1_UP        equ 0004h
SF_B2_DOWN      equ 0008h
SF_B2_UP        equ 0010h
SF_B3_DOWN      equ 0020h                       ; Windows 95/98/ME
SF_B3_UP        equ 0040h
SF_ABSOLUTE     equ 8000h                       ; BX, CX: normalized 0..65535

WO_XBUTTONS     equ 01h                         ; SetWheelOptions: back / forward keys
WO_MIDDLE       equ 02h                         ; middle button to PLATWHL (autoscroll)

VK_MENU         equ 12h
VK_LEFT         equ 25h
VK_RIGHT        equ 27h

segment _DATA
event_proc      dd 0
vmd_entry       dd 0
vxd_entry       dd 0
old74           dd 0
hwnd_wheel      dw 0
postmsg         dd 0
user_name       db 'USER', 0
enabled         db 0
enhanced        db 0
pkt             db 0, 0, 0, 0
pktlen          db 0
pktneed         db 3
last_buttons    db 0
bios_buttons    db 0
vxd_buttons     db 0
absmode         db 0                    ; deliver: AX/BX are an absolute position
swap            db 0
ps2id           db 0FFh                 ; 0FFh: no real PS/2 mouse
hooked          db 0
hooked08        db 0
in_timer        db 0
latch           db 0
%ifndef PKG_HID
last_seq        db 0
%endif
mplex           db 0                    ; DOS resident's INT 2Fh id (0: not found)
cb_sel          dw 0
cb_off          dw 0
old08           dd 0
rmregs          times 50 db 0
ps2bios         db 0
dosmouse        db 0                    ; 0: absent, 1: old, 2: version 6.0 or later
bios_flag       db 0
bios_stat       db 0
bios_x          db 0
bios_y          db 0
imps_seq        db 0F3h, 200, 0F3h, 100, 0F3h, 80, 0
imex_seq        db 0F3h, 200, 0F3h, 200, 0F3h, 80, 0
imex            db 0                    ; PS/2: IntelliMouse Explorer packets (buttons 4 and 5)
%ifdef PKG_HID
ps2_recovering   db 0
%endif
ps2vxd          db 0                    ; enhanced mode: PLAT.386 drives the PS/2 mouse
%ifndef OLDWIN
ps2_waiting     db 0                    ; PLAT.VXD will report the result after the attempt
%endif
win4            db 0FFh                 ; Windows 95/98/ME (0FFh: not checked yet)
wopts           db WO_XBUTTONS          ; SetWheelOptions
keybd_ev        dd 0                    ; USER.keybd_event
mid_ww          db 0                    ; the middle button press went to PLATWHL
as_on           db 0                    ; autoscroll running
as_x            dw 0                    ; motion since autoscroll started
as_y            dw 0
swallow         db 0                    ; buttons whose release is not delivered
ev_dx           dw 0
ev_dy           dw 0
ev_flags        dw 0
ev_btn          db 0
ev_chg          db 0
%define POINTER_LEVELS_ONLY
%include "mouseevents.inc"
%undef POINTER_LEVELS_ONLY
%ifdef PKG_HID
        pending_storage
%endif

segment _TEXT

; ---------------------------------------------------------------------------
; DLL entry: DI = hInstance, DS = data segment
global LibEntry
LibEntry:
..start:
        mov ax, 1
        retf

; int FAR PASCAL WEP(int)
global WEP
WEP:
        mov ax, 1
        retf 2

; DS = DGROUP: win4 = 1 on Windows 95/98/ME (GetVersion 3.95 and later)
chk_win4:
        cmp byte [win4], 0FFh
        jne .x
        push ax
        push bx
        push cx
        push dx
        push es
        call far GetVersion
        mov byte [win4], 0
        cmp al, 3
        ja .y
        jb .r
        cmp ah, 95
        jb .r
.y:     mov byte [win4], 1
.r:     pop es
        pop dx
        pop cx
        pop bx
        pop ax
.x:     ret

; int FAR PASCAL Inquire(LPMOUSEINFO)
global Inquire
Inquire:
        push bp
        mov bp, sp
        push ds
        push di
        mov ax, DGROUP
        mov ds, ax
        call chk_win4
        cld
        les di, [bp+6]
        mov al, 1                       ; msExists
        stosb
        mov al, 0FFh                    ; msRelative
        stosb
        mov ax, 2                       ; msNumButtons: 3 where Windows knows the middle button
        add al, [win4]
        stosw
        mov ax, 125                     ; msRate
        stosw
        mov ax, 2                       ; thresholds
        stosw
        stosw
        xor ax, ax                      ; resolution
        stosw
        stosw
        mov ax, 14
        pop di
        pop ds
        pop bp
        retf 4

; void FAR PASCAL Enable(FARPROC lpEventProc)
global Enable
Enable:
        push bp
        mov bp, sp
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        cli
        mov ax, [bp+6]
        mov [event_proc], ax
        mov ax, [bp+8]
        mov [event_proc+2], ax
%ifdef PKG_HID
        mov byte [pending_head], 0
        mov byte [pending_n], 0
        mov byte [pending_busy], 0      ; no reservation survives Disable
        mov dword [pending_drops], 0
%endif
        sti
        cmp byte [enabled], 0
%ifdef OLDWIN
        jne .done
%else
        je .first
        cmp byte [win4], 1              ; enabled again: USER's procedure may be another
        jne .done
        cmp byte [enhanced], 0
        je .done
        mov cx, [event_proc+2]
        mov dx, [event_proc]
        call vmd_callback
        jmp .done
.first:
%endif
        call chk_win4
        call resolve_user
        mov ax, 1600h                   ; enhanced mode?
        int 2Fh
        test al, 7Fh
        jz .standard
        mov byte [enhanced], 1
        mov byte [ps2vxd], 0
%ifdef PKG_HID
        mov byte [ps2_recovering], 0
%endif
        mov word [vxd_entry+2], 0
        mov ax, 1684h
        mov bx, HOST_VXD_ID
        xor di, di
        mov es, di
        int 2Fh
        mov ax, es
        or ax, di
        jz .bios
        mov [vxd_entry], di
        mov [vxd_entry+2], es
        mov ax, 1                       ; register before choosing the PS/2 path
        mov cx, cs
        mov dx, MouseCallback
%ifdef PKG_HID
        mov di, HID_PM_MOUSE_KEYS       ; raised calls are answered in AH
%endif
%ifndef OLDWIN
        mov byte [ps2_waiting], 1
        mov bx, HOST_PM_MOUSE_ASYNC
.register:
%endif
        call far [vxd_entry]
%ifndef OLDWIN
        cmp ax, HOST_PM_MOUSE_PENDING
        je .enh_done
        mov byte [ps2_waiting], 0
%endif
        mov ax, 4                       ; PS/2 state after registration and IRQ reclaim
        xor bx, bx
        call far [vxd_entry]
%ifdef PKG_HID
        test bl, HID_PS2_LEAVE_ALONE
        jnz .enh_done
%endif
        test ax, ax
        jnz .bios
        test bl, 1
        jz .bios
        mov byte [ps2vxd], 1
        jmp .enh_done
.bios:  call bios_ps2_enable            ; PS/2 remains available through the BIOS
.enh_done:
%ifndef OLDWIN
        cmp byte [win4], 1
        jne .unasked
        mov cx, [event_proc+2]
        mov dx, [event_proc]
        call vmd_callback
.unasked:
%endif
        mov byte [enabled], 1
        jmp .done
.standard:
        mov byte [enhanced], 0
        call find_mplex
%ifdef PKG_HID
        jc .no_registration
        cmp byte [mplex], 0
        je .ps2
        call mbox_setup
        jc .no_registration
        ; The resident delivers ring pointers even without its own aux decoder.
        mov byte [ps2id], 0FFh
        mov bl, RDCH_MB_REGISTER | RDCH_MB_WHEEL4 | RDCH_MB_AUXWIN
        call mbox_register
        jc .no_registration
        mov byte [last_buttons], 0
        call hook08
        mov es, [cb_sel]
        mov bx, [cb_off]
        test byte [es:bx+CBX_MODE], 1
        jnz .nombox
        jmp .ps2
.no_registration:
        mov byte [ps2id], 0FFh
        mov byte [mplex], 0
        mov word [cb_sel], 0
        jmp .nombox
.ps2:   call ps2_setup
        call hook74
%else
        call mbox_setup
        jc .ps2
        ; a PS/2 touchpad PLATDRV.SYS drives in its own protocol: its motion comes through the
        ; mailbox too, the 8042 is left alone
        mov es, [cb_sel]
        mov bx, [cb_off]
        test byte [es:bx+CBX_MODE], 1
        jnz .mbox
.ps2:   call ps2_setup
        call hook74
        cmp word [cb_sel], 0
        je .nombox
.mbox:  call hook08
        mov ah, [mplex]
        mov al, 03h
        mov bl, 4
        int 2Fh
%endif
.nombox:
        mov byte [enabled], 1
.done:
        pop di
        pop si
        pop ds
        pop bp
        retf 4

%ifndef OLDWIN
; Windows 98 and Me: at every start USER asks VMOUSE whether the mouse driver
; gave it USER's event procedure (its API, function 103h, VMD.INC), and on a
; "no" rewrites [386Enh] mouse= and restarts. Function 3 gives it, as Windows'
; own MOUSE.DRV does, and with 0:0 takes it back; USB mice reach USER through
; it. Before VMOUSE 4.00 nothing asks. CX:DX = the procedure or 0:0.
vmd_callback:
        pusha
        push ds
        push es
        push cx
        push dx
        xor di, di
        mov es, di
        mov ax, 1684h
        mov bx, 000Ch
        int 2Fh
        mov ax, es
        or ax, di
        jz .none
        mov [vmd_entry], di
        mov [vmd_entry+2], es
        xor ax, ax                      ; version in AX
        call far [vmd_entry]
        cmp ax, 0400h
        jb .none
        pop dx
        pop cx
        mov ax, 3
        call far [vmd_entry]
        jmp .x
.none:  pop dx
        pop cx
.x:     pop es
        pop ds
        popa
        ret
%endif

; INT 15h pointing device call with retries on transmission errors. AX, BX as for INT 15h.
i15:
        push cx
        mov cx, 20
.r:     push ax
        push bx
        int 15h
        pop bx
        jnc .ok
        cmp ah, 4                       ; transmission error: retry
        pop ax
        jne .f
        loop .r
.f:     stc
        pop cx
        ret
.ok:    pop ax
        pop cx
        ret

; enhanced mode: enable a real PS/2 mouse through the BIOS and tell VMD about it
bios_ps2_enable:
        int 11h
        test al, 04h                    ; pointing device installed?
        jz .x
        mov ax, 0C205h                  ; initialize, 3-byte packets
        mov bh, 3
        call i15
        jc .x
        mov ax, 0C201h                  ; reset
        call i15
        jc .x
        mov ax, 0C203h                  ; resolution 8 counts/mm
        mov bh, 3
        call i15
        mov ax, 0C207h                  ; install our handler
        push cs
        pop es
        mov bx, BiosCallback
        call i15
        jc .x
        mov ax, 0C206h                  ; 1:1 scaling
        mov bh, 1
        call i15
        mov ax, 0C202h                  ; 100 reports per second
        mov bh, 5
        call i15
        mov ax, 0C200h                  ; enable
        mov bh, 1
        call i15
        jc .x
        mov byte [ps2bios], 1
        call dos_mouse_probe
        mov byte [bios_flag], 0
        call hook74
        ; VMD: mouse type PS/2 on vector 74h, so IRQ 12 is routed to the system VM
        xor di, di
        mov es, di
        mov ax, 1684h
        mov bx, 000Ch
        int 2Fh
        mov ax, es
        or ax, di
        jz .x
        mov [vmd_entry], di
        mov [vmd_entry+2], es
        mov ax, 100h
        mov bx, 7404h
        call far [vmd_entry]
.x:     ret

bios_ps2_disable:
        cmp byte [ps2bios], 0
        je .x
        mov ax, 0C200h
        xor bh, bh
        call i15
        mov ax, 0C207h
        xor bx, bx
        mov es, bx
        call i15
        mov byte [ps2bios], 0
.x:     ret

dos_mouse_probe:
        mov byte [dosmouse], 0
        pusha
        push ds
        push es
%ifndef OLDWIN
        call far GetWinFlags
        test al, 1                      ; WF_PMODE
        jnz .pm
%endif
        mov ax, 3533h                   ; DOS get interrupt vector -> ES:BX
        int 21h
        mov ax, es
        or ax, bx
        jz .x
        cmp byte [es:bx], 0CFh          ; unused vector: IRET
        je .x
%ifndef OLDWIN
        jmp .version
.pm:    mov ax, 0200h                   ; DPMI get real-mode vector -> CX:DX
        mov bl, 33h
        int 31h
        jc .x
        mov bx, cx
        or cx, dx
        jz .x
        mov ax, 0002h                   ; segment to descriptor
        int 31h
        jc .x
        mov es, ax
        mov di, dx
        cmp byte [es:di], 0CFh
        je .x
%endif
.version:
        mov byte [dosmouse], 1
        mov ax, 0024h
        call dos_int33
        jc .x
        cmp ax, 0FFFFh
        je .x
        cmp bh, 6
        jb .x
        mov byte [dosmouse], 2
.x:     pop es
        pop ds
        popa
        ret

dos_mouse_restore:
        cmp byte [dosmouse], 0
        je .x
        pusha
        push es
        xor ax, ax
        cmp byte [dosmouse], 2
        jne .restart
        mov ax, 0020h                   ; preserve the DOS driver's state
.restart:
        call dos_int33
        mov byte [dosmouse], 0
        pop es
        popa
.x:     ret

; AX = function, returns AX and BX, carry on failure.
dos_int33:
%ifndef OLDWIN
        push ax
        call far GetWinFlags
        test al, 1                      ; WF_PMODE
        pop ax
        jnz .pm
%endif
        xor bx, bx                      ; old drivers may leave BX untouched
        xor cx, cx
        xor dx, dx
        push ds
        int 33h
        pop ds
        ret
%ifndef OLDWIN
.pm:    push ax
        call clear_rmregs
        pop dx
        mov [rmregs+1Ch], dx            ; EAX
        mov bl, 33h
        call rm_interrupt
        jc .x
        mov ax, [rmregs+1Ch]
        mov bx, [rmregs+10h]            ; EBX
        mov cl, [rmregs+20h]            ; real-mode FLAGS
        shr cl, 1
.x:     ret
%endif

clear_rmregs:
        push ds
        pop es
        mov di, rmregs
        mov cx, 25
        xor ax, ax
        cld
        rep stosw
        ret

; BL = vector, ES = DGROUP. Return carry from the DPMI host.
rm_interrupt:
        mov di, rmregs
        mov ax, 0300h
        xor bh, bh
        xor cx, cx
        int 31h
        ret

; called by the BIOS IRQ 12 handler with status, X, Y, Z on the stack
BiosCallback:
        push bp
        mov bp, sp
        push ax
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov al, [bp+0Ch]
        mov [bios_stat], al
        mov al, [bp+0Ah]
        mov [bios_x], al
        mov al, [bp+08h]
        mov [bios_y], al
        mov byte [bios_flag], 1
        pop ds
        pop ax
        pop bp
        retf

; Scan the DOS multiplex id range for AL=FFh and the expected BX:CX signature.
; Standard mode queries the real-mode INT 2Fh chain through DPMI.
; CF set if the scan failed and aux ownership is unknown.
find_mplex:
        push ax
        push bx
        push cx
        push dx
        push es
        push di
        mov byte [mplex], 0
%ifdef OLDWIN
        xor ax, ax                      ; Windows 1.x/2.x: real mode
%else
        call far GetWinFlags
%endif
        test al, 1                      ; WF_PMODE
        jnz .pm
        mov byte [mplex], PLAT_MX_FIRST
.real:  mov ah, [mplex]
        mov al, 0
        xor bx, bx
        xor cx, cx
        int 2Fh
        cmp al, 0FFh
        jne .nxt
        cmp bx, HOST_MX_BX
        jne .nxt
        cmp cx, HOST_MX_CX
        jne .nxt
        jmp .x                          ; found: [mplex] holds the id
.nxt:   cmp byte [mplex], PLAT_MX_LAST
        je .nf
        inc byte [mplex]
        jmp .real
.pm:    call clear_rmregs
        mov byte [mplex], PLAT_MX_FIRST
.pml:   mov ah, [mplex]
        mov al, 0
        mov word [rmregs+1Ch], ax       ; AH = candidate id, AL = 0
        mov word [rmregs+10h], 0        ; BX = 0
        mov word [rmregs+18h], 0        ; CX = 0
        mov bl, 2Fh
        call rm_interrupt
        jc .probe_failed
        cmp byte [rmregs+1Ch], 0FFh     ; AL
        jne .pnxt
        cmp word [rmregs+10h], HOST_MX_BX
        jne .pnxt
        cmp word [rmregs+18h], HOST_MX_CX
        jne .pnxt
        jmp .x                          ; found: [mplex] holds the id
.pnxt:  cmp byte [mplex], PLAT_MX_LAST
        je .nf
        inc byte [mplex]
        jmp .pml
.nf:    mov byte [mplex], 0
.x:     clc
        jmp .return
.probe_failed:
        mov byte [mplex], 0
        stc
.return:
        pop di
        pop es
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; standard and real mode: locate the resident control block through the multiplex id
; find_mplex found (in protected mode through DPMI) and make a selector for it. CF set when
; no control block is available.
mbox_setup:
        push es
        push di
%ifdef PKG_HID
        mov word [cb_sel], 0
%endif
        cmp byte [mplex], 0
        je .fail
%ifdef OLDWIN
        xor ax, ax                      ; Windows 1.x/2.x: real mode
%else
        call far GetWinFlags
%endif
        test al, 1                      ; WF_PMODE
        jnz .pm
        mov ah, [mplex]                 ; real mode (Windows 3.0 WIN /R): call it directly
        mov al, 0
%ifdef PKG_HID
        xor bx, bx
        xor cx, cx
%endif
        int 2Fh
        cmp al, 0FFh
        jne .fail
        cmp bx, HOST_MX_BX
        jne .fail
        cmp cx, HOST_MX_CX
        jne .fail
        mov [cb_sel], es
        mov [cb_off], di
        jmp .ok
.pm:    call clear_rmregs
        mov ah, [mplex]
        mov al, 0
        mov word [rmregs+1Ch], ax       ; EAX: AH = multiplex id, AL = 0
        mov bl, 2Fh
        call rm_interrupt
        jc .fail
        cmp byte [rmregs+1Ch], 0FFh     ; AL
        jne .fail
        cmp word [rmregs+10h], HOST_MX_BX      ; BX
        jne .fail
        cmp word [rmregs+18h], HOST_MX_CX      ; CX
        jne .fail
        mov bx, [rmregs+22h]            ; ES
        mov ax, 0002h                   ; segment to descriptor
        int 31h
        jc .fail
        mov [cb_sel], ax
        mov ax, [rmregs+00h]            ; DI
        mov [cb_off], ax
.ok:
%ifndef PKG_HID
        mov byte [last_seq], 0
%endif
        clc
        jmp .x
.fail:  stc
.x:     pop di
        pop es
        ret

%ifdef PKG_HID
; BL = requested route bits, or zero to unregister. CF if refused.
mbox_register:
%ifdef OLDWIN
        xor ax, ax
%else
        push bx
        call far GetWinFlags
        pop bx
%endif
        test al, 1
        mov ah, [mplex]
        mov al, 03h
        jnz .pm
        int 2Fh
        jmp .check
.pm:    push es
        push di
        push ax
        call clear_rmregs
        pop ax
        mov word [rmregs+1Ch], ax
        mov byte [rmregs+10h], bl
        mov bl, 2Fh
        call rm_interrupt
        pop di
        pop es
        jc .x
        mov ax, [rmregs+1Ch]
.check: test ax, ax
        jz .x
        stc
.x:     ret
%endif

; Interrupt vectors are set through DOS: the DOS extender of Windows 3.0 standard mode
; routes hardware interrupts to vectors set this way (not to DPMI 0205h), and real mode
; has no DPMI at all. AL = vector, DS:DX = handler; old vector -> [DI]
setvec:
        push es
        push bx
        push ax
        mov ah, 35h
        int 21h
        mov [di], bx
        mov [di+2], es
        pop ax
        push ds
        push cs
        pop ds
        mov ah, 25h
        int 21h
        pop ds
        pop bx
        pop es
        ret

; AL = vector, restore from [DI]
resetvec:
        push ds
        mov dx, [di]
        mov ds, [di+2]
        mov ah, 25h
        int 21h
        pop ds
        ret

hook08:
        cmp byte [hooked08], 0
        jne .x
        mov al, 08h
        mov di, old08
        mov dx, Timer08
        call setvec
        mov byte [hooked08], 1
.x:     ret

unhook08:
        cmp byte [hooked08], 0
        je .x
        mov al, 08h
        mov di, old08
        call resetvec
        mov byte [hooked08], 0
.x:     ret

; hook INT 74h (IRQ 12)
hook74:
        cmp byte [hooked], 0
        jne .x
        mov al, 74h
        mov di, old74
        mov dx, Irq12
        call setvec
        mov byte [pktlen], 0
        mov byte [hooked], 1
        in al, 0A1h
        and al, 0EFh
        out 0A1h, al
        in al, 21h
        and al, 0FBh
        out 21h, al
.x:     ret

unhook74:
        cmp byte [hooked], 0
        je .x
        mov al, 74h
        mov di, old74
        call resetvec
        mov byte [hooked], 0
.x:     ret

; read the 8042 command byte into AL
kbc_getcmd:
        call kbc_wait
        mov al, 20h
        out 64h, al
        jmp kbc_read

; write AL to the 8042 command byte
kbc_setcmd:
        mov ah, al
        call kbc_wait
        mov al, 60h
        out 64h, al
        call kbc_wait
        mov al, ah
        out 60h, al
        ret

; read one byte from the aux device; CF on timeout. Keyboard bytes are dropped.
aux_read:
        push cx
        push dx
        mov dx, 16
.o:     mov cx, 0FFFFh
.w:     in al, 64h
        test al, 01h
        jz .n
        test al, 20h
        in al, 60h
        jnz .ok
.n:     loop .w
        dec dx
        jnz .o
        stc
        jmp .x
.ok:    clc
.x:     pop dx
        pop cx
        ret

; send AL to the aux device and wait for its acknowledge; CF on failure
aux_cmd:
        mov ah, al
        call kbc_wait
        mov al, 0D4h
        out 64h, al
        call kbc_wait
        mov al, ah
        out 60h, al
        call aux_read
        jc .x
        cmp al, 0FAh
        je .x
        stc
.x:     ret

; probe a real PS/2 mouse, switch it to IntelliMouse mode if possible and enable it.
; Sets ps2id (0FFh = none) and pktneed. The aux interface and IRQ 12 are left enabled
; for the packets PLATDRV.SYS injects.
ps2_setup:
        INTS_OFF
        mov byte [ps2id], 0FFh
        mov byte [pktneed], 3
        mov byte [imex], 0
        call kbc_wait
        mov al, 0A8h                    ; enable aux interface
        out 64h, al
        call kbc_getcmd
        and al, 0DDh                    ; aux clock on, aux interrupt off while probing
        call kbc_setcmd
        mov al, 0F5h                    ; disable reporting
        call aux_cmd
        jc .done
        mov al, 0F6h                    ; defaults
        call aux_cmd
        jc .done
        mov si, imps_seq                ; IntelliMouse knock: wheel
        call aux_knock
        jc .done
        mov [ps2id], al
        cmp al, 3
        jne .rate
        mov byte [pktneed], 4
        mov si, imex_seq                ; IntelliMouse Explorer knock: buttons 4 and 5
        call aux_knock
        jc .rate
        cmp al, 4
        jne .rate
        mov [ps2id], al
        mov byte [imex], 1
.rate:  mov al, 0F3h
        call aux_cmd
        mov al, 100
        call aux_cmd
        mov al, 0F4h                    ; enable reporting
        call aux_cmd
.done:  call kbc_getcmd
        or al, 02h                      ; aux interrupt on
        and al, 0DFh
        call kbc_setcmd
        INTS_BACK
        ret

; send the sample rate sequence at SI, then read the device id into AL; CF on failure
aux_knock:
        lodsb
        test al, al
        jz .id
        call aux_cmd
        jc .x
        jmp aux_knock
.id:    mov al, 0F2h                    ; get device id
        call aux_cmd
        jc .x
        call aux_read
.x:     ret

; leave the mouse in plain 3-byte mode for DOS mouse drivers
ps2_reset:
        cmp byte [ps2id], 0FFh
        je .x
        INTS_OFF
        mov al, 0FFh
        call aux_cmd
        jc .r
        call aux_read                   ; AAh
        call aux_read                   ; 00h
.r:     INTS_BACK
.x:     ret

kbc_wait:
        push cx
        mov cx, 0FFFFh
.w:     in al, 64h
        test al, 02h
        loopnz .w
        pop cx
        ret

kbc_read:
        push cx
        mov cx, 0FFFFh
.r:     in al, 64h
        test al, 01h
        loopz .r
        in al, 60h
        pop cx
        ret

; void FAR PASCAL Disable(void)
global Disable
Disable:
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        cmp byte [enabled], 0
        je .done
%ifndef OLDWIN
        mov byte [ps2_waiting], 0
%endif
%ifdef PKG_HID
        mov byte [ps2_recovering], 0
%endif
        call unhook74
        cmp byte [enhanced], 0
        je .std
        call bios_ps2_disable
        cmp word [vxd_entry+2], 0
        jne .vxd
        call ps2_reset
        jmp .enh_release
.vxd:
%ifdef PKG_HID
        call drop_pending               ; ECX = drops, queued entries included
        mov di, HID_PM_MOUSE_KEYS
%endif
        mov ax, 2
        call far [vxd_entry]
.enh_release:
        call dos_mouse_restore
%ifdef PKG_HID
        call drop_pending               ; entries a raised call queued during AX=2
%endif
        xor ax, ax
        xor bx, bx
        xor dx, dx
        xor si, si
        call deliver_disable_pointer
%ifndef OLDWIN
        cmp byte [win4], 1
        jne .off
        xor cx, cx
        xor dx, dx
        call vmd_callback
%endif
        jmp .off
.std:   call unhook08
        cmp byte [mplex], 0
        je .rst
%ifdef PKG_HID
        xor bl, bl
        call mbox_register
%else
        mov ah, [mplex]
        mov al, 03h
        xor bl, bl
        int 2Fh
%endif
.rst:   call ps2_reset
.off:   mov byte [enabled], 0
.done:
%ifdef PKG_HID
        call drop_pending               ; a repeated Disable counts entries queued since
%endif
        pop di
        pop si
        pop ds
        retf

%ifdef PKG_HID
; Disable never sends a queued notice: it empties the ring and counts each
; entry as dropped, with interrupts off, so ECX is the full count. Entries a
; raised call queues later in Disable, or while the driver is disabled until
; a repeated Disable, are counted the same way, after the AX=2 report; Enable
; clears the counter. Returns ECX = drops; uses EAX.
drop_pending:
        INTS_OFF
        movzx eax, byte [pending_n]
        add [pending_drops], eax
        mov ecx, [pending_drops]
        mov byte [pending_head], 0
        mov byte [pending_n], 0
        INTS_BACK
        ret
%endif

; int FAR PASCAL MouseGetIntVect(void)
global MouseGetIntVect
MouseGetIntVect:
        mov ax, -1
        retf

; void FAR PASCAL SetWheelWindow(HWND)
global SetWheelWindow
SetWheelWindow:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        push si
        push di
        call resolve_user
        mov ax, [bp+6]
        cli
        mov [hwnd_wheel], ax
        test ax, ax
        jnz .set
        ; PLATWHL is gone: no autoscroll, the middle button goes to Windows again
        and byte [wopts], ~WO_MIDDLE
        mov byte [as_on], 0
.set:   sti
        pop di
        pop si
        pop ds
        pop bp
        retf 2

; USER.PostMessage and USER.keybd_event (DS = DGROUP)
resolve_user:
%ifdef OLDWIN
        ret
%endif
        push ax
        push bx
        push cx
        push dx
        push es
        cmp word [postmsg+2], 0
        jne .x
        push ds
        push word user_name
        call far GetModuleHandle
        test ax, ax
        jz .x
        push ax
        push ax
        push word 0
        push word 110                   ; PostMessage
        call far GetProcAddress
        mov [keybd_ev], ax              ; temporary
        mov [keybd_ev+2], dx
        pop ax
        push ax
        push word 0
        push word 289                   ; keybd_event
        call far GetProcAddress
        cli
        mov bx, [keybd_ev]
        mov cx, [keybd_ev+2]
        mov [keybd_ev], ax
        mov [keybd_ev+2], dx
        mov [postmsg], bx
        mov [postmsg+2], cx
        sti
.x:     pop es
        pop dx
        pop cx
        pop bx
        pop ax
        ret

; void FAR PASCAL SetWheelOptions(WORD): WO_XBUTTONS, WO_MIDDLE
global SetWheelOptions
SetWheelOptions:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov al, [bp+6]
        mov [wopts], al
        pop ds
        pop bp
        retf 2

; DWORD FAR PASCAL AutoScroll(WORD mode): 1 start (the motion is held back and added up),
; 0 stop, 2 query; returns the motion since the start: low word X, high word Y
global AutoScroll
AutoScroll:
        push bp
        mov bp, sp
        push ds
        mov ax, DGROUP
        mov ds, ax
        mov ax, [bp+6]
        cli
        cmp ax, 1
        jne .n1
        mov word [as_x], 0
        mov word [as_y], 0
        mov byte [as_on], 1
        jmp .q
.n1:    test ax, ax
        jnz .q
        mov byte [as_on], 0
.q:     mov ax, [as_x]
        mov dx, [as_y]
        sti
        pop ds
        pop bp
        retf 2

; void FAR PASCAL MiddleButton(WORD down): a middle button event PLATWHL hands back to
; Windows (95/98/ME)
global MiddleButton
MiddleButton:
        push bp
        mov bp, sp
        push ds
        push si
        push di
        mov ax, DGROUP
        mov ds, ax
        cmp byte [win4], 1
        jne .x
        cmp word [event_proc+2], 0
        je .x
        mov ax, SF_B3_UP
        cmp word [bp+6], 0
        je .up
        mov ax, SF_B3_DOWN
.up:    xor bx, bx
        xor cx, cx
        mov dx, 3
        xor si, si
        xor di, di
        push ds
        call far [event_proc]
        pop ds
.x:     pop di
        pop si
        pop ds
        pop bp
        retf 2

; ---------------------------------------------------------------------------
; common event path. In: AX dx, BX dy, CL buttons (bit 0 left, 1 right, 2 middle, 3 back,
; 4 forward), DX wheel, SI tilt. DS = DGROUP. The decisions are taken with interrupts off
; (the IRQ 12 handler can enter here while the timer handler is inside), the calls into
; USER come afterwards.
deliver:
        xor ch, ch
deliver_pointer:
        push bp
        mov bp, sp
        push dx                         ; [bp-2] wheel
        push si                         ; [bp-4] tilt
        sub sp, 10                      ; [bp-6] status, [bp-8] dX, [bp-10] dY, [bp-11] keys,
                                        ; [bp-12] middle button message, [bp-13] autoscroll end,
                                        ; [bp-14] called from the VxD's input event
        mov byte [bp-14], 0
%ifdef PKG_HID
        cmp ch, POINTER_VXD
        jne .notraised
        test di, HID_MOUSE_RAISED
        jz .notraised
        mov byte [bp-14], 1
.notraised:
%endif
        INTS_OFF
        cmp ch, POINTER_VXD
        jne .levels
        test di, 1
        jz .levels
        mov byte [absmode], 1
.levels:
        merge_pointer_levels
        mov word [bp-6], 0
        mov word [bp-12], 0
        mov byte [bp-13], 0
        ; autoscroll: the motion goes to the offset PLATWHL reads, not to the cursor
        cmp byte [as_on], 0
        je .mv
        cmp byte [absmode], 0
        jne .asabs
        push cx
        mov cx, [as_x]
        call add_clamp
        mov [as_x], cx
        mov ax, bx
        mov cx, [as_y]
        call add_clamp
        mov [as_y], cx
        pop cx
.asabs: mov byte [absmode], 0
        xor ax, ax
        xor bx, bx
.mv:    mov [bp-8], ax
        mov [bp-10], bx
        cmp byte [absmode], 0
        je .rel
        mov word [bp-6], SF_MOVEMENT | SF_ABSOLUTE
        mov byte [absmode], 0
        jmp .btn
.rel:   or ax, bx
        jz .btn
        mov word [bp-6], SF_MOVEMENT
.btn:   and cl, 1Fh
        mov ch, [last_buttons]
        mov [last_buttons], cl
        xor ch, cl                      ; CH = changed buttons
        ; a press during autoscroll ends it; neither the press nor its release is delivered
        cmp byte [as_on], 0
        je .sw
        mov al, ch
        and al, cl
        jz .sw
        mov byte [as_on], 0
        mov byte [bp-13], 1
        or [swallow], al
        not al
        and ch, al
.sw:    mov al, cl
        not al
        and al, ch
        and al, [swallow]               ; releases of swallowed presses
        jz .b1
        not al
        and ch, al
        and [swallow], al
.b1:    test ch, 1
        jz .b2
        test cl, 1
        jz .b1up
        or word [bp-6], SF_B1_DOWN
        jmp .b2
.b1up:  or word [bp-6], SF_B1_UP
.b2:    test ch, 2
        jz .b3
        test cl, 2
        jz .b2up
        or word [bp-6], SF_B2_DOWN
        jmp .b3
.b2up:  or word [bp-6], SF_B2_UP
.b3:    test ch, 4
        jz .b45
        test cl, 4
        jz .b3up
        ; middle pressed: to PLATWHL when it asked for it (autoscroll), else to Windows 95/98/ME
        test byte [wopts], WO_MIDDLE
        jz .b3win
        cmp word [hwnd_wheel], 0
        je .b3win
        cmp word [postmsg+2], 0
        je .b3win
        mov byte [mid_ww], 1
        mov byte [bp-12], 2
        jmp .b45
.b3win: mov byte [mid_ww], 0
        cmp byte [win4], 1
        jne .b45
        or word [bp-6], SF_B3_DOWN
        jmp .b45
.b3up:  cmp byte [mid_ww], 0            ; the release goes where the press went
        je .b3upw
        mov byte [mid_ww], 0
        mov byte [bp-12], 1
        jmp .b45
.b3upw: cmp byte [win4], 1
        jne .b45
        or word [bp-6], SF_B3_UP
.b45:   and ch, cl                      ; back / forward act on the press
        and ch, 18h
        test byte [wopts], WO_XBUTTONS
        jnz .k
        xor ch, ch
.k:     mov [bp-11], ch
%ifdef PKG_HID
        ; Commit the whole batch before Mouse_Event can nest another delivery.
        cmp byte [bp-14], 0
        je .mouse
        call .notifications
.mouse:
%endif
        INTS_BACK
        ; mouse event to USER
        mov ax, [bp-6]
        test ax, ax
        jz .ev_done
        cmp word [event_proc+2], 0
        je .ev_done
        mov bx, [bp-8]                  ; BX = delta X
        mov cx, [bp-10]                 ; CX = delta Y
        call emit_mouse_events
.ev_done:
%ifdef PKG_HID
        cmp byte [bp-14], 0
        jne .x
%endif
        call .notifications
.x:     mov sp, bp
        pop bp
        ret

.notifications:
        ; Keep the same message and key order in both delivery paths.
        cmp byte [bp-13], 0
        je .mid
        mov al, WM_PLATASEND - WM_PLATWHL + PENDING_MESSAGE
        xor dx, dx
        call notify_user
.mid:   mov al, [bp-12]
        test al, al
        jz .keys
        dec al
        mov dl, al
        xor dh, dh
        mov al, WM_PLATMBUTTON - WM_PLATWHL + PENDING_MESSAGE
        call notify_user
.keys:  test byte [bp-11], 08h
        jz .fwd
        mov al, PENDING_BACK
        xor dx, dx
        call notify_user
.fwd:   test byte [bp-11], 10h
        jz .wheel
        mov al, PENDING_FORWARD
        xor dx, dx
        call notify_user
.wheel: mov dx, [bp-2]
        test dx, dx
        jz .tilt
        mov al, PENDING_MESSAGE
        call notify_user
.tilt:  mov dx, [bp-4]
        test dx, dx
        jz .done
        mov al, PENDING_TILT
        jmp notify_user
.done:  ret

; AL is the type, DX is wParam for messages. The raised path owns the
; queue with interrupts off. Legacy pointer delivery is already gated.
notify_user:
        mov cx, [hwnd_wheel]
%ifdef PKG_HID
        INTS_OFF
        cmp byte [bp-14], 0
        jne .queue
        cmp byte [pending_busy], 0
        jne .queue
        mov byte [pending_busy], 1
        INTS_BACK
        jmp drain_pending
.queue:
        call queue_notice
        INTS_BACK
        ret

queue_notice:
        cmp al, PENDING_MESSAGE
        jb .key
        test cx, cx
        jz .x
        cmp word [postmsg+2], 0
        je .x
        jmp push_pending
.key:   cmp word [keybd_ev+2], 0
        jne push_pending
.x:     ret
; AL is the current gated item, or zero for a drain with no current item.
drain_pending:
        push ax
        push cx
        push dx
.next:
        INTS_OFF
        call take_pending
        test al, al
        jz .empty
        INTS_BACK
        call send_pending
        jmp .next
.empty:
        pop bx
        pop dx
        pop cx
        pop ax
        test al, al
        jnz .current
        mov byte [pending_busy], 0
        push bx
        INTS_BACK
        ret
.current:
        push bx
        INTS_BACK
        call send_pending
        ; A nested notification can queue work while the current item sends.
        xor al, al
        jmp drain_pending
%endif

send_pending:
        cmp al, PENDING_FORWARD
        jb .back
        je .forward
        movzx bx, al
        add bx, WM_PLATWHL - PENDING_MESSAGE
        jmp post_wheel
.back:  mov ax, VK_LEFT
        mov bx, 14Bh
        jmp alt_key
.forward:
        mov ax, VK_RIGHT
        mov bx, 14Dh
        jmp alt_key

%include "mouseevents.inc"

; AX status, BX/CX motion. Rebuild the USER callback's other inputs each time.
send_mouse_event:
        mov dx, 2
        cmp byte [win4], 1
        jne .nb
        inc dx
.nb:    xor si, si
        xor di, di
        INTS_OFF
        push bp
        push ds
        sti
        call far [event_proc]
        pop ds
        pop bp
        INTS_BACK
        ret

; AX += CX into CX, limited to +-4000 (autoscroll offset)
add_clamp:
        push eax
        push edx
        movsx eax, ax
        movsx edx, cx
        add eax, edx
        cmp eax, 4000
        jle .lo
        mov eax, 4000
.lo:    cmp eax, -4000
        jge .ok
        mov eax, -4000
.ok:    mov cx, ax
        pop edx
        pop eax
        ret

; PostMessage(CX, BX, DX, 0). The helper may have unregistered while gated.
post_wheel:
        test cx, cx
        jz .x
        cmp cx, [hwnd_wheel]
        jne .x
        cmp word [postmsg+2], 0
        je .x
        push cx
        push bx
        push dx
        push word 0
        push word 0
        call far [postmsg]
.x:     ret

; Alt + the key AX (virtual key) / BX (scan code, BH = 1 extended) through USER.keybd_event
alt_key:
        cmp word [keybd_ev+2], 0
        je .x
        push bx
        push ax
        mov ax, VK_MENU
        mov bx, 38h
        call key_ev
        pop ax
        pop bx
        call key_ev
        or ax, 8000h
        call key_ev
        mov ax, VK_MENU | 8000h
        mov bx, 38h
        call key_ev
.x:     ret

; AX = virtual key (AH bit 7: released), BX = scan code
key_ev:
        pusha
        push ds
        push es
        xor si, si
        xor di, di
        call far [keybd_ev]
        pop es
        pop ds
        popa
        ret

; called by PLAT.386 (nested execution in the system VM)
global MouseCallback
MouseCallback:
        push ds
        push es
        push bp
        push di
        push si
        push dx
        push cx
        push bx
        push ax
        push ax
        mov ax, DGROUP
        mov ds, ax
        pop ax
%ifdef PKG_HID
        cmp di, HID_MOUSE_ROUTE_LOST
        je .route_lost
        cmp di, HID_MOUSE_KEYS
        je .send_keys
%endif
%ifndef OLDWIN
        cmp di, HOST_MOUSE_PS2_READY
        je .ps2_ready
%endif
        call deliver_vxd_pointer
.return:
        pop ax
%ifdef PKG_HID
        mov ah, [pending_n]             ; for the VxD: entries waiting for its gated call
%endif
        pop bx
        pop cx
        pop dx
        pop si
        pop di
        pop bp
        pop es
        pop ds
        retf
%ifdef PKG_HID
.send_keys:
        ; A raised call can add entries while USER is sending. Hold the
        ; drain reservation until the queue is empty under the same lock.
        INTS_OFF
        cmp byte [pending_busy], 0
        jne .unlock
        mov byte [pending_busy], 1
        INTS_BACK
        xor al, al
        call drain_pending
        jmp .return
.unlock:
        INTS_BACK
        jmp .return
.route_lost:
        cmp byte [enabled], 0
        je .return
        cmp byte [ps2vxd], 0
        jne .retire
        cmp byte [ps2_recovering], 0
        je .return
.retire:
        mov byte [ps2vxd], 0
        mov byte [ps2_recovering], 1
        test bl, HID_PS2_LEAVE_ALONE
        jnz .return
        mov byte [ps2_recovering], 0
        call bios_ps2_enable
        jmp .return
%endif
%ifndef OLDWIN
.ps2_ready:
        cmp byte [ps2_waiting], 0
        je .return
        mov byte [ps2_waiting], 0
%ifdef PKG_HID
        test bl, HID_PS2_LEAVE_ALONE
        jz .ready_status
        mov byte [ps2_recovering], 1
        jmp .return
.ready_status:
%endif
        test bl, 1
        jz .bios
        mov byte [ps2vxd], 1
        jmp .return
.bios:  call bios_ps2_enable
        jmp .return
%endif

; Real and standard mode read the mailbox after the resident timer handler.
Timer08:
        push ds
        push ax
        mov ax, DGROUP
        mov ds, ax
        pushf
        call far [old08]
        cmp byte [in_timer], 0
        jne .x
        mov byte [in_timer], 1
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push es
        mov es, [cb_sel]
        mov bx, [cb_off]
        cli
%ifdef PKG_HID
        ; A publication can have the same sequence after wrap or consumer change.
        test byte [es:bx+311], RDCH_MB_UNREAD
        jz .none
%else
        mov al, [es:bx+310]             ; mb_seq
        cmp al, [last_seq]
        je .none
        mov [last_seq], al
%endif
        mov ch, [es:bx+311]             ; bits 4-6 / 1-2: buttons 1-3 / 4-5 pressed since the last read
        and byte [es:bx+311], 01h
        mov cl, ch
        shr ch, 4
        and ch, 7
        shl cl, 2
        and cl, 18h
        or ch, cl
        mov [latch], ch
        mov ax, [es:bx+304]             ; mb_dx
        mov si, [es:bx+306]             ; mb_dy
        movsx dx, byte [es:bx+308]      ; mb_dz
        mov cl, [es:bx+309]             ; mb_btn
        mov word [es:bx+304], 0
        mov word [es:bx+306], 0
        mov byte [es:bx+308], 0
        test byte [es:bx+311], 1        ; mb_flags: tablet position
        jz .relm
        and byte [es:bx+311], 0FEh
        mov ax, [es:bx+2042]            ; mb_absx
        mov si, [es:bx+2044]            ; mb_absy
        mov byte [absmode], 1
.relm:  mov bx, si
        xor si, si
        ; a button pressed and released between two ticks: deliver the press first
        mov ch, cl
        or ch, [last_buttons]
        not ch
        and ch, [latch]                 ; pressed, but neither down now nor before
        jz .one
        push cx
        or cl, ch
        call deliver                    ; movement and the press
        pop cx
        xor ax, ax
        xor bx, bx
        xor dx, dx
        xor si, si
.one:   call deliver
.none:  pop es
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        mov byte [in_timer], 0
.x:     pop ax
        pop ds
        iret

; IRQ 12 (standard mode): assemble PS/2 packets coming from the 8042 aux port
Irq12:
        push ax
        push ds
        mov ax, DGROUP
        mov ds, ax
        cmp byte [ps2bios], 0
        je .direct
        pushf
        call far [old74]                ; the BIOS reads the packet and calls BiosCallback
        mov ax, DGROUP
        mov ds, ax
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push es
        cmp byte [bios_flag], 0
        je .x
        mov byte [bios_flag], 0
        mov cl, [bios_stat]
        movzx ax, byte [bios_x]
        test cl, 10h
        jz .xp
        or ah, 0FFh
.xp:    movzx bx, byte [bios_y]
        test cl, 20h
        jz .yp
        or bh, 0FFh
.yp:    neg bx
        and cl, 07h
        xor dx, dx
        xor si, si
        call deliver_bios_pointer
.x:     pop es
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ds
        pop ax
        iret
.direct:
        pop ds
        pop ax

Irq12Direct:
        push ax
        push bx
        push cx
        push dx
        push si
        push di
        push bp
        push ds
        push es
        mov ax, DGROUP
        mov ds, ax
.more:  in al, 64h
        test al, 01h
        jz .eoi
        test al, 20h
        jz .eoi                         ; keyboard byte: leave it to the keyboard handler
        in al, 60h
        movzx bx, byte [pktlen]
        cmp bx, 0
        jne .store
        test al, 08h                    ; first byte always has bit 3 set
        jz .more
.store: mov [pkt+bx], al
        inc bl
        mov [pktlen], bl
        cmp bl, [pktneed]
        jb .more
        mov byte [pktlen], 0
        ; decode
        mov cl, [pkt]
        movzx ax, byte [pkt+1]
        test cl, 10h
        jz .xp
        or ah, 0FFh
.xp:    movzx bx, byte [pkt+2]
        test cl, 20h
        jz .yp
        or bh, 0FFh
.yp:    neg bx                          ; PS/2 Y grows upwards
        and cl, 07h                     ; PS/2: bit0 left, bit1 right, bit2 middle
        xor dx, dx
        xor si, si
        cmp byte [pktneed], 4
        jne .now
        mov dl, [pkt+3]                 ; (AX holds the X motion)
        cmp byte [imex], 0
        jne .imex
        movsx dx, dl
        neg dx                          ; positive = away from the user
        jmp .now
.imex:  ; IntelliMouse Explorer: bits 7-6 = 10b 6-bit wheel, 01b 6-bit tilt, else 4-bit wheel
        ; and buttons 4 (bit 4) and 5 (bit 5)
        mov dh, dl
        and dh, 0C0h
        cmp dh, 80h
        je .v6
        cmp dh, 40h
        je .h6
        test dl, 10h
        jz .nb4
        or cl, 08h
.nb4:   test dl, 20h
        jz .nb5
        or cl, 10h
.nb5:   shl dl, 4
        sar dl, 4
        movsx dx, dl
        neg dx
        jmp .now
.v6:    shl dl, 2
        sar dl, 2
        movsx dx, dl
        neg dx
        jmp .now
.h6:    shl dl, 2
        sar dl, 2
        movsx si, dl
        neg si                          ; positive = right
        xor dx, dx
.now:   call deliver
        jmp .more
.eoi:   mov al, 20h
        out 0A0h, al
        out 20h, al
        pop es
        pop ds
        pop bp
        pop di
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        iret
