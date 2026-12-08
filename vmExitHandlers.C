#include <ntddk.h>
#include <intrin.h>
#include "vmcs.h"

static VOID AdvanceGuestRip(ULONG64 Len) {
    ULONG64 guestRip = 0;
    __vmx_vmread(VMCS_GUEST_RIP, &guestRip);
    __vmx_vmwrite(VMCS_GUEST_RIP, guestRip + Len);
}

static VOID HandleCpuid(PCPU_CONTEXT Regs, ULONG64 InstLen) {
    int info[4] = { 0 };
    UINT32 leaf = (UINT32)Regs->Rax;
    UINT32 subLeaf = (UINT32)Regs->Rcx;

    __cpuidex(info, (int)leaf, (int)subLeaf);

    if (leaf == 1) {
=        info[2] |= (1 << 31);
    }

    Regs->Rax = (ULONG64)(UINT32)info[0];
    Regs->Rbx = (ULONG64)(UINT32)info[1];
    Regs->Rcx = (ULONG64)(UINT32)info[2];
    Regs->Rdx = (ULONG64)(UINT32)info[3];

    AdvanceGuestRip(InstLen);
}

static BOOLEAN EptInvalidateCurrentCore(UINT64 Eptp) {
    INVEPT_DESC desc = { 0 };
    desc.Eptp = Eptp;
    desc.Reserved = 0;

    return AsmInvept(INVEPT_TYPE_SINGLE_CONTEXT, &desc);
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
=        if (Regs->Rax == VMCALL_INVEPT_CURRENT_CORE) {
            EptInvalidateCurrentCore(Regs->Rcx);
        }
        AdvanceGuestRip(instLen);
        break;

    case EXIT_REASON_EPT_VIOLATION:
        HandleEptViolation(&g_EptState);
        break;

    case EXIT_REASON_EPT_VIOLATION: {
    UINT64 gpa = 0;
    UINT64 exitQual = 0;
    __vmx_vmread(VMCS_GUEST_PHYSICAL_ADDRESS, &gpa);
    __vmx_vmread(VMCS_EXIT_QUALIFICATION, &exitQual);

    if (EptHandleHookViolation(&g_EptState, gpa, exitQual)) {
        break;
    }
    break;
    }

    case EXIT_REASON_MONITOR_TRAP_FLAG: {
        EptHandleMtf(&g_EptState);
        break;
    }

    default:
        KdPrint(("VmExitHandler: unhandled exit reason %u, qual 0x%llx\n",
                 basicExitReason, exitQual));
        return FALSE;
    }

    return TRUE;
}
