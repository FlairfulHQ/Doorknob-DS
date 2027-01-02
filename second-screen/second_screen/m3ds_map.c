#include "m3ds_map.h"

#include <string.h>

/* Addresses as in src/m3_widescreen.cpp (English v1.3). The room is used only
 * when what they say reproduces the screen, so a translation that moved them
 * gets no room instead of a wrong one. */
#define CAMERA 0x02001004u     /* s16 x, y */
#define LAYERS 0x02005C5Cu     /* 3 x u32, u16 per 16px cell */
#define LAYER_INFO 0x02005C1Cu /* 4 bytes per layer: size in 256px units, looping */
#define MAP_LOOPS 0x02005C11u  /* bit 5 horizontally, bit 4 vertically */
#define TILE_DATA 0x02009C88u  /* u32: 0x300 x 8-byte definitions */
/* Not 0x020281E4: the game sets that one only when the player walks into a room,
 * not after a scene, a battle or a loaded save. */
#define MAP_ID 0x0200C3ACu
#define IO 0x04000000u
#define VRAM 0x06000000u

enum {
    SCREEN_W = 240, SCREEN_H = 160,
    CHECK_EVERY = 30,   /* frames between checks of a known map */
    SETTLE = 30,        /* frames before a new map counts as on screen (fade-in) */
    RETRY = 15          /* frames between tries to recognise a map */
};

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }
static int in_ewram(uint32_t a) { return a >= 0x02000000u && a < 0x02040000u; }
static int s16_at(const uint8_t *p) { const int v = (int)u16_at(p); return v >= 0x8000 ? v - 0x10000 : v; }

static int get(const m3ds_map *m, uint32_t address, void *out, uint32_t size) {
    return m->memory.read(m->memory.context, address, out, size);
}

static int wrap(int v, int size) { v %= size; return v < 0 ? v + size : v; }

/* Applies looping. Returns 0 outside the map. */
static int inside(const m3ds_map *m, int *x, int *y) {
    if (m->loop_x) *x = wrap(*x, m->width);
    if (m->loop_y) *y = wrap(*y, m->height);
    return *x >= 0 && *y >= 0 && *x < m->width && *y < m->height;
}

/* The four background entries (as in VRAM) that make up one cell of a layer. */
static int cell_entries(const m3ds_map *m, int layer, int x, int y, uint16_t out[4]) {
    uint8_t raw[8];
    uint32_t cell, tile;
    int q, hflip, vflip;
    if (!get(m, m->layer[layer] + 2u * (uint32_t)(y * m->width + x), raw, 2)) return 0;
    cell = u16_at(raw);
    tile = cell & 0x3FF;
    memset(out, 0, 4 * sizeof *out);
    if (tile >= 0x300) return 1;
    if (!get(m, m->tiles + 8u * tile, raw, 8)) return 0;
    hflip = (cell >> 14) & 1;
    vflip = (cell >> 15) & 1;
    for (q = 0; q < 4; ++q) {
        const int from = q ^ hflip ^ (vflip << 1);
        const uint32_t part = raw[4 + from];
        if (!((u16_at(raw + 2) >> from) & 1)) continue; /* hidden part */
        out[q] = (uint16_t)((tile >> 6) * 64 + (part & 0x3F)
                            + ((((part >> 6) & 1) ^ (uint32_t)hflip) << 10)
                            + ((((part >> 7) & 1) ^ (uint32_t)vflip) << 11)
                            + (((cell >> 10) & 15) << 12));
    }
    return 1;
}

/* Does this layer, at this size, explain what its background shows now? */
static int layer_matches(const m3ds_map *m, const uint8_t *io, int layer, int *samples) {
    const int bg = layer + 1;
    const uint32_t control = u16_at(io + 0x08 + 2 * bg);
    const uint32_t screen = VRAM + ((control >> 8) & 31) * 0x800u;
    const int sx = (int)u16_at(io + 0x10 + 4 * bg), sy = (int)u16_at(io + 0x12 + 4 * bg);
    const int cx = m->camera_x >> 4, cy = m->camera_y >> 4;
    int good = 0, total = 0, x, y, q;
    for (y = 1; y < SCREEN_H / 16; ++y)
        for (x = 1; x < SCREEN_W / 16; ++x) {
            uint16_t want[4];
            int mx = cx + x, my = cy + y;
            if (!inside(m, &mx, &my)) continue;
            if (!cell_entries(m, layer, mx, my, want)) return 0;
            for (q = 0; q < 4; ++q) {
                /* The cell's first pixel on the screen, then into the 32x32 ring. */
                const int px = ((cx + x) * 16 - m->camera_x) + sx + 8 * (q & 1);
                const int py = ((cy + y) * 16 - m->camera_y) + sy + 8 * (q >> 1);
                uint8_t raw[2];
                if (!get(m, screen + 2u * (uint32_t)(((py >> 3) & 31) * 32 + ((px >> 3) & 31)), raw, 2)) return 0;
                if (!want[q] && !u16_at(raw)) continue;
                ++total;
                good += want[q] == u16_at(raw);
            }
        }
    *samples = total;
    return good * 10 >= total * 9;
}

/* Sets m->layers. The two scenery layers must match; the top one joins only if
 * it does, because it can be weather or sky that moves by itself. */
static int map_matches(m3ds_map *m, const uint8_t *io) {
    int layer, samples = 0, all = 0;
    m->layers = 0;
    for (layer = 2; layer >= 0; --layer) {
        if (!m->layer[layer]) continue;
        if (layer_matches(m, io, layer, &samples)) m->layers |= (uint8_t)(1 << layer);
        else if (layer) return 0;
        if (layer) all += samples;
    }
    return all >= 100;
}

static void read_camera(m3ds_map *m, const uint8_t *io) {
    uint8_t raw[4];
    int i, v[2];
    if (!get(m, CAMERA, raw, sizeof raw)) return;
    /* The scroll registers hold the exact low 4 bits; the variable can be a
     * frame behind. */
    for (i = 0; i < 2; ++i) {
        const int low = (int)u16_at(io + 0x18 + 2 * i) & 15, d = s16_at(raw + 2 * i) - low;
        v[i] = low + 16 * ((d >= 0 ? d + 8 : d - 8) / 16);
    }
    if (v[0] == m->camera_x && v[1] == m->camera_y) return;
    m->camera_x = v[0];
    m->camera_y = v[1];
}

/* Is the loaded map known, or can it be recognised now? */
static int find_map(m3ds_map *m, const uint8_t *io) {
    uint8_t raw[12], info[8], loops;
    uint32_t id, layer[3], tiles, cells = 0;
    int i, w, h, changed;
    if (!get(m, MAP_ID, raw, 2)) return 0;
    id = u16_at(raw);
    if (!get(m, LAYERS, raw, 12)) return 0;
    for (i = 0; i < 3; ++i) layer[i] = u32_at(raw + 4 * i);
    if (!get(m, TILE_DATA, raw, 4) || !get(m, LAYER_INFO, info, 8) || !get(m, MAP_LOOPS, &loops, 1)) return 0;
    tiles = u32_at(raw);
    if (!in_ewram(layer[1]) || !in_ewram(layer[2]) || (layer[0] && !in_ewram(layer[0])) || !in_ewram(tiles) ||
        id >= M3DS_MAP_IDS || layer[2] <= layer[1])
        return 0;

    changed = !m->valid || id != m->id;
    if (!changed && layer[1] == m->layer[1] && layer[2] == m->layer[2] && layer[0] == m->layer[0] &&
        tiles == m->tiles) {
        if (m->check_in && --m->check_in) return 1;
        m->check_in = CHECK_EVERY;
        if (map_matches(m, io)) { m->misses = 0; return 1; }
        /* One bad moment (a tile being replaced) does not lose the map. */
        return ++m->misses < 3;
    }

    if (m->retry_in) { --m->retry_in; return 0; }
    if (changed) {
        m->valid = 0;
        m->settled = 0;
    }
    for (i = 0; i < 3; ++i) m->layer[i] = layer[i];
    m->tiles = tiles;
    m->loop_x = (loops >> 5) & 1;
    m->loop_y = (loops >> 4) & 1;
    /* Layers follow each other in memory and have one size. The width is in the
     * layer's settings; if that does not fit the screen, try the others. */
    cells = (layer[2] - layer[1]) / 2;
    w = 16 * ((info[4] & 7) + 1);
    for (i = 0; i <= M3DS_MAP_CELLS; ++i) {
        const int width = i ? i : w;
        if ((i && i < 8) || cells % (uint32_t)width) continue;
        h = (int)(cells / (uint32_t)width);
        if (h < 1 || h > M3DS_MAP_CELLS) continue;
        m->width = width;
        m->height = h;
        if (!map_matches(m, io)) continue;
        m->check_in = CHECK_EVERY;
        m->misses = 0;
        if (changed) {
            m->id = id;
            m->valid = 1;
        }
        return 1;
    }
    m->layer[1] = 0; /* not recognised */
    m->retry_in = RETRY;
    return 0;
}

/* A fade or a spotlight hides part of the screen, so the player may not be in control. */
static int fully_shown(const uint8_t *io) {
    const uint32_t blend = (u16_at(io + 0x50) >> 6) & 3;
    return !(u16_at(io) & 0xE080) && !(blend >= 2 && (io[0x54] & 31));
}

void m3ds_map_init(m3ds_map *m, m3ds_memory memory) {
    memset(m, 0, sizeof *m);
    m->memory = memory;
}

void m3ds_map_frame(m3ds_map *m, m3ds_scene scene) {
    uint8_t io[0x60];
    /* Menus and battles reuse the video memory the check looks at. */
    m->live = 0;
    if (scene != M3DS_SCENE_FIELD || !get(m, IO, io, sizeof io)) return;
    read_camera(m, io);
    if (!find_map(m, io)) return;
    if (!fully_shown(io)) { m->settled = 0; return; }
    if (m->settled < SETTLE) { ++m->settled; return; }
    m->live = 1;
}
