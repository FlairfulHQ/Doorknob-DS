/* Shared second screen, room: which map the running game has loaded, how large
 * it is and what part of it is on the screen. The town map needs this to place the
 * player. Same rules as m3ds_core.h: plain C, no heap, no threads, read only.
 *
 * The loaded map itself is never drawn: only the game's own town
 * maps are. */
#ifndef M3DS_MAP_H
#define M3DS_MAP_H

#include "m3ds_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    M3DS_MAP_WIDTH = 320,      /* the part of the picture above the tabs */
    M3DS_MAP_HEIGHT = 208,
    M3DS_MAP_CELLS = 128,      /* largest map side, in 16-pixel cells */
    M3DS_MAP_IDS = 1024
};

typedef struct {
    m3ds_memory memory;
    uint8_t live;          /* the map is fully on screen right now */
    /* The loaded map. valid stays 1 through menus and battles. */
    uint8_t valid, loop_x, loop_y, layers; /* layers: bit per usable layer */
    uint32_t id;
    uint32_t layer[3], tiles;
    int width, height;     /* cells */
    int camera_x, camera_y; /* top left of the game's screen, in map pixels */
    uint16_t settled;      /* frames this map has been checked and on screen */
    uint16_t check_in, retry_in, misses;
} m3ds_map;

void m3ds_map_init(m3ds_map *map, m3ds_memory memory);

/* Once per game frame, after m3ds_core_frame. */
void m3ds_map_frame(m3ds_map *map, m3ds_scene scene);

#ifdef __cplusplus
}
#endif
#endif
