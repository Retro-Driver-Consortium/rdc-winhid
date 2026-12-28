; vxdent.asm - PLAT.386 / PLAT.VXD VxD entry: DDB, control dispatch, callback thunks
; and VMM/VxD service wrappers callable from C (cdecl).
        bits 32

%ifdef TEST_VXD_ENTRY
extern _mock_ifs_r0io
%else
%include "vxdsvc.inc"
%endif
%ifdef PKG_HID
%include "hidid.inc"
%else
%include "platid.inc"
WINHID_MOVE_CAPS equ PLAT_CAP_VALID | PLAT_CAP_INPUT | PLAT_CAP_BUS | PLAT_CAP_INTREE_I2C
%endif

%macro VMMCALL 1
        int 20h
        dd %1
%endmacro

extern _vxd_control
%ifdef PKG_HID
extern _hid_plat_arrived
extern _hid_pointer_deliver
extern _hid_screen_touch
extern _hid_version_caps
%else
extern _vxd_get_bus_interface
%endif
extern _vxd_v86api
extern _vxd_pmapi
%ifndef TEST_VXD_ENTRY
extern _vxd_timer
extern _vxd_keyretry
extern _vxd_event
extern _vxd_hwint
extern _vxd_vmevent
extern _vxd_int15
%endif

segment _LTEXT public class=CODE use32 align=16
%ifdef TEST_VXD_ENTRY
segment _LDATA public class=DATA use32 align=16
%else
segment _LDATA public class=CODE use32 align=16
%endif

; ---------------------------------------------------------------------------
segment _LDATA
global WINCORE_DDB
WINCORE_DDB:
        dd 0                    ; next
%ifdef WIN9X
        dw 0400h                ; SDK version: Windows 95 DDB layout (dynamic VxD)
%else
        dw 030Ah                ; SDK version
%endif
%ifdef PKG_HID
        dw HID_VXD_ID
        db HID_VERSION >> 8, HID_VERSION & 0FFh
        dw 0                    ; flags
        db HID_DDB_NAME
        dd HID_INIT_ORDER
%else
        dw PLAT_VXD_ID          ; device id (inc/platid.inc)
        db 1, 3                 ; version 1.3
        dw 0                    ; flags
DDB_Name equ $ - WINCORE_DDB
        db 'PLAT    '           ; name
%ifdef WIN9X
        dd 015000000h           ; init order: after VTD, before VXDLDR, CONFIGMG and IOS (static load)
%else
        dd 0A0000000h           ; init order: after VPICD/VTD/VKD
%endif
%endif
        dd Control
        dd V86Api
        dd PMApi
        dd 0, 0                 ; V86/PM API CS:IP
        dd 0                    ; reference data
%ifdef PKG_HID
        dd HidServices
        dd (HidServicesEnd - HidServices) / 4
%else
DDB_Service_Table_Ptr equ $ - WINCORE_DDB
        dd PlatServices
DDB_Service_Table_Size equ $ - WINCORE_DDB
        dd (PlatServicesEnd - PlatServices) / 4
%endif
        dd 0                    ; Win32 services
        dd 0x50726576           ; 'Prev' as the MASM constant
        dd 80                   ; DDB size (Windows 95 layout)
        dd 0x52737631, 0x52737632, 0x52737633   ; 'Rsv1' 'Rsv2' 'Rsv3'

global _vxd_refdata
_vxd_refdata    dd 0

; VMM 3.x and 4.x both use a table of 32-bit near entry addresses.
%ifdef PKG_HID
HidServices:
        times HID_PLAT_ARRIVED - ($ - HidServices) / 4 dd 0
        dd HidPlatArrived
        times HID_GET_VERSION - ($ - HidServices) / 4 dd 0
        dd HidGetVersion
        times HID_POINTER_DELIVER - ($ - HidServices) / 4 dd 0
        dd HidPointerDeliver
        times HID_SCREEN_TOUCH - ($ - HidServices) / 4 dd 0
        dd HidScreenTouch
HidServicesEnd:
%else
PlatServices:
        times PLAT_GET_VERSION - ($ - PlatServices) / 4 dd 0
        dd PlatGetVersion
        times PLAT_GET_BUS_INTERFACE - ($ - PlatServices) / 4 dd 0
        dd PlatGetBusInterface
PlatServicesEnd:
%endif

; uninitialized data: VMM does not clear these pages when Windows is started again,
; Sys_Critical_Init zeroes everything between the two labels. The C data segments are
; declared here first so that DGROUP keeps the order CONST, CONST2, _DATA, _BSS, ZZBSS.
%ifdef TEST_VXD_ENTRY
global _bss_begin, _bss_end
_bss_begin:
_bss_end:
%else
segment CONST public class=DATA use32 align=4
segment CONST2 public class=DATA use32 align=4
segment _DATA public class=DATA use32 align=4
segment _BSS public class=BSS use32 align=16
global _bss_begin
_bss_begin:
segment ZZBSS public class=BSS use32 align=16
global _bss_end
_bss_end:
group DGROUP CONST CONST2 _DATA _BSS ZZBSS
%endif

; ---------------------------------------------------------------------------
segment _LTEXT

Control:
        pushad
        cld                     ; C code assumes DF = 0
        lea ecx, [esp+4]        ; ESI slot in the saved pushad frame
        push ecx
        push esi
        push edx
        push ebx
        push eax
        call _vxd_control
        add esp, 20
%ifdef PKG_HID
        cmp dword [esp+28], 23h ; W32_DEVICEIOCONTROL: EAX = Win32 error code
        jne .check_pnp
        mov [esp+28], eax
        popad
        clc
        ret
.check_pnp:
%endif
        cmp dword [esp+28], 22h ; PNP_New_DevNode: EAX = CONFIGRET, carry when not CR_SUCCESS
        jne .plain
        mov [esp+28], eax
        test eax, eax
        popad
        jnz .fail
        clc
        ret
.fail:  stc
        ret
.plain: bt eax, 0               ; return 1 -> carry set (fail)
        popad
        ret

V86Api:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_v86api
        add esp, 8
        popad
        ret

PMApi:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_pmapi
        add esp, 8
        popad
        ret

%ifdef PKG_HID
%ifdef TEST_VXD_ENTRY
extern _hid_test_version_values
global _hid_test_get_version
_hid_test_get_version:
        sub esp, 8
        mov eax, esp
        lea ecx, [esp+4]
        push ecx
        push eax
        call _hid_test_version_values
        add esp, 8
        pop eax
        pop ecx
        ret
%endif

; void hid_get_plat_version(u32 entry, u32 *version, u32 *caps)
global _hid_get_plat_version
_hid_get_plat_version:
        pushfd
        pushad
        xor ecx, ecx
        call [esp+40]
        mov edx, [esp+44]
        mov [edx], eax
        mov edx, [esp+48]
        mov [edx], ecx
        popad
        popfd
        ret

; const struct i2c_bus_if *hid_get_plat_bus(u32 entry)
global _hid_get_plat_bus
_hid_get_plat_bus:
        pushfd
        pushad
        call [esp+40]
        mov [esp+28], eax
        popad
        popfd
        ret

HidPlatArrived:
        pushfd
        pushad
        cld
        push eax
        call _hid_plat_arrived
        add esp, 4
        popad
        popfd
        ret

HidGetVersion:
        pushfd
        cld
        sub esp, 4
        mov edx, esp            ; address of the driver code result
        push dword 0            ; Status is served only over DIOC
        push edx
        call _hid_version_caps
        add esp, 8
        pop edx
        mov ecx, eax
        mov eax, HID_VERSION
        popfd
        clc
        ret

HidPointerDeliver:
        pushad
        cld
        push esi
        call _hid_pointer_deliver
        add esp, 4
        cmp eax, 2              ; closing or not yet initialised
        jne .result
        mov dword [esp+28], HID_POINTER_CLOSED ; EAX, with CF set below
        xor eax, eax
.result:
        cmp eax, 1              ; CF clear on the C function's success result
        popad
        ret
; ESI -> struct hid_screen_call (hidscreen.h); EAX the result, other registers and
; flags kept.
HidScreenTouch:
        pushfd
        pushad
        cld
        push esi
        call _hid_screen_touch
        add esp, 4
        mov [esp+28], eax       ; EAX is the service result
        popad
        popfd
        ret
%else
PlatGetVersion:
        mov eax, WIN_VERSION
        mov ecx, WINHID_MOVE_CAPS
        clc
        ret

PlatGetBusInterface:
        pushfd
        pushad
        cld
        call _vxd_get_bus_interface
        mov [esp+28], eax       ; EAX is the service result
        popad
        popfd
        ret

%ifdef WIN9X
; void vxd_call_plat_arrived(u32 ddb): winhid service index 0, EAX = PLAT DDB
global _vxd_call_plat_arrived
_vxd_call_plat_arrived:
        pushfd
        pushad
        mov ecx, [esp+40]       ; first cdecl argument after saved flags and registers
        test ecx, ecx
        jz .done
        cmp dword [ecx+DDB_Name], PLAT_WINHID_DDB_NAME & 0FFFFFFFFh
        jne .done
        cmp dword [ecx+DDB_Name+4], PLAT_WINHID_DDB_NAME >> 32
        jne .done
        cmp dword [ecx+DDB_Service_Table_Size], 1
        jb .done
        mov ecx, [ecx+DDB_Service_Table_Ptr]
        test ecx, ecx
        jz .done
        mov ecx, [ecx]
        test ecx, ecx
        jz .done
        mov eax, WINCORE_DDB
        call ecx
.done:  popad
        popfd
        ret

%ifdef TEST_VXD_ENTRY
extern _mock_plat_arrived
global _mock_winhid_arrival
_mock_winhid_arrival:
        push eax
        call _mock_plat_arrived
        add esp, 4
        ; Deliberately clobber the caller's registers and flags.
        not ebx
        not ebp
        not esi
        not edi
        xor eax, eax
        xor ecx, ecx
        xor edx, edx
        ret
%endif
%endif
%endif

%ifdef PKG_HID
%ifndef TEST_VXD_ENTRY
extern _hid_flush_diagnostics
global _thk_hid_diag
_thk_hid_diag:
        pushad
        cld
        call _hid_flush_diagnostics
        popad
        ret

; Windows Me DDK VMM.INC, Client_Ptr_Flat. DS:DX in a copy of the
; current client frame. A ring-3 writable data selector must also
; cover the entire buffer.
global _hid_map_pm
_hid_map_pm:
        push ebx
        push ebp
        push esi
        push edi
        mov ebx, [esp+20]
        mov ebp, [esp+24]
        movzx ecx, word [ebp+60] ; Client_DS
        mov eax, ecx
        and eax, 3
        cmp eax, 3
        jne .bad
        verw cx
        jnz .bad
        lar edx, ecx
        jnz .bad
        test edx, 400h          ; reject expand-down data selectors
        jnz .bad
        lsl eax, ecx
        jnz .bad
        movzx edx, word [ebp+20] ; Client_DX
        add edx, [esp+28]       ; nonzero length, at most FFFFh
        dec edx
        cmp edx, eax
        ja .bad
        mov ax, 3C14h           ; Client_DS * 100h + Client_DX
        VMMCALL SVC_Map_Flat
        jmp .done
.bad:   mov eax, -1
.done:  pop edi
        pop esi
        pop ebp
        pop ebx
        ret
%endif
%endif

%ifdef WIN9X
%ifdef PKG_HID
; VMM.INC, BeginProc HOOK_PROC: a short jump to the procedure, then an indirect
; jump through the variable in which VMM keeps the next handler.
extern _vxd_open_enter
extern _vxd_open_leave
extern _vxd_kbd_filter
VKD_FILTER_SERVICE equ 000D0012h        ; VKD_Filter_Keyboard_Input
segment _LDATA
global _kbd_hook_next
_kbd_hook_next dd 0
segment _LTEXT
; CL is the scan code VKD is about to queue; carry set drops it.
        align 4
        jmp short _kbd_hook
        jmp dword [_kbd_hook_next]
global _kbd_hook
_kbd_hook:
        pushfd
        pushad
        cld
        movzx eax, cl
        push eax
        call _vxd_kbd_filter
        add esp, 4
        cmp eax, -2
        je .drop
        cmp eax, -1
        je .pass
        mov [esp+24], al                ; CL in the saved registers
.pass:  popad
        popfd
        jmp dword [_kbd_hook_next]
.drop:  popad
        popfd
        stc
        ret
segment _LDATA
global _open_hook_next
_open_hook_next dd 0
segment _LTEXT
        align 4
        jmp short _open_hook
        jmp dword [_open_hook_next]
global _open_hook
_open_hook:
        push ebp
        mov ebp, esp
        cld
        call _vxd_open_enter
        push dword [ebp+12]
        push dword [ebp+8]
        call dword [_open_hook_next]
        add esp, 8
        push eax
        push ecx
        push edx
        call _vxd_open_leave
        pop edx
        pop ecx
        pop eax
        pop ebp
        ret
%endif
%endif

%ifndef TEST_VXD_ENTRY
; Allocate_V86_Call_Back target: the callback must return to the caller itself
global _thk_v86api
_thk_v86api:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_v86api
        add esp, 8
        popad
        VMMCALL SVC_Simulate_Far_Ret
        ret

global _thk_timer
_thk_timer:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_timer
        add esp, 8
        popad
        ret

global _thk_keyretry
_thk_keyretry:
        pushad
        cld
        call _vxd_keyretry
        popad
        ret

%ifdef WIN9X
extern _vxd_pnpbatch
extern _vxd_dispatch_batch
extern _vxd_dispatch_poll
extern _vxd_poll_appy
extern _vxd_batch_appy
extern _vxd_ps2_appy
extern _vxd_restore_appy

%macro CALL_C_EVENT 2
global %1
%1:
        pushad
        cld
        call %2
        popad
        ret
%endmacro

%macro CALL_APPY 2
global %1
%1:
        cld
        push dword [esp+4]
        call %2
        add esp, 4
        ret
%endmacro

%ifdef PKG_HID
extern _hid_diag_appy_write
extern _hid_diag_retry_timeout
CALL_APPY _thk_hid_diag_appy, _hid_diag_appy_write
CALL_C_EVENT _thk_hid_diag_retry, _hid_diag_retry_timeout
extern _vxd_serial_event
CALL_C_EVENT _thk_serial_event, _vxd_serial_event
extern _vxd_serial_appy
CALL_APPY _thk_serial_appy, _vxd_serial_appy

extern _hid_dispatch_arrival
extern _hid_arrival_at_appy
extern _hid_retry_timeout
CALL_C_EVENT _thk_hid_arrival, _hid_dispatch_arrival
CALL_APPY _thk_hid_arrival_appy, _hid_arrival_at_appy
CALL_C_EVENT _thk_hid_retry, _hid_retry_timeout
extern _ps2_aux_timeout
extern _ps2_aux_event
CALL_C_EVENT _thk_ps2_aux_timer, _ps2_aux_timeout
CALL_C_EVENT _thk_ps2_aux_event, _ps2_aux_event
%endif

CALL_C_EVENT _thk_dispatch_batch, _vxd_dispatch_batch
CALL_C_EVENT _thk_dispatch_poll, _vxd_dispatch_poll
CALL_APPY _thk_poll_appy, _vxd_poll_appy
CALL_APPY _thk_batch_appy, _vxd_batch_appy
CALL_APPY _thk_ps2_appy, _vxd_ps2_appy
CALL_APPY _thk_restore_appy, _vxd_restore_appy

%define CAAFL_RING0 1            ; SHELL.INC

; SHELL.H: _SHELL_CallAtAppyTime(callback, reference, CAAFL_RING0, timeout).
global _shell_appy_event
_shell_appy_event:
        mov eax, [esp+4]
        mov edx, [esp+8]
        push dword 0
        push dword CAAFL_RING0
        push edx
        push eax
        int 20h
        dd 0017000Eh
        add esp, 16
        ret

global _shell_cancel_appy_event
_shell_cancel_appy_event:
        push dword [esp+4]
        int 20h
        dd 0017000Fh           ; _SHELL_CancelAppyTimeEvent
        add esp, 4
        ret

%ifdef PKG_HID
; SHELL.H: _SHELL_QueryAppyTimeAvailable, QAAFL_* flags in EAX.
global _shell_query_appy
_shell_query_appy:
        int 20h
        dd 0017000Dh
        ret

; Windows 95 and 98 DDK VMM.INC.
SVC_Get_Cur_Thread_Handle equ 00010108h
SVC_Unhook_Device_Service equ 0001011Ch
VCOMM_OPEN_SERVICE equ 002B0004h        ; _VCOMM_OpenComm
BLOCK_SVC_INTS equ 1

global _vmm_cur_thread
_vmm_cur_thread:
        push edi
        VMMCALL SVC_Get_Cur_Thread_Handle
        mov eax, edi
        pop edi
        ret

global _vmm_create_semaphore
_vmm_create_semaphore:
        xor ecx, ecx
        VMMCALL SVC_Create_Semaphore
        jnc .ok
        xor eax, eax
.ok:    ret

global _vmm_destroy_semaphore
_vmm_destroy_semaphore:
        mov eax, [esp+4]
        VMMCALL SVC_Destroy_Semaphore
        ret

global _vmm_wait_semaphore
_vmm_wait_semaphore:
        mov eax, [esp+4]
        mov ecx, BLOCK_SVC_INTS
        VMMCALL SVC_Wait_Semaphore
        ret

global _vmm_signal_semaphore
_vmm_signal_semaphore:
        mov eax, [esp+4]
        VMMCALL SVC_Signal_Semaphore
        ret

; int vkd_filter_hook(void), int vkd_filter_unhook(void): nonzero on success.
global _vkd_filter_hook
_vkd_filter_hook:
        push ebx
        push esi
        push edi
        mov eax, VKD_FILTER_SERVICE
        mov esi, _kbd_hook
        VMMCALL SVC_Hook_Device_Service
        jmp short hook_result

global _vkd_filter_unhook
_vkd_filter_unhook:
        push ebx
        push esi
        push edi
        mov eax, VKD_FILTER_SERVICE
        mov esi, _kbd_hook
        VMMCALL SVC_Unhook_Device_Service
        jmp near hook_result

; int vcomm_hook_open(void), int vcomm_unhook_open(void): nonzero on success.
global _vcomm_hook_open
_vcomm_hook_open:
        push ebx
        push esi
        push edi
        mov eax, VCOMM_OPEN_SERVICE
        mov esi, _open_hook
        VMMCALL SVC_Hook_Device_Service
        jmp short hook_result

global _vcomm_unhook_open
_vcomm_unhook_open:
        push ebx
        push esi
        push edi
        mov eax, VCOMM_OPEN_SERVICE
        mov esi, _open_hook
        VMMCALL SVC_Unhook_Device_Service
hook_result:
        setnc al
        movzx eax, al
        pop edi
        pop esi
        pop ebx
        ret
%endif

global _vmm_cancel_priority_event
_vmm_cancel_priority_event:
        push ebx
        push esi
        mov esi, [esp+12]
        mov ebx, [esp+16]
        VMMCALL SVC_Cancel_Priority_VM_Event
        pop esi
        pop ebx
        ret

global _thk_pnpbatch
_thk_pnpbatch:
        pushad
        cld
        push ebp
        push ebx
        call _vxd_pnpbatch
        add esp, 8
        popad
        ret
%endif

global _thk_event
_thk_event:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_event
        add esp, 8
        popad
        ret

%ifdef WIN9X
%ifdef PKG_HID
extern _vxd_vmgated
global _thk_vmgated
_thk_vmgated:
        pushad
        cld
        push ebp
        push ebx
        call _vxd_vmgated
        add esp, 8
        popad
        ret

extern _vxd_mousekeys
global _thk_mousekeys
_thk_mousekeys:
        pushad
        cld
        push ebp
        push ebx
        call _vxd_mousekeys
        add esp, 8
        popad
        ret
%endif
%endif

global _thk_vmevent
_thk_vmevent:
        pushad
        cld                     ; C code assumes DF = 0
        push ebp
        push ebx
        call _vxd_vmevent
        add esp, 8
        popad
        ret

; VPICD hardware interrupt: EAX = IRQ handle, EBX = VM. CF set = not ours.
global _thk_hwint
_thk_hwint:
        pushad
        cld                     ; C code assumes DF = 0
        push eax
        call _vxd_hwint
        add esp, 4
        bt eax, 0
        popad
        ret

; V86 interrupt chain hook (INT 15h): EBX = VM, EBP -> client registers.
; C returns 0 when it served the call, 1: the next handler runs (CF set).
global _thk_int15
_thk_int15:
        pushad
        cld
        push ebp
        push ebx
        call _vxd_int15
        add esp, 8
        bt eax, 0
        popad
        ret

; u32 vmm_hook_v86_int(u32 n, void *f) -> 0 ok
global _vmm_hook_v86_int
_vmm_hook_v86_int:
        push esi
        mov eax, [esp+8]
        mov esi, [esp+12]
        VMMCALL SVC_Hook_V86_Int_Chain
        sbb eax, eax
        pop esi
        ret

; u32 vmm_unhook_v86_int(u32 n, void *f) -> 0 ok: Unhook_V86_Int_Chain (VMM 4.0; Windows 3.x has none)
global _vmm_unhook_v86_int
_vmm_unhook_v86_int:
        push esi
        mov eax, [esp+8]
        mov esi, [esp+12]
        VMMCALL SVC_Unhook_V86_Int_Chain
        sbb eax, eax
        pop esi
        ret

; u32 vmm_profile_bool(const char *key, u32 def): [386Enh] key=on/off
global _vmm_profile_bool
_vmm_profile_bool:
        push esi
        push edi
        mov edi, [esp+12]
        mov eax, [esp+16]
        xor esi, esi
        VMMCALL SVC_Get_Profile_Boolean
        pop edi
        pop esi
        ret

global _cpu_has_tsc
_cpu_has_tsc:
        push ebx
        pushfd
        pop ecx
        mov eax, ecx
        xor eax, 00200000h
        push eax
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 00200000h
        jz .no_tsc
        xor eax, eax
        cpuid
        cmp eax, 1
        jb .no_tsc
        mov eax, 1
        cpuid
        xor eax, eax
        bt edx, 4
        adc eax, 0
        pop ebx
        ret
.no_tsc:
        xor eax, eax
        pop ebx
        ret

; u64 cpu_rdtsc64(void), caller checks cpu_has_tsc
global _cpu_rdtsc64
_cpu_rdtsc64:
        rdtsc
        ret

; ---------------------------------------------------------------------------
; service wrappers (cdecl, preserve ebx esi edi ebp)

global _vmm_sys_vm
_vmm_sys_vm:
        push ebx
        VMMCALL SVC_Get_Sys_VM_Handle
        mov eax, ebx
        pop ebx
        ret

global _vmm_cur_vm
_vmm_cur_vm:
        push ebx
        VMMCALL SVC_Get_Cur_VM_Handle
        mov eax, ebx
        pop ebx
        ret

; u32 vmm_version(void): 0300h Windows 3.0, 030Ah Windows 3.1
global _vmm_version
_vmm_version:
        push ecx
        push esi
        VMMCALL SVC_Get_VMM_Version
        movzx eax, ax
        pop esi
        pop ecx
        ret

; u32 vmm_get_ddb(u32 id): DDB of a VxD by device id, 0 none (VMM 4.0)
global _vmm_get_ddb
_vmm_get_ddb:
        push ebx
        push ecx
        push edi
        mov eax, [esp+16]
        xor edi, edi
        xor ecx, ecx
        VMMCALL SVC_Get_DDB
        mov eax, ecx
        jnc .ok
        xor eax, eax
.ok:    pop edi
        pop ecx
        pop ebx
        ret

; u32 vmm_get_system_init_state(void), guarded entry for Windows 98/Me.
; Called from the Appy batch, the keyboard global event and profile checks.
; VMM patches the dynalink on the first call. Timer and priority dispatch
; thunks do not query it. Return a retry without calling it if IF is clear.
%ifdef WIN9X
global _vmm_get_system_init_state
_vmm_get_system_init_state:
        pushfd
        pop eax
        test eax, 200h
        jnz _vmm_init_state
        mov eax, -2             ; SYSSTATE_IF_CLEAR
        ret
%endif

global _vmm_init_state
_vmm_init_state:
        push ecx
        push edx
        VMMCALL SVC_VMM_GetSystemInitState
        pop edx
        pop ecx
        ret

global _vmm_system_time
_vmm_system_time:
        VMMCALL SVC_Get_System_Time
        ret

; u32 vmm_page_alloc(u32 npages, u32 alignmask, u32 maxphyspg, u32 flags, u32 *phys, u32 *lin)
global _vmm_page_alloc
_vmm_page_alloc:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword [ebp+20]     ; flags
        push dword [ebp+24]     ; PhysAddr ptr
        push dword [ebp+16]     ; maxPhys
        push dword 0            ; minPhys
        push dword [ebp+12]     ; AlignMask
        push dword 0            ; VM
        push dword 1            ; PG_SYS
        push dword [ebp+8]      ; nPages
        VMMCALL SVC__PageAllocate
        add esp, 32
        mov ecx, [ebp+28]
        mov [ecx], edx
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; void vmm_page_free(u32 handle)
global _vmm_page_free
_vmm_page_free:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword 0            ; flags
        push dword [ebp+8]
        VMMCALL SVC__PageFree
        add esp, 8
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; u32 vmm_map_phys(u32 phys, u32 len)
global _vmm_map_phys
_vmm_map_phys:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword 0
        push dword [ebp+12]
        push dword [ebp+8]
        VMMCALL SVC__MapPhysToLinear
        add esp, 12
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; const char *vmm_exec_path(u32 *dirlen): full path of the VMM (WIN386.EXE / VMM32.VXD),
; dirlen = characters before its file name
global _vmm_exec_path
_vmm_exec_path:
        push ebx
        VMMCALL SVC_Get_Exec_Path
        mov eax, [esp+8]
        mov [eax], ecx
        mov eax, edx
        pop ebx
        ret

; const char *vmm_config_dir(void): the directory that holds SYSTEM.INI (the Windows
; directory); the string ends with a backslash
global _vmm_config_dir
_vmm_config_dir:
        VMMCALL SVC_Get_Config_Directory
        mov eax, edx
        ret

%endif

; u32 ifs_r0io(u32 func, u32 ebx, u32 ecx, u32 edx, void *esi, void *edi,
;              u32 *err, struct ifs_r0_regs *regs)
; IFSMgr_Ring0_FileIO: rename takes the source in ESI and destination in EDX.
; Return the byte count (ECX) for D600..D603 on success, EAX otherwise.
; err receives carry. If regs is supplied, save raw EAX and ECX there.
global _ifs_r0io
_ifs_r0io:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov eax, [ebp+8]
        mov ebx, [ebp+12]
        mov ecx, [ebp+16]
        mov edx, [ebp+20]
        mov esi, [ebp+24]
        mov edi, [ebp+28]
%ifdef TEST_VXD_ENTRY
        ; Let the host mock set the service's EAX, ECX and CF.
        push 0
        push ecx
        push eax
        mov eax, esp
        push eax
        push edi
        push esi
        push edx
        push ebx
        call _mock_ifs_r0io
        add esp, 20
        pop eax
        pop ecx
        bt dword [esp], 0
        lea esp, [esp+4]
%else
        VMMCALL 00400032h       ; IFSMgr_Ring0_FileIO
%endif
        mov edx, [ebp+32]
        mov dword [edx], 0
        setc byte [edx]
        mov ebx, [ebp+36]
        test ebx, ebx
        jz .result
        mov [ebx], eax
        mov [ebx+4], ecx
.result:
        cmp dword [edx], 0
        jne .done
        mov edx, [ebp+8]
        sub edx, 0D600h
        cmp edx, 3
        ja .done
        mov eax, ecx
.done:  pop edi
        pop esi
        pop ebx
        pop ebp
        ret

%ifndef TEST_VXD_ENTRY
; const char *vmm_profile_string(const char *section, const char *key, const char *def):
; SYSTEM.INI [section] key=; a NULL section means [386Enh]. Returns the value or def.
global _vmm_profile_string
_vmm_profile_string:
        push esi
        push edi
        mov esi, [esp+12]
        mov edi, [esp+16]
        mov edx, [esp+20]
        VMMCALL SVC_Get_Profile_String
        mov eax, edx
        pop edi
        pop esi
        ret

; u32 vmm_heap_alloc(u32 size)
global _vmm_heap_alloc
_vmm_heap_alloc:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword 1            ; HeapZeroInit
        push dword [ebp+8]
        VMMCALL SVC__HeapAllocate
        add esp, 8
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; u32 vmm_alloc_v86_cb(void *func, u32 ref)  -> seg:off or 0
global _vmm_alloc_v86_cb
_vmm_alloc_v86_cb:
        push ebx
        push esi
        push edi
        mov esi, [esp+16]
        mov edx, [esp+20]
        VMMCALL SVC_Allocate_V86_Call_Back
        jnc .ok
        xor eax, eax
.ok:    pop edi
        pop esi
        pop ebx
        ret

; u32 vmm_set_timeout(u32 ms, void *func, u32 ref) -> handle
global _vmm_set_timeout
_vmm_set_timeout:
        push ebx
        push esi
        push edi
        mov eax, [esp+16]
        mov esi, [esp+20]
        mov edx, [esp+24]
        VMMCALL SVC_Set_Global_Time_Out
        mov eax, esi
        pop edi
        pop esi
        pop ebx
        ret

%ifdef PKG_HID
; Windows 98 DDK VTD services: minimum in EBX, period in EAX, carry on failure.
global _vtd_minimum
_vtd_minimum:
        push ebx
        VMMCALL SVC_VTD_Get_Version
        mov eax, ebx
        pop ebx
        ret

global _vtd_begin_period
_vtd_begin_period:
        mov eax, [esp+4]
        VMMCALL SVC_VTD_Begin_Min_Int_Period
        setnc al
        movzx eax, al
        ret

global _vtd_end_period
_vtd_end_period:
        mov eax, [esp+4]
        VMMCALL SVC_VTD_End_Min_Int_Period
        ret

global _vtd_current_period
_vtd_current_period:
        VMMCALL SVC_VTD_Get_Interrupt_Period
        ret
%endif

; void vmm_cancel_timeout(u32 h)
global _vmm_cancel_timeout
_vmm_cancel_timeout:
        push esi
        mov esi, [esp+8]
        VMMCALL SVC_Cancel_Time_Out
        pop esi
        ret

; u32 vmm_global_event(void *func, u32 ref)
global _vmm_global_event
_vmm_global_event:
        push ebx
        push esi
        push edi
        mov esi, [esp+16]
        mov edx, [esp+20]
        VMMCALL SVC_Schedule_Global_Event
        mov eax, esi
        pop edi
        pop esi
        pop ebx
        ret

; u32 vmm_priority_event(u32 boost, u32 vm, u32 flags, u32 ref, void *func, u32 timeout)
; Call_Priority_VM_Event honours PEF_WAIT_NOT_NESTED_EXEC (40h) on 95, 98 and Me,
; although the 98 DDK help lists it only for Call_Restricted_Event: guest probes
; saw no event with it run on a thread inside a nested execution block. Events
; that read the registry use it (PEF_SYSTEM_WORK, 6Bh).
global _vmm_priority_event
_vmm_priority_event:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov eax, [ebp+8]
        mov ebx, [ebp+12]
        mov ecx, [ebp+16]
        mov edx, [ebp+20]
        mov esi, [ebp+24]
        mov edi, [ebp+28]
        VMMCALL SVC_Call_Priority_VM_Event
        mov eax, esi
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; void vmm_heap_free(void *p)
global _vmm_heap_free
_vmm_heap_free:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        push dword 0
        push dword [ebp+8]
        VMMCALL SVC__HeapFree
        add esp, 8
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; Configuration Manager (Windows 95/98/ME) services: C functions, arguments copied through
%macro CMWRAP 3
global %1
%1:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
%assign i %3
%rep %3
        push dword [ebp + 4 + 4*i]
%assign i i-1
%endrep
        int 20h
        dd (0x33 << 16) | %2
        add esp, 4*%3
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
%endmacro

CMWRAP _cm_get_version, 0, 0
CMWRAP _cm_locate_devnode, 2, 3
CMWRAP _cm_get_parent, 3, 3
CMWRAP _cm_get_child, 4, 3
CMWRAP _cm_get_sibling, 5, 3
CMWRAP _cm_get_device_id, 7, 4
CMWRAP _cm_create_devnode, 11, 4
CMWRAP _cm_remove_subtree, 13, 2
CMWRAP _cm_register_device_driver, 14, 4
CMWRAP _cm_register_enumerator, 15, 3
CMWRAP _cm_call_at_appy_time, 78, 3
CMWRAP _cm_setup_devnode, 52, 2
CMWRAP _cm_get_devnode_status, 54, 4
CMWRAP _cm_get_alloc_log_conf, 59, 3
CMWRAP _cm_read_registry_value, 62, 7
CMWRAP _cm_write_registry_value, 63, 7
CMWRAP _cm_set_private_problem, 80, 3

; VMM registry services (C convention, VMM 4.0): arguments copied through
%macro REGWRAP 3-4 00010000h
global %1
%1:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
%assign i %3
%rep %3
        push dword [ebp + 4 + 4*i]
%assign i i-1
%endrep
        int 20h
        dd %4 | %2
        add esp, 4*%3
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
%endmacro

REGWRAP _vmm_reg_open, 148h, 3
REGWRAP _vmm_reg_close, 149h, 1
REGWRAP _vmm_reg_enum, 14Ch, 4
REGWRAP _vmm_reg_delete_value, 14Fh, 2
REGWRAP _vmm_reg_query, 151h, 6
%ifdef PKG_HID
; Windows Me DDK VMM.INC, registry services.
REGWRAP _vmm_reg_create, 14Ah, 3
REGWRAP _vmm_reg_set, 152h, 6
REGWRAP _vmm_reg_flush, 155h, 1
; Windows 98 DDK VCOMM.INC service table, VMM.INC VCOMM_DEVICE_ID,
; and VXDWRAPS.H C argument lists. The table starts at ordinal zero.
REGWRAP _vcomm_open,     04h, 2, 002B0000h
REGWRAP _vcomm_state,    05h, 3, 002B0000h
REGWRAP _vcomm_setup,    07h, 6, 002B0000h
REGWRAP _vcomm_close,    09h, 1, 002B0000h
; The Windows 95 and 98 DDKs agree on this ordinal and C signature.
REGWRAP _vcomm_clear_error, 0Bh, 3, 002B0000h
REGWRAP _vcomm_escape,   0Eh, 4, 002B0000h
REGWRAP _vcomm_rx_mask,  10h, 3, 002B0000h
REGWRAP _vcomm_ack,      11h, 3, 002B0000h
REGWRAP _vcomm_read,     13h, 4, 002B0000h
REGWRAP _vcomm_notify,   14h, 3, 002B0000h
REGWRAP _vcomm_error,    15h, 1, 002B0000h
%endif

; void mmdevldr_register(u32 dn, void *handler, u32 ref): MMDEVLDR_Register_Device_Driver
; (EAX devnode, EBX configuration handler, ECX reference data)
global _mmdevldr_register
_mmdevldr_register:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        mov eax, [ebp+8]
        mov ebx, [ebp+12]
        mov ecx, [ebp+16]
        int 20h
        dd 044A0000h
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

%ifdef WIN9X
; CM_Call_At_Appy_Time callback: C function with the reference data on the stack
extern _vxd_appy
global _thk_appy
_thk_appy:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        cld
        push dword [ebp+8]
        call _vxd_appy
        add esp, 4
        xor eax, eax            ; CR_SUCCESS
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; CONFIGMG calls the enumerator handler as a C function
extern _vxd_cmenum
global _thk_cmenum
_thk_cmenum:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        cld
        push dword [ebp+24]
        push dword [ebp+20]
        push dword [ebp+16]
        push dword [ebp+12]
        push dword [ebp+8]
        call _vxd_cmenum
        add esp, 20
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret

; CONFIGMG calls the configuration handler as a C function
extern _vxd_cmconfig
global _thk_cmconfig
_thk_cmconfig:
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        cld
        push dword [ebp+24]
        push dword [ebp+20]
        push dword [ebp+16]
        push dword [ebp+12]
        push dword [ebp+8]
        call _vxd_cmconfig
        add esp, 20
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
%endif

; nested execution helpers: all take the client register pointer (crs) last
%macro NESTWRAP 2
global %1
%1:
        push ebp
        push ebx
        mov ebp, [esp+12]
        VMMCALL SVC_Get_Cur_VM_Handle
        VMMCALL %2
        pop ebx
        pop ebp
        ret
%endmacro

NESTWRAP _vmm_begin_nest, SVC_Begin_Nest_Exec
NESTWRAP _vmm_begin_nest_v86, SVC_Begin_Nest_V86_Exec
NESTWRAP _vmm_end_nest, SVC_End_Nest_Exec
NESTWRAP _vmm_resume_exec, SVC_Resume_Exec

; void vmm_far_call(u32 seg, u32 off, void *crs)
global _vmm_far_call
_vmm_far_call:
        push ebp
        push ebx
        mov ecx, [esp+12]
        mov edx, [esp+16]
        mov ebp, [esp+20]
        VMMCALL SVC_Get_Cur_VM_Handle
        VMMCALL SVC_Simulate_Far_Call
        pop ebx
        pop ebp
        ret

; void vmm_exec_int(u32 n, void *crs)
global _vmm_exec_int
_vmm_exec_int:
        push ebp
        push ebx
        mov eax, [esp+12]
        mov ebp, [esp+16]
        VMMCALL SVC_Get_Cur_VM_Handle
        VMMCALL SVC_Exec_Int
        pop ebx
        pop ebp
        ret

; void vmm_save_client(void *buf, void *crs) / vmm_restore_client(void *buf, void *crs)
global _vmm_save_client
_vmm_save_client:
        push ebp
        push edi
        mov edi, [esp+12]
        mov ebp, [esp+16]
        VMMCALL SVC_Save_Client_State
        pop edi
        pop ebp
        ret

global _vmm_restore_client
_vmm_restore_client:
        push ebp
        push esi
        mov esi, [esp+12]
        mov ebp, [esp+16]
        VMMCALL SVC_Restore_Client_State
        pop esi
        pop ebp
        ret

; void vmm_begin_crit(void) / vmm_end_crit(void)
global _vmm_begin_crit
_vmm_begin_crit:
        push ecx
        mov ecx, 1              ; Block_Svc_Ints
        VMMCALL SVC_Begin_Critical_Section
        pop ecx
        ret

global _vmm_end_crit
_vmm_end_crit:
        VMMCALL SVC_End_Critical_Section
        ret

; u32 vpicd_virtualize(void *vid) -> handle or 0
global _vpicd_virtualize
_vpicd_virtualize:
        push edi
        mov edi, [esp+8]
        VMMCALL SVC_VPICD_Virtualize_IRQ
        jnc .ok
        xor eax, eax
.ok:    pop edi
        ret

global _vpicd_force_default
_vpicd_force_default:
        mov eax, [esp+4]
        VMMCALL SVC_VPICD_Force_Default_Behavior
        ret

global _vpicd_phys_eoi
_vpicd_phys_eoi:
        mov eax, [esp+4]
        VMMCALL SVC_VPICD_Phys_EOI
        ret

global _vpicd_unmask
_vpicd_unmask:
        mov eax, [esp+4]
        VMMCALL SVC_VPICD_Physically_Unmask
        ret

global _vpicd_mask
_vpicd_mask:
        mov eax, [esp+4]
        VMMCALL SVC_VPICD_Physically_Mask
        ret

; int vkd_force_keys(u8 *buf, u32 n) -> number of keys not accepted
global _vkd_force_keys
_vkd_force_keys:
        push esi
        mov esi, [esp+8]
        mov ecx, [esp+12]
        VMMCALL SVC_VKD_Force_Keys
        jc .full
        xor ecx, ecx
.full:  mov eax, ecx
        pop esi
        ret

; u32 vkd_kbd_owner(void)
global _vkd_kbd_owner
_vkd_kbd_owner:
        push ebx
        VMMCALL SVC_VKD_Get_Kbd_Owner
        mov eax, ebx
        pop ebx
        ret

; u64-free cpu helpers
global _cpu_rdtsc_lo
_cpu_rdtsc_lo:
        rdtsc
        ret
%endif
