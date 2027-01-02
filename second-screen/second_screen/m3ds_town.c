#include "m3ds_town.h"

#include <string.h>

#define ROM 0x08000000u
#define ROM_END 0x0A000000u
#define SIZES 0x080C2AF8u       /* 20 x 12 bytes: shape, width, height, ... */
#define ROOMS 0x080C2BE8u       /* 1000 x 12 bytes: town map, room's place on it */
#define PLACES 0x080C5AC8u      /* 20 x 12 bytes: flag, town map, x, y, which picture */
#define MARK_PICTURES 0x080C1E50u /* 24 bytes each: tiles, colors and shape */
#define UI 0x09AF3790u          /* lists: pictures that lie over the field, and their colors */
#define SPRITES 0x094383E4u     /* sprite pictures */
#define SPRITE_COLORS 0x09A41548u
#define PICTURES 0x09B18308u    /* a count, then offsets: tiles, colours, layout */
#define PICTURES_CODE 0x08011F10u /* the game's own copy of that address */
#define OWNED 0x02004870u       /* gSave.key_items, not 0 = owned */
#define FLAGS 0x02004AA0u       /* gSave.event_flags, one bit each */
#define STORY_3 0x02004BE3u     /* gSave: progression flag 3 */
#define ROOM 0x0200C3ACu        /* gGame: the room the player is in, as the R button reads it */
#define LAYERS_INFO 0x02005C0Cu /* gGame: byte 2 bits 6-7 = main layer; + 0x10: 4 bytes a layer */
#define CAMERA 0x02001004u      /* s16 x, y */
#define LEADER 0x0200C3C8u      /* the first character's position, s16 x and y in 1/16 pixel */

enum {
    ROOM_COUNT = 1000, ROW = 12, NO_FLAG = 0x800, CHECK_EVERY = 10,
    TILE_BYTES = 0x5000, COLOR_BYTES = 0x80, SHEET = 0x800
};

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }
static int s16_at(const uint8_t *p) { const int v = (int)u16_at(p); return v >= 0x8000 ? v - 0x10000 : v; }
static int get(const m3ds_town *t, uint32_t from, void *out, uint32_t size) {
    return t->memory.read(t->memory.context, from, out, size);
}

/* The game's numbers for a town map are key items, with three special cases. */
static int index_of(const m3ds_town *t, uint32_t number, int is_room, uint8_t *item) {
    uint8_t story = 0;
    switch (number) {
    case 0xF0: *item = 0xF2; return 15;
    case 0xEF: *item = 0xF1; return 16;
    case 0xEE:
        if (!is_room) return -1;
        *item = 0xF1;
        return get(t, STORY_3, &story, 1) && story == 0xFF ? 16 : 0;
    }
    if (number < 0xF1 || number > 0xFF) return -1;
    *item = (uint8_t)number;
    return (int)number - 0xF1;
}

static int owned(const m3ds_town *t, uint8_t item) {
    uint8_t count = 0;
    return get(t, OWNED + item, &count, 1) && count;
}

typedef struct { int width, height; } size;

static int size_of(const m3ds_town *t, int index, size *out) {
    uint8_t raw[6];
    if (index < 0 || index >= M3DS_TOWNS || !get(t, SIZES + ROW * (uint32_t)index, raw, sizeof raw)) return 0;
    out->width = (int)u16_at(raw + 2);
    out->height = (int)u16_at(raw + 4);
    /* The real table did not pass a stricter test.
     * Every layout is stored as 64x64 tiles, so that is the most there can be. */
    if (out->width < 8 || out->width > 512) out->width = 512;
    if (out->height < 8 || out->height > 512) out->height = 512;
    return 1;
}

/* Address of part 0 (tiles), 1 (colours) or 2 (layout) of a picture. */
static uint32_t part(const m3ds_town *t, int index, int which) {
    uint8_t raw[4];
    const uint32_t at = t->pictures + 4u * (uint32_t)(3 * index + which + 1);
    return get(t, at, raw, 4) ? t->pictures + u32_at(raw) : 0;
}

static int pictures_at(m3ds_town *t, uint32_t at) {
    uint8_t raw[4];
    int i;
    if (at < ROM || at >= ROM_END || (at & 3)) return 0;
    t->pictures = at;
    if (!get(t, at, raw, 4) || u32_at(raw) < 17 || u32_at(raw) > 1024) return 0;
    for (i = 0; i < 17; ++i) { /* the 17 that rooms can use */
        const uint32_t tiles = part(t, i, 0), colors = part(t, i, 1), layout = part(t, i, 2);
        if (tiles < ROM || tiles >= ROM_END || colors < ROM || colors >= ROM_END || layout < ROM || layout >= ROM_END)
            return 0;
    }
    return 1;
}

void m3ds_town_init(m3ds_town *t, m3ds_memory memory) {
    uint8_t raw[4];
    memset(t, 0, sizeof *t);
    t->memory = memory;
    t->here = t->shown = -1;
    t->player_x = t->player_y = -1;
    t->zoom = 1;
    if (!(get(t, PICTURES_CODE, raw, 4) && pictures_at(t, u32_at(raw))) && !pictures_at(t, PICTURES)) return;
    t->usable = 1;
}

/* Bit per marked place whose map the player has. */
static uint32_t read_marks(const m3ds_town *t, int8_t map_of[M3DS_MARKS]) {
    uint32_t on = 0;
    int i;
    for (i = 0; i < M3DS_MARKS; ++i) {
        uint8_t row[ROW], bits, item = 0;
        uint32_t flag;
        map_of[i] = -1;
        if (!get(t, PLACES + ROW * (uint32_t)i, row, ROW)) continue;
        flag = u16_at(row);
        map_of[i] = (int8_t)index_of(t, u16_at(row + 2), 0, &item);
        if (flag >= NO_FLAG || map_of[i] < 0 || !owned(t, item)) continue;
        if (get(t, FLAGS + (flag >> 3), &bits, 1) && ((bits >> (flag & 7)) & 1)) on |= 1u << i;
    }
    return on;
}

/* The room's size, from its main layer: 3 bits each way, in 256-pixel units less one. */
static int room_size(const m3ds_town *t, size *out) {
    uint8_t raw[0x1C];
    int layer;
    if (!get(t, LAYERS_INFO, raw, sizeof raw) || (layer = raw[2] >> 6) > 2) return 0;
    out->width = ((raw[0x10 + 4 * layer] & 7) + 1) * 256;
    out->height = (((raw[0x10 + 4 * layer] >> 3) & 7) + 1) * 256;
    return 1;
}

/* The game's own sum: how far through the room, on the room's box on the map. */
static void place_player(m3ds_town *t, const uint8_t *row) {
    const int x1 = (int)u16_at(row + 2), y1 = (int)u16_at(row + 4), x2 = (int)u16_at(row + 6), y2 = (int)u16_at(row + 8);
    int x, y, left, top;
    uint8_t raw[4];
    size room;
    t->player_x = t->player_y = -1;
    if (t->here < 0 || (!x1 && !y1 && !y2) || !room_size(t, &room) || !get(t, CAMERA, raw, 4)) return;
    left = s16_at(raw), top = s16_at(raw + 2);
    x = left + 120, y = top + 80;
    /* The leader's position, if it is on the screen as it should be. */
    if (get(t, LEADER, raw, 4)) {
        const int px = s16_at(raw) >> 4, py = s16_at(raw + 2) >> 4;
        if (px >= left && px < left + 240 && py >= top && py < top + 200) x = px, y = py;
    }
    if (x < 0 || y < 0 || x > room.width || y > room.height) return; /* the next room is still loading */
    t->player_x = (int16_t)(x1 + (x2 - x1) * x / room.width);
    t->player_y = (int16_t)(y1 + (y2 - y1) * y / room.height);
}

static void look_at(m3ds_town *t, int index) {
    if (t->shown == index) return;
    t->shown = (int8_t)index;
    t->pan_x = t->pan_y = 0;
    ++t->version;
}

/* Fills the screen where the map is large enough, centers it where not. */
static int keep_inside(int v, int map, int screen) {
    if (map <= screen) return (map - screen) / 2;
    return v < 0 ? 0 : v > map - screen ? map - screen : v;
}

/* Screen pixels per 8-pixel tile. */
static int tile_size(const m3ds_town *t) { return 8 * (t->zoom + 1); }

/* Top left of the 216x208 picture, in map pixels times the scale, before and
 * after keeping it on the map. */
static void origin(const m3ds_town *t, const size *s, int wanted[2], int real[2]) {
    const int n = tile_size(t);
    int cx = s->width / 2, cy = s->height / 2;
    if (t->shown == t->here && t->player_x >= 0) cx = t->player_x, cy = t->player_y;
    wanted[0] = cx * n / 8 - M3DS_TOWN_WIDTH / 2 + t->pan_x;
    wanted[1] = cy * n / 8 - M3DS_TOWN_HEIGHT / 2 + t->pan_y;
    real[0] = keep_inside(wanted[0], s->width * n / 8, M3DS_TOWN_WIDTH);
    real[1] = keep_inside(wanted[1], s->height * n / 8, M3DS_TOWN_HEIGHT);
}

/* The place Mapson just marked goes to the middle. */
static void show_mark(m3ds_town *t, int mark) {
    uint8_t row[ROW];
    int wanted[2], real[2];
    size s;
    if (!size_of(t, t->shown, &s) || !get(t, PLACES + ROW * (uint32_t)mark, row, ROW)) return;
    t->pan_x = t->pan_y = 0;
    origin(t, &s, wanted, real);
    t->pan_x = (int16_t)((int)u16_at(row + 4) % 512 * tile_size(t) / 8 - M3DS_TOWN_WIDTH / 2 - wanted[0]);
    t->pan_y = (int16_t)((int)u16_at(row + 6) % 512 * tile_size(t) / 8 - M3DS_TOWN_HEIGHT / 2 - wanted[1]);
}

void m3ds_town_frame(m3ds_town *t, int playing) {
    uint8_t row[ROW], raw[2], item = 0;
    int8_t map_of[M3DS_MARKS];
    const int old_x = t->player_x, old_y = t->player_y;
    uint32_t marks, added, room;
    int here = -1;
    if (!t->usable) return;
    if (!playing) { t->check_in = 0; t->marks_known = 0; return; }
    if (!get(t, ROOM, raw, 2) || (room = u16_at(raw)) >= ROOM_COUNT || !get(t, ROOMS + ROW * room, row, ROW)) return;
    /* The player's dot moves with every step; the rest changes rarely. */
    if (room == t->room && t->check_in && --t->check_in) {
        place_player(t, row);
        if (t->player_x != old_x || t->player_y != old_y) ++t->version;
        return;
    }
    t->check_in = CHECK_EVERY;
    t->number = row[0];
    here = index_of(t, row[0], 1, &item);
    if (here >= 0 && !owned(t, item)) here = -1;
    marks = read_marks(t, map_of);
    added = marks & ~t->marks;
    if (marks != t->marks) ++t->version;
    if (here != t->here || room != t->room) {
        t->room = (uint16_t)room;
        t->here = (int8_t)here;
        look_at(t, here);
    }
    /* Exactly one new mark is Mapson at work; loading a save changes many. */
    if (t->marks_known && added && !(added & (added - 1))) {
        int i = 0;
        while (!((added >> i) & 1)) ++i;
        look_at(t, map_of[i]);
        t->fresh = (uint8_t)(i + 1);
    }
    t->marks = marks;
    t->marks_known = 1;
    place_player(t, row);
    if (t->fresh) show_mark(t, t->fresh - 1);
    if (t->player_x != old_x || t->player_y != old_y) ++t->version;
}

/* The game's picture for a place Mapson marked. The R map keeps the sprite tiles and
 * colors of the field, so these are the field's. */
int m3ds_town_mark(const m3ds_town *t, int mark, m3ds_sign *sign) {
    static const struct { uint16_t first, end; uint32_t list; uint8_t entry; } tile[] = {
        {0x380, 0x3B0, UI, 10}, {0x300, 0x380, SPRITES, 0xFE}, {0x3C0, 0x3E0, SPRITES, 0xA6}, {0x3F0, 0x400, UI, 35},
        {0x220, 0x240, UI, 13}, {0x260, 0x2C0, UI, 30}};
    static const struct { uint8_t first, end; uint32_t list; uint8_t entry; } color[] = {
        {12, 13, UI, 11}, {0, 7, SPRITE_COLORS, 0}, {14, 15, UI, 31}};
    enum { TILE_SETS = sizeof tile / sizeof *tile, COLOR_SETS = sizeof color / sizeof *color };
    m3ds_tiles tiles[TILE_SETS];
    m3ds_colors colors[COLOR_SETS];
    uint8_t row[ROW];
    int i;
    memset(sign, 0, sizeof *sign);
    if (mark < 0 || mark >= M3DS_MARKS || !get(t, PLACES + ROW * (uint32_t)mark, row, ROW)) return 0;
    for (i = 0; i < TILE_SETS; ++i) {
        const m3ds_tiles set = {tile[i].first, tile[i].end, m3ds_list_entry(&t->memory, tile[i].list, tile[i].entry), 0};
        tiles[i] = set;
    }
    for (i = 0; i < COLOR_SETS; ++i) {
        const m3ds_colors set = {color[i].first, color[i].end, m3ds_list_entry(&t->memory, color[i].list, color[i].entry)};
        colors[i] = set;
    }
    return m3ds_sign_read(&t->memory, MARK_PICTURES + 24u * row[8], tiles, TILE_SETS, colors, COLOR_SETS, sign);
}

static void dot(uint16_t *px, int stride, int x, int y, uint16_t color) {
    if (x >= 0 && y >= 0 && x < M3DS_TOWN_WIDTH && y < M3DS_TOWN_HEIGHT) px[y * stride + x] = color;
}

/* As large as the map is shown now; the game has the place in the middle of 32x32. */
static void draw_mark(uint16_t *px, int stride, int x, int y, int size, const m3ds_sign *sign) {
    int i, sx, sy;
    x += (sign->x - 16) * size;
    y += (sign->y - 16) * size;
    for (i = 0; i < sign->w * sign->h; ++i) {
        const uint32_t c = sign->pixel[i];
        for (sy = 0; c && sy < size; ++sy)
            for (sx = 0; sx < size; ++sx)
                dot(px, stride, x + i % sign->w * size + sx, y + i / sign->w * size + sy,
                    (uint16_t)(((c & 31) << 11) | (((c >> 5) & 31) << 6) | ((c >> 10) & 31)));
    }
}

/* Our own shapes: a filled dot for the player, and a ring for a mark whose picture can't
 * be read. Both have a dark edge, so they show on any map. */
static void ring(uint16_t *px, int stride, int cx, int cy, int inner, int outer, uint16_t color) {
    int x, y;
    for (y = -outer - 1; y <= outer + 1; ++y)
        for (x = -outer - 1; x <= outer + 1; ++x) {
            const int d = x * x + y * y;
            if (d >= inner * inner && d <= outer * outer) dot(px, stride, cx + x, cy + y, color);
            else if (d <= (outer + 1) * (outer + 1) && d >= (inner - 1) * (inner - 1)) dot(px, stride, cx + x, cy + y, 0);
        }
}

/* One 8x8 tile of the map, every pixel as a square. */
static void draw_tile(const m3ds_town *t, uint16_t *px, int stride, const uint16_t *colors, uint32_t tiles, uint32_t e,
                      int left, int top) {
    const int n = tile_size(t), size = n / 8;
    uint8_t raw[32];
    int x, y;
    if ((e & 0x3FF) * 32u + 32u > TILE_BYTES || !get(t, tiles + (e & 0x3FF) * 32u, raw, 32)) return;
    for (y = 0; y < n; ++y)
        for (x = 0; x < n; ++x) {
            const int sx = e & 0x400 ? 7 - x / size : x / size, sy = e & 0x800 ? 7 - y / size : y / size;
            const uint32_t v = (raw[sy * 4 + sx / 2] >> ((sx & 1) * 4)) & 15u;
            const uint32_t c = v ? colors[((e >> 12) & 3) * 16 + v] : 0;
            dot(px, stride, left + x, top + y, (uint16_t)(((c & 31) << 11) | (((c >> 5) & 31) << 6) | ((c >> 10) & 31)));
        }
}

void m3ds_town_draw(const m3ds_town *t, uint16_t *px, int stride) {
    const int cell = tile_size(t);
    uint8_t raw[COLOR_BYTES];
    uint16_t colors[COLOR_BYTES / 2];
    uint32_t tiles, layout;
    int wanted[2], real[2], ox, oy, x, y, i;
    size s;
    if (!t->usable || !size_of(t, t->shown, &s) || !get(t, part(t, t->shown, 1), raw, sizeof raw)) return;
    for (i = 0; i < COLOR_BYTES / 2; ++i) colors[i] = (uint16_t)u16_at(raw + 2 * i);
    tiles = part(t, t->shown, 0);
    layout = part(t, t->shown, 2);
    origin(t, &s, wanted, real);
    ox = real[0];
    oy = real[1];
    for (y = 0; y < (s.height + 7) / 8; ++y) {
        if ((y + 1) * cell <= oy || y * cell >= oy + M3DS_TOWN_HEIGHT) continue;
        for (x = 0; x < (s.width + 7) / 8; ++x) {
            /* 32x32 sheets; the lower ones follow two further on in every shape. */
            const uint32_t sheet = (uint32_t)((x >> 5) + 2 * (y >> 5));
            if ((x + 1) * cell <= ox || x * cell >= ox + M3DS_TOWN_WIDTH) continue;
            if (!get(t, layout + sheet * SHEET + 2u * (uint32_t)((y & 31) * 32 + (x & 31)), raw, 2)) continue;
            draw_tile(t, px, stride, colors, tiles, u16_at(raw), x * cell - ox, y * cell - oy);
        }
    }
    for (i = 0; i < M3DS_MARKS; ++i) {
        m3ds_sign sign;
        uint8_t item;
        int at_x, at_y;
        if (!((t->marks >> i) & 1) || !get(t, PLACES + ROW * (uint32_t)i, raw, ROW)) continue;
        if (index_of(t, u16_at(raw + 2), 0, &item) != t->shown) continue;
        at_x = (int)u16_at(raw + 4) * cell / 8 - ox;
        at_y = (int)u16_at(raw + 6) * cell / 8 - oy;
        if (m3ds_town_mark(t, i, &sign)) draw_mark(px, stride, at_x, at_y, cell / 8, &sign);
        else ring(px, stride, at_x, at_y, 7, 9, 0xF9E7);
    }
    if (t->shown == t->here && t->player_x >= 0)
        ring(px, stride, t->player_x * cell / 8 - ox, t->player_y * cell / 8 - oy, 0, 3, 0xFFE0);
}

/* What is in the middle stays there. */
void m3ds_town_zoom(m3ds_town *t, int closer) {
    const int old = tile_size(t);
    if (closer ? t->zoom >= M3DS_ZOOM_MAX : !t->zoom) return;
    t->zoom = (uint8_t)(closer ? t->zoom + 1 : t->zoom - 1);
    t->pan_x = (int16_t)(t->pan_x * tile_size(t) / old);
    t->pan_y = (int16_t)(t->pan_y * tile_size(t) / old);
    ++t->version;
}

void m3ds_town_center(m3ds_town *t) {
    t->pan_x = t->pan_y = 0;
    ++t->version;
}

/* Only as far as the picture really moves, so that dragging back answers at once. */
void m3ds_town_pan(m3ds_town *t, int x, int y) {
    int wanted[2], real[2];
    size s;
    if (!size_of(t, t->shown, &s)) return;
    origin(t, &s, wanted, real);
    t->pan_x = (int16_t)(t->pan_x + real[0] - wanted[0] + x);
    t->pan_y = (int16_t)(t->pan_y + real[1] - wanted[1] + y);
    origin(t, &s, wanted, real);
    t->pan_x = (int16_t)(t->pan_x + real[0] - wanted[0]);
    t->pan_y = (int16_t)(t->pan_y + real[1] - wanted[1]);
    ++t->version;
}
