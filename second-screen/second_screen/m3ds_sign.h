/* Shared second screen: small pictures the game itself puts on top of a menu or a map,
 * such as the one for poison in a text or Mapson's circle, read from the loaded ROM.
 * Same rules as m3ds_core.h. */
#ifndef M3DS_SIGN_H
#define M3DS_SIGN_H

#include "m3ds_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_SIGN_SIZE = 32 };

typedef struct {
    uint8_t w, h; /* without empty edges; 0 = none */
    uint8_t x, y; /* where that part starts in the whole picture */
    uint16_t pixel[M3DS_SIGN_SIZE * M3DS_SIGN_SIZE]; /* rows of w; 0 = clear, else BGR555 with bit 15 set */
} m3ds_sign;

/* What the game has in video memory at that time, and where it comes from. `from` = 0: not known. */
typedef struct { uint16_t first, end; uint32_t from; uint8_t packed; } m3ds_tiles;   /* sprite tiles, 4 bits a pixel */
typedef struct { uint8_t first, end; uint32_t from; } m3ds_colors;                   /* sprite palettes */

/* Entry `i` of one of the game's lists: a count, then where each entry is. 0 = there is none. */
uint32_t m3ds_list_entry(const m3ds_memory *memory, uint32_t list, uint32_t i);

/* First `size` bytes of a GBA BIOS LZ77 block. Returns 0 if it is none, or shorter. */
int m3ds_unpack(const m3ds_memory *memory, uint32_t from, uint8_t *out, uint32_t size);

/* Puts a picture together from the game's description of it: how many parts, their tiles,
 * colors, shape, and the step from one part to the next. Returns 0 if any of it is not known. */
int m3ds_sign_read(const m3ds_memory *memory, uint32_t description, const m3ds_tiles *tiles, int tile_count,
                   const m3ds_colors *colors, int color_count, m3ds_sign *sign);

#ifdef __cplusplus
}
#endif
#endif
