#include "m3ds_sign.h"

#include <string.h>

#define ROM 0x08000000u
#define ROM_END 0x0A000000u

enum { PARTS = 4, TILE = 32, PACKED_MAX = 0x1000 };

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }

uint32_t m3ds_list_entry(const m3ds_memory *memory, uint32_t list, uint32_t i) {
    uint8_t raw[4];
    uint32_t at;
    if (!memory->read(memory->context, list, raw, 4) || u32_at(raw) <= i || u32_at(raw) > 0x10000 ||
        !memory->read(memory->context, list + 4 * (i + 1), raw, 4))
        return 0;
    at = list + u32_at(raw);
    return at >= ROM && at < ROM_END ? at : 0;
}

int m3ds_unpack(const m3ds_memory *memory, uint32_t from, uint8_t *out, uint32_t size) {
    uint8_t in[4];
    uint32_t n = 0;
    if (!memory->read(memory->context, from, in, 4) || in[0] != 0x10) return 0;
    if (((uint32_t)in[1] | ((uint32_t)in[2] << 8) | ((uint32_t)in[3] << 16)) < size) return 0;
    from += 4;
    while (n < size) {
        uint8_t flags;
        int bit;
        if (!memory->read(memory->context, from++, &flags, 1)) return 0;
        for (bit = 0; bit < 8 && n < size; ++bit) {
            if (flags & (0x80 >> bit)) {
                uint32_t length, back;
                if (!memory->read(memory->context, from, in, 2)) return 0;
                from += 2;
                length = (in[0] >> 4) + 3u;
                back = (((in[0] & 15u) << 8) | in[1]) + 1u;
                if (back > n) return 0;
                for (; length && n < size; --length, ++n) out[n] = out[n - back];
            } else if (!memory->read(memory->context, from++, &out[n++], 1)) {
                return 0;
            }
        }
    }
    return 1;
}

static int read_tiles(const m3ds_memory *memory, const m3ds_tiles *tiles, int count, uint32_t tile, uint32_t bytes, uint8_t *out) {
    uint8_t all[PACKED_MAX];
    for (; count--; ++tiles) {
        const uint32_t skip = TILE * (tile - tiles->first);
        if (!tiles->from || tile < tiles->first || TILE * tile + bytes > TILE * (uint32_t)tiles->end) continue;
        if (!tiles->packed) return memory->read(memory->context, tiles->from + skip, out, bytes);
        if (skip + bytes > sizeof all || !m3ds_unpack(memory, tiles->from, all, skip + bytes)) return 0;
        memcpy(out, all + skip, bytes);
        return 1;
    }
    return 0;
}

static int read_colors(const m3ds_memory *memory, const m3ds_colors *colors, int count, uint32_t row, uint8_t out[32]) {
    for (; count--; ++colors)
        if (colors->from && row >= colors->first && row < colors->end)
            return memory->read(memory->context, colors->from + 32 * (row - colors->first), out, 32);
    return 0;
}

int m3ds_sign_read(const m3ds_memory *memory, uint32_t description, const m3ds_tiles *tiles, int tile_count,
                   const m3ds_colors *colors, int color_count, m3ds_sign *sign) {
    static const uint8_t wide[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
    static const uint8_t high[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
    uint16_t full[M3DS_SIGN_SIZE * M3DS_SIGN_SIZE];
    uint8_t raw[20], part[M3DS_SIGN_SIZE * M3DS_SIGN_SIZE / 2], color[32];
    int left = M3DS_SIGN_SIZE, right = 0, top = M3DS_SIGN_SIZE, bottom = 0, i, x, y, w, h, across = 0, down = 0;
    memset(sign, 0, sizeof *sign);
    if (!memory->read(memory->context, description, raw, sizeof raw)) return 0;
    if (!u16_at(raw) || u16_at(raw) > PARTS || raw[10] > 2 || raw[11] > 3) return 0;
    w = wide[raw[10]][raw[11]];
    h = high[raw[10]][raw[11]];
    memset(full, 0, sizeof full);
    for (i = 0; i < (int)u16_at(raw); ++i, across += raw[8], down += raw[9]) {
        if (across + w > M3DS_SIGN_SIZE || down + h > M3DS_SIGN_SIZE ||
            !read_tiles(memory, tiles, tile_count, u16_at(raw + 2) + (uint32_t)i * raw[6], (uint32_t)(w * h / 2), part) ||
            !read_colors(memory, colors, color_count, u16_at(raw + 4) + (uint32_t)i * raw[7], color))
            return 0;
        for (y = 0; y < h; ++y)
            for (x = 0; x < w; ++x) {
                const int c = part[(y / 8 * (w / 8) + x / 8) * TILE + (y & 7) * 4 + (x & 7) / 2] >> ((x & 1) * 4) & 15;
                uint16_t *const p = &full[(down + y) * M3DS_SIGN_SIZE + across + x];
                if (c && !*p) *p = (uint16_t)(u16_at(color + 2 * c) | 0x8000u); /* the first part is in front */
            }
    }
    for (y = 0; y < M3DS_SIGN_SIZE; ++y)
        for (x = 0; x < M3DS_SIGN_SIZE; ++x) {
            if (!full[y * M3DS_SIGN_SIZE + x]) continue;
            if (x < left) left = x;
            if (x >= right) right = x + 1;
            if (y < top) top = y;
            bottom = y + 1;
        }
    if (!bottom) return 0;
    sign->x = (uint8_t)left;
    sign->y = (uint8_t)top;
    sign->w = (uint8_t)(right - left);
    sign->h = (uint8_t)(bottom - top);
    for (y = 0; y < sign->h; ++y) memcpy(sign->pixel + y * sign->w, full + (top + y) * M3DS_SIGN_SIZE + left, 2u * sign->w);
    return 1;
}
