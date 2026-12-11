#include <ntddk.h>
#include <stdint.h>
#include "vmcs.h"

static UINT64* EptPhysToHostVa(UINT64 PhysAddr) {
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = (LONGLONG)(PhysAddr & EPT_PFN_MASK);
    if (pa.QuadPart == 0) {
        return NULL;
    }
    return (UINT64*)MmGetVirtualForPhysical(pa);
}

static UINT64 EptGetEntryRights(UINT64 Entry) {
    return Entry & (EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT);
}

static VOID EptSetEntryRights(UINT64* Entry, UINT64 Rights) {
    if (!Entry) {
        return;
    }
    *Entry = (*Entry & ~(EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT)) |
        (Rights & (EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT));
}

NTSTATUS EptWalkGpa(
    UINT64 Pml4PhysBase,
    UINT64 GuestPhysAddr,
    PEPT_WALK_RESULT EptResult
) {
    if (!EptResult || Pml4PhysBase == 0) {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(EptResult, sizeof(*EptResult));

    UINT32 pml4Index = (UINT32)((GuestPhysAddr >> 39) & 0x1FFULL);
    UINT32 pdptIndex = (UINT32)((GuestPhysAddr >> 30) & 0x1FFULL);
    UINT32 pdIndex = (UINT32)((GuestPhysAddr >> 21) & 0x1FFULL);
    UINT32 ptIndex = (UINT32)((GuestPhysAddr >> 12) & 0x1FFULL);

    EptResult->PageOffset = (UINT16)(GuestPhysAddr & 0xFFFULL);

    UINT64* pml4Va = EptPhysToHostVa(Pml4PhysBase);
    if (!pml4Va) {
        return STATUS_NOT_FOUND;
    }
    EptResult->Pml4e = &pml4Va[pml4Index];

    UINT64 pml4eVal = *EptResult->Pml4e;
    if (EptGetEntryRights(pml4eVal) == 0) {
        return STATUS_NOT_FOUND;
    }

    UINT64* pdptVa = EptPhysToHostVa(pml4eVal);
    if (!pdptVa) {
        return STATUS_NOT_FOUND;
    }
    EptResult->Pdpte = &pdptVa[pdptIndex];

    UINT64 pdpteVal = *EptResult->Pdpte;
    if (EptGetEntryRights(pdpteVal) == 0) {
        return STATUS_NOT_FOUND;
    }

    UINT64* pdVa = EptPhysToHostVa(pdpteVal);
    if (!pdVa) {
        return STATUS_NOT_FOUND;
    }
    EptResult->Pde = &pdVa[pdIndex];

    UINT64 pdeVal = *EptResult->Pde;
    if (EptGetEntryRights(pdeVal) == 0) {
        return STATUS_NOT_FOUND;
    }

    if (pdeVal & EPT_LARGE_PAGE_BIT) {
        EptResult->IsLargePage = TRUE;
        return STATUS_SUCCESS;
    }

    UINT64* ptVa = EptPhysToHostVa(pdeVal);
    if (!ptVa) {
        return STATUS_NOT_FOUND;
    }
    EptResult->Pte = &ptVa[ptIndex];

    return STATUS_SUCCESS;
}

static UINT64 BuildEptPointer(UINT64 Pml4PhysAddr) {
    UINT64 walkLenMinusOne = 3ULL;
    return (Pml4PhysAddr & EPT_PFN_MASK) |
        EPTP_MEMTYPE_WB |
        (walkLenMinusOne << 3);
}

static VOID* AllocZero4KbPage(UINT64* OutPhysAddr) {
    PHYSICAL_ADDRESS low = { 0 }, high = { 0 }, boundary = { 0 };
    high.QuadPart = -1;

    VOID* va = MmAllocateContiguousMemorySpecifyCache(
        PAGE_SIZE, low, high, boundary, MmCached);
    if (!va) {
        *OutPhysAddr = 0;
        return NULL;
    }

    RtlZeroMemory(va, PAGE_SIZE);
    *OutPhysAddr = (UINT64)MmGetPhysicalAddress(va).QuadPart;
    return va;
}

NTSTATUS EptInitializeIdentity(PEPT_STATE Ept, UINT32 GigabytesToMap) {
    if (!Ept || GigabytesToMap == 0 || GigabytesToMap > 512) {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(Ept, sizeof(*Ept));

    InitializeListHead(&Ept->HookList);
    InitializeListHead(&Ept->SplitList);
    KeInitializeSpinLock(&Ept->EptLock);

    Ept->Pml4Va = (UINT64*)AllocZero4KbPage(&Ept->Pml4Pa);
    Ept->PdptVa = (UINT64*)AllocZero4KbPage(&Ept->PdptPa);
    if (!Ept->Pml4Va || !Ept->PdptVa) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Ept->PdCount = GigabytesToMap;
    Ept->PdVas = (UINT64**)ExAllocatePoolWithTag(NonPagedPool, sizeof(UINT64*) * Ept->PdCount, 'tpeD');
    Ept->PdPas = (UINT64*)ExAllocatePoolWithTag(NonPagedPool, sizeof(UINT64) * Ept->PdCount, 'tpeP');
    if (!Ept->PdVas || !Ept->PdPas) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Ept->PdVas, sizeof(UINT64*) * Ept->PdCount);
    RtlZeroMemory(Ept->PdPas, sizeof(UINT64) * Ept->PdCount);

    Ept->Pml4Va[0] = (Ept->PdptPa & EPT_PFN_MASK) | EPT_RWX_BITS;

    for (UINT32 g = 0; g < Ept->PdCount; g++) {
        UINT64 pdPa = 0;
        UINT64* pdVa = (UINT64*)AllocZero4KbPage(&pdPa);
        if (!pdVa) {
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        Ept->PdVas[g] = pdVa;
        Ept->PdPas[g] = pdPa;

        Ept->PdptVa[g] = (pdPa & EPT_PFN_MASK) | EPT_RWX_BITS;

        for (UINT32 i = 0; i < 512; i++) {
            UINT64 gpa2Mb = ((UINT64)g << 30) | ((UINT64)i << 21);
            pdVa[i] = (gpa2Mb & 0x000FFFFFFFE00000ULL) |
                EPT_MEMTYPE_WB |
                EPT_LARGE_PAGE_BIT |
                EPT_RWX_BITS;
        }
    }

    Ept->Eptp = BuildEptPointer(Ept->Pml4Pa);
    return STATUS_SUCCESS;
}

static BOOLEAN IsEptSupportedByCpu(VOID) {
    UINT64 procCtls2 = __readmsr(IA32_VMX_PROCBASED_CTLS2_MSR);
    UINT32 allowedOne = (UINT32)(procCtls2 >> 32);

    if ((allowedOne & SECONDARY_EXEC_ENABLE_EPT) == 0) {
        return FALSE;
    }

    UINT64 eptCap = __readmsr(IA32_VMX_EPT_VPID_CAP_MSR);
    UINT64 requiredCapabilities =
        VMX_EPT_VPID_CAP_WALK_LENGTH_4 |
        VMX_EPT_VPID_CAP_WB |
        VMX_EPT_VPID_CAP_2MB_PAGE;
    if ((eptCap & requiredCapabilities) != requiredCapabilities) {
        return FALSE;
    }

    return TRUE;
}

VOID EptInvalidateSingleContextLocal(UINT64 Eptp) {
    if (!Eptp) {
        return;
    }

    INVEPT_DESCRIPTOR desc = { 0 };
    desc.Eptp = Eptp;
    desc.Reserved = 0;

    BOOLEAN failed = AsmInvept(INVEPT_TYPE_SINGLE_CONTEXT, &desc);
    if (failed) {
        AsmInvept(INVEPT_TYPE_ALL_CONTEXT, &desc);
    }
}

static ULONG_PTR NTAPI EptIpiInvalidateRoutine(ULONG_PTR Context) {
    UINT64 eptp = *(UINT64*)Context;
    EptInvalidateSingleContextLocal(eptp);
    return 0;
}

VOID EptInvalidateAllCores(UINT64 Eptp) {
    if (!Eptp) {
        return;
    }

    KeIpiGenericCall(EptIpiInvalidateRoutine, (ULONG_PTR)&Eptp);
}

NTSTATUS EptEnable(PEPT_STATE Ept) {
    if (!Ept || !Ept->Eptp) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!IsEptSupportedByCpu()) {
        return STATUS_NOT_SUPPORTED;
    }

    ULONG32 primaryControls = 0;
    ULONG32 secondaryControls = 0;
    if (__vmx_vmread(VMCS_PRIMARY_PROC_EXEC_CTL, &primaryControls) != 0 ||
        (primaryControls & PRIMARY_EXEC_ACTIVATE_SECONDARY_CONTROLS) == 0) {
        return STATUS_INVALID_DEVICE_STATE;
    }
    if (__vmx_vmread(VMCS_SECONDARY_EXEC_CTL, &secondaryControls) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    secondaryControls |= SECONDARY_EXEC_ENABLE_EPT;
    if (__vmx_vmwrite(VMCS_SECONDARY_EXEC_CTL, secondaryControls) != 0) {
        return STATUS_UNSUCCESSFUL;
    }
    if (__vmx_vmwrite(VMCS_EPT_POINTER, Ept->Eptp) != 0) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}