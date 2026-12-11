#include <ntddk.h>
#include "vmcs.h"
#include <intrin.h>
#include <stdint.h>

PVCPU_DATA g_LaunchingVcpu = NULL;

NTSTATUS InitVmcs(PVCPU_DATA Vcpu, PEPT_STATE Ept) {
    if (!Vcpu || !Vcpu->VmcsVa || !Vcpu->VmcsPa.QuadPart || !Ept || !Ept->Eptp) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG64 vmxBasic = __readmsr(IA32_VMX_BASIC);
    UINT32 revID = (UINT32)(vmxBasic & 0x7FFFFFFFULL);
    *(UINT32*)Vcpu->VmcsVa = revID;

    unsigned char vmxStatus = __vmx_vmclear((unsigned __int64*)&Vcpu->VmcsPa.QuadPart);
    if (vmxStatus != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    vmxStatus = __vmx_vmptrld((unsigned __int64*)&Vcpu->VmcsPa.QuadPart);
    if (vmxStatus != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    if (__vmx_vmwrite(VMCS_GUEST_VMCS_LINK_POINTER, ~0ULL) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    CPU_CONTEXT guestContext = { 0 };
    CAPTURED_SEGMENTS segments = { 0 };
    CaptureContext(&guestContext);
    CaptureSegmentsASM(&segments);

    NTSTATUS status = writeCtrlRg();
    if (!NT_SUCCESS(status)) return status;
    status = writeDR7();
    if (!NT_SUCCESS(status)) return status;
    status = writeGuestStateArea(&guestContext);
    if (!NT_SUCCESS(status)) return status;
    status = SetGuestState(&segments, &segments.Gdtr);
    if (!NT_SUCCESS(status)) return status;
    status = hostStateArea(&segments, &segments.Gdtr, Vcpu);
    if (!NT_SUCCESS(status)) return status;
    status = writeVmxControls(Vcpu);
    if (!NT_SUCCESS(status)) return status;

    return EptEnable(Ept);
}

static ULONG_PTR getRG(ULONG_PTR val, UINT64 fixedmsr0, UINT64 fixedmsr1) {
    ULONG_PTR fixed0 = (ULONG_PTR)__readmsr(fixedmsr0);
    ULONG_PTR fixed1 = (ULONG_PTR)__readmsr(fixedmsr1);

    val |= fixed0;
    val &= fixed1;

    return val;
}

NTSTATUS writeCtrlRg(VOID) {
    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_FIXED0, IA32_VMX_CR0_FIXED1);
    ULONG_PTR guestCr4 = getRG(cr4 & ~(ULONG_PTR)CR4_VMXE,
        IA32_VMX_CR4_FIXED0,
        IA32_VMX_CR4_FIXED1);

    if (__vmx_vmwrite(VMCS_GUEST_CR0, cr0getRG) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_CR4, guestCr4) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_CR3, cr3) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

NTSTATUS writeDR7(VOID) {
    ULONG_PTR dr7 = __readdr(7);

    dr7 &= ~0xFFULL;
    dr7 |= 0x400ULL;

    if (__vmx_vmwrite(VMCS_GUEST_DR7, dr7) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}

NTSTATUS writeGuestStateArea(PCPU_CONTEXT context) {
    ULONG_PTR flags = __readeflags();
    ULONG_PTR rsp = context->Rsp;
    ULONG_PTR rip = context->Rip;

    if (__vmx_vmwrite(VMCS_GUEST_RIP, rip) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_RSP, rsp) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_RFLAGS, flags) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

NTSTATUS fillSegmentData(
    ULONG64 gdtBase,
    USHORT  selector,
    ULONG   vmcsSelectorfield,
    ULONG   vmcsBasefield,
    ULONG   vmcsLimitfield,
    ULONG   vmcsArfield
) {
    if (__vmx_vmwrite(vmcsSelectorfield, selector) != 0) return STATUS_UNSUCCESSFUL;

    if (selector == 0) {
        if (__vmx_vmwrite(vmcsBasefield, 0) != 0) return STATUS_UNSUCCESSFUL;
        if (__vmx_vmwrite(vmcsLimitfield, 0) != 0) return STATUS_UNSUCCESSFUL;
        if (__vmx_vmwrite(vmcsArfield, 0x10000) != 0) return STATUS_UNSUCCESSFUL;
        return STATUS_SUCCESS;
    }

    ULONG64 offset = selector & 0xf8;
    ULONG64 descAddr = gdtBase + offset;
    ULONG64 desc = *(PULONG64)descAddr;

    ULONG64 base = ((desc >> 16) & 0xFFFFFFULL) |
        (((desc >> 56) & 0xFFULL) << 24);

    if (((desc >> 44) & 1ULL) == 0) {
        ULONG32 descHigh = *(ULONG32*)(descAddr + 8);
        base |= ((ULONG64)descHigh << 32);
    }

    ULONG64 limit = (desc & 0xFFFFULL) |
        (((desc >> 48) & 0xFULL) << 16);

    if ((desc >> 55) & 1ULL) {
        limit = (limit << 12) | 0xFFFULL;
    }

    ULONG accessRights = (ULONG)((desc >> 40) & 0xF0FFULL);

    if (__vmx_vmwrite(vmcsBasefield, base) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(vmcsLimitfield, limit) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(vmcsArfield, accessRights) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

NTSTATUS SetGuestState(PCAPTURED_SEGMENTS sgSt, PGDTR gdt) {
    if (!sgSt || !gdt) return STATUS_INVALID_PARAMETER;

    ULONG64 gdtBase = gdt->Base;
    NTSTATUS status = fillSegmentData(gdtBase, sgSt->Es, VMCS_GUEST_ES_SELECTOR, VMCS_GUEST_ES_BASE, VMCS_GUEST_ES_LIMIT, VMCS_GUEST_ES_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Cs, VMCS_GUEST_CS_SELECTOR, VMCS_GUEST_CS_BASE, VMCS_GUEST_CS_LIMIT, VMCS_GUEST_CS_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Ss, VMCS_GUEST_SS_SELECTOR, VMCS_GUEST_SS_BASE, VMCS_GUEST_SS_LIMIT, VMCS_GUEST_SS_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Ds, VMCS_GUEST_DS_SELECTOR, VMCS_GUEST_DS_BASE, VMCS_GUEST_DS_LIMIT, VMCS_GUEST_DS_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Fs, VMCS_GUEST_FS_SELECTOR, VMCS_GUEST_FS_BASE, VMCS_GUEST_FS_LIMIT, VMCS_GUEST_FS_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Gs, VMCS_GUEST_GS_SELECTOR, VMCS_GUEST_GS_BASE, VMCS_GUEST_GS_LIMIT, VMCS_GUEST_GS_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Ldtr, VMCS_GUEST_LDTR_SELECTOR, VMCS_GUEST_LDTR_BASE, VMCS_GUEST_LDTR_LIMIT, VMCS_GUEST_LDTR_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;
    status = fillSegmentData(gdtBase, sgSt->Tr, VMCS_GUEST_TR_SELECTOR, VMCS_GUEST_TR_BASE, VMCS_GUEST_TR_LIMIT, VMCS_GUEST_TR_AR_BYTES);
    if (!NT_SUCCESS(status)) return status;

    if (__vmx_vmwrite(VMCS_GUEST_FS_BASE, __readmsr(0xC0000100)) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_GS_BASE, __readmsr(0xC0000101)) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_GDTR_BASE, gdt->Base) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_GDTR_LIMIT, gdt->Limit) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_IDTR_BASE, sgSt->Idtr.Base) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_IDTR_LIMIT, sgSt->Idtr.Limit) != 0) return STATUS_UNSUCCESSFUL;

    if (__vmx_vmwrite(VMCS_GUEST_ACTIVITY_STATE, 0) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_INTERRUPTIBILITY_STATE, 0) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_GUEST_PENDING_DBG_EXCEPTIONS, 0) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

ULONG64 getRgBaseAddr(USHORT segment, ULONG64 gdtBase) {
    ULONG64 index = segment & 0xF8ULL;
    ULONG64 addr = gdtBase + index;
    ULONG64 desc = *(volatile ULONG64*)addr;

    ULONG64 base = ((desc >> 16) & 0xFFFFFFULL) |
        (((desc >> 56) & 0xFFULL) << 24);

    if (((desc >> 44) & 1ULL) == 0) {
        ULONG32 baseHigh = *(volatile ULONG32*)(addr + 8);
        base |= ((ULONG64)baseHigh << 32);
    }

    return base;
}

NTSTATUS hostStateArea(PCAPTURED_SEGMENTS sgSt, PGDTR gtr, PVCPU_DATA Vcpu) {
    if (!sgSt || !gtr || !Vcpu || !Vcpu->HostStackBase || !Vcpu->HostStackSize) {
        return STATUS_INVALID_PARAMETER;
    }

    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_FIXED0, IA32_VMX_CR0_FIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_FIXED0, IA32_VMX_CR4_FIXED1);

    if (__vmx_vmwrite(VMCS_HOST_CR0, cr0getRG) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_CR4, cr4getRG) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_CR3, cr3) != 0) return STATUS_UNSUCCESSFUL;

    if (__vmx_vmwrite(VMCS_HOST_ES_SELECTOR, sgSt->Es & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_CS_SELECTOR, sgSt->Cs & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_SS_SELECTOR, sgSt->Ss & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_DS_SELECTOR, sgSt->Ds & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_FS_SELECTOR, sgSt->Fs & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GS_SELECTOR, sgSt->Gs & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_TR_SELECTOR, sgSt->Tr & ~7U) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GDTR_BASE, gtr->Base) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_IDTR_BASE, sgSt->Idtr.Base) != 0) return STATUS_UNSUCCESSFUL;

    ULONG64 fsBase = __readmsr(0xC0000100);
    ULONG64 gsBase = __readmsr(0xC0000101);
    ULONG64 trBase = getRgBaseAddr(sgSt->Tr, gtr->Base);

    if (__vmx_vmwrite(VMCS_HOST_FS_BASE, fsBase) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GS_BASE, gsBase) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_TR_BASE, trBase) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_IA32_EFER, __readmsr(IA32_EFER_MSR)) != 0) return STATUS_UNSUCCESSFUL;

    Vcpu->HostRsp = (PVOID)(((ULONG64)Vcpu->HostStackBase + Vcpu->HostStackSize) & ~0xFULL);

    if (__vmx_vmwrite(VMCS_HOST_RSP, (ULONG64)Vcpu->HostRsp) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    if (__vmx_vmwrite(VMCS_HOST_RIP, (ULONG64)VmExitHandlerAsm) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}

static ULONG32 adjust(ULONG64 desired, UINT64 msr) {
    ULONG64 msrVal = __readmsr(msr);
    ULONG32 allowed0 = (ULONG32)(msrVal & 0xFFFFFFFFULL);
    ULONG32 allowed1 = (ULONG32)(msrVal >> 32);

    ULONG32 val = (ULONG32)desired;
    val |= allowed0;
    val &= allowed1;
    return val;
}

BOOLEAN PrepareGuestLaunch(ULONG64 GuestRsp, ULONG64 GuestRip) {
    if (!g_LaunchingVcpu ||
        __vmx_vmwrite(VMCS_GUEST_RSP, GuestRsp) != 0 ||
        __vmx_vmwrite(VMCS_GUEST_RIP, GuestRip) != 0) {
        return FALSE;
    }

    g_LaunchingVcpu->LaunchRsp = GuestRsp;
    return TRUE;
}

ULONG64 VmExitRecoverLaunchFailure(VOID) {
    PVCPU_DATA vcpu = g_LaunchingVcpu;
    if (!vcpu || vcpu->GuestLaunched || !vcpu->LaunchRsp) {
        return 0;
    }

    __vmx_off();
    vcpu->VmxOperationActive = FALSE;
    g_LaunchingVcpu = NULL;
    return vcpu->LaunchRsp;
}

static NTSTATUS LaunchGuestOnCore(PVCPU_DATA Vcpu) {
    if (!Vcpu || !Vcpu->VmxOperationActive || !Vcpu->VmcsPa.QuadPart) {
        return STATUS_INVALID_PARAMETER;
    }

    if (__vmx_vmptrld((unsigned __int64*)&Vcpu->VmcsPa.QuadPart) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    ULONG64 pinControls = 0;
    ULONG64 primaryControls = 0;
    ULONG64 exitControls = 0;
    ULONG64 msrBitmapPa = 0;
    if (__vmx_vmread(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, &pinControls) != 0 ||
        __vmx_vmread(VMCS_CTRL_PROC_BASED_EXEC_CONTROLS, &primaryControls) != 0 ||
        __vmx_vmread(VMCS_CTRL_VMEXIT_CONTROLS, &exitControls) != 0) {
        return STATUS_UNSUCCESSFUL;
    }
    if ((pinControls & PIN_BASED_VMX_PREEMPTION_TIMER) != 0) {
        DbgPrint("VMLAUNCH blocked: VMCS enables preemption timer (pin=0x%llX exit=0x%llX).\n",
            pinControls, exitControls);
        return STATUS_NOT_SUPPORTED;
    }
    if ((primaryControls & PRIMARY_EXEC_USE_MSR_BITMAPS) != 0 &&
        (__vmx_vmread(VMCS_CTRL_MSR_BITMAP, &msrBitmapPa) != 0 ||
            msrBitmapPa != (ULONG64)Vcpu->MsrBitmapPa.QuadPart)) {
        DbgPrint("VMLAUNCH blocked: MSR bitmap mismatch (control=0x%llX VMCS-PA=0x%llX expected-PA=0x%llX).\n",
            primaryControls, msrBitmapPa, (ULONG64)Vcpu->MsrBitmapPa.QuadPart);
        return STATUS_NOT_SUPPORTED;
    }
    DbgPrint("VMX launch checks: pin=0x%llX primary=0x%llX exit=0x%llX MSR-bitmap-PA=0x%llX.\n",
        pinControls, primaryControls, exitControls, msrBitmapPa);

    if (Vcpu->HostRsp) {
        if (__vmx_vmwrite(VMCS_HOST_RSP, (ULONG64)Vcpu->HostRsp) != 0 ||
            __vmx_vmwrite(VMCS_HOST_RIP, (ULONG64)VmExitHandlerAsm) != 0) {
            return STATUS_UNSUCCESSFUL;
        }
    }

    g_LaunchingVcpu = Vcpu;
    unsigned char fail = AsmVmlaunch();
    if (fail != 0) {
        g_LaunchingVcpu = NULL;
        size_t vmErr = 0;
        if (Vcpu->VmxOperationActive) {
            __vmx_vmread(VMCS_VM_INSTRUCTION_ERROR, &vmErr);
        }
        DbgPrint("VMLAUNCH failed (ret=%u), VM_INSTRUCTION_ERROR=0x%llX, VMX-active=%u\n",
            fail, (ULONG64)vmErr, Vcpu->VmxOperationActive);
        return STATUS_UNSUCCESSFUL;
    }

    Vcpu->GuestLaunched = TRUE;
    g_LaunchingVcpu = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS LaunchGuestOnAllCores(VOID) {
    if (!VcpuDataArray || ProcessorCount == 0) {
        return STATUS_INVALID_DEVICE_STATE;
    }

    NTSTATUS finalStatus = STATUS_SUCCESS;

    for (ULONG i = 0; i < ProcessorCount; i++) {
        KAFFINITY oldAffinity = KeSetSystemAffinityThreadEx((KAFFINITY)(1ULL << i));

        NTSTATUS st = LaunchGuestOnCore(&VcpuDataArray[i]);
        if (!NT_SUCCESS(st)) {
            KdPrint((" LaunchGuestOnAllCores: core %u failed (0x%08X)\n", i, st));
            finalStatus = st;
            KeRevertToUserAffinityThreadEx(oldAffinity);
            break;
        }

        DbgPrint("Guest launched successfully on core %u.\n", i);
        KeRevertToUserAffinityThreadEx(oldAffinity);
    }

    return finalStatus;
}

NTSTATUS writeVmxControls(PVCPU_DATA Vcpu) {
    if (!Vcpu) {
        return STATUS_INVALID_PARAMETER;
    }
    ULONG64 vmxBasic = __readmsr(IA32_VMX_BASIC);
    BOOLEAN trueControlsAvailable = (vmxBasic & (1ULL << 55)) != 0;
    UINT64 pinControlsMsr = trueControlsAvailable ? IA32_VMX_TRUE_PINBASED_CTLS : IA32_VMX_PINBASED_CTLS;
    UINT64 procControlsMsr = trueControlsAvailable ? IA32_VMX_TRUE_PROCBASED_CTLS : IA32_VMX_PROCBASED_CTLS;
    UINT64 exitControlsMsr = trueControlsAvailable ? IA32_VMX_TRUE_EXIT_CTLS : IA32_VMX_EXIT_CTLS;
    UINT64 entryControlsMsr = trueControlsAvailable ? IA32_VMX_TRUE_ENTRY_CTLS : IA32_VMX_ENTRY_CTLS;

    ULONG32 pin = adjust(0, pinControlsMsr);
    ULONG32 proc = adjust(
        PRIMARY_EXEC_ACTIVATE_SECONDARY_CONTROLS |
        PRIMARY_EXEC_USE_MSR_BITMAPS,
        procControlsMsr);
    ULONG32 secondary = adjust(0, IA32_VMX_PROCBASED_CTLS2_MSR);
    ULONG32 exitCtl = adjust(
        (1UL << 9) | VMEXIT_SAVE_IA32_EFER | VMEXIT_LOAD_IA32_EFER,
        exitControlsMsr);
    ULONG32 entry = adjust((1ULL << 9) | (1ULL << 15), entryControlsMsr);
    ULONG64 guestEfer = __readmsr(IA32_EFER_MSR);

    if ((pin & PIN_BASED_VMX_PREEMPTION_TIMER) != 0) {
        DbgPrint("VMX setup rejected: this CPU/VM requires the preemption timer (pin=0x%X exit=0x%X); this driver cannot safely rearm it after expiry.\n",
            pin, exitCtl);
        return STATUS_NOT_SUPPORTED;
    }

    if ((exitCtl & ((1UL << 9) | VMEXIT_SAVE_IA32_EFER | VMEXIT_LOAD_IA32_EFER)) !=
        ((1UL << 9) | VMEXIT_SAVE_IA32_EFER | VMEXIT_LOAD_IA32_EFER) ||
        (entry & ((1UL << 9) | (1UL << 15))) != ((1UL << 9) | (1UL << 15))) {
        return STATUS_NOT_SUPPORTED;
    }

    if (__vmx_vmwrite(VMCS_GUEST_IA32_EFER, guestEfer) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, pin) != 0) return STATUS_UNSUCCESSFUL;

    ULONG64 verifiedPinControls = 0;
    if (__vmx_vmread(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, &verifiedPinControls) != 0) {
        return STATUS_UNSUCCESSFUL;
    }
    if ((verifiedPinControls & PIN_BASED_VMX_PREEMPTION_TIMER) != 0) {
        DbgPrint("VMX setup rejected after VMCS read-back: preemption timer is enabled (pin=0x%llX exit=0x%X).\n",
            verifiedPinControls, exitCtl);
        return STATUS_NOT_SUPPORTED;
    }

    if (__vmx_vmwrite(VMCS_CTRL_PROC_BASED_EXEC_CONTROLS, proc) != 0) return STATUS_UNSUCCESSFUL;
    if ((proc & PRIMARY_EXEC_USE_MSR_BITMAPS) != 0) {
        if (!Vcpu->MsrBitmapVa || !Vcpu->MsrBitmapPa.QuadPart ||
            (Vcpu->MsrBitmapPa.QuadPart & (PAGE_SIZE - 1)) != 0 ||
            __vmx_vmwrite(VMCS_CTRL_MSR_BITMAP, (ULONG64)Vcpu->MsrBitmapPa.QuadPart) != 0) {
            DbgPrint("VMX setup failed: required MSR bitmap is missing, unaligned, or could not be written.\n");
            return STATUS_UNSUCCESSFUL;
        }
        DbgPrint("VMX MSR bitmap enabled at PA=0x%llX (architectural bitmap ranges pass through).\n",
            (ULONG64)Vcpu->MsrBitmapPa.QuadPart);
    }
    if (__vmx_vmwrite(VMCS_SECONDARY_EXEC_CTL, secondary) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_VMEXIT_CONTROLS, exitCtl) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_VMENTRY_CONTROLS, entry) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}