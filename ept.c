#pragma once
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
    UINT32 pdIndex   = (UINT32)((GuestPhysAddr >> 21) & 0x1FFULL);
    UINT32 ptIndex   = (UINT32)((GuestPhysAddr >> 12) & 0x1FFULL);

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