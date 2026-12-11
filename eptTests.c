#include <ntddk.h>
#include <stdint.h>
#include "vmcs.h"

#define EPT_TEST_TAG 'tseT'

static BOOLEAN TestMtfState(BOOLEAN expectedEnabled) {
    UINT64 procControls = 0;
    unsigned char status = __vmx_vmread(VMCS_PRIMARY_PROC_EXEC_CTL, &procControls);
    if (status != 0) {
        KdPrint((" TestMtfState: __vmx_vmread failed with status %u\n", status));
        return FALSE;
    }

    BOOLEAN enabled = (procControls & PRIMARY_EXEC_MONITOR_TRAP_FLAG) != 0;
    if (enabled != expectedEnabled) {
        KdPrint((" TestMtfState: expected MTF %s, got %s\n",
            expectedEnabled ? "enabled" : "disabled",
            enabled ? "enabled" : "disabled"));
        return FALSE;
    }

    return TRUE;
}

static BOOLEAN TestEptWalk2MbAnd4Kb(PEPT_STATE Ept) {

    UINT64 gpa2Mb = 0x0000000000200000ULL + 0x234ULL;
    EPT_WALK_RESULT walk = { 0 };

    NTSTATUS status = EptWalkGpa(Ept->Pml4Pa, gpa2Mb, &walk);
    if (!NT_SUCCESS(status)) {
        KdPrint(("TestEptWalk2MbAnd4Kb: EptWalkGpa(2MB) failed: 0x%X\n", status));
        return FALSE;
    }

    if (!walk.IsLargePage || !walk.Pde || walk.PageOffset != 0x234) {
        KdPrint((" TestEptWalk2MbAnd4Kb: unexpected 2MB walk result (Large=%d, Pde=%p, Off=0x%X)\n",
            walk.IsLargePage, walk.Pde, walk.PageOffset));
        return FALSE;
    }

    
    UINT64 gpa4KbEdge = 0x0000000000400FFFULL;
    RtlZeroMemory(&walk, sizeof(walk));
    status = EptWalkGpa(Ept->Pml4Pa, gpa4KbEdge, &walk);
    if (!NT_SUCCESS(status) || walk.PageOffset != 0x0FFFULL) {
        KdPrint((" TestEptWalk2MbAnd4Kb: edge offset failed: 0x%X, off=0x%X\n",
            status, walk.PageOffset));
        return FALSE;
    }

    KdPrint((" TestEptWalk2MbAnd4Kb passed\n"));
    return TRUE;
}

static BOOLEAN TestEptSplitAndHookInstall(PEPT_STATE Ept) {

    PHYSICAL_ADDRESS low = { 0 }, high = { 0 }, boundary = { 0 };
    high.QuadPart = -1;

    PUCHAR testPageVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
        PAGE_SIZE, low, high, boundary, MmCached);
    if (!testPageVa) {
        KdPrint((" TestEptSplitAndHookInstall: MmAllocateContiguousMemorySpecifyCache failed\n"));
        return FALSE;
    }


    RtlFillMemory(testPageVa, PAGE_SIZE, 0x90);
    testPageVa[0x10] = 0x55; 
    testPageVa[0x11] = 0x48; 
    testPageVa[0x12] = 0x89;
    testPageVa[0x13] = 0xE5;

    UINT64 targetGpa = (UINT64)MmGetPhysicalAddress(testPageVa).QuadPart + 0x10ULL;
    UCHAR patchBytes[] = { 0xCC }; 
    UCHAR trampoline[] = { 0x90, 0xC3 }; 

    NTSTATUS status = EptInstallHook(
        Ept,
        testPageVa + 0x10,
        targetGpa,
        patchBytes,
        sizeof(patchBytes),
        trampoline,
        sizeof(trampoline)
    );

    if (!NT_SUCCESS(status)) {
        KdPrint(("TestEptSplitAndHookInstall: EptInstallHook failed: 0x%X\n", status));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

   
    EPT_WALK_RESULT walk = { 0 };
    status = EptWalkGpa(Ept->Pml4Pa, targetGpa, &walk);
    if (!NT_SUCCESS(status) || walk.IsLargePage || !walk.Pte) {
        KdPrint((" TestEptSplitAndHookInstall: expected 4KB PTE after split, status=0x%X, large=%d, pte=%p\n",
            status, walk.IsLargePage, walk.Pte));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    UINT64 activePte = *walk.Pte;
    if ((activePte & EPT_EXEC_BIT) == 0 || (activePte & (EPT_READ_BIT | EPT_WRITE_BIT)) != 0) {
        KdPrint(("TestEptSplitAndHookInstall: unexpected FakePte permissions: 0x%llX\n", activePte));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    
    if (IsListEmpty(&Ept->HookList)) {
        KdPrint((" TestEptSplitAndHookInstall: HookList is empty\n"));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    PEPT_HOOK_ENTRY hook = CONTAINING_RECORD(Ept->HookList.Flink, EPT_HOOK_ENTRY, ListEntry);
    if (hook->FakePageVa[0x10] != 0xCC || testPageVa[0x10] != 0x55) {
        KdPrint((" TestEptSplitAndHookInstall: FakePageVa/Original page mismatch (fake=0x%X, orig=0x%X)\n",
            hook->FakePageVa[0x10], testPageVa[0x10]));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    KdPrint((" TestEptSplitAndHookInstall passed (FakePA=0x%llX, OrigPA=0x%llX)\n",
        hook->FakePagePa, hook->OriginalPagePa));

    EptCleanupHooksAndSplits(Ept);
    MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
    return TRUE;
}

static BOOLEAN TestEptViolationAndMtfFlow(PEPT_STATE Ept) {
    PHYSICAL_ADDRESS low = { 0 }, high = { 0 }, boundary = { 0 };
    high.QuadPart = -1;

    PUCHAR testPageVa = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(
        PAGE_SIZE, low, high, boundary, MmCached);
    if (!testPageVa) {
        return FALSE;
    }

    RtlZeroMemory(testPageVa, PAGE_SIZE);
    UINT64 gpa = (UINT64)MmGetPhysicalAddress(testPageVa).QuadPart;
    UCHAR patch = 0x90;

    NTSTATUS status = EptInstallHook(Ept, testPageVa, gpa, &patch, sizeof(patch), NULL, 0);
    if (!NT_SUCCESS(status)) {
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    BOOLEAN handled = EptHandleHookViolation(Ept, gpa, EPT_VIOL_READ);
    EPT_WALK_RESULT walk = { 0 };
    NTSTATUS walkStatus = EptWalkGpa(Ept->Pml4Pa, gpa, &walk);

    if (!handled || !NT_SUCCESS(walkStatus) || !walk.Pte ||
        (*walk.Pte & (EPT_READ_BIT | EPT_WRITE_BIT)) == 0 ||
        (*walk.Pte & EPT_EXEC_BIT) != 0 || !TestMtfState(TRUE)) {
        KdPrint((" TestEptViolationAndMtfFlow: READ violation check failed (handled=%d, status=0x%X, pte=0x%llX)\n",
            handled, walkStatus, walk.Pte ? *walk.Pte : 0ULL));
        EptSetMtf(FALSE);
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    EptHandleMtf(Ept);
    RtlZeroMemory(&walk, sizeof(walk));
    walkStatus = EptWalkGpa(Ept->Pml4Pa, gpa, &walk);

    if (!NT_SUCCESS(walkStatus) || !walk.Pte || (*walk.Pte & EPT_EXEC_BIT) == 0 ||
        (*walk.Pte & (EPT_READ_BIT | EPT_WRITE_BIT)) != 0 || !TestMtfState(FALSE)) {
        KdPrint((" TestEptViolationAndMtfFlow: MTF restore check failed (status=0x%X, pte=0x%llX)\n",
            walkStatus, walk.Pte ? *walk.Pte : 0ULL));
        EptSetMtf(FALSE);
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

   
    handled = EptHandleHookViolation(Ept, gpa, EPT_VIOL_EXEC);
    RtlZeroMemory(&walk, sizeof(walk));
    walkStatus = EptWalkGpa(Ept->Pml4Pa, gpa, &walk);

    if (!handled || !NT_SUCCESS(walkStatus) || !walk.Pte || (*walk.Pte & EPT_EXEC_BIT) == 0) {
        KdPrint(("TestEptViolationAndMtfFlow: EXEC violation check failed\n"));
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
        return FALSE;
    }

    KdPrint(("TestEptViolationAndMtfFlow passed\n"));

    EptCleanupHooksAndSplits(Ept);
    MmFreeContiguousMemorySpecifyCache(testPageVa, PAGE_SIZE, MmCached);
    return TRUE;
}

static BOOLEAN TestEptCleanupRestoresLists(PEPT_STATE Ept) {
    PHYSICAL_ADDRESS low = { 0 }, high = { 0 }, boundary = { 0 };
    high.QuadPart = -1;

    PUCHAR p1 = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, boundary, MmCached);
    PUCHAR p2 = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, low, high, boundary, MmCached);
    if (!p1 || !p2) {
        if (p1) MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        if (p2) MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }

    UCHAR patch = 0x90;
    UINT64 gpa1 = (UINT64)MmGetPhysicalAddress(p1).QuadPart;
    UINT64 gpa2 = (UINT64)MmGetPhysicalAddress(p2).QuadPart;
    EPT_WALK_RESULT initialWalk = { 0 };

    NTSTATUS status = EptWalkGpa(Ept->Pml4Pa, gpa1, &initialWalk);
    if (!NT_SUCCESS(status) || !initialWalk.Pde) {
        KdPrint((" TestEptCleanupRestoresLists: failed to walk first page before installing hooks (status=0x%X)\n", status));
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }
    UINT64 originalPde1 = *initialWalk.Pde;

    RtlZeroMemory(&initialWalk, sizeof(initialWalk));
    status = EptWalkGpa(Ept->Pml4Pa, gpa2, &initialWalk);
    if (!NT_SUCCESS(status) || !initialWalk.Pde) {
        KdPrint((" TestEptCleanupRestoresLists: failed to walk second page before installing hooks (status=0x%X)\n", status));
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }
    UINT64 originalPde2 = *initialWalk.Pde;

    if (!NT_SUCCESS(EptInstallHook(Ept, p1, gpa1, &patch, 1, NULL, 0)) ||
        !NT_SUCCESS(EptInstallHook(Ept, p2, gpa2, &patch, 1, NULL, 0))) {
        EptCleanupHooksAndSplits(Ept);
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }

    EptCleanupHooksAndSplits(Ept);

    if (!IsListEmpty(&Ept->HookList) || !IsListEmpty(&Ept->SplitList)) {
        KdPrint((" TestEptCleanupRestoresLists: lists are not empty after cleanup\n"));
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }

    EPT_WALK_RESULT walk = { 0 };
    NTSTATUS st1 = EptWalkGpa(Ept->Pml4Pa, gpa1, &walk);
    if (!NT_SUCCESS(st1) || !walk.IsLargePage || !walk.Pde || *walk.Pde != originalPde1) {
        KdPrint((" TestEptCleanupRestoresLists: first PDE not restored (status=0x%X, large=%d, pde=0x%llX, expected=0x%llX)\n",
            st1, walk.IsLargePage, walk.Pde ? *walk.Pde : 0ULL, originalPde1));
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }

    RtlZeroMemory(&walk, sizeof(walk));
    NTSTATUS st2 = EptWalkGpa(Ept->Pml4Pa, gpa2, &walk);
    if (!NT_SUCCESS(st2) || !walk.IsLargePage || !walk.Pde || *walk.Pde != originalPde2) {
        KdPrint((" TestEptCleanupRestoresLists: second PDE not restored (status=0x%X, large=%d, pde=0x%llX, expected=0x%llX)\n",
            st2, walk.IsLargePage, walk.Pde ? *walk.Pde : 0ULL, originalPde2));
        MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
        MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
        return FALSE;
    }

    KdPrint(("TestEptCleanupRestoresLists passed\n"));
    MmFreeContiguousMemorySpecifyCache(p1, PAGE_SIZE, MmCached);
    MmFreeContiguousMemorySpecifyCache(p2, PAGE_SIZE, MmCached);
    return TRUE;
}

BOOLEAN RunEptSelfTests(PEPT_STATE Ept) {
    if (!Ept || !Ept->Pml4Pa) {
        KdPrint((" RunEptSelfTests: invalid EPT_STATE\n"));
        return FALSE;
    }

    KdPrint(("Starting EPT & EPT Hook Self-Tests\n"));

    BOOLEAN walkPassed = TestEptWalk2MbAnd4Kb(Ept);
    KdPrint((" EPT walk test: %s\n", walkPassed ? "PASS" : "FAIL"));

    BOOLEAN hookPassed = TestEptSplitAndHookInstall(Ept);
    KdPrint((" EPT hook install test: %s\n", hookPassed ? "PASS" : "FAIL"));

    BOOLEAN violationPassed = TestEptViolationAndMtfFlow(Ept);
    KdPrint((" EPT violation/MTF test: %s\n", violationPassed ? "PASS" : "FAIL"));

    BOOLEAN cleanupPassed = TestEptCleanupRestoresLists(Ept);
    KdPrint((" EPT cleanup test: %s\n", cleanupPassed ? "PASS" : "FAIL"));

    KdPrint((" VMLAUNCH/CPUID test: runs after successful EPT validation\n"));

    BOOLEAN allPassed = walkPassed && hookPassed && violationPassed && cleanupPassed;
    KdPrint((" EPT Self-Tests Result: %s\n", allPassed ? "ALL PASSED" : "FAILED"));
    return allPassed;
}