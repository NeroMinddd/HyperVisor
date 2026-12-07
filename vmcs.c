#pragma once
#include <ntddk.h>
#include <vmcs.h>
#include <intrin.h>
#include <stdint.h>

NTSTATUS InitVmcs(PVCPU_DATA Vcpu) {
    ULONG64 vmxBasic = __readmsr(IA32_VMX_BASIC);

    UINT32 revID = (UINT32)(vmxBasic & 0x7FFFFFFFULL);
    *(UINT32*)Vcpu->VmcsVa = revID;

    unsigned char status = __vmx_vmclear(&Vcpu->VmcsPa.QuadPart);

    if(status != 0){
        return STATUS_UNSUCCESSFUL;
    }


    status = __vmx_vmptrld(&Vcpu->VmcsPa.QuadPart);

    if(status != 0){
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}

static ULONG_PTR getRG(ULONG_PTR val, UINT64 fixedmsr0, UINT64 fixedmsr1) {
    ULONG_PTR fixed0 = (ULONG_PTR)__readmsr(fixedmsr0);
    ULONG_PTR fixed1 = (ULONG_PTR)__readmsr(fixedmsr1);

    val |= fixed0;
    val &= fixed1;

    return val;
}

// В функцию writeCtrlRg (строки 42, 44, 46)
NTSTATUS writeCtrlRg(VOID) {
    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_FIXED0, IA32_VMX_CR0_FIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_FIXED0, IA32_VMX_CR4_FIXED1);

    if (__vmx_vmwrite(VMCS_GUEST_CR0, cr0getRG) != 0) return STATUS_UNSUCCESSFUL;

    if (__vmx_vmwrite(VMCS_GUEST_CR4, cr4getRG) != 0) return STATUS_UNSUCCESSFUL;

    if (__vmx_vmwrite(VMCS_GUEST_CR3, cr3) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

NTSTATUS writeDR7(void) {
    ULONG_PTR dr7 = __readdr(7);

    dr7 &= ~0xFFULL;
    dr7 |= 0x400ULL;

    if (__vmx_vmwrite(VMCS_GUEST_DR7, dr7) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}

NTSTATUS writeGuestStateArea(PCPU_CONTEXT context){
    ULONG_PTR flags = __readeflags();
    ULONG_PTR rsp = context->Rsp;
    ULONG_PTR rip = context->Rip;

    if(__vmx_vmwrite(VMCS_GUEST_RIP, rip) != 0) return STATUS_UNSUCCESSFUL;
    if(__vmx_vmwrite(VMCS_GUEST_RSP, rsp) != 0) return STATUS_UNSUCCESSFUL;
    if(__vmx_vmwrite(VMCS_GUEST_RFLAGS, flags) != 0) return STATUS_UNSUCCESSFUL;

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
    __vmx_vmwrite(vmcsSelectorfield, selector);

    if(selector == 0){
        __vmx_vmwrite(vmcsBasefield, 0);
        __vmx_vmwrite(vmcsLimitfield, 0);
        __vmx_vmwrite(vmcsArfield, 0x10000);
        return STATUS_SUCCESS;
    }
    ULONG64 offset = selector & 0xf8;
    ULONG64 descAddr = gdtBase + offset;
    ULONG64 desc = *(PULONG64*) descAddr;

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

    __vmx_vmwrite(vmcsBasefield, base);
    __vmx_vmwrite(vmcsLimitfield, limit);
    __vmx_vmwrite(vmcsArfield, accessRights);
    
    return STATUS_SUCCESS;

}


NTSTATUS sgSttate(PSEGMENT_STATE sgSt, PGDTR gdt){
    fillSegmentData(gdtBase, sgSt->Es,   VMCS_GUEST_ES_SELECTOR,   VMCS_GUEST_ES_BASE,   VMCS_GUEST_ES_LIMIT,   VMCS_GUEST_ES_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Cs,   VMCS_GUEST_CS_SELECTOR,   VMCS_GUEST_CS_BASE,   VMCS_GUEST_CS_LIMIT,   VMCS_GUEST_CS_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Ss,   VMCS_GUEST_SS_SELECTOR,   VMCS_GUEST_SS_BASE,   VMCS_GUEST_SS_LIMIT,   VMCS_GUEST_SS_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Ds,   VMCS_GUEST_DS_SELECTOR,   VMCS_GUEST_DS_BASE,   VMCS_GUEST_DS_LIMIT,   VMCS_GUEST_DS_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Fs,   VMCS_GUEST_FS_SELECTOR,   VMCS_GUEST_FS_BASE,   VMCS_GUEST_FS_LIMIT,   VMCS_GUEST_FS_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Gs,   VMCS_GUEST_GS_SELECTOR,   VMCS_GUEST_GS_BASE,   VMCS_GUEST_GS_LIMIT,   VMCS_GUEST_GS_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Ldtr, VMCS_GUEST_LDTR_SELECTOR, VMCS_GUEST_LDTR_BASE, VMCS_GUEST_LDTR_LIMIT, VMCS_GUEST_LDTR_AR_BYTES);
    fillSegmentData(gdtBase, sgSt->Tr,   VMCS_GUEST_TR_SELECTOR,   VMCS_GUEST_TR_BASE,   VMCS_GUEST_TR_LIMIT,   VMCS_GUEST_TR_AR_BYTES);

    __vmx_vmwrite(GUEST_FS_BASE, __readmsr(0xC0000100));
    __vmx_vmwrite(GUEST_GS_BASE, __readmsr(0xC0000101));

    DESCRIPTOR_TABLE_REGISTER idtr = {0};
    GetIdtr(&idtr);

    __vmx_vmwrite(GUEST_GDTR_BASE,  gdt->Base);
    __vmx_vmwrite(GUEST_GDTR_LIMIT, gdt->Limit);
    __vmx_vmwrite(GUEST_IDTR_BASE,  idtr.Base);
    __vmx_vmwrite(GUEST_IDTR_LIMIT, idtr.Limit);

    __vmx_vmwrite(0x00004826, 0);
    __vmx_vmwrite(0x00004824, 0);
    __vmx_vmwrite(0x00006822, 0);

    return STATUS_SUCCESS;
}

ULONG64 getRgBaseAddr(USHORT segment, ULONG64 gdtBase){
    ULONG64 index = segment & 0xF8ULL;
    ULONG64 addr = gdtBase + index;
    ULONG64 desc = *(volatile ULONG64*) addr;

    ULONG64 base = ((desc >> 16) & 0xFFFFFFULL) |
                    (((desc >> 56) & 0xFFULL) << 24);

    if(((desc >> 44) & 1ULL) == 0){
        ULONG32 baseHigh = *(volatile ULONG32*)(addr + 8);
        base |= ((ULONG64)baseHigh << 32);
    }

    return base;
}

NTSTATUS hostStateArea(PCAPTURED_SEGMENTS sgSt, PGDTR gtr, PVCPU_DATA Vcpu){

    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_FIXED0, IA32_VMX_CR0_FIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_FIXED0, IA32_VMX_CR4_FIXED1);

    if(__vmx_vmwrite(VMCS_HOST_CR0, cr0getRG) != 0) return STATUS_UNSUCCESSFUL;
    
    if(__vmx_vmwrite(VMCS_HOST_CR4, cr4getRG) != 0) return STATUS_UNSUCCESSFUL;

    if(__vmx_vmwrite(VMCS_HOST_CR3, cr3) != 0) return STATUS_UNSUCCESSFUL;


    if (__vmx_vmwrite(VMCS_HOST_ES_SELECTOR, sgSt->Es) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_CS_SELECTOR, sgSt->Cs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_SS_SELECTOR, sgSt->Ss) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_DS_SELECTOR, sgSt->Ds) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_FS_SELECTOR, sgSt->Fs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GS_SELECTOR, sgSt->Gs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_TR_SELECTOR, sgSt->Tr) != 0) return STATUS_UNSUCCESSFUL;



    ULONG64 fsBase = __readmsr(0xC0000100);
    ULONG64 gsBase = __readmsr(0xC0000101);
    ULONG64 trBase = getRgBaseAddr(sgSt->Tr, gtr->Base);

    if (__vmx_vmwrite(VMCS_HOST_FS_BASE, fsBase) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GS_BASE, gsBase) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_TR_BASE, trBase) != 0) return STATUS_UNSUCCESSFUL;

    Vcpu->HostRsp = ((ULONG64)Vcpu->HostStackBase + Vcpu->HostStackSize) & ~0xFULL;

    if (__vmx_vmwrite(VMCS_HOST_RSP, HostRsp) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    extern void VmExitHandlerAsm(void);

    if (__vmx_vmwrite(VMCS_HOST_RIP, (ULONG64)VmExitHandlerAsm) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;

}

static ULONG32 adjust(ULONG64 ds, ULONG32 msrLow, ULONG32 msrHigh){
    ULONG64 msr = __readmsr(msrHigh);
    ULONG32 allowed0 = (ULONG32)(msr & 0xFFFFFFFFULL);
    ULONG32 allowed1 = (ULONG32)(msr>> 32);

    ULONG32 val = (ULONG32)ds;
    val |= allowed0;
    val &= allowed1;
    UNREFERENCED_PARAMETER(msrLow);
    return (ULONG32)val;
}

NTSTATUS writeVmxControls() {
    ULONG64 pin = adjust(
        0,
        IA32_VMX_PINBASED_CTLS,
        IA32_VMX_TRUE_PINBASED_CTLS
    );

    ULONG64 proc = adjust(
        0,
        IA32_VMX_PROCBASED_CTLS,
        IA32_VMX_TRUE_PROCBASED_CTLS
    );

    ULONG64 exit = adjust(
        (1ULL << 9), 
        IA32_VMX_EXIT_CTLS,
        IA32_VMX_TRUE_EXIT_CTLS
    );

    ULONG64 entry = adjust(
        (1ULL << 9),
        IA32_VMX_ENTRY_CTLS,
        IA32_VMX_TRUE_ENTRY_CTLS
    );

    if (__vmx_vmwrite(VMCS_CTRL_PIN_BASED_EXEC_CONTROLS, pin) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_PROC_BASED_EXEC_CONTROLS, proc) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_VMEXIT_CONTROLS, exit) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_CTRL_VMENTRY_CONTROLS, entry) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}
