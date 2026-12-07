#pragma once
#include <ntddk.h>
#include <stdint.h>

#define IA32_FEATURE_CONTROL            (0x3AULL)
#define IA32_VMX_BASIC                  (0x480ULL)
#define IA32_VMX_PINBASED_CTLS          (0x481ULL)
#define IA32_VMX_PROCBASED_CTLS         (0x482ULL)
#define IA32_VMX_EXIT_CTLS              (0x483ULL)
#define IA32_VMX_ENTRY_CTLS             (0x484ULL)
#define IA32_VMX_MISC                   (0x485ULL)
#define IA32_VMX_CR0_FIXED0             (0x486ULL)
#define IA32_VMX_CR0_FIXED1             (0x487ULL)
#define IA32_VMX_CR4_FIXED0             (0x488ULL)
#define IA32_VMX_CR4_FIXED1             (0x489ULL)
#define IA32_VMX_PROCBASED_CTLS2        (0x48BULL)
#define IA32_VMX_TRUE_PINBASED_CTLS     (0x48DULL)
#define IA32_VMX_TRUE_PROCBASED_CTLS    (0x48EULL)
#define IA32_VMX_TRUE_EXIT_CTLS         (0x48FULL)
#define IA32_VMX_TRUE_ENTRY_CTLS        (0x490ULL)
#define VMCS_GUEST_CR0                  0x00006800ULL
#define VMCS_GUEST_CR3                  0x00006802ULL
#define VMCS_GUEST_CR4                  0x00006804ULL

#define VMCS_GUEST_DR7                  0x0000681A
#define VMCS_GUEST_RSP                  (0x681CULL)
#define VMCS_GUEST_RIP                  (0x681EULL)
#define VMCS_GUEST_RFLAGS               0x6820ULL

#define VMCS_GUEST_ES_SELECTOR          0x00000800
#define VMCS_GUEST_CS_SELECTOR          0x00000802
#define VMCS_GUEST_SS_SELECTOR          0x00000804
#define VMCS_GUEST_DS_SELECTOR          0x00000806
#define VMCS_GUEST_FS_SELECTOR          0x00000808
#define VMCS_GUEST_GS_SELECTOR          0x0000080A
#define VMCS_GUEST_LDTR_SELECTOR        0x0000080C
#define VMCS_GUEST_TR_SELECTOR          0x0000080E
#define VMCS_HOST_CR0                   0x00006C00ULL
#define VMCS_HOST_CR3                   0x00006C02ULL
#define VMCS_HOST_CR4                   0x00006C04ULL
#define VMCS_HOST_ES_SELECTOR           0x00000C00ULL
#define VMCS_HOST_CS_SELECTOR           0x00000C02ULL
#define VMCS_HOST_SS_SELECTOR           0x00000C04ULL
#define VMCS_HOST_DS_SELECTOR           0x00000C06ULL
#define VMCS_HOST_FS_SELECTOR           0x00000C08ULL
#define VMCS_HOST_GS_SELECTOR           0x00000C0AULL
#define VMCS_HOST_TR_SELECTOR           0x00000C0CULL
#define VMCS_HOST_FS_BASE               0x00006C06ULL
#define VMCS_HOST_GS_BASE               0x00006C08ULL
#define VMCS_HOST_TR_BASE               0x00006C0AULL
#define VMCS_HOST_GDTR_BASE             0x00006C0CULL
#define VMCS_HOST_IDTR_BASE             0x00006C0EULL
#define VMCS_HOST_IA32_SYSENTER_ESP     0x00006C10ULL
#define VMCS_HOST_IA32_SYSENTER_EIP     0x00006C12ULL
#define VMCS_HOST_IA32_PERF_GLOBAL_CTRL 0x00002C06ULL
#define VMCS_HOST_IA32_PAT              0x00002C00ULL
#define VMCS_HOST_IA32_EFER             0x00002C02ULL
#define VMCS_HOST_RSP                   0x00006C14ULL
#define VMCS_HOST_RIP                   0x00006C16ULL
#define VMCS_EXIT_REASON                0x00004402ULL
#define VMCS_EXIT_QUALIFICATION         0x00006400ULL
#define VMCS_VM_EXIT_INSTRUCTION_LEN    0x0000440CULL
#define EPT_POINTER                     0x201AULL
#define SECONDARY_VM_EXEC_CONTROL       0x401EULL
#define INVEPT_TYPE_SINGLE_CONTEXT  1ULL
#define INVEPT_TYPE_ALL_CONTEXT     2ULL
#define EPT_READ_BIT            (1ULL << 0)
#define EPT_WRITE_BIT           (1ULL << 1)
#define EPT_EXEC_BIT            (1ULL << 2)
#define EPT_MEMTYPE_WB          (6ULL << 3)
#define EPT_LARGE_PAGE_BIT      (1ULL << 7)
#define EPT_PFN_MASK            0x000FFFFFFFFFF000ULL
#define VMCS_SECONDARY_EXEC_CTL 0x0000401EULL
#define VMCS_EPT_POINTER        0x0000201AULL
#define SECONDARY_EXEC_ENABLE_EPT (1UL << 1)
#define IA32_VMX_PROCBASED_CTLS2_MSR   0x48BULL
#define IA32_VMX_EPT_VPID_CAP_MSR      0x48CULL
#define VMX_EPT_VPID_CAP_2MB_PAGE      (1ULL << 16)
#define VMX_EPT_VPID_CAP_INVEPT_SINGLE (1ULL << 20)
#define VMX_EPT_VPID_CAP_INVEPT_ALL    (1ULL << 21)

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
} VCPU_DATA, *PVCPU_DATA;

BOOLEAN InitVmcs(
    ULONG64 VmcsPhysicalAddress,
    PVOID HostRsp,
    PVOID HostRip,
    PVOID GuestRip,
    PVOID GuestRsp
);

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
} CPU_CONTEXT, *PCPU_CONTEXT;

#pragma pack(push, 1)
typedef struct _SEGMENT_STATE {
    ULONG64 selector;
    ULONG64 limit;
    ULONG64 accessRight;
    ULONG_PTR base;
} SEGMENT_STATE, *PSEGMENT_STATE;

typedef struct _GDTR {
    USHORT Limit;
    ULONG_PTR Base;
} GDTR, *PGDTR;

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
} CAPTURED_SEGMENTS, *PCAPTURED_SEGMENTS;
#pragma pack(pop)

#pragma pack(push, 1)
typedef struct _INVEPT_DESC {
    UINT64 Eptp;
    UINT64 Reserved;
} INVEPT_DESC, *PINVEPT_DESC;
#pragma pack(pop)

typedef struct _EPT_WALK_RESULT {
    UINT64* Pml4e;
    UINT64* Pdpte;
    UINT64* Pde;
    UINT64* Pte;          
    ULONG32  PageOffset;  
    BOOLEAN IsLargePage;  
} EPT_WALK_RESULT, *PEPT_WALK_RESULT;


void CaptureContext(PCPU_CONTEXT ContextRecord);
void RestoreContext(PCPU_CONTEXT ContextRecord);
void CaptureSegmentsASM(PCAPTURED_SEGMENTS Segments);
void GetGdtr(PGDTR Gdtr);
void GetIdtr(PGDTR Idtr);
void VmExitHandlerAsm(VOID);
BOOLEAN AsmInvept(UINT64 InveptType, PVOID Descriptor);