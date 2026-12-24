# stage1: the 512 bytes the BIOS loads to 0x7c00. Only loads stage2 (LBA 1-63) and jumps to it.
.code16
.globl start
start:
    cli
    ljmp $0, $1f
1:  xor %ax, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $0x7c00, %sp
    sti
    mov %dl, drive
    mov $dap, %si
    mov $0x42, %ah
    int $0x13
    jc fail
    mov drive, %dl
    ljmp $0, $0x8000
fail:
    mov $msg, %si
2:  lodsb
    test %al, %al
    jz 3f
    mov $0x0e, %ah
    int $0x10
    jmp 2b
3:  hlt
    jmp 3b
msg:   .asciz "stage1: disk read error"
drive: .byte 0
.balign 4
dap:   .byte 16, 0
       .word 63
       .word 0x8000, 0
       .quad 1
    .org 510
    .word 0xaa55
