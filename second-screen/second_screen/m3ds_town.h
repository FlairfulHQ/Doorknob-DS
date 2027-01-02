/* Shared second screen, town maps: the game's own drawn maps of an area, read
 * from the loaded ROM. Same rules as m3ds_core.h.
 *
 * Only what the game itself would show: a map after the player got it, and a
 * Mapson mark while the game has that mark switched on. */
#ifndef M3DS_TOWN_H
#define M3DS_TOWN_H

#include "m3ds_core.h"
#include "m3ds_map.h"
#include "m3ds_sign.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_TOWNS = 20, M3DS_MARKS = 20, M3DS_ZOOM_MAX = 3, M3DS_TOWN_WIDTH = 216, M3DS_TOWN_HEIGHT = 208 };

typedef struct {
    m3ds_memory memory;
    uint8_t usable;       /* the ROM's tables are where they should be */
    uint32_t pictures;    /* the ROM's list of town map pictures */

    int8_t here;          /* the map of the player's area, -1 = none or not owned */
    int8_t shown;         /* the map to draw: `here`, or one Mapson just marked */
    uint8_t fresh;        /* a mark appeared while playing: its number + 1, until taken */
    uint32_t marks;       /* bit per place in the ROM's list that is marked now */
    uint8_t marks_known;  /* `marks` was read before in this game */
    uint16_t room;        /* the player's, as the game's R button reads it */
    uint8_t number;       /* the ROM's town map number for it, 0 = none */
    uint8_t check_in;
    int16_t player_x, player_y; /* on the town map, -1 = not known */

    uint8_t zoom;         /* 0: the game's size, up to 3: four times that */
    int16_t pan_x, pan_y; /* map pixels the player moved the picture by */
    uint32_t version;     /* goes up whenever the picture changed */
} m3ds_town;

void m3ds_town_init(m3ds_town *town, m3ds_memory memory);

/* The game's own picture for a marked place, 0 if it can't be read. Its place is 16 pixels in. */
int m3ds_town_mark(const m3ds_town *town, int mark, m3ds_sign *sign);

/* Once per game frame. `playing` is 1 while the player is in the field of a game
 * that may be shown (m3ds_stage). */
void m3ds_town_frame(m3ds_town *town, int playing);

/* All 216x208, from the first pixel given: the party is beside it. */
void m3ds_town_draw(const m3ds_town *town, uint16_t *pixels, int stride);
void m3ds_town_zoom(m3ds_town *town, int closer);
/* Back to the player. */
void m3ds_town_center(m3ds_town *town);
/* Screen pixels, opposite to the finger. */
void m3ds_town_pan(m3ds_town *town, int x, int y);

#ifdef __cplusplus
}
#endif
#endif
