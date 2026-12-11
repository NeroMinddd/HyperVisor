#include <ntddk.h>
#include <intrin.h>
#include "vmcs.h"

static UINT64 EptBuildEntry(UINT64 PhysAddr, UINT64 FlagsAndMemType) {
    return (PhysAddr & EPT_PFN_MASK) | (FlagsAndMemType & ~EPT_PFN_MASK);
}

static PEPT_HOOK_ENTRY EptFindHookByPagePa(PEPT_STATE Ept, UINT64 PagePa) {
    UINT64 targetPa = PagePa & EPT_PFN_MASK;

    for (PLIST_ENTRY entry = Ept->HookList.Flink;
        entry != &Ept->HookList;
        entry = entry->Flink)
    {
        PEPT_HOOK_ENTRY hook = CONTAINING_RECORD(entry, EPT_HOOK_ENTRY, ListEntry);
        if ((hook->TargetPhysicalAddress & EPT_PFN_MASK) == targetPa) {
            return hook;
        }
    }
    return NULL;
}

static NTSTATUS EptSplit2MbTo4Kb(PEPT_STATE Ept, UINT64* PdeEntry, UINT64 Gpa, UINT64** OutPteEntry) {
    if (!Ept || !PdeEntry || !OutPteEntry) {
        return STATUS_INVALID_PARAMETER;
    }

    UINT64 oldPde = *PdeEntry;
    if ((oldPde & EPT_LARGE_PAGE_BIT) == 0) {
        UINT64* ptVa = (UINT64*)MmGetVirtualForPhysical((PHYSICAL_ADDRESS) { .QuadPart = (LONGLONG)(oldPde & EPT_PFN_MASK) });
        UINT64 ptIndex = (Gpa >> 12) & 0x1FFULL;
        *OutPteEntry = &ptVa[ptIndex];
        return STATUS_SUCCESS;
    }

    PEPT_SPLIT_ENTRY split = (PEPT_SPLIT_ENTRY)ExAllocatePoolWithTag(NonPagedPool, sizeof(EPT_SPLIT_ENTRY), EPT_SPLIT_TAG);
    if (!split) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(split, sizeof(*split));

    UINT64 base2MbPa = oldPde & ~0x1FFFFFULL;
    UINT64 lowAttrMask = oldPde & ~EPT_PFN_MASK;
    lowAttrMask &= ~EPT_LARGE_PAGE_BIT;

    for (UINT64 i = 0; i < 512; i++) {
        UINT64 page4KbPa = base2MbPa + (i * PAGE_SIZE);
        split->Pml1[i] = EptBuildEntry(page4KbPa, lowAttrMask);
    }

    PHYSICAL_ADDRESS splitPa = MmGetPhysicalAddress(split->Pml1);
    UINT64 newPde = EptBuildEntry((UINT64)splitPa.QuadPart, EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT);

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ept->EptLock, &oldIrql);
    *PdeEntry = newPde;
    split->PdeEntry = PdeEntry;
    split->OriginalPdeValue = oldPde;
    InsertTailList(&Ept->SplitList, &split->ListEntry);
    KeReleaseSpinLock(&Ept->EptLock, oldIrql);

    EptInvalidateAllCores(Ept->Eptp);

    UINT64 ptIndex = (Gpa >> 12) & 0x1FFULL;
    *OutPteEntry = &split->Pml1[ptIndex];
    return STATUS_SUCCESS;
}

NTSTATUS EptSetGpaMemoryType(PEPT_STATE Ept, UINT64 Gpa, UINT64 MemoryType) {
    if (!Ept || !Ept->Eptp || (MemoryType & ~EPT_MEMTYPE_MASK) != 0) {
        return STATUS_INVALID_PARAMETER;
    }

    EPT_WALK_RESULT walk = { 0 };
    NTSTATUS status = EptWalkGpa(Ept->Pml4Pa, Gpa, &walk);
    if (!NT_SUCCESS(status) || !walk.Pde) {
        return STATUS_NOT_FOUND;
    }

    UINT64* pte = walk.Pte;
    if (walk.IsLargePage) {
        status = EptSplit2MbTo4Kb(Ept, walk.Pde, Gpa, &pte);
        if (!NT_SUCCESS(status)) {
            return status;
        }
    }
    if (!pte) {
        return STATUS_UNSUCCESSFUL;
    }

    *pte = (*pte & ~EPT_MEMTYPE_MASK) | MemoryType;
    EptInvalidateAllCores(Ept->Eptp);
    return ((*pte & EPT_MEMTYPE_MASK) == MemoryType)
        ? STATUS_SUCCESS
        : STATUS_UNSUCCESSFUL;
}

NTSTATUS EptInstallHook(
    PEPT_STATE Ept,
    PVOID TargetVa,
    UINT64 TargetGpa,
    PVOID PatchBytes,
    SIZE_T PatchSize,
    PVOID TrampolineCode,
    SIZE_T TrampolineSize
) {
    if (!Ept || !TargetGpa || !PatchBytes || PatchSize == 0 || PatchSize > PAGE_SIZE) {
        return STATUS_INVALID_PARAMETER;
    }

    EPT_WALK_RESULT walk = { 0 };
    NTSTATUS status = EptWalkGpa(Ept->Pml4Pa, TargetGpa, &walk);
    if (!NT_SUCCESS(status) || !walk.Pde) {
        return STATUS_NOT_FOUND;
    }

    UINT64* pte = walk.Pte;
    if (walk.IsLargePage) {
        status = EptSplit2MbTo4Kb(Ept, walk.Pde, TargetGpa, &pte);
        if (!NT_SUCCESS(status)) {
            return status;
        }
    }

    if (!pte) {
        return STATUS_UNSUCCESSFUL;
    }

    PEPT_HOOK_ENTRY hook = (PEPT_HOOK_ENTRY)ExAllocatePoolWithTag(NonPagedPool, sizeof(EPT_HOOK_ENTRY), EPT_HOOK_TAG);
    if (!hook) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(hook, sizeof(*hook));

    UINT64 pageGpa = TargetGpa & EPT_PFN_MASK;
    UINT64 pageOffset = TargetGpa & PAGE_OFFSET_MASK;
    if (pageOffset + PatchSize > PAGE_SIZE) {
        ExFreePoolWithTag(hook, EPT_HOOK_TAG);
        return STATUS_BUFFER_TOO_SMALL;
    }

    PVOID origVa = MmGetVirtualForPhysical((PHYSICAL_ADDRESS) { .QuadPart = (LONGLONG)pageGpa });
    if (!origVa) {
        ExFreePoolWithTag(hook, EPT_HOOK_TAG);
        return STATUS_UNSUCCESSFUL;
    }

    RtlCopyMemory(hook->FakePageVa, origVa, PAGE_SIZE);
    RtlCopyMemory(hook->FakePageVa + pageOffset, PatchBytes, PatchSize);

    if (TrampolineCode && TrampolineSize > 0) {
        hook->TrampolineVa = ExAllocatePoolWithTag(NonPagedPool, TrampolineSize, EPT_HOOK_TAG);
        if (!hook->TrampolineVa) {
            ExFreePoolWithTag(hook, EPT_HOOK_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(hook->TrampolineVa, TrampolineCode, TrampolineSize);
    }

    PHYSICAL_ADDRESS fakePa = MmGetPhysicalAddress(hook->FakePageVa);
    UINT64 baseAttrs = (*pte) & ~(EPT_PFN_MASK | EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT);

    hook->TargetVirtualAddress = TargetVa;
    hook->TargetPhysicalAddress = TargetGpa;
    hook->OriginalPagePa = pageGpa;
    hook->OriginalPteValue = EptBuildEntry(pageGpa, baseAttrs | EPT_READ_BIT | EPT_WRITE_BIT);
    hook->FakePagePa = (UINT64)fakePa.QuadPart;
    hook->FakePteValue = EptBuildEntry(hook->FakePagePa, baseAttrs | EPT_EXEC_BIT);
    hook->PteEntry = pte;

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ept->EptLock, &oldIrql);
    *hook->PteEntry = hook->FakePteValue;
    InsertTailList(&Ept->HookList, &hook->ListEntry);
    KeReleaseSpinLock(&Ept->EptLock, oldIrql);

    EptInvalidateAllCores(Ept->Eptp);
    return STATUS_SUCCESS;
}

BOOLEAN EptHandleHookViolation(PEPT_STATE Ept, UINT64 Gpa, UINT64 ExitQual) {
    KIRQL oldIrql;
    KeAcquireSpinLock(&Ept->EptLock, &oldIrql);

    PEPT_HOOK_ENTRY hook = EptFindHookByPagePa(Ept, Gpa);
    if (!hook || !hook->PteEntry) {
        KeReleaseSpinLock(&Ept->EptLock, oldIrql);
        return FALSE;
    }

    if (ExitQual & EPT_VIOL_EXEC) {
        *hook->PteEntry = hook->FakePteValue;
        KeReleaseSpinLock(&Ept->EptLock, oldIrql);
        EptInvalidateSingleContextLocal(Ept->Eptp);
        return TRUE;
    }

    if (ExitQual & (EPT_VIOL_READ | EPT_VIOL_WRITE)) {
        *hook->PteEntry = hook->OriginalPteValue;
        KeReleaseSpinLock(&Ept->EptLock, oldIrql);
        EptInvalidateSingleContextLocal(Ept->Eptp);
        EptSetMtf(TRUE);
        return TRUE;
    }

    KeReleaseSpinLock(&Ept->EptLock, oldIrql);
    return FALSE;
}

VOID EptHandleMtf(PEPT_STATE Ept) {
    EptSetMtf(FALSE);

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ept->EptLock, &oldIrql);

    for (PLIST_ENTRY entry = Ept->HookList.Flink; entry != &Ept->HookList; entry = entry->Flink) {
        PEPT_HOOK_ENTRY hook = CONTAINING_RECORD(entry, EPT_HOOK_ENTRY, ListEntry);
        if (hook->PteEntry && *hook->PteEntry == hook->OriginalPteValue) {
            *hook->PteEntry = hook->FakePteValue;
        }
    }

    KeReleaseSpinLock(&Ept->EptLock, oldIrql);
    EptInvalidateSingleContextLocal(Ept->Eptp);
}

VOID EptCleanupHooksAndSplits(PEPT_STATE Ept) {
    if (!Ept) {
        return;
    }

    KIRQL oldIrql;
    KeAcquireSpinLock(&Ept->EptLock, &oldIrql);

    while (!IsListEmpty(&Ept->HookList)) {
        PLIST_ENTRY entry = RemoveHeadList(&Ept->HookList);
        PEPT_HOOK_ENTRY hook = CONTAINING_RECORD(entry, EPT_HOOK_ENTRY, ListEntry);

        if (hook->PteEntry && hook->OriginalPteValue) {
            *hook->PteEntry = EptBuildEntry(hook->OriginalPagePa, EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT);
        }

        if (hook->TrampolineVa) {
            ExFreePoolWithTag(hook->TrampolineVa, EPT_HOOK_TAG);
        }

        ExFreePoolWithTag(hook, EPT_HOOK_TAG);
    }

    while (!IsListEmpty(&Ept->SplitList)) {
        PLIST_ENTRY entry = RemoveHeadList(&Ept->SplitList);
        PEPT_SPLIT_ENTRY split = CONTAINING_RECORD(entry, EPT_SPLIT_ENTRY, ListEntry);

        if (split->PdeEntry && split->OriginalPdeValue) {
            *split->PdeEntry = split->OriginalPdeValue;
        }

        ExFreePoolWithTag(split, EPT_SPLIT_TAG);
    }

    KeReleaseSpinLock(&Ept->EptLock, oldIrql);
    EptInvalidateSingleContextLocal(Ept->Eptp);
}

EPT_STATE g_EptState = { 0 };

VOID HandleEptViolation(PEPT_STATE Ept)
{
    UNREFERENCED_PARAMETER(Ept);
}

VOID EptSetMtf(BOOLEAN Enable) {
    UINT64 procCtl = 0;
    __vmx_vmread(VMCS_PRIMARY_PROC_EXEC_CTL, &procCtl);

    if (Enable) {
        procCtl |= PRIMARY_EXEC_MONITOR_TRAP_FLAG;
    }
    else {
        procCtl &= ~PRIMARY_EXEC_MONITOR_TRAP_FLAG;
    }

    __vmx_vmwrite(VMCS_PRIMARY_PROC_EXEC_CTL, procCtl);
}