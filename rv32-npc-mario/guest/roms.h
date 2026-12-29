/* FCEUX-AM's no-filesystem loader reads one cartridge from the board. */
#ifndef NPC_FCEUX_ROMS_H
#define NPC_FCEUX_ROMS_H

#include "npc_board.h"

struct rom {
    const char *name;
    const void *body;
    const unsigned int *size;
};

static struct rom roms[] = {{
    "cartridge", (const void *)(NPC_CART_BASE + 4), (const unsigned int *)NPC_CART_BASE
}};
static const int nroms = 1;

#endif
