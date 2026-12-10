#include <ntddk.h>
#include <intrin.h>
#include "vmcs.h"

PVCPU_DATA VcpuDataArray = NULL;
ULONG ProcessorCount = 0;

BOOLEAN CpuidCheck(VOID)
{
    int cpuInfo[4] = { 0 };
    __cpuid(cpuInfo, 1);
    return (cpuInfo[2] & (1U << 5)) != 0;
}

NTSTATUS CheckControlRegisters(VOID)
{
    ULONG_PTR cr0 = __readcr0();
    cr0 |= (ULONG_PTR)__readmsr(IA32_VMX_CR0_FIXED0);
    cr0 &= (ULONG_PTR)__readmsr(IA32_VMX_CR0_FIXED1);
    __writecr0(cr0);

    ULONG_PTR cr4 = __readcr4();
    cr4 |= (1ULL << 13);
    cr4 |= (ULONG_PTR)__readmsr(IA32_VMX_CR4_FIXED0);
    cr4 &= (ULONG_PTR)__readmsr(IA32_VMX_CR4_FIXED1);
    __writecr4(cr4);

    return STATUS_SUCCESS;
}

BOOLEAN CheckFeatureControl(VOID)
{
    ULONG64 msr = __readmsr(IA32_FEATURE_CONTROL);
    const ULONG64 lockBit = (1ULL << 0);
    const ULONG64 vmxOutsideSmx = (1ULL << 2);

    if ((msr & lockBit) == 0) {
        msr |= (lockBit | vmxOutsideSmx);
        __writemsr(IA32_FEATURE_CONTROL, msr);
        return TRUE;
    }

    return (msr & vmxOutsideSmx) != 0;
}

NTSTATUS AllocateMemory(PVCPU_DATA Vcpu)
{
    Vcpu->HostStackSize = HOST_STACK_SIZE;
    Vcpu->HostStackBase = ExAllocatePoolWithTag(NonPagedPool, HOST_STACK_SIZE, MY_POOL_TAG);
    if (!Vcpu->HostStackBase) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Vcpu->HostRsp = (PVOID)(((ULONG_PTR)Vcpu->HostStackBase + HOST_STACK_SIZE - 0x40) & ~0xFULL);

    PHYSICAL_ADDRESS low = { 0 };
    PHYSICAL_ADDRESS high = { .QuadPart = -1 };
    PHYSICAL_ADDRESS boundary = { 0 };

    PVOID vmxonVa = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, boundary, MmCached);
    PVOID vmcsVa = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, boundary, MmCached);

    if (!vmxonVa || !vmcsVa) {
        if (vmxonVa) MmFreeContiguousMemorySpecifyCache(vmxonVa, PAGE_SIZE, MmCached);
        if (vmcsVa) MmFreeContiguousMemorySpecifyCache(vmcsVa, PAGE_SIZE, MmCached);
        ExFreePoolWithTag(Vcpu->HostStackBase, MY_POOL_TAG);
        Vcpu->HostStackBase = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(vmxonVa, PAGE_SIZE);
    RtlZeroMemory(vmcsVa, PAGE_SIZE);

    UINT32 revId = (UINT32)(__readmsr(IA32_VMX_BASIC) & 0x7FFFFFFFULL);
    *(UINT32*)vmxonVa = revId;
    *(UINT32*)vmcsVa = revId;

    Vcpu->VmxonVa = vmxonVa;
    Vcpu->VmxonPa = MmGetPhysicalAddress(vmxonVa);

    Vcpu->VmcsVa = vmcsVa;
    Vcpu->VmcsPa = MmGetPhysicalAddress(vmcsVa);

    return STATUS_SUCCESS;
}

NTSTATUS FreeMemory(PVCPU_DATA Vcpu)
{
    if (!Vcpu) {
        return STATUS_INVALID_PARAMETER;
    }

    if (Vcpu->VmxonVa) {
        MmFreeContiguousMemorySpecifyCache(Vcpu->VmxonVa, PAGE_SIZE, MmCached);
        Vcpu->VmxonVa = NULL;
        Vcpu->VmxonPa.QuadPart = 0;
    }

    if (Vcpu->VmcsVa) {
        MmFreeContiguousMemorySpecifyCache(Vcpu->VmcsVa, PAGE_SIZE, MmCached);
        Vcpu->VmcsVa = NULL;
        Vcpu->VmcsPa.QuadPart = 0;
    }

    if (Vcpu->HostStackBase) {
        ExFreePoolWithTag(Vcpu->HostStackBase, MY_POOL_TAG);
        Vcpu->HostStackBase = NULL;
        Vcpu->HostRsp = NULL;
    }

    if (Vcpu->Ept.PdVas) {
        for (UINT32 g = 0; g < Vcpu->Ept.PdCount; g++) {
            if (Vcpu->Ept.PdVas[g]) {
                MmFreeContiguousMemorySpecifyCache(Vcpu->Ept.PdVas[g], PAGE_SIZE, MmCached);
                Vcpu->Ept.PdVas[g] = NULL;
            }
        }
        ExFreePoolWithTag(Vcpu->Ept.PdVas, MY_POOL_TAG);
        Vcpu->Ept.PdVas = NULL;
    }

    if (Vcpu->Ept.PdPas) {
        ExFreePoolWithTag(Vcpu->Ept.PdPas, MY_POOL_TAG);
        Vcpu->Ept.PdPas = NULL;
    }

    if (Vcpu->Ept.PdptVa) {
        MmFreeContiguousMemorySpecifyCache(Vcpu->Ept.PdptVa, PAGE_SIZE, MmCached);
        Vcpu->Ept.PdptVa = NULL;
    }

    if (Vcpu->Ept.Pml4Va) {
        MmFreeContiguousMemorySpecifyCache(Vcpu->Ept.Pml4Va, PAGE_SIZE, MmCached);
        Vcpu->Ept.Pml4Va = NULL;
    }

    Vcpu->Ept.PdCount = 0;
    Vcpu->Ept.Pml4Pa = 0;
    Vcpu->Ept.PdptPa = 0;
    Vcpu->Ept.Eptp = 0;

    return STATUS_SUCCESS;
}

NTSTATUS InitForEveryCore(VOID)
{
    NTSTATUS status = STATUS_SUCCESS;
    ProcessorCount = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);

    VcpuDataArray = (PVCPU_DATA)ExAllocatePoolWithTag(
        NonPagedPool,
        (SIZE_T)ProcessorCount * sizeof(VCPU_DATA),
        'VCPU'
    );

    if (!VcpuDataArray) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(VcpuDataArray, (SIZE_T)ProcessorCount * sizeof(VCPU_DATA));

    for (ULONG i = 0; i < ProcessorCount; i++) {
        KAFFINITY oldAffinity = KeSetSystemAffinityThreadEx((KAFFINITY)(1ULL << i));

        status = AllocateMemory(&VcpuDataArray[i]);
        if (!NT_SUCCESS(status)) {
            goto Cleanup;
        }

        status = CheckControlRegisters();
        if (!NT_SUCCESS(status)) {
            goto Cleanup;
        }

        if (!CpuidCheck() || !CheckFeatureControl()) {
            status = STATUS_NOT_SUPPORTED;
            goto Cleanup;
        }

        if (__vmx_on(&VcpuDataArray[i].VmxonPa.QuadPart) != 0) {
            status = STATUS_UNSUCCESSFUL;
            goto Cleanup;
        }

        status = InitVmcs(&VcpuDataArray[i]);
        if (!NT_SUCCESS(status)) {
            goto Cleanup;
        }

        KeRevertToUserAffinityThreadEx(oldAffinity);
        continue;

    Cleanup:
        for (ULONG k = 0; k <= i; k++) {
            FreeMemory(&VcpuDataArray[k]);
        }
        ExFreePoolWithTag(VcpuDataArray, 'VCPU');
        VcpuDataArray = NULL;
        ProcessorCount = 0;
        KeRevertToUserAffinityThreadEx(oldAffinity);
        return status;
    }

    return STATUS_SUCCESS;
}

VOID DriverUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (ProcessorCount && VcpuDataArray) {
        for (ULONG i = 0; i < ProcessorCount; i++) {
            FreeMemory(&VcpuDataArray[i]);
        }
        ExFreePoolWithTag(VcpuDataArray, 'VCPU');
        VcpuDataArray = NULL;
        ProcessorCount = 0;
    }
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->DriverUnload = DriverUnload;

    EPT_STATE g_EptState;


    EptInitializeIdentity(&g_EptState, 512); 
    InitializeListHead(&g_EptState.HookList);
    InitializeListHead(&g_EptState.SplitList);
    KeInitializeSpinLock(&g_EptState.EptLock);

    if (!CpuidCheck() || !CheckFeatureControl()) {
        DbgPrint("VMX is not supported or disabled in BIOS.\n");
        return STATUS_NOT_SUPPORTED;
    }

    NTSTATUS status = InitForEveryCore();
    if (!NT_SUCCESS(status)) {
        DbgPrint("Failed to initialize VMX on cores.\n");
        return status;
    }

    DbgPrint("VMX initialized successfully on %u cores.\n", ProcessorCount);
    return STATUS_SUCCESS;
}