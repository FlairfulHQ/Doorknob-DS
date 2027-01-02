#include "m3ds_items.h"

#include <string.h>

#define ROM 0x08000000u
#define ROM_END 0x0A000000u
#define ITEM_DATA 0x080E5108u /* gGoodsInfo: 256 entries of 0x6C bytes */
#define NAME_CODE 0x08064980u /* Goods::getName */
#define TEXT_CODE 0x08001BCCu /* routines that read the text blocks... */
#define TEXT_CODE_END 0x08001DC8u /* ... and keep the address of the list */
#define TEXT_LIST 0x08D1EE78u /* the list: a count, then where each block is */
#define TEXT_PARTS 0x09B8FD84u /* pairs: numbers that follow a control code, the code */
#define SIGN_CODE 0xFFE1u      /* the control code for a small picture; its number follows */
#define SIGN_SPRITES 0x080C6490u /* 20 bytes for each: which tiles, colors and shape */
#define MENU_DATA 0x09B8FFC0u  /* the menu's own list: tiles, colors by window color */
#define FONT 0x08CE39F8u       /* 32 bytes a letter */
#define FLAVOR (SAVE + 0x81Eu) /* the window color */
#define SAVE 0x02004860u       /* gSave; the names the player typed in are at +0x682 */
#define ICONS 0x094383E4u      /* sprite pictures; list entry 1000 holds the item icons */
#define ICON_INFO 0x09433D7Cu  /* 12 bytes a sprite; items start at sprite 720 */
#define ICON_COLORS 0x09A41548u
#define NAMES_JP 0x08D22290u  /* item names in the Japanese ROM */

enum {
    ENTRY_SIZE = 0x6C,
    NAME_CODE_SIZE = 0x2C,
    CALLED_SIZE = 0x40,  /* bytes looked at in a routine that getName calls */
    TEXT_BLOCKS = 17,
    ITEM_NAMES = 2,      /* which text block holds them */
    ITEM_TEXT_AT = 3, ITEM_TEXT = 4, /* where each description starts, and all of them */
    ICON_BYTES = 0x120, ICON_ENTRY = 1000, ICON_SPRITE = 720,
    LISTS = 8,
    MIN_LENGTH = 8,      /* letters per name; Japanese has 9, English about 20 */
    MAX_MISFITS = 25,    /* entries of the 256 that may look odd */
    MAX_FULL = 64,       /* entries without room for an end code */
    MIN_FILLED = 100,    /* entries that must hold a name */
    CHUNK = 0x4000,      /* ROM bytes searched per frame: all of it in 34 s */
    OVERLAP = 64,
    FONT_CODES = 0x400,
    MENU_TILES = 25, MENU_TILES_MORE = 26, MENU_COLORS = 28, MENU_COLORS_LAST = 87, /* entries of the menu's list */
    SIGNS = 16
};

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }
static uint32_t letter(const uint8_t *p, int size) { return size == 2 ? u16_at(p) : *p; }
static uint32_t end_code(int size) { return size == 2 ? 0xFFFFu : 0xFFu; }

static int get(const m3ds_items *t, uint32_t from, void *out, uint32_t size) {
    return t->memory.read(t->memory.context, from, out, size);
}

/* A table of names: `length` letters each, every letter `size` bytes. */
typedef struct {
    uint32_t at;
    int length, size;
    int loose; /* anything may follow an end code: only when the place is certain */
} table;

/* One fixed-length name: letters, then nothing but end codes and zeros. That
 * rule is what makes a wrong start or length fail. Returns the number of
 * letters, or -1. */
static int entry(const m3ds_items *t, table n, int id, uint16_t *code) {
    uint8_t raw[2 * M3DS_ITEM_NAME_MAX];
    const uint32_t bytes = (uint32_t)(n.length * n.size), at = n.at + (uint32_t)id * bytes;
    int i, count;
    if (at < ROM || at >= ROM_END || n.length > M3DS_ITEM_NAME_MAX || !get(t, at, raw, bytes)) return -1;
    for (i = 0; i < n.length; ++i) {
        const uint32_t c = letter(raw + i * n.size, n.size);
        if (c == end_code(n.size)) break;
        if (c >= FONT_CODES) return -1;
        code[i] = (uint16_t)c;
    }
    count = i;
    for (; i < n.length; ++i) {
        const uint32_t c = letter(raw + i * n.size, n.size);
        if (c && c != end_code(n.size) && !n.loose) return -1;
    }
    while (count && !code[count - 1]) --count; /* zeros can also be the filler */
    return count;
}

/* How well 256 names fit here, 0 if they do not. A few odd entries are allowed:
 * a translation may use a letter or control code we do not know. */
static int fit(const m3ds_items *t, table n) {
    uint16_t code[M3DS_ITEM_NAME_MAX];
    int id, misfits = 0, filled = 0, full = 0;
    for (id = 0; id < M3DS_ITEMS; ++id) {
        const int count = entry(t, n, id, code);
        if (count < 0 && ++misfits > MAX_MISFITS) return 0;
        filled += count > 0 && code[0]; /* a wrong start often begins with filler */
        full += count == n.length;      /* data without end codes is no table of names */
    }
    return filled < MIN_FILLED || full > MAX_FULL ? 0 : M3DS_ITEMS - misfits + filled;
}

/* Many tables hold names, of enemies for example. One holds item names if the
 * name routine itself points at it (`sure`, every language), or if well-known
 * English names are in it and their item data fits. The names shown always come
 * from the ROM. */
static const struct { const char *name; uint8_t type; int16_t hp; } known[] = {
    {"Beef Jerky", M3DS_FOOD, 60}, {"Nut Bread", M3DS_FOOD, 30}, {"Nut", M3DS_FOOD, 5},
    {"Fresh Egg", M3DS_FOOD, 80},  {"Beefsteak", M3DS_FOOD, 300}, {"Stick", M3DS_WEAPON, 0},
    {"Antidote", M3DS_MEDICINE, 0},
};
enum { KNOWN = sizeof known / sizeof *known, MIN_KNOWN = 4, ANCHORS = 2 };

static int same_word(const uint16_t *code, int count, const char *word) {
    int i;
    for (i = 0; i < count; ++i)
        if (!word[i] || code[i] != (uint16_t)(word[i] - ' ')) return 0;
    return !word[count];
}

/* 0, or higher the better the item data fits the names. */
static int english(const m3ds_items *t, table n) {
    uint16_t code[M3DS_ITEM_NAME_MAX];
    int id, k, seen = 0, found = 0, score = 0;
    for (id = 1; id < M3DS_ITEMS; ++id) {
        const int count = entry(t, n, id, code);
        for (k = 0; k < (int)KNOWN && count > 0; ++k) {
            m3ds_item item;
            if ((seen >> k & 1) || !same_word(code, count, known[k].name)) continue;
            if (!m3ds_items_get(t, id, &item) || item.type != known[k].type) return 0;
            seen |= 1 << k;
            ++found;
            score += 1 + 2 * (item.hp == known[k].hp);
        }
    }
    return found >= MIN_KNOWN ? score : 0;
}

static int use(m3ds_items *t, table n, m3ds_names how) {
    t->name_table = n.at;
    t->name_length = (uint8_t)n.length;
    t->letter_size = (uint8_t)n.size;
    t->loose = (uint8_t)n.loose;
    t->names = (uint8_t)how;
    return 1;
}

/* The best table that starts at `p`, with or without a short header. */
static int best_at(const m3ds_items *t, uint32_t p, table *best) {
    table n = {0, 0, 0, 0};
    int most = 0;
    uint32_t skip;
    for (skip = 0; skip <= 8; skip += 2)
        for (n.size = 2; n.size; --n.size)
            for (n.length = MIN_LENGTH; n.length <= M3DS_ITEM_NAME_MAX; ++n.length) {
                int score;
                n.at = p + skip;
                score = fit(t, n);
                if (score > most) { most = score; *best = n; }
            }
    return most;
}

static void add(m3ds_items *t, uint32_t p, int sure) {
    int i;
    if (p < ROM || p >= ROM_END || (p & 1)) return;
    for (i = 0; i < t->places; ++i)
        if (t->place[i] == p) return;
    if (t->places == M3DS_NAME_PLACES) return;
    if (sure) t->sure |= (uint64_t)1 << t->places;
    t->place[t->places++] = p;
}

/* The addresses a routine keeps between its instructions. */
static void add_literals(m3ds_items *t, const uint8_t *code, int size, int sure) {
    int i;
    for (i = 0; i + 4 <= size; i += 4) add(t, u32_at(code + i), sure);
}

/* What the game itself does (Goods::getName, by the decompilation): block 2 of
 * the text list holds the letters per name, a second number, then the names. */
static int as_the_game(m3ds_items *t) {
    uint8_t raw[4];
    uint32_t at, list[LISTS];
    int i, lists = 0;
    for (at = TEXT_CODE; at < TEXT_CODE_END; at += 4) {
        if (!get(t, at, raw, 4)) break;
        for (i = 0; i < lists && list[i] != u32_at(raw); ++i) {}
        if (i == lists && lists < LISTS && u32_at(raw) >= ROM && u32_at(raw) < ROM_END && !(raw[0] & 3))
            list[lists++] = u32_at(raw);
    }
    for (i = 0; i < lists; ++i) {
        uint8_t head[4 * (ITEM_NAMES + 2)];
        table n = {0, 0, 2, 1};
        uint32_t count;
        if (!get(t, list[i], head, sizeof head)) continue;
        count = u32_at(head);
        if (count <= ITEM_NAMES || count > 64) continue;
        /* A translation may have moved the block anywhere, so its place is no test. */
        n.at = list[i] + u32_at(head + 4 * (ITEM_NAMES + 1));
        if (!get(t, n.at, raw, 4)) continue;
        t->text_list = list[i];
        t->name_block = n.at;
        t->block_length = (uint16_t)u16_at(raw);
        n.length = (int)u16_at(raw);
        n.at += 4;
        if (n.length < MIN_LENGTH || n.length > M3DS_ITEM_NAME_MAX) continue;
        if (fit(t, n)) return use(t, n, M3DS_NAMES_FROM_CODE);
    }
    return 0;
}

/* Places to try first: what the name routine uses, what the routines it calls
 * use, the game's list of text blocks, and the Japanese address. */
static void collect(m3ds_items *t) {
    uint8_t code[NAME_CODE_SIZE], called[CALLED_SIZE], list[4 * (TEXT_BLOCKS + 1)];
    int i;
    if (get(t, NAME_CODE, code, sizeof code)) {
        add_literals(t, code, sizeof code, 1);
        for (i = 0; i + 4 <= NAME_CODE_SIZE; i += 2) {
            const uint32_t high = u16_at(code + i), low = u16_at(code + i + 2);
            uint32_t to;
            if ((high & 0xF800) != 0xF000 || (low & 0xF800) != 0xF800) continue; /* not a call */
            to = (high & 0x7FF) << 12 | (low & 0x7FF) << 1;
            if (to & 0x400000) to |= 0xFF800000u;
            to += NAME_CODE + (uint32_t)i + 4;
            if (t->calls < M3DS_NAME_CALLS) t->call[t->calls++] = to;
            if (get(t, to & ~3u, called, sizeof called)) add_literals(t, called, sizeof called, 0);
        }
    }
    if (get(t, TEXT_LIST, list, sizeof list))
        for (i = 0; i <= TEXT_BLOCKS; ++i) {
            const uint32_t w = u32_at(list + 4 * i);
            add(t, w, 0);
            if (w && w < ROM_END - TEXT_LIST) add(t, TEXT_LIST + w, 0);
        }
    add(t, NAMES_JP, 0);
}

static int try_place(m3ds_items *t, int i) {
    table n;
    if (!best_at(t, t->place[i], &n)) return 0;
    t->fits |= (uint64_t)1 << i;
    return ((t->sure >> i & 1) || english(t, n)) && use(t, n, M3DS_NAMES_FROM_CODE);
}

/* Last way, for English: find a known name anywhere in the ROM, then the table
 * around it. Item data tells which entry is number 0. */
static int around(m3ds_items *t, uint32_t word, int size) {
    table n = {0, 0, 0, 0}, best = {0, 0, 0, 0};
    int id, most = 0, ties = 0;
    n.size = size;
    for (n.length = MIN_LENGTH; n.length <= M3DS_ITEM_NAME_MAX; ++n.length)
        for (id = 1; id < M3DS_ITEMS; ++id) {
            m3ds_item item;
            int score;
            if (!m3ds_items_get(t, id, &item) || item.type != known[0].type) continue;
            n.at = word - (uint32_t)(id * n.length * size);
            if (!fit(t, n) || !(score = english(t, n))) continue;
            if (score > most) { most = score; best = n; ties = 0; }
            else ties += score == most;
        }
    return most && !ties && use(t, best, M3DS_NAMES_FROM_WORDS); /* a wrong name is worse than none */
}

static int from_words(m3ds_items *t) {
    static uint8_t chunk[CHUNK + OVERLAP];
    const uint32_t left = ROM_END - t->scan_at, bytes = left < sizeof chunk ? left : (uint32_t)sizeof chunk;
    uint32_t at;
    int i, k, size;
    if (!get(t, t->scan_at, chunk, bytes)) { t->scan_at = ROM_END; return 0; }
    for (at = 0; at < CHUNK && at + OVERLAP <= bytes; ++at)
        for (k = 0; k < (int)ANCHORS; ++k) { /* both are food */
            const char *word = known[k].name;
            if (chunk[at] != word[0] - ' ') continue;
            size = chunk[at + 1] ? 1 : 2;
            if (size == 2 && (at & 1)) continue;
            for (i = 1; word[i] && letter(chunk + at + i * size, size) == (uint32_t)(word[i] - ' '); ++i) {}
            if (word[i]) continue;
            if (t->words < M3DS_NAME_WORDS) t->word[t->words] = t->scan_at + at;
            if (t->words < 0xFFFF) ++t->words;
            if (around(t, t->scan_at + at, size)) return 1;
        }
    t->scan_at += CHUNK;
    return 0;
}

int m3ds_items_get(const m3ds_items *t, int id, m3ds_item *item) {
    uint8_t raw[ENTRY_SIZE];
    if (!t->usable || id <= 0 || id >= M3DS_ITEMS ||
        !get(t, ITEM_DATA + (uint32_t)id * ENTRY_SIZE, raw, sizeof raw))
        return 0;
    item->type = raw[4];
    item->wearers = u32_at(raw + 0x0C);
    item->hp = (int16_t)u16_at(raw + 0x10);
    item->pp = (int16_t)u16_at(raw + 0x14);
    item->offense = (int8_t)raw[0x18];
    item->defense = (int8_t)raw[0x19];
    item->iq = (int8_t)raw[0x1A];
    item->speed = (int8_t)raw[0x1B];
    item->kindness = (int8_t)raw[0x1C];
    item->can_toss = raw[0x08] != 0;
    item->used_up = raw[0x6A] == 1;
    item->effect = raw[0x40]; /* a word, 8 at most */
    item->target = raw[0x48];
    item->least = (uint16_t)u16_at(raw + 0x4E);
    item->most = (uint16_t)u16_at(raw + 0x50);
    item->ailment = raw[0x52];
    item->causes = raw[0x54];
    return 1;
}

int m3ds_items_name(const m3ds_items *t, int id, uint16_t code[M3DS_ITEM_NAME_MAX]) {
    int n;
    table names;
    if (!t->name_table || id <= 0 || id >= M3DS_ITEMS) return 0;
    names.at = t->name_table;
    names.length = t->name_length;
    names.size = t->letter_size;
    names.loose = t->loose;
    n = entry(t, names, id, code);
    return n > 0 ? n : 0;
}

static uint32_t entry_of(const m3ds_items *t, uint32_t list, uint32_t i) { return m3ds_list_entry(&t->memory, list, i); }

/* How many numbers follow a control code. */
static int parts_of(const m3ds_items *t, uint32_t code) {
    uint8_t raw[4];
    int i;
    for (i = 0; i < 64 && get(t, TEXT_PARTS + 4u * (uint32_t)i, raw, 4) && u16_at(raw + 2) != 0xFFFF; ++i)
        if (u16_at(raw + 2) == code) return (int)(u16_at(raw) & 15);
    return 0;
}

/* Names the player typed in: a place and a length in gSave, by control code. */
static int typed_name(const m3ds_items *t, uint32_t code, uint16_t *out, int room) {
    static const struct { uint16_t at; uint8_t length; } name[] = {{0x682, 9}, {0x6A2, 9}, {0x6B4, 9}, {0x6C6, 9}, {0x6D8, 16}};
    uint8_t raw[32];
    int i;
    if (code < 0xFF44 || code > 0xFF48 || !get(t, SAVE + name[code - 0xFF44].at, raw, 2u * name[code - 0xFF44].length)) return 0;
    for (i = 0; i < name[code - 0xFF44].length && i < room && u16_at(raw + 2 * i) < FONT_CODES; ++i) out[i] = (uint16_t)u16_at(raw + 2 * i);
    return i;
}

/* The small picture with this number, with the tiles and colors the menu has. */
static int read_sign(const m3ds_items *t, uint32_t number, m3ds_sign *sign) {
    m3ds_tiles tiles[2] = {{0x180, 0x380, 0, 0}, {0x380, 0x400, 0, 1}};
    m3ds_colors colors[2] = {{5, 14, 0}, {15, 16, 0}}; /* the first ones go with the window color */
    uint8_t flavor = 0;
    sign->w = sign->h = 0;
    if (number >= SIGNS) return 0;
    if (!get(t, FLAVOR, &flavor, 1) || flavor > 6) flavor = 0;
    tiles[0].from = entry_of(t, MENU_DATA, MENU_TILES);
    tiles[1].from = entry_of(t, MENU_DATA, MENU_TILES_MORE);
    colors[0].from = entry_of(t, MENU_DATA, MENU_COLORS + flavor);
    colors[1].from = entry_of(t, MENU_DATA, MENU_COLORS_LAST);
    return m3ds_sign_read(&t->memory, SIGN_SPRITES + 20u * number, tiles, 2, colors, 2, sign);
}

static int empty_letter(const m3ds_items *t, uint32_t code) {
    static const uint8_t none[32];
    uint8_t raw[32];
    return code < FONT_CODES && get(t, FONT + 32 * code, raw, sizeof raw) && !memcmp(raw, none, sizeof none);
}

/* Keeps the last picture's place, if there is a picture for it, and takes away brackets with nothing in them. */
static int tidy(const m3ds_items *t, uint16_t *code, int count, int keep) {
    int i, n = 0, at = -1;
    for (i = 0; i < count; ++i)
        if (code[i] == M3DS_SIGN) at = i;
    for (i = 0; i < count; ++i) {
        if (code[i] == M3DS_SIGN && (i != at || !keep)) continue;
        if (code[i] == ')' - ' ' && n && code[n - 1] == '(' - ' ') {
            --n;
            if (n && empty_letter(t, code[n - 1])) --n;
            continue;
        }
        code[n++] = code[i];
    }
    return n;
}

/* Returns the letters, or -1 when this is no text. Line ends become spaces: the
 * second screen breaks lines by itself. `sign` gets the last small picture's number,
 * or stays as it is. */
static int read_text(const m3ds_items *t, uint32_t at, uint16_t code[M3DS_ITEM_TEXT_MAX], int *sign, uint16_t other[M3DS_OTHER_CODES]) {
    int n = 0, i;
    for (i = 0; i < 2 * M3DS_ITEM_TEXT_MAX; ++i, at += 2) {
        uint8_t raw[2];
        uint32_t c;
        if (!get(t, at, raw, 2)) return -1;
        c = u16_at(raw);
        if (c == 0xFFFF) {
            while (n && !code[n - 1]) --n;
            return n;
        }
        if (c < FONT_CODES || c == 0xFF00 || c == 0xFF01) {
            const uint16_t l = (uint16_t)(c < FONT_CODES ? c : 0);
            if (n < M3DS_ITEM_TEXT_MAX && (l || (n && code[n - 1]))) code[n++] = l;
        } else if (c > 0xFF00) {
            const int typed = typed_name(t, c, code + n, M3DS_ITEM_TEXT_MAX - n);
            n += typed;
            if (c == SIGN_CODE) {
                if (n < M3DS_ITEM_TEXT_MAX && get(t, at + 2, raw, 2)) *sign = (int)u16_at(raw), code[n++] = M3DS_SIGN;
            } else if (other && !typed) {
                int k;
                for (k = 0; k < M3DS_OTHER_CODES - 1 && other[k] && other[k] != c; ++k) {}
                if (!other[k]) other[k] = (uint16_t)c;
            }
            at += 2u * (uint32_t)parts_of(t, c);
        } else return -1;
    }
    return -1;
}

static int text_of(const m3ds_items *t, int id, uint16_t code[M3DS_ITEM_TEXT_MAX], int *sign, uint16_t *other) {
    uint8_t raw[2];
    return get(t, t->text_offsets + 2u * (uint32_t)id, raw, 2) ? read_text(t, t->texts + u16_at(raw), code, sign, other) : -1;
}

/* Descriptions sit in the text list that led to the names. All of them must read
 * as text, except for a few. */
static void find_texts(m3ds_items *t) {
    uint16_t code[M3DS_ITEM_TEXT_MAX];
    m3ds_sign picture;
    int id, good = 0, bad = 0;
    if (!t->text_list) return;
    t->text_offsets = entry_of(t, t->text_list, ITEM_TEXT_AT);
    t->texts = entry_of(t, t->text_list, ITEM_TEXT);
    for (id = 1; id < M3DS_ITEMS && t->text_offsets && t->texts; ++id) {
        int sign = -1;
        const int n = text_of(t, id, code, &sign, t->other_code);
        if (n > 0 && sign >= 0) {
            ++t->signs;
            t->signs_lost += !read_sign(t, (uint32_t)sign, &picture);
        }
        good += n > 0;
        bad += n < 0;
    }
    if (good < MIN_FILLED || bad > MAX_MISFITS) t->text_offsets = t->texts = 0;
}

int m3ds_items_text(const m3ds_items *t, int id, uint16_t code[M3DS_ITEM_TEXT_MAX], m3ds_sign *sign) {
    int n, number = -1;
    sign->w = sign->h = 0;
    if (!t->texts || id <= 0 || id >= M3DS_ITEMS) return 0;
    n = text_of(t, id, code, &number, 0);
    if (n <= 0) return 0;
    return tidy(t, code, n, number >= 0 && read_sign(t, (uint32_t)number, sign));
}

int m3ds_items_icon(const m3ds_items *t, int id, uint8_t pixel[M3DS_ICON * M3DS_ICON], uint16_t color[16]) {
    uint8_t raw[ICON_BYTES];
    int i, any = 0;
    if (!t->icons || id <= 0 || id >= M3DS_ITEMS) return 0;
    if (!get(t, t->icon_info + 12u * (uint32_t)(ICON_SPRITE + id), raw, 2) ||
        !get(t, t->icon_colors + 32u * (raw[1] & 15u), raw, 32))
        return 0;
    for (i = 0; i < 16; ++i) color[i] = (uint16_t)u16_at(raw + 2 * i);
    if (!get(t, t->icons + ICON_BYTES * (uint32_t)id, raw, sizeof raw)) return 0;
    for (i = 0; i < M3DS_ICON * M3DS_ICON; ++i) { /* 3x3 tiles, 4 bits a pixel */
        const int x = i % M3DS_ICON, y = i / M3DS_ICON;
        const int at = (y / 8 * 3 + x / 8) * 32 + (y & 7) * 4 + (x & 7) / 2;
        pixel[i] = (raw[at] >> ((x & 1) * 4)) & 15;
        any |= pixel[i];
    }
    return any != 0;
}

void m3ds_items_init(m3ds_items *t, m3ds_memory memory) {
    int i;
    memset(t, 0, sizeof *t);
    t->memory = memory;
    t->scan_at = ROM;
    /* Every entry starts with its own number and has a known type. */
    for (i = 0; i < M3DS_ITEMS; ++i) {
        uint8_t raw[8];
        if (!get(t, ITEM_DATA + (uint32_t)i * ENTRY_SIZE, raw, sizeof raw) || u32_at(raw) != (uint32_t)i ||
            u32_at(raw + 4) >= M3DS_ITEM_TYPES) {
            t->names = M3DS_NAMES_NOT_FOUND;
            return;
        }
    }
    t->usable = 1;
    t->icons = entry_of(t, ICONS, ICON_ENTRY);
    t->icon_info = entry_of(t, ICON_INFO, 0);
    t->icon_colors = entry_of(t, ICON_COLORS, 0);
    if (!t->icon_info || !t->icon_colors) t->icons = 0;
    collect(t);
}

int m3ds_items_frame(m3ds_items *t) {
    if (t->names != M3DS_NAMES_SEARCHING) return 0;
    /* One place per frame, so that no frame gets long. */
    if (!t->tried && as_the_game(t)) { find_texts(t); return 1; }
    if (t->tried < t->places) return try_place(t, t->tried++);
    if (from_words(t)) return 1;
    if (t->scan_at >= ROM_END) t->names = M3DS_NAMES_NOT_FOUND;
    return 0;
}
