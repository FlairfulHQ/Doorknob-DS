/* Shared second screen, battle: uses an item in the turn of the character who is
 * choosing right now, by pressing the buttons of the game's own Goods menu.
 * Nothing in the game's memory is written, so the item, the target, the turn it
 * costs and its order are the game's own doing. Same rules as m3ds_core.h. */
#ifndef M3DS_BATTLE_H
#define M3DS_BATTLE_H

#include "m3ds_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    M3DS_PICK_RUNNING = 0,
    M3DS_PICK_DONE,      /* the game took the choice */
    M3DS_PICK_TARGET,    /* the game asks for a target: the player goes on there */
    M3DS_PICK_NOT_TURN,  /* this character is not choosing now */
    M3DS_PICK_CANNOT,    /* no Goods command, no such item, or the game refused it */
    M3DS_PICK_STOPPED    /* the player pressed a button, or a menu was not as expected */
} m3ds_pick;

typedef struct {
    m3ds_memory memory;
    uint8_t on;          /* buttons are being pressed */
    uint8_t result;      /* m3ds_pick, when `on` is 0 again */
    uint8_t character, place, item;
    uint8_t other;       /* the target, a character; 0 = the player picks it */
    uint8_t picked, sent; /* the item is chosen; the target is confirmed */
    uint8_t refused, turns, hold, rest;
    uint16_t key, frames, still;
    uint16_t player;     /* the last buttons of the player's own, for the log */
    /* The menu that had the buttons last, for the log: 1 commands, 2 bag, 3 target, 0 none known. */
    uint8_t top, busy;
    uint32_t focus, state;
} m3ds_battle;

void m3ds_battle_init(m3ds_battle *battle, m3ds_memory memory);

/* The character whose command menu is open, 0 = nobody's. */
int m3ds_battle_turn(const m3ds_memory *memory);

/* Returns 0 when it is not this character's turn, and then nothing starts. */
int m3ds_battle_use(m3ds_battle *battle, int character, int place, int item, int other);

/* Once per game frame. `player` has a bit for every button the player holds.
 * Returns the buttons to hold in the next frame, in the order of the GBA's button
 * register, 1 = held. */
uint16_t m3ds_battle_frame(m3ds_battle *battle, uint16_t player);

#ifdef __cplusplus
}
#endif
#endif
