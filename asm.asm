PUBLIC CaptureContext
PUBLIC RestoreContext
PUBLIC CaptureSegmentsASM
PUBLIC GetGdtr
PUBLIC GetIdtr
PUBLIC VmExitHandlerAsm
PUBLIC AsmInvept
PUBLIC AsmVmlaunch

EXTERN VmExitHandler : PROC
EXTERN VmExitFatalFailure : PROC
EXTERN VmExitRecoverLaunchFailure : PROC
EXTERN PrepareGuestLaunch : PROC

VMEXIT_FAILURE_UNHANDLED   EQU 1
VMEXIT_FAILURE_VMRESUME_CF EQU 2
VMEXIT_FAILURE_VMRESUME_ZF EQU 3

.code

CaptureContext PROC
    mov [rcx + 00h], rax
    mov [rcx + 08h], rcx
    mov [rcx + 10h], rdx
    mov [rcx + 18h], rbx

    lea rax, [rsp + 8]
    mov [rcx + 20h], rax

    mov [rcx + 28h], rbp
    mov [rcx + 30h], rsi
    mov [rcx + 38h], rdi
    mov [rcx + 40h], r8
    mov [rcx + 48h], r9
    mov [rcx + 50h], r10
    mov [rcx + 58h], r11
    mov [rcx + 60h], r12
    mov [rcx + 68h], r13
    mov [rcx + 70h], r14
    mov [rcx + 78h], r15

    mov rax, [rsp]
    mov [rcx + 80h], rax

    xor rax, rax
    ret
CaptureContext ENDP

RestoreContext PROC
    mov rdx, [rcx + 10h]
    mov rbx, [rcx + 18h]
    mov rbp, [rcx + 28h]
    mov rsi, [rcx + 30h]
    mov rdi, [rcx + 38h]
    mov r8,  [rcx + 40h]
    mov r9,  [rcx + 48h]
    mov r10, [rcx + 50h]
    mov r11, [rcx + 58h]
    mov r12, [rcx + 60h]
    mov r13, [rcx + 68h]
    mov r14, [rcx + 70h]
    mov r15, [rcx + 78h]

    mov rsp, [rcx + 20h]
    sub rsp, 8
    mov rax, [rcx + 80h]
    mov [rsp], rax

    mov rax, [rcx + 00h]
    mov rcx, [rcx + 08h]
    ret
RestoreContext ENDP

CaptureSegmentsASM PROC
    mov [rcx + 0],  cs
    mov [rcx + 2],  ss
    mov [rcx + 4],  ds
    mov [rcx + 6],  es
    mov [rcx + 8],  fs
    mov [rcx + 10], gs
    str word ptr [rcx + 12]
    sldt word ptr [rcx + 14]
    sgdt fword ptr [rcx + 16]
    sidt fword ptr [rcx + 26]
    ret
CaptureSegmentsASM ENDP

GetGdtr PROC
    sgdt fword ptr [rcx]
    ret
GetGdtr ENDP

GetIdtr PROC
    sidt fword ptr [rcx]
    ret
GetIdtr ENDP

VmExitHandlerAsm PROC
    push r15
    push r14
    push r13
    push r12
    push r11
    push r10
    push r9
    push r8
    push rbp
    push rdi
    push rsi
    push rdx
    push rcx
    push rbx
    push rax

    mov rcx, rsp

    sub rsp, 28h
    call VmExitHandler
    add rsp, 28h

    cmp eax, 1
    je VmExitResume
    cmp eax, 2
    je VmEntryFailureRecover
    jmp VmExitHandlerFailed

VmExitResume:
    pop rax
    pop rbx
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    pop rbp
    pop r8
    pop r9
    pop r10
    pop r11
    pop r12
    pop r13
    pop r14
    pop r15

    vmresume
    jc VmResumeFailedCf
    jz VmResumeFailedZf
    int 3

VmEntryFailureRecover:
    sub rsp, 28h
    call VmExitRecoverLaunchFailure
    add rsp, 28h
    test rax, rax
    jz VmExitHandlerFailed
    mov r10, rax

    pop rax
    pop rbx
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    pop rbp
    pop r8
    pop r9
    pop r11
    pop r11
    pop r12
    pop r13
    pop r14
    pop r15

    mov rsp, r10
    mov eax, 1
    ret

VmExitHandlerFailed:
    mov ecx, VMEXIT_FAILURE_UNHANDLED
    sub rsp, 28h
    call VmExitFatalFailure
    int 3

VmResumeFailedCf:
    mov ecx, VMEXIT_FAILURE_VMRESUME_CF
    sub rsp, 28h
    call VmExitFatalFailure
    int 3

VmResumeFailedZf:
    mov ecx, VMEXIT_FAILURE_VMRESUME_ZF
    sub rsp, 28h
    call VmExitFatalFailure
    int 3
VmExitHandlerAsm ENDP

AsmInvept PROC
    invept rcx, oword ptr [rdx]
    setbe al
    movzx eax, al
    ret
AsmInvept ENDP

AsmVmlaunch PROC
    mov rcx, rsp
    lea rdx, VmlaunchGuestResume
    sub rsp, 28h
    call PrepareGuestLaunch
    add rsp, 28h
    test al, al
    jz VmlaunchSetupFailed

    vmlaunch
    setbe al
    movzx eax, al
    ret

VmlaunchSetupFailed:
    mov eax, 1
    ret

VmlaunchGuestResume:
    xor eax, eax
    ret
AsmVmlaunch ENDP

END
