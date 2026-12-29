#include <am.h>
#ifdef NPC_MINI_GUEST
#include <klib.h>
#else
#include <stdio.h>
#endif

#include "npc_board.h"

extern char __heap_start, __heap_end;
extern int main(const char *args);

Area heap = { &__heap_start, &__heap_end };

void putch(char ch) {
    *(volatile uint8_t *)NPC_UART_TX = (uint8_t)ch;
}

void halt(int code) {
    register int status __asm__("a0") = code;
    __asm__ volatile("ebreak" : : "r"(status) : "memory");
    __builtin_unreachable();
}

void npc_boot(void) {
#ifndef NPC_MINI_GUEST
    setvbuf(stdout, NULL, _IONBF, 0);
#endif
    halt(main("cartridge"));
}

bool ioe_init(void) {
    return true;
}

static uint64_t read_time(void) {
    const uint32_t hi = *(volatile uint32_t *)NPC_TIME_HI;
    const uint32_t lo = *(volatile uint32_t *)NPC_TIME_LO;
    return ((uint64_t)hi << 32) | lo;
}

static AM_INPUT_KEYBRD_T read_keyboard(void) {
    static const uint8_t am_key[] = {
        [NPC_UP] = AM_KEY_W, [NPC_DOWN] = AM_KEY_S, [NPC_LEFT] = AM_KEY_A,
        [NPC_RIGHT] = AM_KEY_D, [NPC_SELECT] = AM_KEY_U, [NPC_START] = AM_KEY_I,
        [NPC_A] = AM_KEY_J, [NPC_B] = AM_KEY_K, [NPC_QUIT] = AM_KEY_Q
    };
    uint32_t event = *(volatile uint32_t *)NPC_KEYBOARD;
    uint32_t code = event & ~NPC_KEY_DOWN;
    return (AM_INPUT_KEYBRD_T){
        .keydown = (event & NPC_KEY_DOWN) != 0,
        .keycode = code < sizeof(am_key) ? am_key[code] : AM_KEY_NONE
    };
}

static AM_GPU_CONFIG_T read_gpu_config(void) {
    uint32_t size = *(volatile uint32_t *)NPC_GPU_CONFIG;
    int width = (int)(size >> 16);
    int height = (int)(size & 0xffff);
    return (AM_GPU_CONFIG_T){
        .present = size != 0, .width = width, .height = height,
        .vmemsz = width * height * (int)sizeof(uint32_t)
    };
}

static void draw_pixels(const AM_GPU_FBDRAW_T *draw) {
    if (draw->pixels && draw->w > 0 && draw->h > 0) {
        const int left = draw->x < 0 ? 0 : draw->x;
        const int top = draw->y < 0 ? 0 : draw->y;
        const int64_t right = (int64_t)draw->x + draw->w;
        const int64_t bottom = (int64_t)draw->y + draw->h;
        if (left < NPC_GPU_WIDTH && top < NPC_GPU_HEIGHT && right > left && bottom > top) {
            const int width = (int)(right < NPC_GPU_WIDTH ? right : NPC_GPU_WIDTH) - left;
            const int rows = (int)(bottom < NPC_GPU_HEIGHT ? bottom : NPC_GPU_HEIGHT) - top;
            volatile uint32_t *dst = (volatile uint32_t *)NPC_GPU_FB + top * NPC_GPU_WIDTH + left;
            const size_t x_offset = (size_t)((int64_t)left - draw->x);
            const size_t y_offset = (size_t)((int64_t)top - draw->y);
            const uint32_t *src = (const uint32_t *)draw->pixels + y_offset * (size_t)draw->w + x_offset;
            for (int row = 0; row < rows; ++row) {
                volatile uint32_t *dst_row = dst + row * NPC_GPU_WIDTH;
                const uint32_t *src_row = src + (size_t)row * (size_t)draw->w;
                for (int col = 0; col < width; ++col) dst_row[col] = src_row[col];
            }
        }
    }
    if (draw->sync) *(volatile uint32_t *)NPC_GPU_SYNC = 1;
}

void ioe_read(int reg, void *buf) {
    switch (reg) {
        case AM_TIMER_CONFIG:
            *(AM_TIMER_CONFIG_T *)buf = (AM_TIMER_CONFIG_T){.present = true};
            break;
        case AM_TIMER_UPTIME:
            *(AM_TIMER_UPTIME_T *)buf = (AM_TIMER_UPTIME_T){.us = read_time()};
            break;
        case AM_TIMER_RTC:
            *(AM_TIMER_RTC_T *)buf = (AM_TIMER_RTC_T){.year = 1900};
            break;
        case AM_UART_CONFIG:
            *(AM_UART_CONFIG_T *)buf = (AM_UART_CONFIG_T){.present = true};
            break;
        case AM_UART_RX:
            *(AM_UART_RX_T *)buf = (AM_UART_RX_T){.data = (char)-1};
            break;
        case AM_INPUT_CONFIG:
            *(AM_INPUT_CONFIG_T *)buf = (AM_INPUT_CONFIG_T){.present = true};
            break;
        case AM_INPUT_KEYBRD:
            *(AM_INPUT_KEYBRD_T *)buf = read_keyboard();
            break;
        case AM_GPU_CONFIG:
            *(AM_GPU_CONFIG_T *)buf = read_gpu_config();
            break;
        case AM_GPU_STATUS:
            *(AM_GPU_STATUS_T *)buf = (AM_GPU_STATUS_T){.ready = true};
            break;
        case AM_AUDIO_CONFIG:
            *(AM_AUDIO_CONFIG_T *)buf = (AM_AUDIO_CONFIG_T){0};
            break;
        default:
            printf("Unsupported AM read register %d\n", reg);
            halt(2);
    }
}

void ioe_write(int reg, void *buf) {
    if (reg == AM_UART_TX) {
        putch(((AM_UART_TX_T *)buf)->data);
        return;
    }
    if (reg == AM_GPU_FBDRAW) {
        draw_pixels((const AM_GPU_FBDRAW_T *)buf);
        return;
    }
    printf("Unsupported AM write register %d\n", reg);
    halt(2);
}
