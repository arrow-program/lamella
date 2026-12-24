# stage2: chooses and loads the system, gets the memory map, enters 64-bit mode and jumps to the kernel.
# The system is in two places (slot 0 / 1). The boot record (written to LBA 56 and 57 in turn) decides which one is used.
#   Record: +0 "LAMB" +4 generation +8 usual slot +12 slot to try (-1 if none) +16 tries left +20 inverted sum of the first five
# When trying a new version, the number of tries left is reduced and written before starting. If it stops halfway, the next start uses the old version.
# Holding Shift during the start uses the other slot just once.
.set INFO,    0x5000        # Information passed to the kernel
.set E820,    0x6000
.set BOUNCE,  0x10000       # Low memory the BIOS can write to
.set PT,      0x70000
.set KPHYS,   0x100000
.set IPHYS,   0x1000000
.set HDR,     0x5200        # Start of the slot we booted from (description of the version). The kernel reads it too
.set CTL,     0x8000+55*512 # Boot record (stage1 has already loaded it)
.code16
.globl start
start:
    jmp begin
    .org 4
# build.py fills this in
slot_lba:       .long 0, 0
slot_secs:      .long 0
                .long 0, 0
data_lba:       .long 0     # Byte 24 from the start. Tools of older versions read it too, so do not move it
data_secs:      .long 0

begin:
    mov %dl, drive
    mov TICK, %eax
    mov %eax, start_t
    movl $0, INFO+40        # The mark that says times were recorded is set last
    movl $0, MARKS+24
    movl $0, MARKS+28
    xor %bx, %bx
    call mark
    cmp $0xcd00, %si        # Came from cdboot.S: 2048-byte sectors
    jne 1f
    movb $2, cdshift
1:
    mov $3, %ax             # 80x25 text
    int $0x10
    pushfl                  # Is this a 64-bit CPU. Without this check it would restart over and over
    popl %eax
    mov %eax, %ecx
    xor $0x200000, %eax
    pushl %eax
    popfl
    pushfl
    popl %eax
    xor %ecx, %eax
    test $0x200000, %eax
    jz no64                 # A very old one without cpuid
    mov $0x80000000, %eax
    cpuid
    cmp $0x80000001, %eax
    jb no64
    mov $0x80000001, %eax
    cpuid
    test $0x20000000, %edx
    jnz 2f
no64:
    mov $s_no64, %si
1:  lodsb
    test %al, %al
    jz 3f
    mov $0x0e, %ah
    mov $7, %bx
    int $0x10
    jmp 1b
3:  hlt
    jmp 3b
s_no64:
    .ascii "Lamella needs a 64-bit (x86_64) computer.\r\n\r\n"
    .ascii "This one is 32-bit. If it is a virtual machine, change its architecture\r\n"
    .asciz "or type to x86_64 / 64-bit. In UTM, make a new one and choose x86_64."
2:
    mov $0x2401, %ax        # A20
    int $0x15
    in $0x92, %al
    or $2, %al
    and $0xfe, %al
    out %al, $0x92

    # Choose the newer record
    xor %bp, %bp
    mov $CTL, %bx
    call ctl_sum
    jne 1f
    mov %bx, %bp
1:  mov $CTL+512, %bx
    call ctl_sum
    jne 2f
    test %bp, %bp
    jz 3f
    mov 4(%bx), %eax
    cmp 4(%bp), %eax
    jbe 2f
3:  mov %bx, %bp
2:  mov %bp, ctl
    test %bp, %bp
    jz go
    mov 8(%bp), %eax
    and $1, %eax
    mov %eax, slot
    mov $2, %ah             # The other slot if Shift is held
    int $0x16
    mov ctl, %bx
    test $3, %al
    jz 1f
    xorl $1, slot
    movl $2, flags
    jmp go
1:  cmpl $-1, 12(%bx)
    je go
    movl $4, flags
    cmpl $0, 16(%bx)
    je go                   # The last try did not finish starting
    decl 16(%bx)
    incl 4(%bx)
    call ctl_sum
    mov %eax, 20(%bx)
    mov %bx, wdap+4         # Write to the other copy
    movl $57, wdap+8
    cmp $CTL, %bx
    je 1f
    movl $56, wdap+8
1:  mov $wdap, %si
    mov $0x4300, %ax
    mov drive, %dl
    int $0x13
    jc go                   # Do not try if it cannot be written
    mov ctl, %bx
    mov 12(%bx), %eax
    and $1, %eax
    mov %eax, slot
    movl $1, flags

go: mov slot, %ebx
    mov slot_lba(,%ebx,4), %esi
    mov $1, %ebp
    mov $HDR, %edi
    call load
    jc bad
    cmpl $0x554d414c, HDR   # "LAMUPD1"
    jne bad
    cmpl $0x00314450, HDR+4
    jne bad
    call splash             # Start screen
    mov $1, %bx
    call mark
    mov $s_kernel, %bx
    call item
    mov HDR+16, %ebp        # Kernel
    mov $KPHYS, %edi
    call load
    jc bad
    mov $2, %bx
    call mark
    mov $s_files, %bx
    call item
    mov HDR+20, %ebp        # System files
    mov $IPHYS, %edi
    call load
    jc bad
    cmpl $0, slot_secs      # Trying from a CD: also load an untouched kernel right behind, for the installer
    jne 1f
    movl $8, flags
    mov slot, %ebx
    mov slot_lba(,%ebx,4), %esi
    inc %esi
    mov HDR+20, %edi
    shl $9, %edi
    add $IPHYS, %edi
    mov HDR+16, %ebp
    call load
    jc bad
1:  testl $1, flags         # Only when trying a version: check the contents with a sum
    jz ok
    mov $3, %bx
    call mark
    mov $s_check, %bx
    call item
    call unreal
    xor %eax, %eax
    mov $KPHYS, %edi
    mov HDR+16, %ecx
    call sum
    mov $IPHYS, %edi
    mov HDR+20, %ecx
    call sum
    cmp HDR+28, %eax
    je ok
bad:
    cmpb $0, fell
    jne fail
    movb $1, fell
    xorl $1, slot
    cmpl $2, flags
    movl $4, flags
    jne go
    movl $0, flags
    jmp go

sum:                        # Add the 32-bit sum of ecx sectors to eax
    shl $7, %ecx
    jz 2f
1:  addr32 add (%edi), %eax
    add $4, %edi
    dec %ecx
    jnz 1b
2:  ret

ctl_sum:                    # Record at bx: eax = the right checksum, ZF if it matches
    mov (%bx), %eax
    add 4(%bx), %eax
    add 8(%bx), %eax
    add 12(%bx), %eax
    add 16(%bx), %eax
    not %eax
    cmpl $0x424d414c, (%bx)
    jne 1f
    cmp %eax, 20(%bx)
1:  ret

ok: mov $1, %ah             # If Esc was pressed while loading, use the text screen instead of the start screen
    int $0x16
    jz 1f
    cmp $27, %al
    jne 1f
    orl $16, flags
    xor %ah, %ah
    int $0x16
1:
    # Memory map
    xor %ebx, %ebx
    mov $E820, %di
    xor %bp, %bp
1:  mov $0xe820, %eax
    mov $24, %ecx
    mov $0x534d4150, %edx
    int $0x15
    jc 2f
    cmp $0x534d4150, %eax
    jne 2f
    inc %bp
    add $24, %di
    cmp $60, %bp
    jae 2f
    test %ebx, %ebx
    jnz 1b
2:  movzwl %bp, %eax
    mov %eax, INFO
    movl $IPHYS, INFO+4
    mov HDR+24, %eax
    mov %eax, INFO+8
    mov data_lba, %eax
    mov %eax, INFO+12
    mov data_secs, %eax
    mov %eax, INFO+16
    mov slot, %eax
    mov %eax, INFO+20
    mov flags, %eax
    mov %eax, INFO+24
    mov slot_lba, %eax
    mov %eax, INFO+28
    mov slot_lba+4, %eax
    mov %eax, INFO+32
    mov slot_secs, %eax
    mov %eax, INFO+36
    mov $4, %bx
    call mark
    movl $0x4b52414d, INFO+40

    cli
    lgdt gdtr
    mov %cr0, %eax
    or $1, %eax
    mov %eax, %cr0
    .byte 0x66, 0xea        # ljmpl $0x08, $pm
    .long pm
    .word 0x08

# esi=LBA ebp=sectors edi=destination (physical). CF if it cannot be read
load:
    test %ebp, %ebp
    jz 9f
    mov $64, %ecx
    cmp %ecx, %ebp
    jae 1f
    mov %ebp, %ecx
1:  pushal
    movl $0, skew
    cmpb $0, cdshift
    je 2f
    mov %esi, %eax          # CD: read from the sector divided by 4 and skip the remainder
    and $3, %eax
    add %eax, %ecx
    add $3, %ecx
    shr $2, %ecx
    shr $2, %esi
    shl $9, %eax
    mov %eax, skew
2:  mov %cx, dap_n
    mov %esi, dap_lba
    mov $dap, %si
    mov $0x42, %ah
    mov drive, %dl
    int $0x13
    jnc 3f
    mov %ah, derr           # For the diagnosis. CF is not changed
3:  popal
    jc 8f
    call unreal             # The BIOS may leave this mode, so enter it again every time
    push %esi
    push %ecx
    mov $BOUNCE, %esi
    add skew, %esi
    shl $7, %ecx
    cld
    addr32 rep movsl
    pop %ecx
    pop %esi
    add %ecx, %esi
    sub %ecx, %ebp
    call bar
    jmp load
9:  clc
8:  ret

# unreal mode: reach 4 GB while staying in 16-bit
unreal:
    cli
    push %eax
    push %ds
    push %es
    lgdt gdtr
    mov %cr0, %eax
    or $1, %al
    mov %eax, %cr0
    jmp 1f
1:  mov $0x10, %bx
    mov %bx, %ds
    mov %bx, %es
    and $0xfe, %al
    mov %eax, %cr0
    jmp 2f
2:  pop %es
    pop %ds
    pop %eax
    sti
    ret

# ---- Start screen (80x25 text). Logo and clock on top, tree of steps below. kernel/splash.c takes over the same layout ----
.set VER, HDR+64
.set BARN, 80               # Length of the bar. Loading fills BARN*3/5 of it, the kernel fills the rest
.set MARKS, INFO+48         # Time of each step (TSC): begin, kernel, files, check, end
.set TICK, 0x46c            # BIOS clock (18.2 times a second)
.macro CELL x, y
    mov $((\y)*80+(\x))*2, %di
.endm
mark:                       # Write the current time to entry bx
    pushal
    rdtsc
    shl $3, %bx
    mov %eax, MARKS(%bx)
    mov %edx, MARKS+4(%bx)
    popal
    ret
splash:                     # If the version does not know the start screen, just return to the normal text screen
    pushal
    push %es
    movb $0, shown
    mov $3, %ax
    int $0x10
    cmpl $1, HDR+408
    jne 9f
    mov $1, %ah             # Hide the cursor
    mov $0x2000, %cx
    int $0x10
    mov $dac, %si           # Use the logo colors for colors 1-3
    xor %bx, %bx
    mov $6, %bp
1:  lodsb                   # Number, red, green, blue
    mov %al, %bl
    lodsb
    mov %al, %dh
    lodsw
    mov %ax, %cx
    mov $0x1010, %ax
    int $0x10
    dec %bp
    jnz 1b
    mov $0xb800, %ax
    mov %ax, %es
    cld
    mov $screen, %si
    xor %di, %di
    mov $2000, %cx
    rep movsw
    CELL 23, 1              # The version after "Lamella "
    mov $VER, %si
    mov $15, %ah
    call puts
    mov HDR+16, %eax
    cmpl $0, slot_secs      # A CD loads the kernel twice
    jne 4f
    add %eax, %eax
4:  add HDR+20, %eax
    mov %eax, total
    movl $0, count
    movw $9, row            # The "Boot loader" line
    movb $1, shown
9:  pop %es
    popal
    ret
puts:                       # String at si in color ah to es:di
    lodsb
    test %al, %al
    jz 1f
    stosw
    jmp puts
1:  ret
num:                        # Write eax in color ch, ending at di, with at least cl digits from the right
    push %edx
    push %ebx
    mov $10, %ebx
1:  xor %edx, %edx
    div %ebx
    add $'0', %dl
    mov %ch, %dh
    mov %dx, %es:(%di)
    sub $2, %di
    dec %cl
    test %eax, %eax
    jnz 1b
    cmp $0, %cl
    jg 1b
    pop %ebx
    pop %edx
    ret
item:                       # Begin the step named at bx. Change the branch of the previous step so that it goes on
    cmpb $0, shown
    je 9f
    pushal
    push %es
    mov $0xb800, %ax
    mov %ax, %es
    imul $160, row, %di
    cmpw $9, row
    je 1f
    movb $0xc3, %es:(%di)
1:  add $160, %di
    incw row
    mov $0x03c0, %ax
    stosw
    mov $0x03c4, %ax
    stosw
    add $2, %di
    mov %bx, %si
    mov $15, %ah
    call puts
    mov TICK, %eax
    mov %eax, item_t
    movl $0, item_c
    pop %es
    popal
9:  ret
bar:                        # ecx sectors were read
    cmpb $0, shown
    je 9f
    pushal
    push %es
    mov $0xb800, %ax
    mov %ax, %es
    add %ecx, item_c
    add count, %ecx
    mov %ecx, count
    mov TICK, %eax          # Draw only when the clock moved (writing to the screen is slow)
    cmp drawn, %eax
    je 3f
    mov %eax, drawn
    mov $(BARN*3/5), %eax
    mul %ecx
    divl total
    cmp $(BARN*3/5), %ax
    jbe 1f
    mov $(BARN*3/5), %ax
1:  mov %ax, %cx
    jcxz 2f
    CELL 0, 6
    mov $0x03dc, %ax
    cld
    rep stosw
2:  imul $160, row, %bp     # Amount read
    lea 52(%bp), %di
    mov item_c, %eax
    shr $1, %eax
    mov $0x0701, %cx
    call num
    lea 56(%bp), %di
    mov $kb, %si
    mov $7, %ah
    call puts
    mov TICK, %eax          # Time of this step
    sub item_t, %eax
    call cs_
    lea 96(%bp), %di
    mov $0x0e02, %cx
    mov %eax, %ebx
    xor %edx, %edx
    mov $100, %esi
    div %esi
    push %eax
    mov %edx, %eax
    call num
    movw $0x0e2e, %es:(%di)
    sub $2, %di
    pop %eax
    mov $0x0e01, %cx
    call num
    call clock
3:  pop %es
    popal
9:  ret
cs_:                        # BIOS clock ticks in eax to 1/100 seconds
    push %edx
    push %ebx
    mov $5493, %ebx
    mul %ebx
    mov $1000, %ebx
    div %ebx
    pop %ebx
    pop %edx
    ret
clock:                      # The clock with big digits
    mov TICK, %eax
    sub start_t, %eax
    call cs_
    mov $digit_x, %si
    mov $4, %bp
1:  xor %edx, %edx
    mov $10, %ebx
    div %ebx
    push %eax
    test %eax, %eax         # Do not show a leading 0
    jnz 2f
    test %dx, %dx
    jnz 2f
    cmp $1, %bp
    je 4f
2:  imul $24, %dx, %bx
    add $digits, %bx
    lodsw
    push %si
    mov %ax, %di
    mov %bx, %si
    mov $3, %dx
3:  mov $4, %cx
    rep movsw
    add $(80-4)*2, %di
    dec %dx
    jnz 3b
    pop %si
4:  pop %eax
    dec %bp
    jnz 1b
    ret
digit_x:  .word (80+75)*2, (80+70)*2, (80+63)*2, (80+58)*2
kb:       .asciz "KB"
s_kernel: .asciz "B1 Kernel"
s_files:  .asciz "B2 System files"
s_check:  .asciz "B3 Check the update"
dac:      .byte 1, 15, 49, 31, 2, 22, 57, 42, 3, 35, 63, 52, 5, 46, 63, 40, 20, 60, 46, 38, 57, 27, 51, 55   # Number, red, green, blue (same as dacs in kernel/splash.c)
shown:    .byte 0
.balign 4
total:    .long 0
count:    .long 0
start_t:  .long 0
item_t:   .long 0
item_c:   .long 0
drawn:    .long 0
row:      .word 0
.balign 2
screen:   .incbin "build/splash.cel"
digits:   .incbin "build/digits.cel"

fail:                       # Neither version can be used: show the diagnosis and restart on a key
    mov $3, %ax
    int $0x10
    mov $msg, %si
    call say
    mov derr, %al
    call hex
    mov $msg2, %si
    call say
    mov $dap_lba+3, %di
    mov $4, %cx
1:  mov (%di), %al
    call hex
    dec %di
    loop 1b
    mov $msg3, %si
    call say
    sti
1:  xor %ax, %ax            # Throw away keys that were waiting
    int $0x16
    mov $1, %ah
    int $0x16
    jnz 1b
    int $0x19
say:
    lodsb
    test %al, %al
    jz 1f
    call chr
    jmp say
1:  ret
hex:
    push %ax
    shr $4, %al
    call 1f
    pop %ax
1:  and $15, %al
    cmp $10, %al
    sbb $0x69, %al
    das
chr:
    pusha
    mov $0x0e, %ah
    mov $7, %bx
    int $0x10
    popa
    ret
msg:   .asciz "STOPPED at B0  Boot loader\r\n\r\nWhy     No usable system on this disk.\r\nDisk    status "
msg2:  .asciz ", sector "
msg3:  .asciz "\r\nTry     Status 00: the system is damaged. Install it again.\r\n        Other: the disk cannot be read. Check the disk and the cable.\r\nHelp    github.com/arrow-program/lamella/blob/main/BOOT.md\r\n\r\nPress a key to restart."
derr:  .byte 0
drive: .byte 0
.balign 4
dap:   .byte 16, 0
dap_n: .word 0
       .word 0, BOUNCE >> 4
dap_lba: .long 0, 0
wdap:  .byte 16, 0
       .word 1, 0, 0
       .long 0, 0
slot:  .long 0
flags: .long 0              # 1=trying 2=Shift, just once 4=the new version failed, went back 8=trying from a CD
ctl:   .word 0
cdshift: .byte 0
.balign 4
skew:  .long 0
.balign 2
fell:  .byte 0

.code32
pm: mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    mov $0x7c00, %esp
    # Page tables: map physical 0-4GB at 0, at 0xffff8000_00000000 and in the top 2GB
    mov $PT, %edi
    xor %eax, %eax
    mov $(7*1024), %ecx
    cld
    rep stosl
    movl $(PT+0x1003), PT
    movl $(PT+0x1003), PT+256*8
    movl $(PT+0x2003), PT+511*8
    movl $(PT+0x3003), PT+0x1000
    movl $(PT+0x4003), PT+0x1008
    movl $(PT+0x5003), PT+0x1010
    movl $(PT+0x6003), PT+0x1018
    movl $(PT+0x3003), PT+0x2000+510*8
    mov $(PT+0x3000), %edi
    mov $0x83, %eax
    mov $2048, %ecx
1:  mov %eax, (%edi)
    add $0x200000, %eax
    add $8, %edi
    loop 1b
    mov %cr4, %eax
    or $0x620, %eax         # PAE, OSFXSR, OSXMMEXCPT
    mov %eax, %cr4
    mov $PT, %eax
    mov %eax, %cr3
    mov $0xc0000080, %ecx
    rdmsr
    or $0x901, %eax         # SCE, LME, NXE
    wrmsr
    mov %cr0, %eax
    and $0xfffffff3, %eax   # Clear EM and TS
    or $0x80010002, %eax    # PG, WP, MP
    mov %eax, %cr0
    ljmp $0x18, $lm
.code64
lm: mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    movabs $0xffffffff80100000, %rax
    jmp *%rax

.balign 8
gdt:  .quad 0
      .quad 0x00cf9a000000ffff   # 0x08 code32
      .quad 0x00cf92000000ffff   # 0x10 data
      .quad 0x00af9a000000ffff   # 0x18 code64
gdtr: .word . - gdt - 1
      .long gdt
