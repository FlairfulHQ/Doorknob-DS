#include "m3ds_view.h"

#include "m3ds_sprite.h"

#include <string.h>

/* ROM addresses, as in src/m3_assets.cpp. */
#define ROM 0x08000000u
#define ROM_CODE (ROM + 0xACu)
#define ROM_FONT (ROM + 0x00CE39F8u)     /* 16x16 1bpp, 32 bytes a letter */
#define ROM_MENU_GFX (ROM + 0x01B90140u) /* LZ77 window tiles */
#define ROM_MENU_PAL (ROM + 0x01B90824u) /* 7 flavors of 6 palettes; the first is the window's */
#define FLAVOR 0x0200507Eu               /* gSave + 0x81E: the window colour the player chose */

enum { WIN_CORNER = 2, WIN_TOP = 3, WIN_FILL = 25, WIN_LEFT = 34 };
/* Party page: cards, two side by side from the third member on. */
enum { CARD_HEIGHT = 104 };
enum { ROW_HEIGHT = 52, TAB_TOP = M3DS_MAP_HEIGHT, MARGIN = 8, TABS = 2 };
/* Items page: who, the bag as a grid of pictures, and beside it the chosen item. */
enum { ITEMS_TOP = 32, OWNER_WIDTH = 60, COLUMNS = 4, CELL_WIDTH = 36, CELL_HEIGHT = 40, GRID_LEFT = 8, GRID_TOP = ITEMS_TOP + 8 };
enum { SIDE = 160, SIDE_TEXT = SIDE + 10, SIDE_END = M3DS_WIDTH - 9, SIDE_TOP = ITEMS_TOP + 7, LINE = 16, CLOSE_LINE = 12 };
/* Item management in the same place: the buttons, and for whom an item is. */
enum { HAND_HEIGHT = 82, GIVE_HEIGHT = 74 }; /* the second leaves a line for "Give it to" */
enum { SIDE_BUTTONS = 160, SIDE_BUTTON = 24, WHO_TOP = 60, WHO_ROW = 34 };
/* Battle: everyone and the switch for the guide in the top 72 lines, where the guide
 * leaves room, then the bag as on the items page. */
enum { BATTLE_TOP = 72, BATTLE_CELL = 38, COMBO_WIDTH = 64, BATTLE_USE = M3DS_HEIGHT - SIDE_BUTTON,
       SIZE_TOP = BATTLE_TOP + 84, SIZE_LEFT = 242, SIZE_STEP = 38, SIZE_BUTTON = 32, SIZE_HEIGHT = 24, /* minus and plus for the lines */
       ADJUST_WIDTH = 176, ADJUST_LEFT = (M3DS_WIDTH - ADJUST_WIDTH) / 2 };
enum { ZOOM_LEFT = 248, ZOOM_WIDTH = 32, ZOOM_HEIGHT = 32 }; /* the two buttons on the map page */
enum { TOWN_LEFT = M3DS_WIDTH - M3DS_TOWN_WIDTH, STRIP_ROW = 50 }; /* the party beside the map */
/* The equipment page's button, and how long a result stays. */
enum { NEWS_TOP = 176, GEAR_BUTTON = 232, NEWS_FRAMES = 150 };
static const int16_t tab_x[TABS + 1] = {0, 192, 320};
/* Pictures for the tabs: the map one gets first, and a bread. Items of the game. */
enum { ITEM_MAP = 0xF1, ITEM_BREAD = 0x5E };

typedef struct {
    const m3ds_view *view;
    uint16_t *px;
    int stride;
    const m3ds_sign *sign; /* the small picture in the text being drawn, if any */
} canvas;

static uint16_t rgb565(uint32_t bgr555) {
    const uint32_t r = bgr555 & 31, g = (bgr555 >> 5) & 31, b = (bgr555 >> 10) & 31;
    return (uint16_t)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
}

/* One letter's pixels; returns its width in pixels, 0 when it is blank. */
static int glyph(const m3ds_view *v, uint32_t code, uint16_t rows[16]) {
    uint8_t g[32];
    int y, x, width = 0;
    if (code >= 0x2000u || !v->memory.read(v->memory.context, ROM_FONT + 32u * code, g, sizeof g))
        return 0;
    for (y = 0; y < 16; ++y) {
        const int half = (y >> 3) * 16 + (y & 7);
        rows[y] = (uint16_t)((g[half] << 8) | g[half + 8]);
        for (x = 15; x >= width; --x)
            if ((rows[y] << x) & 0x8000) { width = x + 1; break; }
    }
    return width;
}

/* The middle of a line of text, where a small picture goes. */
static int middle(const m3ds_view *v) {
    uint16_t rows[16];
    int top = 0, bottom = 16;
    if (!glyph(v, 'A' - ' ', rows)) return 8;
    while (!rows[top]) ++top;
    while (!rows[bottom - 1]) --bottom;
    return (top + bottom) / 2;
}

/* Draws letters by their code (the font's index) and returns the end x. With
 * draw = 0 it only measures. Nothing is drawn past `limit`, so long names in
 * any language stay inside their column. */
static int letters(const canvas *c, int x, int y, int limit, const uint16_t *code, int count,
                   uint16_t ink, int draw) {
    int i;
    for (i = 0; i < count; ++i) {
        uint16_t rows[16];
        const m3ds_sign *const sign = code[i] == M3DS_SIGN ? c->sign : 0;
        const int width = sign ? sign->w : glyph(c->view, code[i], rows);
        int gx, gy;
        if (x + width > limit) break;
        if (draw && sign) {
            const int top = y + middle(c->view) - sign->h / 2;
            for (gy = 0; gy < sign->h; ++gy)
                for (gx = 0; gx < width; ++gx)
                    if (sign->pixel[gy * width + gx]) c->px[(top + gy) * c->stride + x + gx] = rgb565(sign->pixel[gy * width + gx]);
        } else if (draw)
            for (gy = 0; gy < 16; ++gy)
                for (gx = 0; gx < width; ++gx)
                    if ((rows[gy] << gx) & 0x8000) c->px[(y + gy) * c->stride + x + gx] = ink;
        x += width ? width + 1 : 4;
    }
    return x;
}

/* Our own labels. The English font starts at the space character. */
static int text(const canvas *c, int x, int y, const char *s, uint16_t ink, int right_align) {
    uint16_t code[32];
    int n = 0;
    while (s[n] && n < 32) { code[n] = (uint16_t)(s[n] - ' '); ++n; }
    if (right_align) x -= letters(c, 0, 0, M3DS_WIDTH, code, n, ink, 0) - 1;
    return letters(c, x, y, M3DS_WIDTH - MARGIN, code, n, ink, 1);
}

static void number(const canvas *c, int right, int y, uint32_t value, uint16_t ink) {
    char s[11];
    int i = 10;
    s[i] = 0;
    do { s[--i] = (char)('0' + value % 10); value /= 10; } while (value);
    text(c, right, y, s + i, ink, 1);
}

/* "HP 12/ 34" in fixed columns; dashes when the values are hidden. */
static void gauge(const canvas *c, int x, int y, const char *label, uint32_t now, uint32_t max,
                  int hidden) {
    const uint16_t ink = c->view->ink, dim = c->view->dim;
    text(c, x, y, label, dim, 0);
    if (hidden) text(c, x + 54, y, "--", dim, 1);
    else number(c, x + 54, y, now, ink);
    text(c, x + 58, y, "/", dim, 0);
    number(c, x + 92, y, max, ink);
}

static void tile(const canvas *c, int index, int x, int y, int hflip, int vflip) {
    const uint8_t *t = c->view->tiles + index * 32;
    int px, py;
    for (py = 0; py < 8; ++py)
        for (px = 0; px < 8; ++px) {
            const int sx = hflip ? 7 - px : px, sy = vflip ? 7 - py : py;
            const int v = (t[sy * 4 + sx / 2] >> ((sx & 1) * 4)) & 15;
            if (v) c->px[(y + py) * c->stride + x + px] = c->view->palette[v];
        }
}

/* An item's picture, every pixel as a square of `size`. */
static int icon(const canvas *c, int id, int x, int y, int size) {
    uint8_t pixel[M3DS_ICON * M3DS_ICON];
    uint16_t color[16];
    int i, px, py;
    if (!m3ds_items_icon(&c->view->items, id, pixel, color)) return 0;
    for (i = 0; i < M3DS_ICON * M3DS_ICON; ++i)
        for (py = 0; pixel[i] && py < size; ++py)
            for (px = 0; px < size; ++px)
                c->px[(y + i / M3DS_ICON * size + py) * c->stride + x + i % M3DS_ICON * size + px] = rgb565(color[pixel[i]]);
    return 1;
}

/* The same without its empty edges, in the middle of a place: twice as large, or as
 * large as fits. Whole pixels only, so it stays sharp. */
static int icon_in(const canvas *c, int id, int x, int y, int w, int h) {
    uint8_t pixel[M3DS_ICON * M3DS_ICON];
    uint16_t color[16];
    int i, px, py, left = M3DS_ICON, right = 0, top = M3DS_ICON, bottom = 0, wide, high;
    if (!m3ds_items_icon(&c->view->items, id, pixel, color)) return 0;
    for (i = 0; i < M3DS_ICON * M3DS_ICON; ++i) {
        const int at = i % M3DS_ICON, line = i / M3DS_ICON;
        if (!pixel[i]) continue;
        if (at < left) left = at;
        if (at >= right) right = at + 1;
        if (line < top) top = line;
        bottom = line + 1;
    }
    right -= left;
    bottom -= top; /* sizes from here */
    wide = 2 * right;
    high = 2 * bottom;
    if (wide > w) high = high * w / wide, wide = w;
    if (high > h) wide = wide * h / high, high = h;
    x += (w - wide) / 2;
    y += (h - high) / 2;
    for (py = 0; py < high; ++py)
        for (px = 0; px < wide; ++px) {
            const int p = pixel[(top + py * bottom / high) * M3DS_ICON + left + px * right / wide];
            if (p) c->px[(y + py) * c->stride + x + px] = rgb565(color[p]);
        }
    return 1;
}

/* The fonts have more than one empty letter, and texts use another one than names do. */
static int blank(const canvas *c, uint16_t code) {
    uint16_t rows[16];
    return code != M3DS_SIGN && !glyph(c->view, code, rows);
}

/* How many letters of a paragraph go on one line: whole words, or as many as fit of
 * a longer one, as in languages without spaces. */
static int line_of(const canvas *c, int width, const uint16_t *code, int count) {
    int n = 0, fits = 0;
    while (n < count) {
        int word = n;
        while (word < count && !blank(c, code[word])) ++word;
        if (letters(c, 0, 0, M3DS_WIDTH * 8, code, word, 0, 0) > width) break;
        fits = word;
        n = word < count ? word + 1 : word;
    }
    if (!fits)
        for (fits = 1; fits < count && letters(c, 0, 0, M3DS_WIDTH * 8, code, fits + 1, 0, 0) <= width; ++fits) {}
    return fits;
}

/* A paragraph between y and bottom. The lines move closer if there are many, and dots
 * end what still has no room. A small picture taller than its line gets more room, so it
 * covers no other line. Returns where the next line would be. */
static int paragraph(const canvas *c, int left, int y, int right, int bottom, const uint16_t *code, int count, uint16_t ink) {
    static const uint16_t dots[3] = {'.' - ' ', '.' - ' ', '.' - ' '};
    const int width = right - left, half = c->sign ? (c->sign->h + 1) / 2 : 0, mid = half ? middle(c->view) : 0;
    const int above = half > mid ? half - mid : 0, below = mid + half > LINE ? mid + half - LINE : 0;
    const int apart = half + LINE / 2; /* from the picture's line to the next one */
    int at, line, needed = 0, step = LINE, with = -1;
    while (count && blank(c, *code)) ++code, --count;
    while (count && blank(c, code[count - 1])) --count;
    for (at = 0; at < count; ++needed) {
        int n = line_of(c, width, code + at, count - at);
        for (; n--; ++at)
            if (half && code[at] == M3DS_SIGN) with = needed;
        while (at < count && blank(c, code[at])) ++at;
    }
    for (; step > CLOSE_LINE; --step) {
        const int more = with >= 0 && apart > step ? apart - step : 0;
        if (LINE + (needed - 1) * step + (with > 0 ? more : 0) + (with >= 0 && with < needed - 1 ? more : 0) +
                (with ? 0 : above) + (with == needed - 1 ? below : 0) <= bottom - y) break;
    }
    if (!with) y += above;
    if (y + LINE + (with ? 0 : below) > bottom) return y;
    for (at = line = 0; at < count; ++line) {
        const int start = at, near = with >= 0 && (line == with || line + 1 == with);
        const int next = y + (near && apart > step ? apart : step);
        int fits = line_of(c, width, code + at, count - at), x;
        for (at += fits; at < count && blank(c, code[at]);) ++at;
        if (at < count && next + LINE + (line + 1 == with ? below : 0) > bottom) { /* the last one, and there is more */
            fits = line_of(c, width - letters(c, 0, 0, M3DS_WIDTH, dots, 3, 0, 0), code + start, count - start);
            x = letters(c, left, y, right + 1, code + start, fits, ink, 1);
            letters(c, x, y, right + 1, dots, 3, ink, 1);
            return next;
        }
        letters(c, left, y, right + 1, code + start, fits, ink, 1);
        y = next;
    }
    return y;
}

/* The same for our own words. */
static int words(const canvas *c, int y, int lines, const char *s, uint16_t ink) {
    uint16_t code[96];
    int n = 0;
    while (s[n] && n < 96) { code[n] = (uint16_t)(s[n] - ' '); ++n; }
    return paragraph(c, SIDE_TEXT, y, SIDE_END, y + lines * LINE, code, n, ink);
}

static void box(const canvas *c, int x, int y, int w, int h, uint16_t color) {
    int px, py;
    for (py = 0; py < h; ++py) {
        const int edge = py < h - 1 - py ? py : h - 1 - py, in = edge < 2 ? 2 - edge : 0;
        for (px = in; px < w - in; ++px) c->px[(y + py) * c->stride + x + px] = color;
    }
}

/* The game's menu window; position and size in pixels, multiples of 8 wide and
 * high. */
static void window(const canvas *c, int x, int y, int w, int h) {
    int tx, ty;
    for (ty = 0; ty < h; ty += 8)
        for (tx = 0; tx < w; tx += 8) {
            const int top = ty == 0, bottom = ty == h - 8, left = tx == 0, right = tx == w - 8;
            const int t = (top || bottom) && (left || right) ? WIN_CORNER
                          : top || bottom                    ? WIN_TOP
                          : left || right                    ? WIN_LEFT
                                                             : WIN_FILL;
            tile(c, t, x + tx, y + ty, right, bottom);
        }
}

static void name(const canvas *c, const m3ds_member *m, int x, int y, int limit) {
    letters(c, x, y, limit, m->name, m->name_length, c->view->ink, 1);
}

/* A character's picture without its clear edges: first and last column, first and last row. */
static int bounds(const m3ds_sprite *s, int edge[4]) {
    int i;
    edge[0] = edge[2] = M3DS_SPRITE_MAX;
    edge[1] = edge[3] = -1;
    for (i = 0; i < s->width * s->height; ++i) {
        if (!s->pixel[i]) continue;
        if (i % s->width < edge[0]) edge[0] = i % s->width;
        if (i % s->width > edge[1]) edge[1] = i % s->width;
        if (i / s->width < edge[2]) edge[2] = i / s->width;
        edge[3] = i / s->width;
    }
    return edge[1] >= 0;
}

/* How large the characters are drawn, and how far their feet are from the bottom of the box. */
typedef struct { int size, below; } scale;

/* The largest one at which the first `count` fit, so that their sizes compare as in the game. The
 * feet are `below` from the bottom, or down to `least` if that makes room. */
static scale scale_for(const canvas *c, const m3ds_snapshot *s, int count, int w, int h, int below, int least) {
    scale z = {8, below};
    int i, edge[4], tall = 0;
    m3ds_sprite p;
    for (i = 0; i < count; ++i) {
        int wide, high;
        if (!m3ds_sprite_get(&c->view->memory, s->member[i].sprite, &p) || !bounds(&p, edge)) continue;
        wide = (w - 2) / (edge[1] - edge[0] + 1);
        high = (h - least) / (edge[3] - edge[2] + 1);
        if (wide < z.size) z.size = wide;
        if (high < z.size) z.size = high;
        if (edge[3] - edge[2] >= tall) tall = edge[3] - edge[2] + 1;
    }
    if (z.size < 1) z.size = 1;
    if (h - z.size * tall < z.below) z.below = h - z.size * tall > least ? h - z.size * tall : least;
    return z;
}

/* How a character looks in the game, standing in a box. Cut at its edges if need be. */
static void portrait(const canvas *c, const m3ds_member *m, int x, int y, int w, int h, scale z) {
    m3ds_sprite s;
    int i, px, py, left, top, edge[4];
    box(c, x, y, w, h, c->view->rhythm.colors.line);
    if (!m3ds_sprite_get(&c->view->memory, m->sprite, &s) || !bounds(&s, edge)) return;
    left = x + (w - z.size * (edge[1] - edge[0] + 1)) / 2;
    top = y + h - z.below - z.size * (edge[3] - edge[2] + 1);
    if (top < y) top = y;
    for (i = 0; i < s.width * s.height; ++i)
        for (py = 0; s.pixel[i] && py < z.size; ++py)
            for (px = 0; px < z.size; ++px) {
                const int at_x = left + (i % s.width - edge[0]) * z.size + px, at_y = top + (i / s.width - edge[2]) * z.size + py;
                if (at_x >= x && at_x < x + w && at_y >= y && at_y < y + h)
                    c->px[at_y * c->stride + at_x] = rgb565(s.color[s.pixel[i]]);
            }
}

/* "HP 12/34" and how much of it is left. */
static void meter(const canvas *c, int x, int right, int y, const char *label, uint32_t now, uint32_t max, uint16_t color,
                  int hidden) {
    const int w = right - x, full = max ? (int)((uint32_t)w * (now < max ? now : max) / max) : 0;
    const int slash = right - 30;
    text(c, x, y, label, c->view->dim, 0);
    if (hidden) text(c, slash - 2, y, "--", c->view->dim, 1);
    else number(c, slash - 2, y, now, c->view->ink);
    text(c, slash, y, "/", c->view->dim, 0);
    number(c, right, y, max, c->view->ink);
    box(c, x, y + 15, w, 4, c->view->rhythm.colors.line);
    if (!hidden && now) box(c, x, y + 15, full < 4 ? 4 : full, 4, color);
}

/* Where a member's card is. */
static void card_at(int count, int i, int *x, int *y, int *w, int *h) {
    const int half = count > 2;
    *w = half ? M3DS_WIDTH / 2 : M3DS_WIDTH;
    *h = count == 1 ? TAB_TOP : CARD_HEIGHT;
    *x = half ? (i & 1) * *w : 0;
    *y = (half ? i >> 1 : i) * CARD_HEIGHT;
}

static void stat(const canvas *c, int x, int y, const char *label, uint32_t value);

static void party_page(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    const int hidden = s->status == M3DS_HIDDEN;
    const int side = s->count == 1 ? 112 : s->count == 2 ? 80 : 50;
    const scale z = scale_for(c, s, s->count, side, (s->count == 1 ? TAB_TOP : CARD_HEIGHT) - 16, 4, 1);
    int i;
    for (i = 0; i < s->count; ++i) {
        const m3ds_member *m = &s->member[i];
        int x, y, w, h, left, right;
        card_at(s->count, i, &x, &y, &w, &h);
        window(c, x, y, w, h);
        portrait(c, m, x + 7, y + 8, side, h - 16, z);
        left = x + side + 14;
        right = x + w - 9;
        if (m->guest) { name(c, m, left, y + h / 2 - 8, right); continue; } /* no numbers: the game never uses them */
        y += 7 + (v->pressed == i); /* the pressed card moves, so a tap can be felt */
        name(c, m, left, y, right);
        text(c, left, y + 15, "Lv", v->dim, 0);
        number(c, right, y + 15, m->level, v->ink);
        /* Green, then yellow and red as it runs out; the numbers are the game's. */
        meter(c, left, right, y + 32, "HP", m->hp, m->max_hp,
              m->hp * 4u <= m->max_hp ? 0xE9A6 : m->hp * 2u <= m->max_hp ? 0xF5E4 : 0x4E2C, hidden);
        if (m->max_pp) meter(c, left, right, y + 53, "PP", m->pp, m->max_pp, 0x4D3D, hidden);
        if (m->to_next) {
            text(c, left, y + 74, w < M3DS_WIDTH ? "Next" : "Next level", v->dim, 0);
            number(c, right, y + 74, m->to_next, v->ink);
        }
        if (s->count == 1) { /* room for more */
            stat(c, left, y + 104, "Offense", m->offense);
            stat(c, left, y + 122, "Defense", m->defense);
            stat(c, left, y + 140, "IQ", m->iq);
            stat(c, left, y + 158, "Speed", m->speed);
        }
    }
}

static void stat(const canvas *c, int x, int y, const char *label, uint32_t value) {
    text(c, x, y, label, c->view->dim, 0);
    number(c, x + 128, y, value, c->view->ink);
}

static const char *type_label(const m3ds_view *v, int id, m3ds_item *item) {
    static const char *const label[M3DS_ITEM_TYPES] = {"Weapon", "Body", "Head", "Arms", "Food", "Medicine",
                                                       "Battle item", "Special", "Key item", "Key item"};
    memset(item, 0, sizeof *item);
    if (!m3ds_items_get(&v->items, id, item) || item->type >= M3DS_ITEM_TYPES) return "?";
    return label[item->type];
}

/* The item's name, or its type while the name is not known. */
static void item_name(const canvas *c, int id, int x, int y, int limit, uint16_t ink) {
    uint16_t code[M3DS_ITEM_NAME_MAX];
    m3ds_item item;
    const int n = m3ds_items_name(&c->view->items, id, code);
    if (n) letters(c, x, y, limit, code, n, ink, 1);
    else text(c, x, y, type_label(c->view, id, &item), c->view->dim, 0);
}

/* What the equipment adds, "Offense +5". The game shows this when equipping. */
static int bonus(const canvas *c, int x, int y, const char *label, int value) {
    char s[8]; /* up to -65535 */
    int i = 7;
    unsigned left = (unsigned)(value < 0 ? -value : value);
    if (!value) return x;
    s[i] = 0;
    do { s[--i] = (char)('0' + left % 10); left /= 10; } while (left);
    s[--i] = value < 0 ? '-' : '+';
    x = text(c, x, y, label, c->view->dim, 0) + 4;
    return text(c, x, y, s + i, c->view->ink, 0) + 8;
}

/* Equipment slots are the first four item types, in the same order. */
enum { SLOTS = 4, SLOT_TOP = 116, SLOT_ROW = 20, GEAR_TOP = 40, GEAR_ROWS = 7, GEAR_NOTE = 160 };

static int worn(const m3ds_view *v, const m3ds_member *m, int slot) {
    m3ds_item item;
    int i;
    for (i = 0; i < M3DS_BAG; ++i)
        if (((m->equipped >> i) & 1) && m3ds_items_get(&v->items, m->item[i], &item) && item.type == slot)
            return m->item[i];
    return 0;
}

/* What this character carries and can wear in the slot, each item once. */
static int gear(const m3ds_view *v, const m3ds_member *m, uint8_t id[GEAR_ROWS]) {
    int i, k, n = 0;
    memset(id, 0, GEAR_ROWS);
    for (i = 0; i < M3DS_BAG && n < GEAR_ROWS; ++i) {
        m3ds_item item;
        if (!m3ds_items_get(&v->items, m->item[i], &item) || item.type != v->slot) continue;
        if (!((item.wearers >> m->character) & 1)) continue;
        for (k = 0; k < n && id[k] != m->item[i]; ++k) {}
        if (k == n) id[n++] = m->item[i];
    }
    return n;
}

/* What would change, never the resulting number: whether the stats in memory
 * already include the equipment is not known. */
static void gear_page(const canvas *c, const m3ds_member *m) {
    const m3ds_view *v = c->view;
    static const char *const slot[SLOTS] = {"Weapon", "Body", "Head", "Arms"};
    static const char *const label[6] = {"Offense", "Defense", "HP", "PP", "IQ", "Speed"};
    const int now = worn(v, m, v->slot);
    uint8_t id[GEAR_ROWS];
    const int n = gear(v, m, id);
    const int button = v->edit && v->chosen >= 0 && v->chosen < n;
    int i;
    window(c, 0, 0, button ? GEAR_BUTTON : M3DS_WIDTH, 32);
    text(c, 10, 8, "<", v->dim, 0);
    name(c, m, 24, 8, 150);
    text(c, 168, 8, slot[v->slot], v->dim, 0);
    if (button) {
        window(c, GEAR_BUTTON, 0, M3DS_WIDTH - GEAR_BUTTON, 32);
        text(c, GEAR_BUTTON + 14, 8 + (v->pressed == M3DS_ON_DO), id[v->chosen] == now ? "Take off" : "Equip", v->ink, 0);
    }
    window(c, 0, 32, M3DS_WIDTH, GEAR_NOTE - 32);
    for (i = 0; i < n; ++i) {
        const int y = GEAR_TOP + i * 16;
        if (v->chosen == i) text(c, 10, y, ">", v->ink, 0);
        else if (id[i] == now) text(c, 10, y, "E", v->dim, 0);
        item_name(c, id[i], 24, y + (v->pressed == M3DS_ON_GEAR + i), M3DS_WIDTH - 16, v->ink);
    }
    if (!n) text(c, 24, GEAR_TOP, "--", v->dim, 0);
    window(c, 0, GEAR_NOTE, M3DS_WIDTH, TAB_TOP - GEAR_NOTE);
    if (v->chosen >= 0 && v->chosen < n) {
        m3ds_item a, b;
        int change[6], x = 10, shown = 0;
        memset(&a, 0, sizeof a);
        if (now) m3ds_items_get(&v->items, now, &a);
        m3ds_items_get(&v->items, id[v->chosen], &b);
        change[0] = b.offense - a.offense; change[1] = b.defense - a.defense;
        change[2] = b.hp - a.hp;           change[3] = b.pp - a.pp;
        change[4] = b.iq - a.iq;           change[5] = b.speed - a.speed;
        for (i = 0; i < 6; ++i) {
            if (!change[i]) continue;
            if (shown == 3) x = 10; /* second line */
            x = bonus(c, x, GEAR_NOTE + 8 + (shown >= 3) * 16, label[i], change[i]);
            ++shown;
        }
        if (!shown) text(c, 10, GEAR_NOTE + 8, id[v->chosen] == now ? "Equipped" : "No change", v->dim, 0);
    }
}

static void member_page(const canvas *c, const m3ds_snapshot *s, const m3ds_member *m) {
    const int hidden = s->status == M3DS_HIDDEN;
    window(c, 0, 0, M3DS_WIDTH, TAB_TOP);
    text(c, 16, 10, "<", c->view->dim, 0);
    name(c, m, 36, 10, 160);
    stat(c, 168, 10, "Level", m->level);
    gauge(c, 16, 32, "HP", m->hp, m->max_hp, hidden);
    gauge(c, 168, 32, "PP", m->pp, m->max_pp, hidden);
    stat(c, 16, 54, "Offense", m->offense);
    stat(c, 168, 54, "Defense", m->defense);
    stat(c, 16, 72, "IQ", m->iq);
    stat(c, 168, 72, "Speed", m->speed);
    stat(c, 16, 90, "EXP", m->experience);
    if (m->to_next) stat(c, 168, 90, "Next level", m->to_next);
    if (c->view->items.usable) {
        static const char *const slot[SLOTS] = {"Weapon", "Body", "Head", "Arms"};
        int i;
        for (i = 0; i < SLOTS; ++i) {
            const int id = worn(c->view, m, i), y = SLOT_TOP + i * SLOT_ROW;
            text(c, 16, y, slot[i], c->view->dim, 0);
            if (id) item_name(c, id, 90, y + (c->view->pressed == M3DS_ON_SLOT + i), M3DS_WIDTH - 24, c->view->ink);
            else text(c, 90, y, "--", c->view->dim, 0);
            text(c, M3DS_WIDTH - 20, y, ">", c->view->dim, 0);
        }
    }
}

/* Before the player can move: only proof that this screen works. */
static void start_page(const canvas *c) {
    window(c, 0, 80, M3DS_WIDTH, 80);
    text(c, 16, 96, "DOORKNOB DS", c->view->ink, 0);
    text(c, 16, 120, c->view->build, c->view->dim, 0);
}

/* The prologue: who, and HP. PP, levels, items and the map would say too much. */
static void prologue_page(const canvas *c, const m3ds_snapshot *s) {
    int i;
    for (i = 0; i < s->count; ++i) {
        const m3ds_member *m = &s->member[i];
        window(c, 0, i * ROW_HEIGHT, M3DS_WIDTH, 48);
        name(c, m, 16, i * ROW_HEIGHT + 16, 180);
        if (m->guest) continue;
        gauge(c, 208, i * ROW_HEIGHT + 16, "HP", m->hp, m->max_hp, s->status == M3DS_HIDDEN);
    }
}

static const m3ds_member *open_member(const m3ds_view *v, const m3ds_snapshot *s) {
    int i;
    if (v->page == M3DS_PAGE_MEMBER || v->page == M3DS_PAGE_GEAR)
        for (i = 0; i < s->playable; ++i)
            if (s->member[i].character == v->character) return &s->member[i];
    return 0;
}

/* Whose items can be looked at. A guest who holds something is there until it is taken back. */
static int bags(const m3ds_snapshot *s) { return s->battle ? s->playable : s->bags; }

/* Every one of them has a tab at the top, then key items. */
static int owner_place(const m3ds_view *v, const m3ds_snapshot *s) {
    int i;
    for (i = 0; i < bags(s); ++i)
        if (s->member[i].character == v->owner) return i;
    return v->owner || s->battle ? 0 : bags(s); /* the character left: show the first one */
}

/* The items on the page now, 0 for empty places. Returns the page count. */
static int items_shown(const m3ds_view *v, const m3ds_snapshot *s, uint8_t id[M3DS_BAG], uint16_t *equipped) {
    const int owner = owner_place(v, s);
    int i, n = 0, from;
    memset(id, 0, M3DS_BAG);
    *equipped = 0;
    if (owner < bags(s)) {
        memcpy(id, s->member[owner].item, M3DS_BAG);
        *equipped = s->member[owner].equipped;
        return 1;
    }
    from = v->key_page * M3DS_BAG;
    for (i = 1; i < M3DS_ITEMS; ++i) {
        m3ds_item item;
        if (!((s->owned[i >> 3] >> (i & 7)) & 1)) continue;
        if (!m3ds_items_get(&v->items, i, &item) || item.type != M3DS_KEY_ITEM) continue;
        if (n >= from && n < from + M3DS_BAG) id[n - from] = (uint8_t)i;
        ++n;
    }
    return n ? (n + M3DS_BAG - 1) / M3DS_BAG : 1;
}

static void owners(const canvas *c, const m3ds_snapshot *s, int count) {
    const m3ds_view *v = c->view;
    const int owner = owner_place(v, s);
    int i;
    window(c, 0, 0, M3DS_WIDTH, ITEMS_TOP);
    for (i = 0; i < count; ++i) {
        const int x = 10 + i * OWNER_WIDTH, y = 8 + (v->pressed == M3DS_ON_OWNER + i);
        const uint16_t ink = i == owner ? v->ink : v->dim;
        if (i == owner) box(c, x - 4, 6, OWNER_WIDTH - 2, 20, v->rhythm.colors.line);
        if (i < bags(s)) letters(c, x, y, x + OWNER_WIDTH - 6, s->member[i].name, s->member[i].name_length, ink, 1);
        else text(c, x, y, "Key", ink, 0);
    }
}

/* The place of the item beside the grid, or -1: it may be gone by now. */
static int open_item(const m3ds_view *v, const m3ds_snapshot *s, uint8_t *id, int *equipped) {
    uint8_t all[M3DS_BAG];
    uint16_t worn_places;
    if (v->page != M3DS_PAGE_ITEMS || s->battle || v->chosen < 0 || v->chosen >= M3DS_BAG) return -1;
    items_shown(v, s, all, &worn_places);
    *id = all[v->chosen];
    *equipped = (worn_places >> v->chosen) & 1;
    return *id && *id == v->item ? v->chosen : -1;
}

/* Whose items the grid shows; 0 when nothing can be done with them. */
static const m3ds_member *holder(const m3ds_view *v, const m3ds_snapshot *s) {
    const int owner = owner_place(v, s);
    return v->edit && !s->battle && owner < bags(s) ? &s->member[owner] : 0;
}

/* The first button: what this item is for. */
static m3ds_do main_use(const m3ds_view *v, const m3ds_member *m, int id, int equipped) {
    m3ds_item item;
    if (m->guest) return M3DS_DO_NOTHING;
    if (equipped) return M3DS_DO_TAKE_OFF;
    if (m3ds_action_offered(&v->items, id, M3DS_DO_EQUIP) && m3ds_items_get(&v->items, id, &item))
        return (item.wearers >> m->character) & 1 ? M3DS_DO_EQUIP : M3DS_DO_NOTHING;
    return m3ds_action_offered(&v->items, id, M3DS_DO_USE) ? M3DS_DO_USE : M3DS_DO_NOTHING;
}

/* The main button across, two smaller ones below it. */
static void button(const canvas *c, int index, const char *label, int can) {
    const int x = index == 2 ? SIDE + (M3DS_WIDTH - SIDE) / 2 : SIDE, y = SIDE_BUTTONS + (index > 0) * SIDE_BUTTON;
    window(c, x, y, index ? (M3DS_WIDTH - SIDE) / 2 : M3DS_WIDTH - SIDE, SIDE_BUTTON);
    text(c, x + 12, y + 5 + (c->view->pressed == M3DS_ON_DO + index), label, can ? c->view->ink : c->view->dim, 0);
}

static void buttons(const canvas *c, const m3ds_member *m, int id, int equipped) {
    const m3ds_view *v = c->view;
    const m3ds_do first = main_use(v, m, id, equipped);
    button(c, 0, first == M3DS_DO_TAKE_OFF ? "Take off" : first == M3DS_DO_EQUIP ? "Equip" : "Use", first != M3DS_DO_NOTHING);
    button(c, 1, "Give", 1);
    button(c, 2, "Toss", !m->guest && m3ds_action_offered(&v->items, id, M3DS_DO_TOSS));
}

/* While an item is dragged, and after Give, the panel shows everyone who could take it. Never a guest. */
static void hand_at(int count, int i, int height, int *x, int *y, int *w) {
    const int columns = count > 2 ? 2 : 1;
    *w = (M3DS_WIDTH - SIDE - 12) / columns;
    *x = SIDE + 6 + i % columns * *w;
    *y = ITEMS_TOP + 6 + (height == GIVE_HEIGHT ? 18 : 0) + i / columns * height;
}

static int hand_under(const m3ds_snapshot *s, int height, int px, int py) {
    int i, x, y, w;
    for (i = 0; i < s->playable; ++i) {
        hand_at(s->playable, i, height, &x, &y, &w);
        if (px >= x && px < x + w && py >= y && py < y + height) return i;
    }
    return -1;
}

static void hands(const canvas *c, const m3ds_snapshot *s, const m3ds_member *from, int height) {
    const m3ds_view *v = c->view;
    int i, k, x, y, w, least = M3DS_WIDTH;
    scale z;
    for (i = 0; i < s->playable; ++i) { /* the narrowest box counts */
        hand_at(s->playable, i, height, &x, &y, &w);
        if (w < least) least = w;
    }
    z = scale_for(c, s, s->playable, least - 4, height - 6, 2 * LINE + 5, 2 * LINE + 2);
    for (i = 0; i < s->playable; ++i) {
        const m3ds_member *m = &s->member[i];
        const int self = m == from, lit = !self && (v->over == i || v->pressed == M3DS_ON_WHO + i);
        int room = 0;
        for (k = 0; k < M3DS_BAG; ++k) room += !m->item[k];
        hand_at(s->playable, i, height, &x, &y, &w);
        if (lit) box(c, x, y, w, height - 2, v->ink);
        portrait(c, m, x + 2, y + 2, w - 4, height - 6, z);
        y += height - 7 - 2 * LINE;
        letters(c, x + 6, y, x + w - 5, m->name, m->name_length, self ? v->dim : v->ink, 1);
        if (self) continue;
        x = room ? text(c, x + 6, y + LINE, "Free", v->dim, 0) : text(c, x + 6, y + LINE, "Full", v->dim, 0);
        if (room) number(c, x + 22, y + LINE, (uint32_t)room, v->ink);
    }
}

/* For whom? Everyone who can be played, with what helps to decide. */
static void who(const canvas *c, const m3ds_snapshot *s, const m3ds_member *from, int id) {
    const m3ds_view *v = c->view;
    m3ds_item item;
    int i, pp;
    text(c, SIDE_TEXT, SIDE_TOP, v->ask == M3DS_DO_USE ? "< Use it on" : "< Give it to", v->dim, 0);
    if (v->ask == M3DS_DO_GIVE) { hands(c, s, from, GIVE_HEIGHT); return; }
    memset(&item, 0, sizeof item);
    m3ds_items_get(&v->items, id, &item);
    pp = item.effect == 5;
    for (i = 0; i < s->playable; ++i) {
        const m3ds_member *m = &s->member[i];
        const int y = WHO_TOP + i * WHO_ROW, down = v->pressed == M3DS_ON_WHO + i;
        box(c, SIDE + 6, y - 1, M3DS_WIDTH - SIDE - 12, WHO_ROW - 2, v->rhythm.colors.line);
        letters(c, SIDE_TEXT, y + down, SIDE_END, m->name, m->name_length, v->ink, 1);
        gauge(c, SIDE_TEXT + 40, y + 15 + down, pp ? "PP" : "HP", pp ? m->pp : m->hp, pp ? m->max_pp : m->max_hp, 0);
    }
}

/* The chosen item: its name, what it is, and the game's words about it. */
static void item_side(const canvas *c, const m3ds_snapshot *s, int id, int equipped, int top, int bottom) {
    const m3ds_view *v = c->view;
    const m3ds_member *const m = holder(v, s);
    const int end = (m ? SIDE_BUTTONS : bottom) - 8;
    uint16_t code[M3DS_ITEM_TEXT_MAX];
    m3ds_sign sign;
    canvas with = *c;
    m3ds_item item;
    int n, x, i, shown = 0, y = top + 2 * LINE + 1;
    if (m && (v->ask == M3DS_DO_USE || v->ask == M3DS_DO_GIVE)) { who(c, s, m, id); return; }
    item_name(c, id, SIDE_TEXT, top, SIDE_END, v->ink);
    x = text(c, SIDE_TEXT, top + LINE, type_label(v, id, &item), v->dim, 0) + 8;
    if (equipped) text(c, x, top + LINE, "Equipped", v->ink, 0);
    if (m && v->ask == M3DS_DO_TOSS) {
        y = words(c, y + 8, 2, "Throw it away for good?", v->ink);
        if (equipped) words(c, y + 4, 2, "It is still equipped.", v->ink);
        window(c, SIDE, SIDE_BUTTONS, M3DS_WIDTH - SIDE, SIDE_BUTTON);
        text(c, SIDE + 16, SIDE_BUTTONS + 4 + (v->pressed == M3DS_ON_DO), "Toss it", v->ink, 0);
        window(c, SIDE, SIDE_BUTTONS + SIDE_BUTTON, M3DS_WIDTH - SIDE, SIDE_BUTTON);
        text(c, SIDE + 16, SIDE_BUTTONS + SIDE_BUTTON + 4 + (v->pressed == M3DS_ON_DO + 1), "Keep", v->ink, 0);
        return;
    }
    if (item.type <= M3DS_ARMS) { /* two to a line */
        static const char *const label[4] = {"Offense", "Defense", "IQ", "Speed"};
        const int value[4] = {item.offense, item.defense, item.iq, item.speed};
        for (i = 0, x = SIDE_TEXT; i < 4; ++i) {
            if (!value[i]) continue;
            if (shown && !(shown & 1)) x = SIDE_TEXT, y += LINE;
            x = bonus(c, x, y, label[i], value[i]);
            ++shown;
        }
        if (shown) y += LINE;
    }
    n = m3ds_items_text(&v->items, id, code, &sign);
    if (sign.w) with.sign = &sign;
    y = paragraph(&with, SIDE_TEXT, y, SIDE_END, end, code, n, v->ink);
    if (m) buttons(c, m, id, equipped);
    else if (y + 3 * M3DS_ICON <= end) icon(c, id, SIDE + (M3DS_WIDTH - SIDE) / 2 - 3 * M3DS_ICON / 2, y, 3);
    else if (y + 2 * M3DS_ICON <= end) icon(c, id, SIDE + (M3DS_WIDTH - SIDE) / 2 - M3DS_ICON, y, 2);
}

/* Nothing chosen: whose bag this is and how full. */
static void bag_side(const canvas *c, const m3ds_snapshot *s, const uint8_t id[M3DS_BAG], int pages) {
    const m3ds_view *v = c->view;
    const int owner = owner_place(v, s);
    int i, n = 0, y = SIDE_TOP;
    if (owner < bags(s)) {
        for (i = 0; i < M3DS_BAG; ++i) n += id[i] != 0;
        letters(c, SIDE_TEXT, y, SIDE_END, s->member[owner].name, s->member[owner].name_length, v->ink, 1);
        text(c, SIDE_TEXT, y + LINE + 4, "Items", v->dim, 0);
        number(c, SIDE_TEXT + 80, y + LINE + 4, (uint32_t)n, v->ink);
        text(c, SIDE_TEXT + 84, y + LINE + 4, "/ 16", v->dim, 0);
    } else {
        text(c, SIDE_TEXT, y, "Key items", v->ink, 0);
        if (pages > 1) {
            text(c, SIDE_TEXT, y + LINE + 4, "Page", v->dim, 0);
            number(c, SIDE_TEXT + 80, y + LINE + 4, v->key_page + 1u, v->ink);
            text(c, SIDE_TEXT + 84, y + LINE + 4, "/", v->dim, 0);
            number(c, SIDE_TEXT + 104, y + LINE + 4, (uint32_t)pages, v->dim);
            words(c, y + 3 * LINE + 8, 3, "Tap Key again for the next page.", v->dim);
        }
    }
    if (s->has_money) { /* unknown before chapter 4 */
        text(c, SIDE_TEXT, y + 2 * LINE + 4, "DP", v->dim, 0);
        number(c, SIDE_TEXT + 80, y + 2 * LINE + 4, s->money, v->ink);
    }
    if (owner < bags(s) && s->member[owner].guest)
        words(c, 120, 6, v->edit ? "Guests carry nothing in the game. Tap an item, then Give, to take it back." :
                                   "Guests carry nothing in the game. Turn on items in the setup to take these back.", v->dim);
    else if (owner < bags(s)) words(c, 120, 5, v->edit ? "Tap an item to use it. Drag it to move it or to give it away." :
                                           "To use or move items here, turn it on in the setup.", v->dim);
}

/* The bag as it will be when the dragged item lands: the ones between close up. */
static void rearrange(uint8_t id[M3DS_BAG], uint16_t *equipped, int from, int to) {
    const int step = from < to ? 1 : -1, item = id[from], on = (*equipped >> from) & 1;
    int i;
    for (i = from; i != to; i += step) {
        id[i] = id[i + step];
        *equipped = (uint16_t)((*equipped & ~(1u << i)) | ((unsigned)(*equipped >> (i + step)) & 1u) << i);
    }
    id[to] = (uint8_t)item;
    *equipped = (uint16_t)((*equipped & ~(1u << to)) | (unsigned)on << to);
}

/* The bag: one place has a bright edge (-1 = none), one is empty while it is dragged. */
static void grid(const canvas *c, const uint8_t id[M3DS_BAG], unsigned equipped, int top, int cell, int marked, int gone) {
    const m3ds_view *v = c->view;
    int i;
    for (i = 0; i < M3DS_BAG; ++i) {
        const int x = GRID_LEFT + i % COLUMNS * CELL_WIDTH + 1, y = top + i / COLUMNS * cell + 1;
        const int w = CELL_WIDTH - 2, h = cell - 2, down = gone < 0 && v->pressed == M3DS_ON_ITEM + i, edge = marked == i;
        if (edge) box(c, x - 1, y - 1, w + 2, h + 2, v->ink);
        box(c, x + edge, y + edge, w - 2 * edge, h - 2 * edge, v->rhythm.colors.line);
        if (!id[i] || gone == i) continue;
        if (!icon_in(c, id[i], x + 1, y + 1 + down, w - 2, h - 2 - down))
            item_name(c, id[i], x + 2, y + 11 + down, x + w - 1, v->ink);
        if ((equipped >> i) & 1) { /* on a patch of its own: the picture fills the place */
            box(c, x + 1, y + h - 16, 10, 15, v->rhythm.colors.back);
            text(c, x + 3, y + h - 17, "E", v->ink, 0);
        }
    }
}

static void items_page(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    uint8_t id[M3DS_BAG], open = 0;
    uint16_t equipped;
    int on = 0;
    const int pages = items_shown(v, s, id, &equipped), chosen = open_item(v, s, &open, &on);
    const int from = v->pressed - M3DS_ON_ITEM, dragging = v->drop >= 0 && from >= 0 && from < M3DS_BAG && id[from];
    const int dragged = dragging ? id[from] : 0;
    if (dragging) rearrange(id, &equipped, from, v->drop);
    owners(c, s, bags(s) + 1);
    window(c, 0, ITEMS_TOP, SIDE, TAB_TOP - ITEMS_TOP);
    grid(c, id, equipped, GRID_TOP, CELL_HEIGHT, !dragging ? chosen : v->over < 0 ? v->drop : -1, dragging ? v->drop : -1);
    window(c, SIDE, ITEMS_TOP, M3DS_WIDTH - SIDE, TAB_TOP - ITEMS_TOP);
    if (dragging) hands(c, s, holder(v, s), HAND_HEIGHT);
    else if (chosen >= 0) item_side(c, s, open, on, SIDE_TOP, TAB_TOP);
    else bag_side(c, s, id, pages);
    if (dragging) { /* large and above the finger, so that it can be seen */
        const int size = 2 * M3DS_ICON;
        int x = v->touch_x - size / 2, y = v->touch_y - size;
        x = x < 0 ? 0 : x > M3DS_WIDTH - size ? M3DS_WIDTH - size : x;
        y = y < 0 ? 0 : y;
        if (!icon(c, dragged, x, y, 2)) item_name(c, dragged, x, y + size / 2, M3DS_WIDTH, v->ink);
    }
}

/* Does the font hold Latin letters in ASCII order? The Japanese ROM and
 * translations built straight on it do not, and our labels would be garbage.
 * v1.3's own capitals are known by hash (as in src/m3_assets.cpp). A fan
 * translation may have redrawn them, so letter widths decide otherwise. */
static int latin_font(const m3ds_view *v) {
    static const char narrow_wide[][2] = {{'I', 'M'}, {'i', 'm'}, {'l', 'w'}, {'.', 'o'}, {'!', 'W'}, {'t', 'm'}};
    uint64_t hash = 0xCBF29CE484222325ull;
    uint16_t rows[16];
    unsigned i, k;
    for (i = 33; i < 59; ++i) {
        uint8_t g[32];
        if (!v->memory.read(v->memory.context, ROM_FONT + 32u * i, g, sizeof g)) return 0;
        for (k = 0; k < sizeof g; ++k) hash = (hash ^ g[k]) * 0x100000001B3ull;
    }
    if (hash == 0xB8067095DE201A9Bull) return 1;
    if (glyph(v, 0, rows)) return 0; /* space */
    for (i = 0; i < sizeof narrow_wide / sizeof *narrow_wide; ++i) {
        const int narrow = glyph(v, (uint32_t)(narrow_wide[i][0] - ' '), rows);
        const int wide = glyph(v, (uint32_t)(narrow_wide[i][1] - ' '), rows);
        if (!narrow || narrow >= wide) return 0;
    }
    return 1;
}

/* The window and text colours, also for the combo guide. */
static int take_colors(m3ds_view *v, uint8_t flavor) {
    uint8_t raw[32];
    uint32_t light, c;
    int i;
    if (!v->memory.read(v->memory.context, ROM_MENU_PAL + 6u * 32u * flavor, raw, 32)) return 0;
    for (i = 0; i < 16; ++i) v->palette[i] = rgb565((uint32_t)raw[2 * i] | ((uint32_t)raw[2 * i + 1] << 8));
    /* Black or white text, whichever reads on the window's fill colour. */
    c = v->palette[v->tiles[WIN_FILL * 32] & 15];
    light = 2 * (c >> 11) * 3 + ((c >> 5) & 63) * 6 + 2 * (c & 31);
    v->ink = light > 315 ? 0x0000 : 0xFFFF;
    /* Labels sit halfway between ink and fill. */
    v->dim = (uint16_t)(((v->ink & 0xF7DE) >> 1) + ((c & 0xF7DE) >> 1));
    v->rhythm.colors.back = (uint16_t)c;
    v->rhythm.colors.text = v->ink;
    v->rhythm.colors.quiet = v->dim;
    /* A quarter of the way from fill to ink. */
    v->rhythm.colors.line = (uint16_t)(((v->dim & 0xF7DE) >> 1) + ((c & 0xF7DE) >> 1));
    v->flavor = flavor;
    return 1;
}

static uint8_t chosen_flavor(const m3ds_view *v) {
    uint8_t flavor = 0;
    return v->memory.read(v->memory.context, FLAVOR, &flavor, 1) && flavor <= 6 ? flavor : 0;
}

int m3ds_view_init(m3ds_view *v, m3ds_memory memory) {
    uint8_t raw[4];
    memset(v, 0, sizeof *v);
    v->memory = memory;
    v->pressed = M3DS_ON_NOTHING;
    v->owner = 0xFF; /* the first character */
    v->chosen = -1;
    v->drop = v->over = -1;
    if (!memory.read(memory.context, ROM_CODE, raw, 4) || memcmp(raw, "A3UJ", 4)) return 0;
    if (!latin_font(v)) return 0;
    if (!m3ds_unpack(&memory, ROM_MENU_GFX, v->tiles, sizeof v->tiles)) return 0;
    m3ds_items_init(&v->items, memory);
    m3ds_town_init(&v->town, memory);
    m3ds_battle_init(&v->battle, memory);
    m3ds_story_init(&v->story, memory);
    m3ds_rhythm_init(&v->rhythm, memory);
    if (!take_colors(v, chosen_flavor(v))) return 0;
    v->ready = 1;
    return 1;
}

/* What came of the last action, in words. */
static const char *result_text(const m3ds_view *v) {
    static const char *const said[] = {"Done", "Not possible right now", "The bag changed, try again", "The game does not allow this",
                                       "No room left", "Only for someone standing", "It would have no effect",
                                       "Use this in the game's own menu", "The save could not be copied",
                                       "Wait until it is their turn", "Now pick the target on the top screen",
                                       "Stopped. Go on in the game's own menu"};
    return said[v->news <= M3DS_STOPPED ? v->news : M3DS_CANNOT];
}

/* A finger holds an item over the top cards or on its way there. */
static int battle_drag(const m3ds_view *v) { return v->drop >= 0 && v->pressed >= M3DS_ON_ITEM && v->pressed < M3DS_ON_ITEM + M3DS_BAG; }

/* The item in the panel, or 0. */
static int battle_item(const m3ds_view *v, const uint8_t id[M3DS_BAG]) {
    return v->chosen >= 0 && v->chosen < M3DS_BAG && id[v->chosen] == v->item ? v->item : 0;
}

static int battle_width(const m3ds_view *v) { return v->guide == M3DS_GUIDE_NONE ? M3DS_WIDTH : M3DS_WIDTH - COMBO_WIDTH; }

/* Where a card at the top begins; windows are made of 8-pixel tiles. */
static int card_left(const m3ds_view *v, const m3ds_snapshot *s, int i) { return battle_width(v) * i / s->count & ~7; }

/* The latency can be calibrated while nobody's Bash needs the guide. */
static int can_adjust(const m3ds_view *v) {
    const m3ds_rhythm *r = &v->rhythm;
    return r->state == M3DS_RHYTHM_LIVE && !r->bash && !r->ended && (r->combo == M3DS_COMBO_NONE || r->combo == M3DS_COMBO_OVER);
}

/* No lines before the first calibration: they would be wrong on this screen. */
static int must_adjust(const m3ds_view *v) { return !v->adjust.is_set && v->rhythm.state == M3DS_RHYTHM_LIVE; }

void m3ds_view_draw_guide(const m3ds_view *v, uint16_t *pixels, int stride) {
    const canvas c = {v, pixels, stride, 0};
    int i;
    if (!v->adjust.state && !must_adjust(v)) {
        m3ds_rhythm_draw(&v->rhythm, pixels, stride);
        for (i = 0; i < 2; ++i) { /* minus and plus, faint when there is no other size */
            const int x = SIZE_LEFT + SIZE_STEP * i, down = v->pressed == M3DS_ON_SMALLER + i;
            const uint16_t ink = v->rhythm.size == (i ? M3DS_RHYTHM_SIZES - 1 : 0) ? v->dim : v->ink;
            window(&c, x, SIZE_TOP, SIZE_BUTTON, SIZE_HEIGHT);
            box(&c, x + 11, SIZE_TOP + 11 + down, 10, 2, ink);
            if (i) box(&c, x + 15, SIZE_TOP + 7 + down, 2, 10, ink);
        }
        if (!can_adjust(v)) return;
        box(&c, 0, M3DS_ADJUST_TOP, M3DS_WIDTH, M3DS_HEIGHT - M3DS_ADJUST_TOP, v->rhythm.colors.back);
        window(&c, ADJUST_LEFT, M3DS_ADJUST_TOP, ADJUST_WIDTH, M3DS_HEIGHT - M3DS_ADJUST_TOP);
        m3ds_rhythm_words(&v->rhythm, pixels, stride, M3DS_WIDTH / 2, M3DS_ADJUST_TOP + 8 + (v->pressed == M3DS_ON_ADJUST), "Latency calibration", v->ink);
        return;
    }
    m3ds_adjust_draw(&v->adjust, &v->rhythm, pixels, stride);
    for (i = 0; i < 3; ++i) {
        const char *const label = m3ds_adjust_label(&v->adjust, i);
        if (!*label) continue;
        window(&c, 8 + 104 * i, M3DS_ADJUST_TOP, 96, M3DS_HEIGHT - M3DS_ADJUST_TOP);
        m3ds_rhythm_words(&v->rhythm, pixels, stride, 56 + 104 * i, M3DS_ADJUST_TOP + 8 + (v->pressed == M3DS_ON_ADJUST + i), label, v->ink);
    }
}

/* A battle shows what the player may need at once, all of it also in the game's
 * own menus. No HP: it must not be known earlier than the game shows it. */
static void battle_page(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    const int owner = owner_place(v, s), all = battle_width(v), dragging = battle_drag(v), ask = v->ask == M3DS_DO_USE;
    uint8_t id[M3DS_BAG];
    uint16_t equipped;
    int i, n = 0, least = M3DS_WIDTH;
    scale z;
    if (v->guide == M3DS_GUIDE_ON) m3ds_view_draw_guide(v, c->px, c->stride); /* where the items are */
    for (i = 0; i < s->count; ++i) /* the narrowest card counts */
        if (card_left(v, s, i + 1) - card_left(v, s, i) < least) least = card_left(v, s, i + 1) - card_left(v, s, i);
    z = least < 100 ? scale_for(c, s, s->count, least - 16, 43, 1, 1) : scale_for(c, s, s->count, 36, BATTLE_TOP - 17, 4, 1);
    for (i = 0; i < s->count; ++i) {
        const m3ds_member *m = &s->member[i];
        const int x = card_left(v, s, i), w = card_left(v, s, i + 1) - x, down = v->pressed == M3DS_ON_OWNER + i;
        /* Bright edge: whose items these are, or who could get the one in hand. */
        const int edge = !m->guest && (dragging ? v->over == i : ask || i == owner);
        const uint16_t ink = !m->guest && (edge || i == owner || dragging) ? v->ink : v->dim;
        window(c, x, 0, w, BATTLE_TOP);
        if (edge) box(c, x + 5, 5, w - 10, BATTLE_TOP - 10, v->ink);
        box(c, x + 5 + edge, 5 + edge, w - 10 - 2 * edge, BATTLE_TOP - 10 - 2 * edge,
            edge ? v->rhythm.colors.line : v->rhythm.colors.back);
        if (w < 100) { /* the name goes below */
            const int wide = letters(c, 0, 0, M3DS_WIDTH, m->name, m->name_length, 0, 0) > w - 16; /* a long one may use the edge */
            portrait(c, m, x + 8, 7 + down, w - 16, 43, z);
            letters(c, x + (wide ? 4 : 9), 50 + down, x + w - (wide ? 2 : 7), m->name, m->name_length, ink, 1);
        } else {
            portrait(c, m, x + 9, 8 + down, 36, BATTLE_TOP - 17, z);
            letters(c, x + 49, 28 + down, x + w - 7, m->name, m->name_length, ink, 1);
        }
    }
    if (v->guide != M3DS_GUIDE_NONE) {
        const int down = v->pressed == M3DS_ON_GUIDE;
        window(c, all, 0, COMBO_WIDTH, BATTLE_TOP);
        text(c, all + 12, 18 + down, "Combo", v->dim, 0);
        text(c, all + 12, 38 + down, v->guide == M3DS_GUIDE_ON ? "On" : "Off", v->ink, 0);
    }
    if (v->guide == M3DS_GUIDE_ON) return;
    items_shown(v, s, id, &equipped);
    window(c, 0, BATTLE_TOP, SIDE, M3DS_HEIGHT - BATTLE_TOP);
    grid(c, id, equipped, BATTLE_TOP + 8, BATTLE_CELL, !dragging && battle_item(v, id) ? v->chosen : -1,
         dragging ? v->pressed - M3DS_ON_ITEM : -1);
    window(c, SIDE, BATTLE_TOP, M3DS_WIDTH - SIDE, M3DS_HEIGHT - BATTLE_TOP);
    if (dragging) {
        const int size = 2 * M3DS_ICON, held = id[v->pressed - M3DS_ON_ITEM];
        int x = v->touch_x - size / 2, y = v->touch_y - size;
        x = x < 0 ? 0 : x > M3DS_WIDTH - size ? M3DS_WIDTH - size : x;
        y = y < 0 ? 0 : y > M3DS_HEIGHT - size ? M3DS_HEIGHT - size : y;
        item_name(c, held, SIDE_TEXT, BATTLE_TOP + 7, SIDE_END, v->ink);
        words(c, BATTLE_TOP + 35, 5, m3ds_action_in_battle(&v->items, held) == 1 ? "Drop it on the one who gets it." :
              "Drop it on anyone, then pick the target on the top screen.", v->dim);
        if (!icon(c, held, x, y, 2)) item_name(c, held, x, y + size / 2, M3DS_WIDTH, v->ink);
        return;
    }
    if (v->battle.on) { words(c, BATTLE_TOP + 7, 6, "Choosing it in the game's menu. Any button stops this.", v->ink); return; }
    if (v->news_frames) { words(c, BATTLE_TOP + 7, 6, result_text(v), v->ink); return; }
    if (battle_item(v, id)) {
        const int can = v->edit && owner < bags(s) && m3ds_action_in_battle(&v->items, v->item);
        if (ask) {
            item_name(c, v->item, SIDE_TEXT, BATTLE_TOP + 7, SIDE_END, v->ink);
            words(c, BATTLE_TOP + 35, 5, "Who gets it? Tap someone at the top.", v->ink);
        } else item_side(c, s, v->item, (equipped >> v->chosen) & 1, BATTLE_TOP + 7, can ? BATTLE_USE : M3DS_HEIGHT);
        if (can) {
            window(c, SIDE, BATTLE_USE, M3DS_WIDTH - SIDE, M3DS_HEIGHT - BATTLE_USE);
            text(c, SIDE + 16, BATTLE_USE + 4 + (v->pressed == M3DS_ON_DO), ask ? "Back" : "Use",
                 ask || v->turn == s->member[owner].character ? v->ink : v->dim, 0);
        }
        return;
    }
    if (owner >= bags(s)) return;
    for (i = 0; i < M3DS_BAG; ++i) n += id[i] != 0;
    letters(c, SIDE_TEXT, BATTLE_TOP + 7, SIDE_END, s->member[owner].name, s->member[owner].name_length, v->ink, 1);
    text(c, SIDE_TEXT, BATTLE_TOP + 27, "Items", v->dim, 0);
    number(c, SIDE_TEXT + 80, BATTLE_TOP + 27, (uint32_t)n, v->ink);
    text(c, SIDE_TEXT + 84, BATTLE_TOP + 27, "/ 16", v->dim, 0);
    words(c, BATTLE_TOP + 55, 6, !v->battle_items ? "Use them in the game's own menu." : v->edit ? "Tap an item to use it, or drag it onto someone at the top." : "Tap an item to see what it does.", v->dim);
}

int m3ds_view_guide_shown(const m3ds_view *v, const m3ds_snapshot *s) {
    return v->ready && s->battle && s->stage == M3DS_STAGE_PLAY && v->guide == M3DS_GUIDE_ON;
}

static int town_shown(const m3ds_view *v) { return v->town.usable && v->town.shown >= 0; }

/* Left of the map: everyone, with what one looks for most. The rest is a tap away. */
static void party_strip(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    const int hidden = s->status == M3DS_HIDDEN;
    const scale z = scale_for(c, s, s->count, 25, 44, 4, 1);
    int i, k;
    window(c, 0, 0, TOWN_LEFT, TAB_TOP);
    for (i = 0; i < s->count; ++i) {
        const m3ds_member *m = &s->member[i];
        const int top = 4 + i * STRIP_ROW, y = top + 3 + (v->pressed == i), left = 34, right = TOWN_LEFT - 7;
        portrait(c, m, 6, top + 3, 25, 44, z);
        if (m->guest) { name(c, m, left, top + 17, right); continue; }
        name(c, m, left, y - 1, right);
        for (k = 0; k < (m->max_pp ? 2 : 1); ++k) {
            const uint32_t now = k ? m->pp : m->hp, max = k ? m->max_pp : m->max_hp;
            const int line = y + 13 + k * 16, slash = right - 27;
            const uint16_t color = k ? 0x4D3D : now * 4u <= max ? 0xE9A6 : now * 2u <= max ? 0xF5E4 : 0x4E2C;
            text(c, left, line, k ? "PP" : "HP", v->dim, 0);
            if (hidden) text(c, slash - 1, line, "--", v->dim, 1);
            else number(c, slash - 1, line, now, v->ink);
            text(c, slash, line, "/", v->dim, 0);
            number(c, right, line, max, v->dim);
            box(c, left, line + 13, right - left, 2, v->rhythm.colors.line);
            if (!hidden && now && max) {
                const int full = (int)((uint32_t)(right - left) * (now < max ? now : max) / max);
                int px, py;
                for (py = 0; py < 2; ++py)
                    for (px = 0; px < (full ? full : 1); ++px) c->px[(line + 13 + py) * c->stride + left + px] = color;
            }
        }
    }
}

/* The map the game opens with R, and nothing else; the party beside it. */
static void map_page(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    int i;
    m3ds_town_draw(&v->town, c->px + TOWN_LEFT, c->stride);
    for (i = 0; i < 2; ++i) {
        const int can = i ? v->town.zoom < M3DS_ZOOM_MAX : v->town.zoom > 0, x = ZOOM_LEFT + i * (ZOOM_WIDTH + 8);
        window(c, x, 0, ZOOM_WIDTH, ZOOM_HEIGHT);
        text(c, x + (i ? 12 : 13), 8 + (v->pressed == M3DS_ON_FARTHER + i), i ? "+" : "-", can ? v->ink : v->dim, 0);
    }
    party_strip(c, s);
}

/* Whoever is choosing in the battle has their bag open here, until another is tapped. */
static int battle_frame(m3ds_view *v, const m3ds_snapshot *s) {
    const int turn = s->battle ? m3ds_battle_turn(&v->memory) : 0;
    int i, changed = 0;
    if (turn != v->turn) {
        v->turn = (uint8_t)turn;
        changed = 1;
        for (i = 0; i < s->playable; ++i)
            if (turn && s->member[i].character == turn && v->owner != turn && !battle_drag(v)) {
                v->owner = (uint8_t)turn;
                v->chosen = -1;
                v->ask = 0;
            }
    }
    if (v->busy && !v->battle.on) {
        static const uint8_t said[] = {M3DS_STOPPED, M3DS_DONE, M3DS_CHOOSE_ABOVE, M3DS_NOT_TURN, M3DS_CANNOT, M3DS_STOPPED};
        v->chosen = -1;
        if (v->battle.result != M3DS_PICK_DONE) v->news = said[v->battle.result], v->news_frames = NEWS_FRAMES; /* else the game shows it */
        changed = 1;
    }
    v->busy = v->battle.on;
    return changed;
}

/* To black in under half a second and back in a quarter of that; a battle needs its page at once. */
static int story_frame(m3ds_view *v, const m3ds_snapshot *s) {
    const uint8_t was = v->dark;
    if (v->town.fresh) v->story.woken = 1; /* a new mark on the map is meant to be seen */
    /* In some parts of the story nothing brings it back, not even a tap. */
    if (m3ds_story_frame(&v->story, v->ready && s->stage != M3DS_STAGE_START && !s->battle) || s->black) {
        if (!v->dark) v->pressed = M3DS_ON_NOTHING, v->drop = v->over = -1;
        if (v->dark < M3DS_DARK) ++v->dark;
    } else v->dark = (uint8_t)(s->battle || v->dark < 4 ? 0 : v->dark - 4);
    return v->dark != was;
}

int m3ds_view_frame(m3ds_view *v, const m3ds_snapshot *s) {
    const uint8_t flavor = chosen_flavor(v);
    int changed = v->ready && flavor != v->flavor && take_colors(v, flavor);
    if (v->news_frames && !--v->news_frames) changed = 1;
    if (s->battle != v->fighting) { /* nothing half done goes in or out of a battle */
        v->fighting = s->battle;
        v->ask = 0;
        v->chosen = v->drop = v->over = -1;
        v->pressed = M3DS_ON_NOTHING;
        v->battle.on = v->busy = 0;
        v->news_frames = 0;
        changed = 1;
    }
    if (s->stage == M3DS_STAGE_START && (v->page != M3DS_PAGE_PARTY || v->pressed != M3DS_ON_NOTHING || v->ask || v->chosen >= 0 || v->drop >= 0)) {
        /* Back to the title: the next game begins on the first page. */
        v->page = M3DS_PAGE_PARTY;
        v->pressed = M3DS_ON_NOTHING;
        v->chosen = v->drop = v->over = -1;
        v->ask = 0;
        v->owner = 0;
        v->news_frames = 0;
        changed = 1;
    }
    changed |= battle_frame(v, s);
    changed |= story_frame(v, s);
    if (v->adjust.state && (!m3ds_view_guide_shown(v, s) || v->dark || !can_adjust(v))) {
        v->adjust.state = M3DS_ADJUST_OFF; /* the player gets the buttons back at once */
        changed = 1;
    }
    if (!v->adjust.state && must_adjust(v) && !v->adjust.wish && m3ds_view_guide_shown(v, s) && !v->dark && can_adjust(v)) {
        v->adjust.state = M3DS_ADJUST_ASK;
        changed = 1;
    }
    if (!v->town.fresh) return changed;
    v->town.fresh = 0;
    if (s->stage != M3DS_STAGE_PLAY) return changed;
    v->ask = 0;
    v->drop = v->over = -1;
    v->page = M3DS_PAGE_PARTY;
    return 1;
}

/* The leader's head and shoulders, as they are in the field. */
static int head(const canvas *c, const m3ds_snapshot *s, int x, int y, int h) {
    m3ds_sprite p;
    int i;
    if (!s->count || !m3ds_sprite_get(&c->view->memory, s->member[0].sprite, &p)) return x;
    for (i = 0; i < p.width * p.height && i / p.width < h; ++i)
        if (p.pixel[i]) c->px[(y + i / p.width) * c->stride + x + i % p.width] = rgb565(p.color[p.pixel[i]]);
    return x + p.width + 4;
}

/* The page's own tab is bright, the other dim. Every picture is the game's own. */
static void tabs(const canvas *c, const m3ds_snapshot *s) {
    const m3ds_view *v = c->view;
    int i;
    for (i = 0; i < TABS; ++i) {
        const int items = v->page == M3DS_PAGE_ITEMS, down = v->pressed == M3DS_ON_TAB + i, y = TAB_TOP + 8 + down;
        const uint16_t ink = items == i ? v->ink : v->dim;
        int x = tab_x[i] + 10;
        window(c, tab_x[i], TAB_TOP, tab_x[i + 1] - tab_x[i], M3DS_HEIGHT - TAB_TOP);
        if (!i) {
            x = text(c, head(c, s, x, TAB_TOP + 5 + down, 23), y, "Party", ink, 0) + 10;
            if (!town_shown(v)) continue;
        }
        if (icon(c, i ? ITEM_BREAD : ITEM_MAP, x, TAB_TOP + 4 + down, 1)) x += M3DS_ICON + 4;
        text(c, x, y, i ? "Items" : "Map", ink, 0);
    }
}

/* How the last action went, where the buttons are. */
static int news_shown(const m3ds_view *v) {
    return v->news_frames && (v->page == M3DS_PAGE_ITEMS || v->page == M3DS_PAGE_GEAR);
}

static void news(const canvas *c) {
    const char *const what = result_text(c->view);
    if (c->view->page == M3DS_PAGE_GEAR) {
        window(c, 0, NEWS_TOP, M3DS_WIDTH, TAB_TOP - NEWS_TOP);
        text(c, 16, NEWS_TOP + 8, what, c->view->ink, 0);
        return;
    }
    window(c, SIDE, SIDE_BUTTONS, M3DS_WIDTH - SIDE, TAB_TOP - SIDE_BUTTONS);
    words(c, SIDE_BUTTONS + 8, 2, what, c->view->ink);
}

static void draw_page(const m3ds_view *v, const m3ds_snapshot *s, uint16_t *pixels, int stride) {
    const canvas c = {v, pixels, stride, 0};
    const m3ds_member *m = open_member(v, s);
    int y;
    for (y = 0; y < M3DS_HEIGHT; ++y) memset(pixels + y * stride, 0, M3DS_WIDTH * sizeof *pixels);
    if (!v->ready) return;
    if (s->stage == M3DS_STAGE_START) { start_page(&c); return; }
    if (s->stage == M3DS_STAGE_PROLOGUE) { prologue_page(&c, s); return; }
    if (s->battle) { battle_page(&c, s); return; }
    if (v->page == M3DS_PAGE_ITEMS) items_page(&c, s);
    else if (m && v->page == M3DS_PAGE_GEAR) gear_page(&c, m);
    else if (m) member_page(&c, s, m);
    else if (town_shown(v)) map_page(&c, s);
    else party_page(&c, s);
    if (news_shown(v)) news(&c);
    tabs(&c, s);
}

void m3ds_view_draw(const m3ds_view *v, const m3ds_snapshot *s, uint16_t *pixels, int stride) {
    const uint32_t light = v->dark < M3DS_DARK ? 32u - v->dark * 32u / M3DS_DARK : 0;
    int x, y;
    if (light) draw_page(v, s, pixels, stride);
    if (light == 32) return;
    for (y = 0; y < M3DS_HEIGHT; ++y)
        for (x = 0; x < M3DS_WIDTH; ++x) {
            uint16_t *const p = &pixels[y * stride + x];
            const uint32_t c = light ? *p : 0;
            *p = (uint16_t)((((c & 0xF81F) * light >> 5) & 0xF81F) | (((c & 0x07E0) * light >> 5) & 0x07E0));
        }
}

/* The nearest place in the grid. */
static int grid_place(int x, int y, int top, int cell) {
    const int column = x < GRID_LEFT ? 0 : (x - GRID_LEFT) / CELL_WIDTH, row = y < top ? 0 : (y - top) / cell;
    return (row > 3 ? 3 : row) * COLUMNS + (column > 3 ? 3 : column);
}

static int target(const m3ds_view *v, const m3ds_snapshot *s, int x, int y) {
    int card;
    if (x < 0 || x >= M3DS_WIDTH || y < 0 || y >= M3DS_HEIGHT) return M3DS_ON_NOTHING;
    if (s->stage != M3DS_STAGE_PLAY) return M3DS_ON_NOTHING;
    if (s->battle) {
        uint8_t id[M3DS_BAG];
        uint16_t equipped;
        int place;
        if (y < BATTLE_TOP) {
            if (x >= battle_width(v)) return M3DS_ON_GUIDE;
            for (place = s->count - 1; place > 0 && x < card_left(v, s, place);) --place;
            return place < s->playable ? M3DS_ON_OWNER + place : M3DS_ON_NOTHING;
        }
        if (v->guide == M3DS_GUIDE_ON) {
            if (y < M3DS_ADJUST_TOP) {
                if (v->adjust.state || must_adjust(v) || x < SIZE_LEFT || y < SIZE_TOP - 2 || y >= SIZE_TOP + SIZE_HEIGHT + 4) return M3DS_ON_NOTHING;
                return x < SIZE_LEFT + SIZE_STEP - 3 ? M3DS_ON_SMALLER : M3DS_ON_LARGER;
            }
            if (v->adjust.state) return M3DS_ON_ADJUST + m3ds_adjust_button(x);
            return can_adjust(v) && x >= ADJUST_LEFT && x < ADJUST_LEFT + ADJUST_WIDTH ? M3DS_ON_ADJUST : M3DS_ON_NOTHING;
        }
        if (v->battle.on) return M3DS_ON_NOTHING;
        if (x >= SIDE) {
            items_shown(v, s, id, &equipped);
            return y >= BATTLE_USE && v->edit && !v->news_frames && m3ds_action_in_battle(&v->items, battle_item(v, id)) ?
                M3DS_ON_DO : M3DS_ON_NOTHING;
        }
        if (!v->battle_items) return M3DS_ON_NOTHING; /* only to look at */
        place = grid_place(x, y, BATTLE_TOP + 8, BATTLE_CELL);
        items_shown(v, s, id, &equipped);
        return id[place] ? M3DS_ON_ITEM + place : M3DS_ON_NOTHING;
    }
    if (y >= TAB_TOP) return M3DS_ON_TAB + (x >= tab_x[1]);
    if (!open_member(v, s) && v->page != M3DS_PAGE_ITEMS && town_shown(v)) {
        if (x < TOWN_LEFT) {
            card = y >= 4 ? (y - 4) / STRIP_ROW : 0;
            return card < s->playable ? card : M3DS_ON_NOTHING; /* a guest has no page */
        }
        if (y < ZOOM_HEIGHT && x >= ZOOM_LEFT) return x < ZOOM_LEFT + ZOOM_WIDTH + 4 ? M3DS_ON_FARTHER : M3DS_ON_CLOSER;
        return M3DS_ON_MAP;
    }
    if (v->page == M3DS_PAGE_ITEMS) {
        uint8_t id[M3DS_BAG], open;
        uint16_t worn_places;
        int place, equipped;
        if (y < ITEMS_TOP) {
            place = x < 10 ? 0 : (x - 10) / OWNER_WIDTH;
            return place <= bags(s) ? M3DS_ON_OWNER + place : M3DS_ON_NOTHING;
        }
        if (x < SIDE) {
            place = grid_place(x, y, GRID_TOP, CELL_HEIGHT);
            items_shown(v, s, id, &worn_places);
            return id[place] ? M3DS_ON_ITEM + place : M3DS_ON_EMPTY;
        }
        if (!holder(v, s) || v->news_frames || open_item(v, s, &open, &equipped) < 0) return M3DS_ON_NOTHING;
        if (v->ask == M3DS_DO_USE || v->ask == M3DS_DO_GIVE) {
            if (v->ask == M3DS_DO_GIVE && y >= ITEMS_TOP + 24) {
                place = hand_under(s, GIVE_HEIGHT, x, y);
                return place < 0 ? M3DS_ON_NOTHING : M3DS_ON_WHO + place;
            }
            if (y < WHO_TOP - 1) return M3DS_ON_BACK;
            place = (y - (WHO_TOP - 1)) / WHO_ROW;
            return place < s->playable ? M3DS_ON_WHO + place : M3DS_ON_NOTHING;
        }
        if (y < SIDE_BUTTONS) return M3DS_ON_NOTHING;
        if (y < SIDE_BUTTONS + SIDE_BUTTON) return M3DS_ON_DO;
        return M3DS_ON_DO + 1 + (v->ask != M3DS_DO_TOSS && x >= SIDE + (M3DS_WIDTH - SIDE) / 2);
    }
    if (open_member(v, s)) {
        if (v->page == M3DS_PAGE_GEAR) {
            uint8_t id[GEAR_ROWS];
            const int row = (y - GEAR_TOP) / 16;
            if (y >= GEAR_TOP && row < GEAR_ROWS && row < gear(v, open_member(v, s), id)) return M3DS_ON_GEAR + row;
            if (y < 32 && x >= GEAR_BUTTON && v->edit && v->chosen >= 0 && !v->news_frames) return M3DS_ON_DO;
            return y < 32 ? M3DS_ON_BACK : M3DS_ON_NOTHING;
        }
        if (v->items.usable && y >= SLOT_TOP && y < SLOT_TOP + SLOTS * SLOT_ROW)
            return M3DS_ON_SLOT + (y - SLOT_TOP) / SLOT_ROW;
        return M3DS_ON_BACK;
    }
    for (card = 0; card < s->playable; ++card) {
        int left, top, w, h;
        card_at(s->count, card, &left, &top, &w, &h);
        if (x >= left && x < left + w && y >= top && y < top + h) return card;
    }
    return M3DS_ON_NOTHING;
}

/* In a battle, an item goes to somebody at the top. Nothing is asked for what the game
 * would refuse, or in somebody else's turn. */
static void battle_use(m3ds_view *v, const m3ds_snapshot *s, int place, int card) {
    const int owner = owner_place(v, s);
    int id, way;
    v->ask = 0;
    if (owner >= bags(s) || !v->edit || v->battle.on) return;
    id = s->member[owner].item[place];
    way = m3ds_action_in_battle(&v->items, id);
    if (!way) { v->news = M3DS_IN_GAME_MENU; v->news_frames = NEWS_FRAMES; return; }
    v->news_frames = 0;
    if (!m3ds_battle_use(&v->battle, s->member[owner].character, place, id, way == 1 ? s->member[card].character : 0)) {
        v->news = M3DS_NOT_TURN;
        v->news_frames = NEWS_FRAMES;
        return;
    }
    v->busy = 1;
}

/* A second tap lets go of it. */
static void choose_item(m3ds_view *v, const m3ds_snapshot *s, int place) {
    uint8_t id[M3DS_BAG];
    uint16_t equipped;
    items_shown(v, s, id, &equipped);
    v->ask = 0;
    if (v->chosen == place && (s->battle || v->item == id[place])) { v->chosen = -1; return; }
    v->chosen = (int8_t)place;
    v->item = id[place];
}

/* A second tap on key items turns the page. */
static void choose_owner(m3ds_view *v, const m3ds_snapshot *s, int place) {
    const int again = place == owner_place(v, s);
    v->chosen = -1;
    v->ask = 0;
    if (place < bags(s)) { v->owner = s->member[place].character; return; }
    v->owner = 0;
    if (again) {
        uint8_t id[M3DS_BAG];
        uint16_t equipped;
        ++v->key_page;
        if (v->key_page >= items_shown(v, s, id, &equipped)) v->key_page = 0;
    } else {
        v->key_page = 0;
    }
}

static void ask_for(m3ds_view *v, const m3ds_member *m, m3ds_do what, int place, int other, int to) {
    if (v->action.what) return; /* one at a time */
    v->action.what = (uint8_t)what;
    v->action.character = m->character;
    v->action.place = (uint8_t)place;
    v->action.item = m->item[place];
    v->action.other = (uint8_t)other;
    v->action.to = (uint8_t)to;
}

static void say(m3ds_view *v, m3ds_result result) {
    v->news = (uint8_t)result;
    v->news_frames = NEWS_FRAMES;
}

void m3ds_view_done(m3ds_view *v, m3ds_result result) {
    const int what = v->action.what;
    v->action.what = M3DS_DO_NOTHING;
    if (!what) return;
    v->ask = 0;
    if (result == M3DS_DONE && what == M3DS_DO_MOVE) return; /* the list shows it */
    say(v, result);
    if (result != M3DS_DONE) return;
    if (v->page == M3DS_PAGE_ITEMS && (what == M3DS_DO_EQUIP || what == M3DS_DO_TAKE_OFF)) return; /* still there */
    v->chosen = -1;
}

/* One of the buttons below an item. */
static void press(m3ds_view *v, const m3ds_snapshot *s, int which) {
    const m3ds_member *const m = holder(v, s);
    uint8_t id;
    int equipped;
    const int place = open_item(v, s, &id, &equipped);
    m3ds_do what;
    if (!m || place < 0 || v->action.what) return;
    if (v->ask == M3DS_DO_TOSS) {
        if (which == 0) ask_for(v, m, M3DS_DO_TOSS, place, 0, 0);
        else v->ask = 0;
        return;
    }
    what = which == 0 ? main_use(v, m, id, equipped) : which == 1 ? M3DS_DO_GIVE : M3DS_DO_TOSS;
    if (!m3ds_action_offered(&v->items, id, what) || (m->guest && what != M3DS_DO_GIVE)) say(v, M3DS_CANNOT);
    else if (what == M3DS_DO_EQUIP || what == M3DS_DO_TAKE_OFF) ask_for(v, m, what, place, 0, 0);
    else v->ask = (uint8_t)what;
}

static void press_who(m3ds_view *v, const m3ds_snapshot *s, int whom) {
    const m3ds_member *const m = holder(v, s);
    uint8_t id;
    int equipped;
    const int place = open_item(v, s, &id, &equipped);
    if (!m || place < 0 || whom >= s->playable || (v->ask == M3DS_DO_GIVE && &s->member[whom] == m)) return;
    ask_for(v, m, (m3ds_do)v->ask, place, s->member[whom].character, 0);
}

/* The chosen item on the equipment page. */
static void press_gear(m3ds_view *v, const m3ds_snapshot *s) {
    const m3ds_member *const m = open_member(v, s);
    uint8_t id[GEAR_ROWS];
    int i, take_off;
    if (!m || !v->edit || v->chosen < 0 || v->chosen >= gear(v, m, id)) return;
    take_off = id[v->chosen] == worn(v, m, v->slot);
    for (i = 0; i < M3DS_BAG; ++i)
        if (m->item[i] == id[v->chosen] && (!take_off || ((m->equipped >> i) & 1))) {
            ask_for(v, m, take_off ? M3DS_DO_TAKE_OFF : M3DS_DO_EQUIP, i, 0, 0);
            return;
        }
}

/* An item follows the finger to its new place. Returns 1 when the picture changed. */
static int drag_item(m3ds_view *v, const m3ds_snapshot *s, int x, int y) {
    const m3ds_member *const m = holder(v, s);
    const int dx = v->touch_x - x, dy = v->touch_y - y;
    int place, last = M3DS_BAG - 1;
    if (!m || v->action.what || (!v->dragged && dx > -8 && dx < 8 && dy > -8 && dy < 8)) return 0;
    v->dragged = 1;
    v->chosen = -1;
    v->ask = 0;
    v->touch_x = (int16_t)(x < 0 ? 0 : x >= M3DS_WIDTH ? M3DS_WIDTH - 1 : x);
    v->touch_y = (int16_t)(y < 0 ? 0 : y >= TAB_TOP ? TAB_TOP - 1 : y);
    while (last > 0 && !m->item[last]) --last;
    /* Beside the bag it is offered to somebody, and stays where it was until then. */
    v->over = (int8_t)hand_under(s, HAND_HEIGHT, v->touch_x, v->touch_y);
    place = v->touch_x < SIDE && !m->guest ? grid_place(v->touch_x, v->touch_y, GRID_TOP, CELL_HEIGHT) : v->pressed - M3DS_ON_ITEM;
    v->drop = (int8_t)(place > last ? last : place);
    return 1;
}

static int drag(m3ds_view *v, int x, int y) {
    const int dx = v->touch_x - x, dy = v->touch_y - y;
    /* A finger is never quite still, so a few pixels are still a tap. */
    if (!v->dragged && dx > -4 && dx < 4 && dy > -4 && dy < 4) return 0;
    v->touch_x = (int16_t)x;
    v->touch_y = (int16_t)y;
    v->dragged = 1;
    m3ds_town_pan(&v->town, dx, dy);
    return 1;
}

int m3ds_view_touch(m3ds_view *v, const m3ds_snapshot *s, m3ds_touch phase, int x, int y) {
    const int was = v->pressed;
    const int on = target(v, s, x, y);
    if (v->dark) { /* a tap brings the screen back until the scene is over, and does nothing else */
        if (phase == M3DS_TOUCH_DOWN) v->story.woken = 1;
        v->pressed = M3DS_ON_NOTHING;
        return 0;
    }
    switch (phase) {
    case M3DS_TOUCH_DOWN:
        v->pressed = (int8_t)on;
        v->touch_x = (int16_t)x;
        v->touch_y = (int16_t)y;
        v->dragged = 0;
        v->drop = v->over = -1;
        break;
    case M3DS_TOUCH_MOVE:
        /* A map drag may leave the map; anything else that is left is no tap. */
        if (was == M3DS_ON_MAP) return v->page != M3DS_PAGE_ITEMS && town_shown(v) && drag(v, x, y);
        if (was >= M3DS_ON_ITEM && was < M3DS_ON_ITEM + M3DS_BAG && v->page == M3DS_PAGE_ITEMS && holder(v, s))
            return drag_item(v, s, x, y);
        if (s->battle && v->edit && was >= M3DS_ON_ITEM && was < M3DS_ON_ITEM + M3DS_BAG) {
            if (!v->dragged && x - v->touch_x > -8 && x - v->touch_x < 8 && y - v->touch_y > -8 && y - v->touch_y < 8) break;
            v->dragged = 1;
            v->chosen = -1;
            v->ask = 0;
            v->news_frames = 0;
            v->drop = (int8_t)(was - M3DS_ON_ITEM);
            v->over = (int8_t)(on >= M3DS_ON_OWNER && on < M3DS_ON_OWNER + s->playable ? on - M3DS_ON_OWNER : -1);
            v->touch_x = (int16_t)x;
            v->touch_y = (int16_t)y;
            return 1;
        }
        if (on != was) v->pressed = M3DS_ON_NOTHING;
        break;
    case M3DS_TOUCH_CANCEL: v->pressed = M3DS_ON_NOTHING; v->drop = v->over = -1; break;
    case M3DS_TOUCH_UP:
        v->pressed = M3DS_ON_NOTHING;
        if (v->drop >= 0) {
            const m3ds_member *const m = holder(v, s);
            const int from = was - M3DS_ON_ITEM, to = v->drop, over = v->over;
            v->drop = v->over = -1;
            if (s->battle) { if (over >= 0) battle_use(v, s, from, over); return 1; }
            if (!m || was < M3DS_ON_ITEM || from >= M3DS_BAG || !m->item[from]) return 1;
            if (over >= 0 && over < s->playable && &s->member[over] != m) ask_for(v, m, M3DS_DO_GIVE, from, s->member[over].character, 0);
            else if (over < 0 && to != from) ask_for(v, m, M3DS_DO_MOVE, from, 0, to);
            return 1;
        }
        if (was == M3DS_ON_NOTHING || on != was) break;
        if (s->battle && on >= M3DS_ON_ADJUST && on < M3DS_ON_ADJUST + 3) {
            if (v->adjust.state) {
                const int asked = v->adjust.state == M3DS_ADJUST_ASK && !v->adjust.is_set;
                if (m3ds_adjust_tap(&v->adjust, on - M3DS_ON_ADJUST) && asked && !v->adjust.state) v->guide = M3DS_GUIDE_OFF; /* not now: no guide either */
            } else v->adjust.state = M3DS_ADJUST_ASK;
            return 1;
        }
        if (on == M3DS_ON_SMALLER) { if (v->rhythm.size) --v->rhythm.size; return 1; }
        if (on == M3DS_ON_LARGER) { if (v->rhythm.size + 1 < M3DS_RHYTHM_SIZES) ++v->rhythm.size; return 1; }
        if (s->battle && on == M3DS_ON_DO) {
            if (v->ask) v->ask = 0;
            else if (owner_place(v, s) >= bags(s) || v->turn != s->member[owner_place(v, s)].character) v->news = M3DS_NOT_TURN, v->news_frames = NEWS_FRAMES;
            else if (m3ds_action_in_battle(&v->items, v->item) == 1) v->ask = M3DS_DO_USE;
            else battle_use(v, s, v->chosen, 0);
            return 1;
        }
        if (s->battle && v->ask && on >= M3DS_ON_OWNER && on < M3DS_ON_OWNER + s->playable) { battle_use(v, s, v->chosen, on - M3DS_ON_OWNER); return 1; }
        if (on >= M3DS_ON_TAB && on < M3DS_ON_OWNER) v->ask = 0;
        if (on == M3DS_ON_TAB) v->page = M3DS_PAGE_PARTY;
        else if (on == M3DS_ON_TAB + 1) { v->page = M3DS_PAGE_ITEMS; v->chosen = -1; }
        else if (on == M3DS_ON_EMPTY) { v->chosen = -1; v->ask = 0; }
        else if (on >= M3DS_ON_GEAR) v->chosen = (int8_t)(v->chosen == on - M3DS_ON_GEAR ? -1 : on - M3DS_ON_GEAR);
        else if (on >= M3DS_ON_SLOT) { v->page = M3DS_PAGE_GEAR; v->slot = (uint8_t)(on - M3DS_ON_SLOT); v->chosen = -1; }
        else if (on >= M3DS_ON_ITEM) choose_item(v, s, on - M3DS_ON_ITEM);
        else if (on >= M3DS_ON_OWNER) choose_owner(v, s, on - M3DS_ON_OWNER);
        else if (on >= M3DS_ON_DO) { if (v->page == M3DS_PAGE_GEAR) press_gear(v, s); else press(v, s, on - M3DS_ON_DO); }
        else if (on == M3DS_ON_BACK && v->page == M3DS_PAGE_ITEMS) v->ask = 0;
        else if (on == M3DS_ON_BACK) v->page = v->page == M3DS_PAGE_GEAR ? M3DS_PAGE_MEMBER : M3DS_PAGE_PARTY;
        else if (on == M3DS_ON_FARTHER || on == M3DS_ON_CLOSER) m3ds_town_zoom(&v->town, on == M3DS_ON_CLOSER);
        else if (on == M3DS_ON_GUIDE) v->guide = v->guide == M3DS_GUIDE_ON ? M3DS_GUIDE_OFF : M3DS_GUIDE_ON;
        else if (on == M3DS_ON_MAP) {
            if (v->dragged) break;
            m3ds_town_center(&v->town); /* a tap goes back to the player */
        }
        else if (on >= M3DS_ON_WHO) press_who(v, s, on - M3DS_ON_WHO);
        else { v->page = M3DS_PAGE_MEMBER; v->character = s->member[on].character; }
        return 1;
    }
    return v->pressed != was;
}
