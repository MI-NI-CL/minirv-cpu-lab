    .section .text.entry,"ax",@progbits
    .p2align 2
    .globl _start
    .type _start, @function
_start:
#ifndef NPC_MINI_GUEST
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
#endif
    la sp, __stack_top
    la a0, __bss_start
    la a1, __bss_end
.Lclear_bss:
    bgeu a0, a1, .Lboot
    sw zero, 0(a0)
    addi a0, a0, 4
    j .Lclear_bss
.Lboot:
#ifndef NPC_MINI_GUEST
    call __libc_init_array
#endif
    call npc_boot
    .size _start, . - _start
