    .section .text.entry,"ax",@progbits
    .globl _start
_start:
    addi x10, x0, 'O'
    lui  x15, 0x10000
    sb   x10, 0(x15)
    addi x10, x0, 0
    ebreak
