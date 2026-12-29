#include <am.h>
#include <klib-macros.h>
#include <stdio.h>
#include "npc_board.h"

static uint64_t wait_for_ticks(uint64_t from) {
    uint64_t now;
    do {
        now = io_read(AM_TIMER_UPTIME).us;
        if (now < from) halt(1);
    } while (now - from < 128);
    return now;
}

int main(const char *args) {
    (void)args;
    if (!ioe_init() || !io_read(AM_TIMER_CONFIG).present || !io_read(AM_UART_CONFIG).present) return 2;
    if ((*(volatile uint32_t *)NPC_UART_STATUS & 1) == 0) return 3;
    const uint64_t first = io_read(AM_TIMER_UPTIME).us;
    const uint64_t second = wait_for_ticks(first);
    (void)wait_for_ticks(second);
    printf("NPC UART + timer OK (%03d)\n", 55);
    return 0;
}
