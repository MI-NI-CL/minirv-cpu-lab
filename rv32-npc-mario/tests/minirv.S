    .section .text.entry,"ax",@progbits
    .globl _start
_start:
    lui t0, %hi(scratch)
    addi t0, t0, %lo(scratch)
    addi a0, zero, 0
    addi t1, zero, 1
    .rept 10
        add a0, a0, t1
        addi t1, t1, 1
    .endr
    sw a0, 0(t0)              # 1+...+10 = 55, or 0x37
    addi a1, zero, -1
    sb a1, 1(t0)
    lbu a2, 1(t0)
    lw a0, 0(t0)              # 0x0000ff37
    lui a1, 0xffff0
    addi a1, a1, 201         # -0xff37
    add a0, a0, a1
    addi a2, a2, -255
    add a0, a0, a2
    lui t1, %hi(finish)
    addi t1, t1, %lo(finish)
    addi t1, t1, 1
    jalr zero, 0(t1)         # JALR clears the low address bit
    addi a0, zero, 1
finish:
    ebreak

    .section .data,"aw",@progbits
    .p2align 2
scratch:
    .word 0
