#pragma once
#include <ntddk.h>
#include <vmcs.h>
#include <intrin.h>
#include <stdint.h>

NTSTATUS InitVmcs(PVCPU_DATA Vcpu) {
    ULONG64 vmxBasic = __readmsr(IA32_VMX_BASIC);

    UINT32 revID = (UINT32)(vmxBasic & 0x7fULL);
    *(UINT32*)Vcpu->VmcsVa = revID;

    unsigned char status = __vmx_vmclear(&Vcpu->VmcsPa.QuadPart);

    if(status != 0){
        return STATUS_UNSUCCESSfUL;
    }


    status = __vmx_vmptrld(&Vcpu->VmcsPa.QuadPart);

    if(status != 0){
        return STATUS_UNSUCCESSfUL;
    }

    return STATUS_SUCCESS;
}

static ULONG_PTR getRG(ULONG_PTR val, UINT64 fixed0, UINT64 fixed1) {
    ULONG_PTR fixed0 = (ULONG_PTR)__readmsr(fixed0);
    ULONG_PTR fixed1 = (ULONG_PTR)__readmsr(fixed1);

    val |= fixed0;
    val &= fixed1;

    return val;
}

NTSTATUS writeCtrlRg(VOID) {
    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_fIXED0, IA32_VMX_CR0_fIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_fIXED0, IA32_VMX_CR4_fIXED1);

    if(__vmx_vmwrite(GUESTCR0, cr0getRG) != 0) return STATUS_UNSUCCESSfUL;
    
    if(__vmx_vmwrite(GUESTCR4, cr4getRG) != 0) return STATUS_UNSUCCESSfUL;

    if(__vmx_vmwrite(GUESTCR3, cr3) != 0) return STATUS_UNSUCCESSfUL;

    return STATUS_SUCCESS;
}

NTSTATUS writeDR7(void){
    ULONG_PTR dr7 = __readdr(7);

    dr7 &= 0x00000000fULL;

    __vmx_vmwrite(VMCS_GUEST_DR7, dr7);

    return STATUS_SUCCESS;
}  

NTSTATUS writeGuestStateArea(PCPU_CONTEXT context){
    ULONG_PTR flags = __readeflags();
    ULONG_PTR rsp = context->Rsp;
    ULONG_PTR rip = context->Rip;

    if(__vmx_vmwrite(VMCS_GUEST_RIP, rip) != 0) return STATUS_UNSUCCESSfUL;
    if(__vmx_vmwrite(VMCS_GUEST_RSP, rsp) != 0) return STATUS_UNSUCCESSfUL;
    if(__vmx_vmwrite(VMCS_GUEST_RGLAGS, flags) != 0) return STATUS_UNSUCCESSfUL;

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

    ULONG base = ((desc >> 16) & 0xf) |
                    (((desc >> 56) & 0xf) << 24);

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

}


NTSTATUS sgSttate(PSEGMENT_STATE sgSt, PGDTR gdt){
    CAPTURED_sgSt(cs, ss, ds, es, fs, gs, LDTR, TR);

    fillSegmentData(gdtBase, es,   VMCS_GUEST_ES_SELECTOR,   VMCS_GUEST_ES_BASE,   VMCS_GUEST_ES_LIMIT,   VMCS_GUEST_ES_AR_BYTES);
    fillSegmentData(gdtBase, cs,   VMCS_GUEST_CS_SELECTOR,   VMCS_GUEST_CS_BASE,   VMCS_GUEST_CS_LIMIT,   VMCS_GUEST_CS_AR_BYTES);
    fillSegmentData(gdtBase, ss,   VMCS_GUEST_SS_SELECTOR,   VMCS_GUEST_SS_BASE,   VMCS_GUEST_SS_LIMIT,   VMCS_GUEST_SS_AR_BYTES);
    fillSegmentData(gdtBase, ds,   VMCS_GUEST_DS_SELECTOR,   VMCS_GUEST_DS_BASE,   VMCS_GUEST_DS_LIMIT,   VMCS_GUEST_DS_AR_BYTES);
    fillSegmentData(gdtBase, fs,   VMCS_GUEST_fS_SELECTOR,   VMCS_GUEST_fS_BASE,   VMCS_GUEST_fS_LIMIT,   VMCS_GUEST_fS_AR_BYTES);
    fillSegmentData(gdtBase, gs,   VMCS_GUEST_GS_SELECTOR,   VMCS_GUEST_GS_BASE,   VMCS_GUEST_GS_LIMIT,   VMCS_GUEST_GS_AR_BYTES);
    fillSegmentData(gdtBase, ldtr, VMCS_GUEST_LDTR_SELECTOR, VMCS_GUEST_LDTR_BASE, VMCS_GUEST_LDTR_LIMIT, VMCS_GUEST_LDTR_AR_BYTES);
    fillSegmentData(gdtBase, tr,   VMCS_GUEST_TR_SELECTOR,   VMCS_GUEST_TR_BASE,   VMCS_GUEST_TR_LIMIT,   VMCS_GUEST_TR_AR_BYTES);

    __vmx_vmwrite(GUEST_fS_BASE, __readmsr(0xC0000100));
    __vmx_vmwrite(GUEST_GS_BASE, __readmsr(0xC0000101));

    DESCRIPTOR_TABLE_REGISTER idtr = {0};
    GetIdtr(&idtr);

    __vmx_vmwrite(GUEST_GDTR_BASE,  gdtr.Base);
    __vmx_vmwrite(GUEST_GDTR_LIMIT, gdtr.Limit);
    __vmx_vmwrite(GUEST_IDTR_BASE,  idtr.Base);
    __vmx_vmwrite(GUEST_IDTR_LIMIT, idtr.Limit);

    __vmx_vmwrite(0x00004826, 0);
    __vmx_vmwrite(0x00004824, 0);
    __vmx_vmwrite(0x00006822, 0);

    return STATUS_SUCCESS;
}

NTSTATUS getRgBaseAddr(segment, gdtBase){
    ULONG64 index = segment & 0xF8ULL;
    ULONG64 addr = gdtBase + segment;
    ULONG64 desc = *(volatile ULONG64*) addr;

    ULONG64 base = ((desc >> 16) & 0xFFFFFFULL) |
                    (((desc >> 56) & 0xFFULL) << 24);

    if(((desc >> 44) & 1ULL) == 0){
        ULONG32 baseHigh = *(volatile ULONG32*)(addr + 8);
        base |= ((ULONG64)baseHigh << 32);
    }

    return STATUS_SUCCESS;
}

NTSTATUS hostStateArea(PCAPTURED_SEGMENTS sgSt, PGDTR gtr PVCPU_DATA Vcpu){

    ULONG_PTR cr0 = __readcr0();
    ULONG_PTR cr3 = __readcr3();
    ULONG_PTR cr4 = __readcr4();

    ULONG_PTR cr0getRG = getRG(cr0, IA32_VMX_CR0_fIXED0, IA32_VMX_CR0_fIXED1);
    ULONG_PTR cr4getRG = getRG(cr4, IA32_VMX_CR4_fIXED0, IA32_VMX_CR4_fIXED1);

    if(__vmx_vmwrite(VMCS_HOST_CR0, cr0getRG) != 0) return STATUS_UNSUCCESSfUL;
    
    if(__vmx_vmwrite(VMCS_HOST_CR3, cr4getRG) != 0) return STATUS_UNSUCCESSfUL;

    if(__vmx_vmwrite(VMCS_HOST_CR4, cr3) != 0) return STATUS_UNSUCCESSfUL;

    CAPTURED_SEGMENTS(cs, ss, ds, es, fs, gs, LDTR, TR);

    if (__vmx_vmwrite(VMCS_HOST_ES_SELECTOR, sgSt->Es) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_CS_SELECTOR, sgSt->Cs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_SS_SELECTOR, sgSt->Ss) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_DS_SELECTOR, sgSt->Ds) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_FS_SELECTOR, sgSt->Fs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_GS_SELECTOR, sgSt->Gs) != 0) return STATUS_UNSUCCESSFUL;
    if (__vmx_vmwrite(VMCS_HOST_TR_SELECTOR, sgSt->Tr) != 0) return STATUS_UNSUCCESSFUL;

    GDTR gdtr = {0};
    GetGdtr(&gdtr);

    ULONG64 fsBase = __readmsr(VMCS_HOST_FS_BASE);
    ULONG64 gsBase = __readmsr(VMCS_HOST_GS_BASE);
    ULONG64 trBase = getRgBaseAddr(sgSt->Tr, gtr->base);

    Vcpu->HostRsp = ((ULONG64)HostStackBase + HostStackSize) & ~0xFULL;

    if (__vmx_vmwrite(VMCS_HOST_RSP, hostStackTop) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    extern void VmExitHandlerAsm(void);

    if (__vmx_vmwrite(VMCS_HOST_RIP, (ULONG64)VmExitHandlerAsm) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

}

static ULONG64 adjust(ULONG64 ds, ULONG32 msrLow, ULONG32 msrHigh){
    ULONG64 msr = __readmsr(msrHigh);
    ULONG32 allowed0 = (ULONG32)(msr & 0xFFFFFFFFULL);
    ULONG32 allowed1 = (ULONG32)(msr>> 32);

    ULONG32 val = (ULONG32)ds;
    val |= allowed0;
    val &= allowed1;
    UNREFFERENCED_PARAMETER(msrLow);
    return (ULONG32)val;
}

