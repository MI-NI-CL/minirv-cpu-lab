#ifndef NPC_BOARD_H
#define NPC_BOARD_H

#define NPC_RAM_BASE       0x80000000u
#define NPC_RAM_BYTES      0x08000000u
#define NPC_CART_BASE      0x87800000u
#define NPC_UART_TX        0x10000000u
#define NPC_UART_STATUS    0x10000004u
#define NPC_FRAME_SYNC     0x10000008u
#define NPC_TIME_LO        0x20000000u
#define NPC_TIME_HI        0x20000004u
#define NPC_KEYBOARD       0xa0000060u
#define NPC_KEY_DOWN       0x8000u
#define NPC_GPU_CONFIG     0xa0000100u
#define NPC_GPU_SYNC       0xa0000104u
#define NPC_GPU_FB         0xa1000000u
#define NPC_GPU_WIDTH      256
#define NPC_GPU_HEIGHT     240

/* IDs are shared by the board model and the AM input driver. */
enum { NPC_UP = 1, NPC_DOWN, NPC_LEFT, NPC_RIGHT, NPC_SELECT, NPC_START, NPC_A, NPC_B, NPC_QUIT };

#endif
