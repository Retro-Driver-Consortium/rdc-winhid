/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * vmwhost.c - the PS/2 decoder's two host calls for the VMware absolute mouse
 * (record 0027 section 7) in the NT images: the hypervisor's name from CPUID
 * and the backdoor IN with the full register set. x64 has no inline assembler;
 * its two instruction sequences are in vmw64.asm.
 *
 * Where VMware Tools' mouse driver is installed it owns the backdoor: its
 * service "vmmouse" is looked for at every start of the PS/2 driver, and
 * while it is there no access reaches the port.
 */
#include "ntdrv.h"
#include "wh_transport.h"

#ifdef USB_WDM
#define KEY_FLAGS (OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE)
#else
#define KEY_FLAGS OBJ_CASE_INSENSITIVE
#endif

static BOOLEAN ToolsMouse;

/* PASSIVE_LEVEL, before the adapter's probes. Only a key that is not there
   opens the port: an answer that says nothing may hide the service. */
void VmwHostStart(void)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE key;
    NTSTATUS status;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\vmmouse");
    InitializeObjectAttributes(&attributes, &name, KEY_FLAGS, NULL, NULL);
    status = ZwOpenKey(&key, KEY_READ, &attributes);
    if (NT_SUCCESS(status)) ZwClose(key);
    ToolsMouse = (BOOLEAN)(status != STATUS_OBJECT_NAME_NOT_FOUND && status != STATUS_OBJECT_PATH_NOT_FOUND);
}

#ifdef _M_AMD64
int VmwCpuid(wh_u32 sig[3]);
void VmwIn(wh_u32 regs[WH_VMW_REGS]);
#else
/* The ID flag of EFLAGS toggles only where CPUID exists (not on a 386 or an
   early 486). */
static int VmwCpuid(wh_u32 sig[3])
{
    wh_u32 changed, vb = 0, vc = 0, vd = 0;

    __asm {
        pushfd
        pop eax
        mov ecx, eax
        xor eax, 200000h
        push eax
        popfd
        pushfd
        pop eax
        xor eax, ecx
        push ecx
        popfd
        mov changed, eax
    }
    if (!(changed & 0x200000)) return 0;
    __asm {
        push ebx
        xor eax, eax
        cpuid
        or eax, eax
        jz none
        mov eax, 1
        cpuid
        test ecx, 80000000h             ; a hypervisor is present
        jz none
        mov eax, 40000000h
        cpuid
        mov vb, ebx
        mov vc, ecx
        mov vd, edx
    none:
        pop ebx
    }
    sig[0] = vb;
    sig[1] = vc;
    sig[2] = vd;
    return vb || vc || vd;
}

static void VmwIn(wh_u32 regs[WH_VMW_REGS])
{
    wh_u32 ra = regs[WH_VMW_EAX], rb = regs[WH_VMW_EBX], rc = regs[WH_VMW_ECX];
    wh_u32 rd = regs[WH_VMW_EDX], rsi = regs[WH_VMW_ESI], rdi = regs[WH_VMW_EDI];

    __asm {
        push ebx
        push esi
        push edi
        mov eax, ra
        mov ebx, rb
        mov ecx, rc
        mov edx, rd
        mov esi, rsi
        mov edi, rdi
        in eax, dx
        mov ra, eax
        mov rb, ebx
        mov rc, ecx
        mov rd, edx
        mov rsi, esi
        mov rdi, edi
        pop edi
        pop esi
        pop ebx
    }
    regs[WH_VMW_EAX] = ra;
    regs[WH_VMW_EBX] = rb;
    regs[WH_VMW_ECX] = rc;
    regs[WH_VMW_EDX] = rd;
    regs[WH_VMW_ESI] = rsi;
    regs[WH_VMW_EDI] = rdi;
}
#endif

wh_s32 wh_ps2_hypervisor(wh_u32 sig[3])
{
    return VmwCpuid(sig) ? WH_OK : WH_ABSENT;
}

wh_s32 wh_vmw_backdoor(wh_u32 regs[WH_VMW_REGS])
{
    if (ToolsMouse) return WH_DENIED;
    VmwIn(regs);
    return WH_OK;
}
