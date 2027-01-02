/* Shared second screen, sprites: how a character looks in the field, read from the
 * loaded ROM. Same rules as m3ds_core.h. */
#ifndef M3DS_SPRITE_H
#define M3DS_SPRITE_H

#include "m3ds_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_SPRITE_MAX = 64 };

typedef struct {
    uint8_t width, height; /* of what is drawn, up to M3DS_SPRITE_MAX each */
    uint8_t pixel[M3DS_SPRITE_MAX * M3DS_SPRITE_MAX]; /* `width` a row; colour numbers, 0 = clear */
    uint16_t color[16];    /* BGR555 */
} m3ds_sprite;

/* Standing still and facing the player. Returns 0 if the ROM has no such picture
 * where it is expected; nothing half read is ever shown. */
int m3ds_sprite_get(const m3ds_memory *memory, int number, m3ds_sprite *sprite);

#ifdef __cplusplus
}
#endif
#endif
