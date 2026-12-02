#pragma once
#include <ntddk.h>
#include <stdint.h>
#pragma pack(push, 1)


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
#define VMCS_GUEST_DR7 0x0000681A
#define VMCS_GUEST_RGLAGS 0x6820ULL
#define VMCS_GUEST_RSP   (0x681CULL)
#define VMCS_GUEST_RIP   (0x681EULL)

#define VMCS_GUEST_ES_SELECTOR          0x00000800
#define VMCS_GUEST_CS_SELECTOR          0x00000802
#define VMCS_GUEST_SS_SELECTOR          0x00000804
#define VMCS_GUEST_DS_SELECTOR          0x00000806
#define VMCS_GUEST_FS_SELECTOR          0x00000808
#define VMCS_GUEST_GS_SELECTOR          0x0000080A
#define VMCS_GUEST_LDTR_SELECTOR        0x0000080C
#define VMCS_GUEST_TR_SELECTOR          0x0000080E

typedef struct _VCPU_data {a
    PVOID VmxonVa;
    PHYSICAL_ADDRESS VmxonPa;
    PVOID VmcsVa;
    PHYSICAL_ADDRESS VmcsPa;
    PVOID HostStackTop;
    PVOID GuestRip;
    PVOID GuestRsp;
} Vcpu, *PVCPU_DATA;

BOOLEAN InitVmcs(
    ULONG64 VmcsPhysicalAddress,
    PVOID HostStackTop,
    PVOID GuestRip,
    PVOID GuestRsp
);

typedef struct __attribute__((aligned(16))) _CPU_CONTEXT {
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

void CaptureContext(PCPU_CONTEXT ContextRecord);
void RestoreContext(PCPU_CONTEXT ContextRecord);

#pragma pack(push, 1)
typedef struct __SEGMENT_STATE {
    ULONG64 selector;
    ULONG64 limit;
    ULONG64 accessRight;
    ULONG_PTR base;
}SgmntSt, *PSEGMENT_STATE;
#pragma pack(pop)

#pragma pack(push, 1)
typedef struct _GDTR {
    USHORT Limit;
    ULONG_PTR Base;
} GDTR, *PGDTR;
#pragma pack(pop)

extern void CaptureSegmentsASM(PCAPTURED_SEGMENTS Segments);
extern void GetGdtr(PGDTR Gdtr);
