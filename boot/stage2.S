# stage2: OS 本体を選んで読み、メモリマップを取得し、64bit モードに入ってカーネルへ飛ぶ。
# OS 本体は 2 か所 (スロット 0 / 1) にある。どちらを使うかは起動の記録 (LBA 56 と 57 に交互に書く) で決める。
#   記録: +0 "LAMB" +4 世代 +8 ふだん使うスロット +12 試すスロット (無ければ -1) +16 試せる残り回数 +20 前の 5 つの和の反転
# 新しい版を試すときは、残り回数を減らして書いてから起動する。途中で止まっても、次の起動では元の版に戻る。
# Shift を押しながら起動すると、その 1 回だけもう片方を使う。
.set INFO,    0x5000        # カーネルへ渡す情報
.set E820,    0x6000
.set BOUNCE,  0x10000       # BIOS が書ける低位の一時領域
.set PT,      0x70000
.set KPHYS,   0x100000
.set IPHYS,   0x1000000
.set HDR,     0x5200        # 起動したスロットの先頭 (版の説明)。カーネルも読む
.set CTL,     0x8000+55*512 # 起動の記録 (stage1 が一緒に読んでいる)
.code16
.globl start
start:
    jmp begin
    .org 4
# build.py がここを書き換える
slot_lba:       .long 0, 0
slot_secs:      .long 0
                .long 0, 0
data_lba:       .long 0     # 開始から 24 バイト目。前の版の道具も読むので動かさない
data_secs:      .long 0

begin:
    mov %dl, drive
    mov TICK, %eax
    mov %eax, start_t
    movl $0, INFO+40        # 時刻を残したという印は最後に付ける
    movl $0, MARKS+24
    movl $0, MARKS+28
    xor %bx, %bx
    call mark
    cmp $0xcd00, %si        # cdboot.S から来た: 1 セクタ 2048 バイト
    jne 1f
    movb $2, cdshift
1:
    mov $3, %ax             # 80x25 テキスト
    int $0x10
    mov $0x2401, %ax        # A20
    int $0x15
    in $0x92, %al
    or $2, %al
    and $0xfe, %al
    out %al, $0x92

    # 新しい方の記録を選ぶ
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
    mov $2, %ah             # Shift が押されていれば、もう片方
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
    je go                   # 前に試して起動しきれなかった
    decl 16(%bx)
    incl 4(%bx)
    call ctl_sum
    mov %eax, 20(%bx)
    mov %bx, wdap+4         # もう片方の面に書く
    movl $57, wdap+8
    cmp $CTL, %bx
    je 1f
    movl $56, wdap+8
1:  mov $wdap, %si
    mov $0x4300, %ax
    mov drive, %dl
    int $0x13
    jc go                   # 書けないなら試さない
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
    call splash             # 起動画面
    mov $1, %bx
    call mark
    mov $s_kernel, %bx
    call item
    mov HDR+16, %ebp        # カーネル
    mov $KPHYS, %edi
    call load
    jc bad
    mov $2, %bx
    call mark
    mov $s_files, %bx
    call item
    mov HDR+20, %ebp        # ファイル一式
    mov $IPHYS, %edi
    call load
    jc bad
    cmpl $0, slot_secs      # CD などから試している: インストール用に、手つかずのカーネルもすぐ後ろへ読む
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
1:  testl $1, flags         # 試すときだけ、中身が壊れていないか足し算で確かめる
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

sum:                        # eax に ecx セクタ分の 32bit の和を足す
    shl $7, %ecx
    jz 2f
1:  addr32 add (%edi), %eax
    add $4, %edi
    dec %ecx
    jnz 1b
2:  ret

ctl_sum:                    # bx の記録: eax = 正しい検査値、正しければ ZF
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

ok: mov $1, %ah             # 読んでいる間に Esc が押されたら、起動画面を出さず文字画面へ
    int $0x16
    jz 1f
    cmp $27, %al
    jne 1f
    orl $16, flags
    xor %ah, %ah
    int $0x16
1:
    # メモリマップ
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

# esi=LBA ebp=セクタ数 edi=転送先(物理)。読めなければ CF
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
    mov %esi, %eax          # CD: 4 で割ったセクタから読み、余りの分だけ後ろを使う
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
    mov %ah, derr           # 診断用。CF は変わらない
3:  popal
    jc 8f
    call unreal             # BIOS が解除することがあるので毎回入り直す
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

# unreal mode: 16bit のまま 4GB まで届くようにする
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

# ---- 起動画面 (80x25 の文字画面)。上にロゴと時計、下に起動順のツリー。同じ配置を kernel/splash.c が引き継ぐ ----
.set VER, HDR+64
.set BARN, 80               # 棒の長さ。読み込みで BARN*3/5 まで伸び、残りはカーネルが伸ばす
.set MARKS, INFO+48         # 各段階の時刻 (TSC): 始まり、カーネル、ファイル一式、確認、終わり
.set TICK, 0x46c            # BIOS の時計 (1 秒に 18.2 回)
.macro CELL x, y
    mov $((\y)*80+(\x))*2, %di
.endm
mark:                       # bx 番目に今の時刻を書く
    pushal
    rdtsc
    shl $3, %bx
    mov %eax, MARKS(%bx)
    mov %edx, MARKS+4(%bx)
    popal
    ret
splash:                     # 版が起動画面に対応していなければ、ふつうの文字画面に戻すだけ
    pushal
    push %es
    movb $0, shown
    mov $3, %ax
    int $0x10
    cmpl $1, HDR+408
    jne 9f
    mov $1, %ah             # カーソルを消す
    mov $0x2000, %cx
    int $0x10
    mov $dac, %si           # 色 1-3 をロゴの色にする
    xor %bx, %bx
    mov $6, %bp
1:  lodsb                   # 番号、赤、青、緑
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
    CELL 23, 1              # "Lamella " の後ろに版
    mov $VER, %si
    mov $15, %ah
    call puts
    mov HDR+16, %eax
    cmpl $0, slot_secs      # CD ではカーネルを 2 回読む
    jne 4f
    add %eax, %eax
4:  add HDR+20, %eax
    mov %eax, total
    movl $0, count
    movw $9, row            # "Boot loader" の行
    movb $1, shown
9:  pop %es
    popal
    ret
puts:                       # si の文字列を ah の色で es:di へ
    lodsb
    test %al, %al
    jz 1f
    stosw
    jmp puts
1:  ret
num:                        # eax を ch の色で、di で終わるように右から cl けた以上書く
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
item:                       # bx の名前の段階を始める。1 つ前の段階の枝を「つづく」形に変える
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
bar:                        # ecx セクタ読んだ
    cmpb $0, shown
    je 9f
    pushal
    push %es
    mov $0xb800, %ax
    mov %ax, %es
    add %ecx, item_c
    add count, %ecx
    mov %ecx, count
    mov TICK, %eax          # 描くのは時計が進んだ時だけ (画面への書き込みは遅い)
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
2:  imul $160, row, %bp     # 読んだ量
    lea 52(%bp), %di
    mov item_c, %eax
    shr $1, %eax
    mov $0x0701, %cx
    call num
    lea 56(%bp), %di
    mov $kb, %si
    mov $7, %ah
    call puts
    mov TICK, %eax          # この段階の時間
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
cs_:                        # BIOS の時計の数 eax を 1/100 秒に
    push %edx
    push %ebx
    mov $5493, %ebx
    mul %ebx
    mov $1000, %ebx
    div %ebx
    pop %ebx
    pop %edx
    ret
clock:                      # 大きな数字の時計
    mov TICK, %eax
    sub start_t, %eax
    call cs_
    mov $digit_x, %si
    mov $4, %bp
1:  xor %edx, %edx
    mov $10, %ebx
    div %ebx
    push %eax
    test %eax, %eax         # 10 秒の位の 0 は出さない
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
dac:      .byte 1, 15, 49, 31, 2, 22, 57, 42, 3, 35, 63, 52, 5, 46, 63, 40, 20, 60, 46, 38, 57, 27, 51, 55   # 番号、赤、青、緑 (kernel/splash.c の dacs と同じ)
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

fail:                       # どちらの版も使えない: 診断を出して、キーで起動し直す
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
1:  xor %ax, %ax            # たまっていたキーは読み捨てる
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
flags: .long 0              # 1=試し起動 2=Shift で 1 回だけ 4=新しい版が動かず戻った 8=CD などから試している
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
    # ページテーブル: 物理 0-4GB を 0 番地 / 0xffff8000_00000000 / 上位 2GB に見せる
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
    and $0xfffffff3, %eax   # EM, TS を消す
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
