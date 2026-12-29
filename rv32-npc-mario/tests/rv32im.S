    .section .text.entry,"ax",@progbits
    .globl _start

    .macro expect actual, expected
        li t6, \expected
        bne \actual, t6, fail
    .endm

_start:
    li a0, 1
    addi zero, zero, 127
    expect zero, 0

    li a0, 2
    li t0, 0x80000000
    li t1, -1
    div t2, t0, t1
    expect t2, 0x80000000
    rem t2, t0, t1
    expect t2, 0
    div t2, t0, zero
    expect t2, -1
    divu t2, t0, zero
    expect t2, -1
    rem t2, t0, zero
    expect t2, 0x80000000
    remu t2, t0, zero
    expect t2, 0x80000000

    li a0, 3
    li t0, -7
    li t1, 3
    div t2, t0, t1
    expect t2, -2
    rem t2, t0, t1
    expect t2, -1
    divu t2, t0, t1
    expect t2, 1431655763
    remu t2, t0, t1
    expect t2, 0

    li a0, 4
    li t0, -2
    li t1, -1
    mul t2, t0, t1
    expect t2, 2
    mulh t2, t0, t1
    expect t2, 0
    mulhsu t2, t0, t1
    expect t2, -2
    mulhu t2, t0, t1
    expect t2, -3

    li a0, 5
    la t0, scratch
    li t1, 0x12345678
    sw t1, 0(t0)
    li t1, 0x8123
    sh t1, 2(t0)
    lh t2, 2(t0)
    expect t2, 0xffff8123
    lhu t2, 2(t0)
    expect t2, 0x8123
    lw t2, 0(t0)
    expect t2, 0x81235678
    lb t2, 3(t0)
    expect t2, 0xffffff81
    lbu t2, 3(t0)
    expect t2, 0x81
    li t1, 0xab
    sb t1, 1(t0)
    lw t2, 0(t0)
    expect t2, 0x8123ab78

    li a0, 6
    jal ra, call_test
resume:
    expect t0, 16
    la t1, resume
    bne ra, t1, fail
    fence rw, rw
    li a0, 0
fail:
    ebreak

call_test:
    li t0, 32
    srli t0, t0, 1
    jalr zero, 0(ra)

    .section .data,"aw",@progbits
    .p2align 2
scratch:
    .word 0
