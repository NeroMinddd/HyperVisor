#include <ntddk.h>
#include <intrin.h>
#include "vmcs.h"

static VOID AdvanceGuestRip(ULONG64 Len) {
    ULONG64 guestRip = 0;
    __vmx_vmread(VMCS_GUEST_RIP, &guestRip);
    __vmx_vmwrite(VMCS_GUEST_RIP, guestRip + Len);
}

static VOID HandleCpuid(PVMEXIT_CONTEXT Regs, ULONG64 InstLen) {
    int info[4] = { 0 };
    UINT32 leaf = (UINT32)Regs->Rax;
    UINT32 subLeaf = (UINT32)Regs->Rcx;

    if (leaf >= CPUID_HYPERVISOR_LEAF_MIN && leaf <= CPUID_HYPERVISOR_LEAF_MAX) {
        info[0] = 0;
        info[1] = 0;
        info[2] = 0;
        info[3] = 0;
    }
    else {
        __cpuidex(info, (int)leaf, (int)subLeaf);
        if (leaf == 1) {
            info[2] &= ~(int)CPUID_HYPERVISOR_PRESENT;
        }
    }

    Regs->Rax = (ULONG64)(UINT32)info[0];
    Regs->Rbx = (ULONG64)(UINT32)info[1];
    Regs->Rcx = (ULONG64)(UINT32)info[2];
    Regs->Rdx = (ULONG64)(UINT32)info[3];

    AdvanceGuestRip(InstLen);
}

static BOOLEAN TryReadMsr(UINT32 Msr, ULONG64* Value) {
    __try {
        *Value = __readmsr(Msr);
        return TRUE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return FALSE;
    }
}

static BOOLEAN TryWriteMsr(UINT32 Msr, ULONG64 Value) {
    __try {
        __writemsr(Msr, Value);
        return TRUE;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return FALSE;
    }
}

static BOOLEAN InjectGuestGeneralProtection(VOID) {
    ULONG injectionInfo = VM_ENTRY_INJECTION_VALID |
        VM_ENTRY_INJECTION_DELIVER_ERROR_CODE |
        VM_ENTRY_INJECTION_HARDWARE_EXCEPTION |
        EXCEPTION_VECTOR_GENERAL_PROTECTION;

    return __vmx_vmwrite(VMCS_CTRL_VMENTRY_EXCEPTION_ERROR_CODE, 0) == 0 &&
        __vmx_vmwrite(VMCS_CTRL_VMENTRY_INTERRUPTION_INFO, injectionInfo) == 0;
}

static BOOLEAN IsHypervisorMsr(UINT32 Msr) {
    return Msr >= MSR_HYPERVISOR_RANGE_MIN && Msr <= MSR_HYPERVISOR_RANGE_MAX;
}

static PVCPU_DATA GetCurrentVcpu(VOID) {
    PROCESSOR_NUMBER processorNumber;
    KeGetCurrentProcessorNumberEx(&processorNumber);
    ULONG processorIndex = KeGetProcessorIndexFromNumber(&processorNumber);
    return VcpuDataArray && processorIndex < ProcessorCount
        ? &VcpuDataArray[processorIndex]
        : NULL;
}

static BOOLEAN ReadGuestHypervisorMsrShadow(UINT32 Msr, ULONG64* Value) {
    if (Msr < MSR_HYPERVISOR_CRASH_MIN ||
        Msr > MSR_HYPERVISOR_CRASH_MAX || !Value) {
        return FALSE;
    }

    PVCPU_DATA vcpu = GetCurrentVcpu();
    if (!vcpu) {
        return FALSE;
    }

    *Value = vcpu->HypervisorCrashMsrShadow[Msr - MSR_HYPERVISOR_CRASH_MIN];
    return TRUE;
}

static BOOLEAN WriteGuestHypervisorMsrShadow(UINT32 Msr, ULONG64 Value) {
    if (Msr < MSR_HYPERVISOR_CRASH_MIN ||
        Msr > MSR_HYPERVISOR_CRASH_MAX) {
        return FALSE;
    }

    PVCPU_DATA vcpu = GetCurrentVcpu();
    if (!vcpu) {
        return FALSE;
    }

    vcpu->HypervisorCrashMsrShadow[Msr - MSR_HYPERVISOR_CRASH_MIN] = Value;
    return TRUE;
}

static BOOLEAN EptInvalidateCurrentCore(UINT64 Eptp) {
    INVEPT_DESC desc = { 0 };
    desc.Eptp = Eptp;
    desc.Reserved = 0;

    return AsmInvept(INVEPT_TYPE_SINGLE_CONTEXT, &desc);
}

static volatile LONG g_CpuidExitCount = 0;
static volatile LONG g_SerialEventCount = 0;

static VOID SerialOutByte(UCHAR Byte) {
    static const USHORT ComBases[] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    for (ULONG i = 0; i < RTL_NUMBER_OF(ComBases); i++) {
        __outbyte(ComBases[i], Byte);
    }
}

static VOID SerialOutHex64(UINT64 Value) {
    static const char Hex[] = "0123456789abcdef";
    for (int shift = 60; shift >= 0; shift -= 4) {
        SerialOutByte((UCHAR)Hex[(Value >> shift) & 0xFULL]);
    }
}

static VOID SerialOutText(const char* Text) {
    if (!Text) {
        return;
    }
    while (*Text) {
        SerialOutByte((UCHAR)*Text++);
    }
}

VOID VmxSerialInit(VOID) {
    static const USHORT ComBases[] = { 0x3F8, 0x2F8, 0x3E8, 0x2E8 };
    for (ULONG i = 0; i < RTL_NUMBER_OF(ComBases); i++) {
        __outbyte((USHORT)(ComBases[i] + 1), 0x00);
        __outbyte((USHORT)(ComBases[i] + 3), 0x80);
        __outbyte(ComBases[i], 0x01);
        __outbyte((USHORT)(ComBases[i] + 1), 0x00);
        __outbyte((USHORT)(ComBases[i] + 3), 0x03);
        __outbyte((USHORT)(ComBases[i] + 2), 0xC7);
        __outbyte((USHORT)(ComBases[i] + 4), 0x0B);
    }
    SerialOutText("HYPER2 SERIAL BLACK BOX\r\n");
}

static VOID SerialLogVmExit(UINT64 ExitReason, UINT64 ExitQualification,
    UINT64 GuestRip, UINT64 GuestPhysicalAddress, LONG64 SameRipCount) {
    LONG eventIndex = InterlockedIncrement(&g_SerialEventCount);
    BOOLEAN thresholdLog = SameRipCount == 1 || SameRipCount == 10 ||
        SameRipCount == 100 || SameRipCount == 1000 || SameRipCount == 5000;

    if (eventIndex <= 64 || thresholdLog) {
        SerialOutText("VX ");
        SerialOutHex64((UINT16)(ExitReason & 0xFFFF));
        SerialOutText(" R ");
        SerialOutHex64(GuestRip);
        SerialOutText(" Q ");
        SerialOutHex64(ExitQualification);
        if (((UINT16)(ExitReason & 0xFFFF)) == EXIT_REASON_EPT_VIOLATION) {
            SerialOutText(" GPA ");
            SerialOutHex64(GuestPhysicalAddress);
        }
        SerialOutText(" C ");
        SerialOutHex64((UINT64)SameRipCount);
        SerialOutText("\r\n");
    }
}

BOOLEAN HasHandledCpuidExit(VOID) {
    return InterlockedCompareExchange(&g_CpuidExitCount, 0, 0) != 0;
}

ULONG VmExitHandler(PVMEXIT_CONTEXT Regs) {
    ULONG64 exitReason = 0;
    ULONG64 exitQual = 0;
    ULONG64 instLen = 0;
    ULONG64 guestRip = 0;
    ULONG64 guestPhysicalAddress = 0;

    if (__vmx_vmread(VMCS_EXIT_REASON, &exitReason) != 0 ||
        __vmx_vmread(VMCS_EXIT_QUALIFICATION, &exitQual) != 0 ||
        __vmx_vmread(VMCS_VM_EXIT_INSTRUCTION_LEN, &instLen) != 0 ||
        __vmx_vmread(VMCS_GUEST_RIP, &guestRip) != 0) {
        return 0;
    }

    UINT16 basicExitReason = (UINT16)(exitReason & 0xFFFF);
    if (basicExitReason == EXIT_REASON_EPT_VIOLATION &&
        __vmx_vmread(VMCS_GUEST_PHYSICAL_ADDRESS, &guestPhysicalAddress) != 0) {
        return 0;
    }

    PVCPU_DATA vcpu = GetCurrentVcpu();
    if (vcpu) {
        if (vcpu->LastVmExitGuestRip == guestRip &&
            vcpu->LastVmExitReason == exitReason) {
            InterlockedIncrement64(&vcpu->VmExitSameRipCount);
        }
        else {
            InterlockedExchange64(&vcpu->VmExitSameRipCount, 1);
        }
        vcpu->LastVmExitReason = exitReason;
        vcpu->LastVmExitQualification = exitQual;
        vcpu->LastVmExitGuestRip = guestRip;
        vcpu->LastVmExitGuestPhysicalAddress = guestPhysicalAddress;
        LONG64 exitCount = InterlockedIncrement64(&vcpu->VmExitCount);
        LONG64 sameRipCount = vcpu->VmExitSameRipCount;
        SerialLogVmExit(exitReason, exitQual, guestRip,
            guestPhysicalAddress, sameRipCount);
        UNREFERENCED_PARAMETER(exitCount);
    }


    switch (basicExitReason) {
    case EXIT_REASON_CPUID:
        HandleCpuid(Regs, instLen);
        InterlockedIncrement(&g_CpuidExitCount);
        break;

    case EXIT_REASON_VMCALL:
        if (Regs->Rax == VMCALL_INVEPT_CURRENT_CORE) {
            EptInvalidateCurrentCore(Regs->Rcx);
        }
        AdvanceGuestRip(instLen);
        break;

    case EXIT_REASON_RDMSR: {
        UINT32 msr = (UINT32)Regs->Rcx;
        ULONG64 value = 0;
        BOOLEAN virtualizedHypervisorMsr = ReadGuestHypervisorMsrShadow(msr, &value);
        BOOLEAN faulted = virtualizedHypervisorMsr
            ? FALSE
            : (IsHypervisorMsr(msr) || !TryReadMsr(msr, &value));
        if (faulted) {
            if (!InjectGuestGeneralProtection()) {
                return 0;
            }
            break;
        }

        Regs->Rax = (ULONG64)(UINT32)value;
        Regs->Rdx = (ULONG64)(UINT32)(value >> 32);
        AdvanceGuestRip(instLen);
        break;
    }

    case EXIT_REASON_WRMSR: {
        UINT32 msr = (UINT32)Regs->Rcx;
        ULONG64 value = ((ULONG64)(UINT32)Regs->Rdx << 32) | (UINT32)Regs->Rax;
        BOOLEAN virtualizedHypervisorMsr = WriteGuestHypervisorMsrShadow(msr, value);
        BOOLEAN faulted = virtualizedHypervisorMsr
            ? FALSE
            : (IsHypervisorMsr(msr) || !TryWriteMsr(msr, value));
        if (faulted) {
            if (!InjectGuestGeneralProtection()) {
                return 0;
            }
            break;
        }

        AdvanceGuestRip(instLen);
        break;
    }

    case EXIT_REASON_EPT_VIOLATION: {
        if (!EptHandleHookViolation(&g_EptState, guestPhysicalAddress, exitQual)) {
            return 0;
        }
        break;
    }

    case EXIT_REASON_MONITOR_TRAP_FLAG:
        EptHandleMtf(&g_EptState);
        break;

    case EXIT_REASON_VMX_PREEMPTION_TIMER: {
        ULONG64 pinControls = 0;
        if (__vmx_vmread(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, &pinControls) != 0) {
            return 0;
        }

        ULONG64 vmxBasic = __readmsr(IA32_VMX_BASIC);
        ULONG pinControlsMsr = (ULONG)((vmxBasic & (1ULL << 55)) != 0
            ? IA32_VMX_TRUE_PINBASED_CTLS
            : IA32_VMX_PINBASED_CTLS);
        ULONG64 requiredPinControls = __readmsr(pinControlsMsr) & 0xFFFFFFFFULL;
        if ((requiredPinControls & PIN_BASED_VMX_PREEMPTION_TIMER) != 0) {
            return 0;
        }

        pinControls &= ~(ULONG64)PIN_BASED_VMX_PREEMPTION_TIMER;
        if (__vmx_vmwrite(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, pinControls) != 0) {
            return 0;
        }

        ULONG64 verifiedPinControls = 0;
        if (__vmx_vmread(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, &verifiedPinControls) != 0 ||
            (verifiedPinControls & PIN_BASED_VMX_PREEMPTION_TIMER) != 0) {
            return 0;
        }

        break;
    }

    case EXIT_REASON_TPR_BELOW_THRESHOLD:
        break;

    case EXIT_REASON_INVALID_GUEST_STATE:
        return 2;

    default:
        return 0;
    }

    return 1;
}

__declspec(noreturn) VOID VmExitFatalFailure(ULONG64 FailureCode) {
    ULONG64 exitReason = 0;
    ULONG64 exitQual = 0;
    ULONG64 vmInstructionError = 0;

    __vmx_vmread(VMCS_EXIT_REASON, &exitReason);
    __vmx_vmread(VMCS_EXIT_QUALIFICATION, &exitQual);
    __vmx_vmread(VMCS_VM_INSTRUCTION_ERROR, &vmInstructionError);

    KeBugCheckEx(MANUALLY_INITIATED_CRASH,
        (ULONG_PTR)FailureCode,
        (ULONG_PTR)(exitReason & 0xFFFF),
        (ULONG_PTR)exitQual,
        (ULONG_PTR)vmInstructionError);
}
