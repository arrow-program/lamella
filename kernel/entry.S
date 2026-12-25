# Low-level kernel code: entry, interrupts, system calls (calling convention: ms_abi)
.section .text.entry,"x"
.globl _kstart
_kstart:
    lea bss_start(%rip), %rdi
    lea bss_end(%rip), %rcx
    sub %rdi, %rcx
    xor %eax, %eax
    cld
    rep stosb
    lea boot_stack_top(%rip), %rsp
    sub $32, %rsp
    call kmain
1:  hlt
    jmp 1b

.text
.macro PUSHALL
    push %rdi; push %rsi; push %rdx; push %rcx; push %rax
    push %r8; push %r9; push %r10; push %r11
    push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15
.endm

isr_common:
    PUSHALL
    cld
    mov %rsp, %rcx
    sub $32, %rsp
    call trap
    add $32, %rsp
ret_to_user:
    pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx
    pop %r11; pop %r10; pop %r9; pop %r8
    pop %rax; pop %rcx; pop %rdx; pop %rsi; pop %rdi
    add $16, %rsp
    iretq

.globl ret_from_fork
ret_from_fork:
    sub $32, %rsp
    call finish_switch
    call kunlock
    add $32, %rsp
    jmp ret_to_user

# gs is switched to the kernel only for the moment percpu is read. IF=0, so nothing interrupts it.
.globl syscall_entry
syscall_entry:
    swapgs
    mov %rsp, %gs:8
    mov %gs:0, %rsp
    push $0x1b
    push %gs:8
    swapgs
    push %r11
    push $0x23
    push %rcx
    push %rax
    push $0x100
    PUSHALL
    cld
    mov %rsp, %rcx
    sub $32, %rsp
    call syscall_trap
    add $32, %rsp
    jmp ret_to_user

# void switch_stack(u64 *save_rsp, u64 new_rsp)
.globl switch_stack
switch_stack:
    push %rbx; push %rbp; push %rdi; push %rsi
    push %r12; push %r13; push %r14; push %r15
    mov %rsp, (%rcx)
    mov %rdx, %rsp
    pop %r15; pop %r14; pop %r13; pop %r12
    pop %rsi; pop %rdi; pop %rbp; pop %rbx
    ret

# int copy_user_raw(void *dst, const void *src, u64 n)  1 on failure
.globl copy_user_raw
.globl copy_user_insn
.globl copy_user_fail
copy_user_raw:
    push %rdi
    push %rsi
    mov %rcx, %rdi
    mov %rdx, %rsi
    mov %r8, %rcx
    shr $3, %rcx
copy_user_insn:            # Exceptions from here to copy_user_fail count as a failed copy
    rep movsq
    mov %r8, %rcx
    and $7, %ecx
    rep movsb
    xor %eax, %eax
    pop %rsi
    pop %rdi
    ret
copy_user_fail:
    mov $1, %eax
    pop %rsi
    pop %rdi
    ret

.altmacro
.macro ISR n
isr\n:
    .if (\n == 8) || (\n == 10) || (\n == 11) || (\n == 12) || (\n == 13) || (\n == 14) || (\n == 17) || (\n == 21) || (\n == 29) || (\n == 30)
    .else
    push $0
    .endif
    push $\n
    jmp isr_common
.endm
.macro ISRP n
    .quad isr\n
.endm
.set i, 0
.rept 48
    ISR %i
    .set i, i+1
.endr
.data
.globl isr_table
.balign 8
isr_table:
.set i, 0
.rept 48
    ISRP %i
    .set i, i+1
.endr
.bss
.balign 16
    .space 16384
boot_stack_top:
