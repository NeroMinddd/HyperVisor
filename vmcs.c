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

static ULONG_PTR getRG(ULONG_PTR value, UINT64 fixed0, UINT64 fixed1){
    ULONG64 fixed0 = (ULONG_PTR) __readmsr(fixed0);
    ULONG64 fixed1 = (ULONG_PTR) __readmsr(fixed1);

    value |= fixed0;

    value &= fixed1;

    return value;
}

NTSTATUS writeCtrlRg(VOID) {
    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_FIXED0, IA32_VMX_CR0_FIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_FIXED0, IA32_VMX_CR4_FIXED1);

    if(__vmx_vmwrite(GUESTCR0, cr0getRG) != 0) return STATUS_UNSUCCESSFUL;
    
    if(__vmx_vmwrite(GUESTCR4, cr4getRG) != 0) return STATUS_UNSUCCESSFUL;

    if(__vmx_vmwrite(GUESTCR3, cr3) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;
}

NTSTATUS writeDR7(void){
    ULONG_PTR dr7 = __readdr7(7);

    dr7 &= 0x00000000FFFFFFFFULL;

    __vmx_vmwrite(VMCS_GUEST_DR7, dr7);

    return STATUS_SUCCESS;
}  

NTSTATUS writeGuestStateArea(CPU_CONTEXT context){
    ULONG_PTR flags = __readeflags();
    ULONG_PTR rsp = &context->Rsp;
    ULONG_PTR rip = &context->Rip;

    if(__vmx_vmwrite(VMCS_GUEST_RIP, rip) != 0) return STATUS_UNSUCCESSFUL;
    if(__vmx_vmwrite(VMCS_GUEST_RSP, rsp) != 0) return STATUS_UNSUCCESSFUL;
    if(__vmx_vmwrite(VMCS_GUEST_RGLAGS, flags) != 0) return STATUS_UNSUCCESSFUL;

    return STATUS_SUCCESS;

}

NTSTATUS segmentState(PSEGMENT_STATE sgSt){
    __SEGMENT_STATE(cs, ss, ds, es, fs, gs, LDTR, TR);

    
}