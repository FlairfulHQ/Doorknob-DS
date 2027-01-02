#include "m3ds_sprite.h"

#include <string.h>

/* Lists: a count, then where each entry starts, from the list's own address. */
#define ABOUT 0x09433D7Cu    /* entry 0: 12 bytes a sprite */
#define PICTURES 0x094383E4u /* tiles, 4 bits a pixel */
#define COLORS 0x09A41548u   /* entry 0: 16 palettes */
#define SHAPES 0x09A442A4u   /* how the tiles make up each frame, and the animations */
#define ROM 0x08000000u
#define ROM_END 0x0A000000u

enum { SPRITES = 256, FRAMES = 256, PARTS = 4 }; /* the game draws 4 parts at most */

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }
static int get(const m3ds_memory *m, uint32_t from, void *out, uint32_t size) {
    return from >= ROM && from < ROM_END && m->read(m->context, from, out, size);
}

static uint32_t entry_of(const m3ds_memory *m, uint32_t list, uint32_t i) {
    uint8_t raw[4];
    if (!get(m, list, raw, 4) || i >= u32_at(raw) || u32_at(raw) > 4096 || !get(m, list + 4 + 4 * i, raw, 4)) return 0;
    return u32_at(raw) && u32_at(raw) < ROM_END - list ? list + u32_at(raw) : 0;
}

typedef struct { int x, y, width, height, hflip, vflip; uint32_t tile; } part;

/* Four bytes: y, x, then the tile and the flips and size as in the GBA's sprites. */
static int read_part(const uint8_t *raw, part *p) {
    static const uint8_t side[3][4][2] = {{{1, 1}, {2, 2}, {4, 4}, {8, 8}},
                                          {{2, 1}, {4, 1}, {4, 2}, {8, 4}},
                                          {{1, 2}, {1, 4}, {2, 4}, {4, 8}}};
    const uint32_t bits = u16_at(raw + 2), shape = bits >> 14, size = (bits >> 12) & 3;
    if (shape > 2) return 0;
    p->y = raw[0] >= 128 ? raw[0] - 256 : raw[0];
    p->x = raw[1] >= 128 ? raw[1] - 256 : raw[1];
    p->tile = bits & 0x3FF;
    p->hflip = (bits >> 10) & 1;
    p->vflip = (bits >> 11) & 1;
    p->width = 8 * side[shape][size][0];
    p->height = 8 * side[shape][size][1];
    return 1;
}

/* The first frame of the first animation: standing, facing down. */
static int first_frame(const m3ds_memory *m, uint32_t shapes, part parts[PARTS]) {
    uint8_t raw[8];
    uint32_t at, frames, skip;
    int i, frame, count;
    if (!get(m, shapes, raw, 6)) return 0;
    frames = shapes + u16_at(raw + 2) + 2;
    at = shapes + u16_at(raw + 4) + 2; /* entry 0 is not an animation of its own: pass it */
    if (!get(m, at, raw, 2) || (skip = u16_at(raw)) > FRAMES || !get(m, at + 2 + 2 * skip, raw, 4) || !u16_at(raw)) return 0;
    frame = raw[2];
    for (i = 0; i < frame; ++i) {
        if (!get(m, frames, raw, 2) || u16_at(raw) > 64) return 0;
        frames += 4 + 4 * u16_at(raw);
    }
    if (!get(m, frames, raw, 2)) return 0;
    count = (int)u16_at(raw);
    if (count < 1 || count > 64) return 0;
    if (count > PARTS) count = PARTS;
    for (i = 0; i < count; ++i)
        if (!get(m, frames + 2 + 4 * (uint32_t)i, raw, 4) || !read_part(raw, &parts[i])) return 0;
    return count;
}

int m3ds_sprite_get(const m3ds_memory *m, int number, m3ds_sprite *s) {
    uint8_t raw[32], about[12];
    part parts[PARTS];
    uint32_t list, tiles, shapes;
    int i, count, left = 127, top = 127, right = -128, bottom = -128, any = 0;
    memset(s, 0, sizeof *s);
    if (number <= 0 || number >= SPRITES) return 0;
    if (!(list = entry_of(m, ABOUT, 0)) || !get(m, list + 12u * (uint32_t)number, about, 12) || !about[4]) return 0;
    if (!(list = entry_of(m, COLORS, 0)) || !get(m, list + 32u * (about[1] & 15u), raw, 32)) return 0;
    for (i = 0; i < 16; ++i) s->color[i] = (uint16_t)u16_at(raw + 2 * i);
    if (!(tiles = entry_of(m, PICTURES, (uint32_t)number)) || !(shapes = entry_of(m, SHAPES, (uint32_t)number))) return 0;
    if (!(count = first_frame(m, shapes, parts))) return 0;
    for (i = 0; i < count; ++i) {
        const part *p = &parts[i];
        if (p->x < left) left = p->x;
        if (p->y < top) top = p->y;
        if (p->x + p->width > right) right = p->x + p->width;
        if (p->y + p->height > bottom) bottom = p->y + p->height;
    }
    if (right - left > M3DS_SPRITE_MAX || bottom - top > M3DS_SPRITE_MAX) return 0;
    s->width = (uint8_t)(right - left);
    s->height = (uint8_t)(bottom - top);
    for (i = count - 1; i >= 0; --i) { /* the first part is in front */
        const part *p = &parts[i];
        int tx, ty, x, y;
        for (ty = 0; ty < p->height / 8; ++ty)
            for (tx = 0; tx < p->width / 8; ++tx) {
                if (!get(m, tiles + 32u * (p->tile + (uint32_t)(ty * (p->width / 8) + tx)), raw, 32)) return 0;
                for (y = 0; y < 8; ++y)
                    for (x = 0; x < 8; ++x) {
                        const int v = (raw[y * 4 + x / 2] >> ((x & 1) * 4)) & 15;
                        const int px = tx * 8 + x, py = ty * 8 + y;
                        const int dx = p->x - left + (p->hflip ? p->width - 1 - px : px);
                        const int dy = p->y - top + (p->vflip ? p->height - 1 - py : py);
                        if (v) s->pixel[dy * s->width + dx] = (uint8_t)v, any = 1;
                    }
            }
    }
    return any;
}
