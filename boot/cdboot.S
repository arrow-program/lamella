# CD 用の最初の 1 段: BIOS が CD から 0x7c00 へ読む。ディスクの先頭 32KB (stage1 + stage2) を 0x7e00 へ読むと、stage2 が 0x8000 に来る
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
    mov $0xcd00, %si        # stage2 への合図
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
msg:   .asciz "Lamella: CD read error"
drive: .byte 0
.balign 4
dap:   .byte 16, 0
       .word 16
       .word 0x7e00, 0
       .quad 0
    .org 512
