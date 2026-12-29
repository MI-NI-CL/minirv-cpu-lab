/* One workload, three encodings. Only the code between labels is timed. */
#ifdef COURSE
#define _LUT_BIN_PATH "lut.bin"
#include "inst-replace.h"
#endif

.section .text.entry,"ax",@progbits
.globl _start
_start:
    lui  sp, 0x80100   /* scratch space for MiniRV's lookup table macro */
    addi x11, x0, 55
    addi x12, x0, 10
before_sub:
#ifdef CONST
    addi x10, x11, -10
#else
    sub  x10, x11, x12
#endif
after_sub:
    addi x10, x10, -45 /* success returns zero */
    ebreak
