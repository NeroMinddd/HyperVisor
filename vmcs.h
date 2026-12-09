#pragma once
#include <ntddk.h>
#include <stdint.h>

#define IA32_FEATURE_CONTROL            (0x3AULL)
#define IA32_VMX_BASIC                   (0x480ULL)
#define IA32_VMX_PINBASED_CTLS           (0x481ULL)
#define IA32_VMX_PROCBASED_CTLS          (0x482ULL)
#define IA32_VMX_EXIT_CTLS               (0x483ULL)
#define IA32_VMX_ENTRY_CTLS              (0x484ULL)
#define IA32_VMX_MISC                    (0x485ULL)
#define IA32_VMX_CR0_FIXED0              (0x486ULL)
#define IA32_VMX_CR0_FIXED1              (0x487ULL)
#define IA32_VMX_CR4_FIXED0              (0x488ULL)
#define IA32_VMX_CR4_FIXED1              (0x489ULL)
#define IA32_VMX_PROCBASED_CTLS2         (0x48BULL)
#define IA32_VMX_TRUE_PINBASED_CTLS      (0x48DULL)
#define IA32_VMX_TRUE_PROCBASED_CTLS     (0x48EULL)
#define IA32_VMX_TRUE_EXIT_CTLS          (0x48FULL)
#define IA32_VMX_TRUE_ENTRY_CTLS         (0x490ULL)

#define VMCS_GUEST_CR0                   0x00006800ULL
#define VMCS_GUEST_CR3                   0x00006802ULL
#define VMCS_GUEST_CR4                   0x00006804ULL

#define VMCS_GUEST_ES_BASE               0x00006806ULL
#define VMCS_GUEST_CS_BASE               0x00006808ULL
#define VMCS_GUEST_SS_BASE               0x0000680AULL
#define VMCS_GUEST_DS_BASE               0x0000680CULL
#define VMCS_GUEST_FS_BASE               0x0000680EULL
#define VMCS_GUEST_GS_BASE               0x00006810ULL
#define VMCS_GUEST_LDTR_BASE             0x00006812ULL
#define VMCS_GUEST_TR_BASE               0x00006814ULL
#define VMCS_GUEST_GDTR_BASE             0x00006816ULL
#define VMCS_GUEST_IDTR_BASE             0x00006818ULL

#define VMCS_GUEST_DR7                   0x0000681AULL
#define VMCS_GUEST_RSP                   (0x681CULL)
#define VMCS_GUEST_RIP                   (0x681EULL)
#define VMCS_GUEST_RFLAGS                0x6820ULL

#define VMCS_GUEST_ES_SELECTOR           0x00000800ULL
#define VMCS_GUEST_CS_SELECTOR           0x00000802ULL
#define VMCS_GUEST_SS_SELECTOR           0x00000804ULL
#define VMCS_GUEST_DS_SELECTOR           0x00000806ULL
#define VMCS_GUEST_FS_SELECTOR           0x00000808ULL
#define VMCS_GUEST_GS_SELECTOR           0x0000080AULL
#define VMCS_GUEST_LDTR_SELECTOR         0x0000080CULL
#define VMCS_GUEST_TR_SELECTOR           0x0000080EULL

#define VMCS_GUEST_ES_LIMIT              0x00004800ULL
#define VMCS_GUEST_CS_LIMIT              0x00004802ULL
#define VMCS_GUEST_SS_LIMIT              0x00004804ULL
#define VMCS_GUEST_DS_LIMIT              0x00004806ULL
#define VMCS_GUEST_FS_LIMIT              0x00004808ULL
#define VMCS_GUEST_GS_LIMIT              0x0000480AULL
#define VMCS_GUEST_LDTR_LIMIT            0x0000480CULL
#define VMCS_GUEST_TR_LIMIT              0x0000480EULL
#define VMCS_GUEST_GDTR_LIMIT            0x00004810ULL
#define VMCS_GUEST_IDTR_LIMIT            0x00004812ULL

#define VMCS_GUEST_ES_AR_BYTES           0x00004814ULL
#define VMCS_GUEST_CS_AR_BYTES           0x00004816ULL
#define VMCS_GUEST_SS_AR_BYTES           0x00004818ULL
#define VMCS_GUEST_DS_AR_BYTES           0x0000481AULL
#define VMCS_GUEST_FS_AR_BYTES           0x0000481CULL
#define VMCS_GUEST_GS_AR_BYTES           0x0000481EULL
#define VMCS_GUEST_LDTR_AR_BYTES         0x00004820ULL
#define VMCS_GUEST_TR_AR_BYTES           0x00004822ULL

#define VMCS_HOST_CR0                    0x00006C00ULL
#define VMCS_HOST_CR3                    0x00006C02ULL
#define VMCS_HOST_CR4                    0x00006C04ULL
#define VMCS_HOST_ES_SELECTOR            0x00000C00ULL
#define VMCS_HOST_CS_SELECTOR            0x00000C02ULL
#define VMCS_HOST_SS_SELECTOR            0x00000C04ULL
#define VMCS_HOST_DS_SELECTOR            0x00000C06ULL
#define VMCS_HOST_FS_SELECTOR            0x00000C08ULL
#define VMCS_HOST_GS_SELECTOR            0x00000C0AULL
#define VMCS_HOST_TR_SELECTOR            0x00000C0CULL
#define VMCS_HOST_FS_BASE                0x00006C06ULL
#define VMCS_HOST_GS_BASE                0x00006C08ULL
#define VMCS_HOST_TR_BASE                0x00006C0AULL
#define VMCS_HOST_GDTR_BASE              0x00006C0CULL
#define VMCS_HOST_IDTR_BASE              0x00006C0EULL
#define VMCS_HOST_IA32_SYSENTER_ESP      0x00006C10ULL
#define VMCS_HOST_IA32_SYSENTER_EIP      0x00006C12ULL
#define VMCS_HOST_IA32_PERF_GLOBAL_CTRL  0x00002C06ULL
#define VMCS_HOST_IA32_PAT               0x00002C00ULL
#define VMCS_HOST_IA32_EFER              0x00002C02ULL
#define VMCS_HOST_RSP                    0x00006C14ULL
#define VMCS_HOST_RIP                    0x00006C16ULL

#define VMCS_EXIT_REASON                 0x00004402ULL
#define VMCS_EXIT_QUALIFICATION          0x00006400ULL
#define VMCS_VM_EXIT_INSTRUCTION_LEN     0x0000440CULL
#define VMCS_GUEST_PHYSICAL_ADDRESS      0x00002400ULL

#define VMCS_CTRL_PIN_BASED_EXEC_CONTROLS   0x00004000ULL
#define VMCS_CTRL_PROC_BASED_EXEC_CONTROLS  0x00004002ULL
#define VMCS_CTRL_VMEXIT_CONTROLS            0x0000400CULL
#define VMCS_CTRL_VMENTRY_CONTROLS           0x00004012ULL
#define VMCS_PRIMARY_PROC_EXEC_CTL       0x00004002ULL
#define VMCS_SECONDARY_EXEC_CTL          0x0000401EULL
#define EPT_POINTER                      0x201AULL
#define SECONDARY_VM_EXEC_CONTROL        0x401EULL
#define VMCS_EPT_POINTER                 0x0000201AULL

#define INVEPT_TYPE_SINGLE_CONTEXT       1ULL
#define INVEPT_TYPE_ALL_CONTEXT          2ULL

#define EPT_READ_BIT                     (1ULL << 0)
#define EPT_WRITE_BIT                    (1ULL << 1)
#define EPT_EXEC_BIT                     (1ULL << 2)
#define EPT_MEMTYPE_WB                   (6ULL << 3)
#define EPT_LARGE_PAGE_BIT               (1ULL << 7)
#define EPT_PFN_MASK                     0x000FFFFFFFFFF000ULL
#define EPT_ALL_ACCESS_MASK              (EPT_READ_BIT | EPT_WRITE_BIT | EPT_EXEC_BIT)
#define EPT_RWX_BITS                     EPT_ALL_ACCESS_MASK

#define SECONDARY_EXEC_ENABLE_EPT        (1UL << 1)
#define IA32_VMX_PROCBASED_CTLS2_MSR     0x48BULL
#define IA32_VMX_EPT_VPID_CAP_MSR        0x48CULL
#define VMX_EPT_VPID_CAP_2MB_PAGE        (1ULL << 16)
#define VMX_EPT_VPID_CAP_INVEPT_SINGLE   (1ULL << 20)
#define VMX_EPT_VPID_CAP_INVEPT_ALL      (1ULL << 21)
#define VMX_EPT_VPID_CAP_EXECUTE_ONLY    (1ULL << 0)

#define PRIMARY_EXEC_MONITOR_TRAP_FLAG   (1UL << 27)
#define EXIT_REASON_EPT_VIOLATION        48
#define EXIT_REASON_MONITOR_TRAP_FLAG    37
#define EXIT_REASON_CPUID                10
#define EXIT_REASON_VMCALL               18

#define EPT_VIOL_READ                    (1ULL << 0)
#define EPT_VIOL_WRITE                   (1ULL << 1)
#define EPT_VIOL_EXEC                    (1ULL << 2)
#define EPT_VIOLATION_READ               EPT_VIOL_READ
#define EPT_VIOLATION_WRITE              EPT_VIOL_WRITE
#define EPT_VIOLATION_EXEC               EPT_VIOL_EXEC
#define EPT_VIOLATION_READABLE           (1ULL << 3)
#define EPT_VIOLATION_WRITABLE           (1ULL << 4)
#define EPT_VIOLATION_EXECUTABLE         (1ULL << 5)

#define PAGE_OFFSET_MASK                 0x0000000000000FFFULL
#define VMCALL_INVEPT_CURRENT_CORE       0x1ULL

#define EPT_HOOK_TAG                     'HkEP'
#define EPT_SPLIT_TAG                    'SpEP'
#define MY_POOL_TAG                      'pmyH'
#define HOST_STACK_SIZE                  (PAGE_SIZE * 16)

typedef struct _EPT_HOOK_ENTRY {
    LIST_ENTRY ListEntry;
    PVOID  TargetVirtualAddress;
    UINT64 TargetPhysicalAddress;
    UINT64 OriginalPagePa;
    UINT64 OriginalPteValue;
    DECLSPEC_ALIGN(PAGE_SIZE) UCHAR FakePageVa[PAGE_SIZE];
    UINT64 FakePagePa;
    UINT64 FakePteValue;
    UINT64* PteEntry;
    PVOID  TrampolineVa;
} EPT_HOOK_ENTRY, * PEPT_HOOK_ENTRY;

typedef struct _EPT_STATE {
    UINT64* Pml4Va;
    UINT64  Pml4Pa;
    UINT64* PdptVa;
    UINT64  PdptPa;
    UINT64** PdVas;
    UINT64* PdPas;
    UINT32   PdCount;
    UINT64   Eptp;
    LIST_ENTRY HookList;
    LIST_ENTRY SplitList;
    KSPIN_LOCK EptLock;
} EPT_STATE, * PEPT_STATE;

typedef struct _VCPU_DATA {
    PVOID VmxonVa;
    PHYSICAL_ADDRESS VmxonPa;
    PVOID VmcsVa;
    PHYSICAL_ADDRESS VmcsPa;
    PVOID HostRsp;
    PVOID HostStackBase;
    SIZE_T HostStackSize;
    PVOID GuestRip;
    PVOID GuestRsp;
    PEPT_HOOK_ENTRY PendingMtfHook;
    EPT_STATE Ept;         
} VCPU_DATA, * PVCPU_DATA;

NTSTATUS InitVmcs(PVCPU_DATA Vcpu);

__declspec(align(16)) typedef struct _CPU_CONTEXT {
    ULONG_PTR Rax;
    ULONG_PTR Rcx;
    ULONG_PTR Rdx;
    ULONG_PTR Rbx;
    ULONG_PTR Rsp;
    ULONG_PTR Rbp;
    ULONG_PTR Rsi;
    ULONG_PTR Rdi;
    ULONG_PTR R8;
    ULONG_PTR R9;
    ULONG_PTR R10;
    ULONG_PTR R11;
    ULONG_PTR R12;
    ULONG_PTR R13;
    ULONG_PTR R14;
    ULONG_PTR R15;
    ULONG_PTR Rip;
} CPU_CONTEXT, * PCPU_CONTEXT;

#pragma pack(push, 1)
typedef struct _SEGMENT_STATE {
    ULONG64 selector;
    ULONG64 limit;
    ULONG64 accessRight;
    ULONG_PTR base;
} SEGMENT_STATE, * PSEGMENT_STATE;

typedef struct _GDTR {
    USHORT Limit;
    ULONG_PTR Base;
} GDTR, * PGDTR;

typedef struct _CAPTURED_SEGMENTS {
    USHORT Cs;
    USHORT Ss;
    USHORT Ds;
    USHORT Es;
    USHORT Fs;
    USHORT Gs;
    USHORT Tr;
    USHORT Ldtr;
    GDTR   Gdtr;
    GDTR   Idtr;
} CAPTURED_SEGMENTS, * PCAPTURED_SEGMENTS;
#pragma pack(pop)

#pragma pack(push, 1)
typedef struct _INVEPT_DESC {
    UINT64 Eptp;
    UINT64 Reserved;
} INVEPT_DESC, * PINVEPT_DESC;
#pragma pack(pop)

typedef struct _EPT_WALK_RESULT {
    UINT64* Pml4e;
    UINT64* Pdpte;
    UINT64* Pde;
    UINT64* Pte;
    ULONG32  PageOffset;
    BOOLEAN IsLargePage;
} EPT_WALK_RESULT, * PEPT_WALK_RESULT;

typedef struct _EPT_SPLIT_ENTRY {
    LIST_ENTRY ListEntry;
    DECLSPEC_ALIGN(PAGE_SIZE) UINT64 Pml1[512];
    UINT64* PdeEntry;
    UINT64  OriginalPdeValue;
} EPT_SPLIT_ENTRY, * PEPT_SPLIT_ENTRY;

typedef struct _INVEPT_DESCRIPTOR {
    UINT64 Eptp;
    UINT64 Reserved;
} INVEPT_DESCRIPTOR, * PINVEPT_DESCRIPTOR;

NTSTATUS EptWalkGpa(UINT64 Pml4Pa, UINT64 Gpa, PEPT_WALK_RESULT OutWalk);
NTSTATUS EptInitializeIdentity(PEPT_STATE Ept, UINT32 GigabytesToMap);
NTSTATUS EptEnable(PEPT_STATE Ept);
VOID EptInvalidateSingleContextLocal(UINT64 Eptp);
VOID EptInvalidateAllCores(UINT64 Eptp);
VOID EptSetMtf(BOOLEAN Enable);
void CaptureContext(PCPU_CONTEXT ContextRecord);
void RestoreContext(PCPU_CONTEXT ContextRecord);
void CaptureSegmentsASM(PCAPTURED_SEGMENTS Segments);
void GetGdtr(PGDTR Gdtr);
void GetIdtr(PGDTR Idtr);
void VmExitHandlerAsm(VOID);
BOOLEAN AsmInvept(UINT64 InveptType, PVOID Descriptor);

extern EPT_STATE g_EptState;
VOID HandleEptViolation(PEPT_STATE Ept);
BOOLEAN EptHandleHookViolation(PEPT_STATE Ept, UINT64 Gpa, UINT64 ExitQualification);
VOID EptHandleMtf(PEPT_STATE Ept);