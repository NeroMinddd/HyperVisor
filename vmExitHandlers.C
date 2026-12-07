#pragma once
#include <ntddk.h>
#include <intrin.h>
#include <vmcs.h>

static void setGuestRipPos(ULONG64 len){
    ULONG64 guestRip = 0;
    __vmx_vmread(VMCS_GUEST_RIP, &guestRip);
    __vmx_vmwrite(VMCS_GUEST_RIP, guestRip + len);
}

static void handleCpuId(PCPU_CONTEXT regs, ULONG64 len){
    ULONG64 CpuInfo[4] = {0};
    ULONG64 RaxRg = regs->Rax;
    ULONG64 RcxRg = regs->Rcx;

    __cpuidex(CpuInfo, RaxRg, RcxRg);

    if(RaxRg = 1){
        CpuInfo[2] |= (1ULL << 31);
    }

    Regs->Rax = (ULONG64)cpuInfo[0];
    Regs->Rbx = (ULONG64)cpuInfo[1];
    Regs->Rcx = (ULONG64)cpuInfo[2];
    Regs->Rdx = (ULONG64)cpuInfo[3];

    setGuestRipPos(len);

}

BOOLEAN VmExitHandler(PCPU_CONTEXT Regs) {
    ULONG64 exitReason = 0;
    ULONG64 exitQual = 0;
    ULONG64 instLen = 0;

    __vmx_vmread(VMCS_EXIT_REASON, &exitReason);
    __vmx_vmread(VMCS_EXIT_QUALIFICATION, &exitQual);
    __vmx_vmread(VMCS_VM_EXIT_INSTRUCTION_LEN, &instLen);

    UINT16 basicExitReason = (UINT16)(exitReason & 0xFFFF);

    switch (basicExitReason) {
    case EXIT_REASON_CPUID:
        HandleCpuid(Regs, instLen);
        break;

    case EXIT_REASON_VMCALL:
        AdvanceGuestRip(instLen);
        break;

    default:
        KdPrint(("VmExitHandler: unhandled exit reason %u, qual 0x%llx\n",
                 basicExitReason, exitQual));
        return FALSE;
    }

    return TRUE;
}
