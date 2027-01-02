/* Shared second screen, actions: equips, gives, sorts, uses and throws away items
 * for the player. The only part of the second screen that changes the game, and off
 * unless the platform turns it on. Same rules as m3ds_core.h.
 *
 * Every action follows the rules of the game's own menu, and either happens
 * completely or not at all: all checks come before the first write. */
#ifndef M3DS_ACTIONS_H
#define M3DS_ACTIONS_H

#include "m3ds_core.h"
#include "m3ds_items.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    M3DS_DO_NOTHING = 0,
    M3DS_DO_EQUIP,    /* puts the item at `place` on, instead of what is worn there */
    M3DS_DO_TAKE_OFF,
    M3DS_DO_GIVE,     /* to character `other` */
    M3DS_DO_MOVE,     /* to place `to` in the same bag; the ones between close up */
    M3DS_DO_USE,      /* on character `other` */
    M3DS_DO_TOSS
} m3ds_do;

typedef struct {
    uint8_t what;      /* m3ds_do */
    uint8_t character; /* whose bag */
    uint8_t place;     /* 0 to 15 */
    uint8_t item;      /* what the player saw there: nothing happens if it changed */
    uint8_t other;     /* a character */
    uint8_t to;        /* a place */
} m3ds_action;

typedef enum {
    M3DS_DONE = 0,
    M3DS_NOT_NOW,     /* no quiet moment: a scene, a menu, a battle, HP still rolling */
    M3DS_CHANGED,     /* the bag is not what the player saw */
    M3DS_CANNOT,      /* the game does not allow this with this item or person */
    M3DS_BAG_FULL,
    M3DS_FALLEN,      /* the user or the target has no HP left */
    M3DS_NO_EFFECT,   /* it would be wasted */
    M3DS_IN_GAME_MENU, /* reviving also changes how the party looks: left to the game */
    M3DS_NO_COPY,     /* from the platform: the save file could not be copied first */
    /* From a battle (m3ds_battle.h). */
    M3DS_NOT_TURN, M3DS_CHOOSE_ABOVE, M3DS_STOPPED
} m3ds_result;

typedef void (*m3ds_write_fn)(void *context, uint32_t address, const void *in, uint32_t size);

/* Call only at the start of a frame in which the player walks freely, before the
 * game's own work: while nothing of the game is half done. On Android that is the
 * entry of the routine at M3DS_QUIET_ROUTINE. `sound` gets the number of the sound the
 * game's menu makes for this (m3ds_sound.h), or 0. */
#define M3DS_QUIET_ROUTINE 0x0800B00Cu
m3ds_result m3ds_action_run(const m3ds_core *core, const m3ds_items *items, m3ds_write_fn write,
                            const m3ds_action *action, uint32_t *sound);

/* What the player could do with this item at all, for the buttons. */
int m3ds_action_offered(const m3ds_items *items, int id, m3ds_do what);

/* The same in a battle: 0 = no, 1 = for somebody in the party, 2 = the player chooses
 * the target on the top screen. */
int m3ds_action_in_battle(const m3ds_items *items, int id);

#ifdef __cplusplus
}
#endif
#endif
