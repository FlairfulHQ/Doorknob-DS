/* Tests the shared second screen against made-up memory. The font and window
 * are simple shapes made here; nothing comes from a game.
 *
 * Usage: second_screen_test [dump-directory]   (writes .ppm pictures) */
#include "m3ds_battle.h"
#include "m3ds_story.h"
#include "m3ds_core.h"
#include "m3ds_sprite.h"
#include "m3ds_sound.h"
#include "m3ds_view.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LIVE = 0x5400, COPY = 0x20000, PARTY = 0x4860, CHAPTER_1 = PARTY + 0x381, TOTALS = 0xD818, SEARCH_FRAMES = 300 };

static uint8_t ewram[0x40000], io[0x132], vram[0x18000], palette[0x200];
static m3ds_map map;
static uint8_t rom_font[0x100 * 32], rom_menu[4 + 35 * 36 + 8], rom_palette[42 * 32];

static uint8_t iwram[0x8000];
static int read_fake(void *context, uint32_t a, void *out, uint32_t n) {
    const struct { uint32_t start, size; const uint8_t *data; } part[] = {
        {0x02000000u, sizeof ewram, ewram}, {0x03000000u, sizeof iwram, iwram}, {0x04000000u, sizeof io, io},
        {0x05000000u, sizeof palette, palette}, {0x06000000u, sizeof vram, vram},
        {0x080000ACu, 4, (const uint8_t *)"A3UJ"}, {0x08CE39F8u, sizeof rom_font, rom_font},
        {0x09B90140u, sizeof rom_menu, rom_menu}, {0x09B90824u, sizeof rom_palette, rom_palette}};
    size_t i;
    (void)context;
    for (i = 0; i < sizeof part / sizeof *part; ++i)
        if (a >= part[i].start && a - part[i].start + (uint64_t)n <= part[i].size) {
            memcpy(out, part[i].data + (a - part[i].start), n);
            return 1;
        }
    return 0;
}
static const m3ds_memory memory = {read_fake, 0};

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, unsigned v) { put16(p, v); put16(p + 2, v >> 16); }

static void character(int at, int id, const char *name, int level, int hp, int max_hp, int pp, int max_pp) {
    uint8_t *b = ewram + at + (id - 1) * M3DS_BLOCK_SIZE;
    int i;
    memset(b, 0, M3DS_BLOCK_SIZE);
    for (i = 0; i < 8; ++i) put16(b + 2 + 2 * i, *name ? (unsigned)(*name++ - ' ') : 0xFFFFu);
    b[0] = (uint8_t)id;
    b[0x12] = (uint8_t)level;
    put32(b + 0x14, (unsigned)level * 1000u);
    put32(b + 0x18, (unsigned)hp);
    put16(b + 0x1C, (unsigned)pp);
    put32(b + 0x20, (unsigned)max_hp);
    put16(b + 0x24, (unsigned)max_pp);
    b[0x28] = 41; b[0x29] = 52; b[0x2A] = 63; b[0x2B] = 74;
}

static uint8_t *block(int id) { return ewram + LIVE + (id - 1) * M3DS_BLOCK_SIZE; }
static void field(void) { put16(io, 0x0F00); put16(io + 0x0A, 0x0101); put16(io + 0x0C, 0x0202); put16(io + 0x0E, 0x0303); }
static void battle(void) { put16(io, 0x0F00); put16(io + 0x0C, 29 << 8); put16(io + 0x0E, 28 << 8); }
static void menu(void) { put16(io, 0x0100); }

static void game(int at) {
    int id;
    for (id = 1; id <= M3DS_CHARACTERS; ++id) character(at, id, "Someone", id, 10 + id, 20 + id, 0, 0);
    character(at, 2, "Hero", 34, 210, 245, 88, 120);
    character(at, 3, "WWWWWWWW", 31, 999, 999, 0, 0);
    character(at, 4, "Psi", 33, 0, 160, 145, 151);
    character(at, 5, "Dog", 32, 7, 201, 0, 0);
}

static void fresh(void) {
    memset(ewram, 0, sizeof ewram);
    field();
    game(LIVE);
    memcpy(ewram + PARTY, "\2\3\4\5\0", 5);
    ewram[CHAPTER_1] = 0xFF; /* well past the start */
    put32(ewram + 0x2014, 0x02010000u); /* so that battle settings mean a battle */
    put16(io + 0x130, 0x3FF);
}

static void run(m3ds_core *c, int frames) { while (frames--) m3ds_core_frame(c, 0); }

static void make_rom(void) {
    int i, y, k;
    /* Letters: an outlined box as wide as the real letter roughly is. */
    for (i = 1; i < 0x100; ++i) {
        const char ch = (char)(i + ' ');
        const int width = i < 95 && strchr("Iil.!tj'", ch) ? 3 : i < 95 && strchr("MWmw", ch) ? 11 : 8;
        for (y = 3; y < 13; ++y) {
            unsigned row = y == 3 || y == 12 ? (0xFFFFu << (16 - width)) & 0xFFFFu : 0x8000u | (0x8000u >> (width - 1));
            rom_font[i * 32 + (y >> 3) * 16 + (y & 7)] = (uint8_t)(row >> 8);
            rom_font[i * 32 + (y >> 3) * 16 + (y & 7) + 8] = (uint8_t)row;
        }
    }
    /* LZ77 of flat tiles: fill 1, borders 2; one literal, then copies of it. */
    {
        uint8_t *p = rom_menu + 4;
        put32(rom_menu, 0x10u | (35u * 32u) << 8);
        for (i = 0; i < 35; ++i) {
            const uint8_t v = i == 25 ? 0x11 : 0x22;
            *p++ = 0x60; *p++ = v;          /* one literal */
            *p++ = 15 << 4; *p++ = 0;       /* 18 more, from 1 back */
            *p++ = 5 << 4; *p++ = 0;        /* 8 more */
            for (k = 0; k < 5; ++k) *p++ = v;
        }
    }
    for (i = 0; i < 42; ++i) { put16(rom_palette + i * 32 + 2, 0x2000u + 0x0421u * (unsigned)(i % 7)); put16(rom_palette + i * 32 + 4, 0x7FFF); }
}

static void dump(const char *dir, const char *name, const uint16_t *px) {
    char path[512];
    FILE *f;
    int i;
    if (!dir) return;
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    f = fopen(path, "wb");
    assert(f);
    fprintf(f, "P6 %d %d 255\n", M3DS_WIDTH, M3DS_HEIGHT);
    for (i = 0; i < M3DS_WIDTH * M3DS_HEIGHT; ++i) {
        fputc((px[i] >> 11) * 255 / 31, f);
        fputc(((px[i] >> 5) & 63) * 255 / 63, f);
        fputc((px[i] & 31) * 255 / 31, f);
    }
    fclose(f);
}

static void test_finding(void) {
    m3ds_core c;
    m3ds_core_init(&c, memory);

    fresh();
    memset(ewram + LIVE, 0, 13 * M3DS_BLOCK_SIZE); /* title screen */
    run(&c, SEARCH_FRAMES);
    assert(!c.blocks && c.snapshot.status == M3DS_NO_DATA);

    fresh();
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.blocks == 0x02000000u + LIVE && c.matches == 1);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.count == 4);
    assert(c.snapshot.member[0].character == 2 && c.snapshot.member[0].level == 34);
    assert(c.snapshot.member[0].hp == 210 && c.snapshot.member[0].max_hp == 245);
    assert(c.snapshot.member[0].pp == 88 && c.snapshot.member[0].max_pp == 120);
    assert(c.snapshot.member[0].experience == 34000 && c.snapshot.member[0].name_length == 4);
    assert(c.snapshot.member[0].offense == 41 && c.snapshot.member[0].speed == 74);

    /* Two copies and no way to tell which is live: show nothing. */
    fresh();
    game(COPY);
    m3ds_core_reset(&c);
    run(&c, 2 * SEARCH_FRAMES);
    assert(!c.blocks && c.snapshot.status == M3DS_NO_DATA);

    /* A copy beside the expected place: the expected place wins. */
    fresh();
    memset(ewram + LIVE, 0, 13 * M3DS_BLOCK_SIZE);
    game(0x417C);
    game(COPY);
    memcpy(ewram + PARTY, "\2\3\4\5\0", 5);
    m3ds_core_reset(&c);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.blocks == 0x02000000u + 0x417C);

    /* It is found at once, also with HP above the block's own maximum, below 0 or
     * with odd PP: the maximum there is without equipment. */
    character(0x417C, 2, "Hero", 34, 300, 245, 88, 20);
    m3ds_core_reset(&c);
    run(&c, 60);
    assert(c.blocks == 0x02000000u + 0x417C && c.snapshot.status == M3DS_LIVE && c.snapshot.member[0].hp == 300);
    put32(ewram + 0x417C + M3DS_BLOCK_SIZE + 0x18, 0xFFFFFFF0u);
    run(&c, 1);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.member[0].hp == 0);
    character(0x417C, 2, "Hero", 34, 300, 245, 88, 120);

    /* The totals the game keeps, with what the equipment adds. */
    put32(ewram + TOTALS, 305); put32(ewram + TOTALS + 4, 60);
    put16(ewram + TOTALS + 0x0C, 130);
    put16(ewram + TOTALS + 0x12, 141); put16(ewram + TOTALS + 0x14, 100);
    put16(ewram + TOTALS + 0x18, 255); put16(ewram + TOTALS + 0x1A, 250);
    put16(ewram + TOTALS + 0x1E, 0); put16(ewram + TOTALS + 0x20, (unsigned)-90 & 0xFFFFu);
    put16(ewram + TOTALS + 0x24, 74);
    run(&c, 1);
    assert(c.snapshot.member[0].max_hp == 305 && c.snapshot.member[0].max_pp == 130);
    assert(c.snapshot.member[0].offense == 141 && c.snapshot.member[0].defense == 255);
    assert(c.snapshot.member[0].iq == 0 && c.snapshot.member[0].speed == 74);
    put16(ewram + TOTALS + 0x24, 75); /* a wrong sum: not these numbers, or not yet */
    run(&c, 1);
    assert(c.snapshot.member[0].max_hp == 245 && c.snapshot.member[0].offense == 41 && c.snapshot.member[0].speed == 74);
    memset(ewram + TOTALS, 0, 0x30);

    /* Guests without stats are skipped; nonsense is dropped, then searched again. */
    memcpy(ewram + PARTY, "\2\16\0\0\0", 5);
    run(&c, 1);
    assert(c.snapshot.count == 1);
    memcpy(ewram + PARTY, "\2\2\0\0\0", 5);
    run(&c, 60);
    assert(c.snapshot.count == 1);
    run(&c, 60);
    assert(c.snapshot.status == M3DS_NO_DATA && !c.blocks);
}

static void test_battle_hides_hp(void) {
    m3ds_core c;
    int i;
    fresh();
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.snapshot.status == M3DS_LIVE);

    battle();
    run(&c, 1);
    assert(c.snapshot.status == M3DS_HIDDEN);
    character(LIVE, 2, "Hero", 34, 1, 245, 88, 120); /* fatal damage, still rolling */
    for (i = 0; i < 400; ++i) {
        /* Effects flick through other screen settings, even field-like ones. */
        if (i % 50 < 25) battle(); else if (i % 50 < 40) menu(); else field();
        run(&c, 1);
        assert(c.snapshot.status == M3DS_HIDDEN && c.snapshot.member[0].hp == 0 && c.snapshot.member[0].pp == 0);
    }
    field();
    run(&c, 60);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.member[0].hp == 1);

    /* Battle settings without a battle: HP stays hidden, but it is no battle. */
    assert(!c.snapshot.battle);
    put32(ewram + 0x2014, 0);
    battle();
    run(&c, 5);
    assert(c.snapshot.status == M3DS_HIDDEN && !c.snapshot.battle);
    put32(ewram + 0x2014, 0x02010000u);
    run(&c, 1);
    assert(c.snapshot.battle);
    field();
    run(&c, 60);

    /* A menu keeps the last values, and the field brings new ones at once. */
    menu();
    character(LIVE, 2, "Hero", 34, 245, 245, 88, 120);
    run(&c, 30);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.member[0].hp == 1);
    field();
    run(&c, 1);
    assert(c.snapshot.member[0].hp == 245);
}

/* The game's memory must be the same after any amount of second screen. */
static void test_reads_only(void) {
    static uint8_t before[sizeof ewram];
    m3ds_core c;
    fresh();
    memcpy(before, ewram, sizeof ewram);
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(memcmp(before, ewram, sizeof ewram) == 0);
}

static void test_view(const char *dir) {
    /* Guard rows and columns catch drawing outside the picture. */
    enum { STRIDE = M3DS_WIDTH + 16, ROWS = M3DS_HEIGHT + 16 };
    static uint16_t guarded[STRIDE * ROWS], a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_core c;
    m3ds_view v;
    uint8_t saved[32];
    int x, y, i;
    fresh();
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(m3ds_view_init(&v, memory) && v.tiles[25 * 32] == 0x11 && v.tiles[34 * 32 + 31] == 0x22);

    for (i = 0; i < 2; ++i) {
        v.page = (uint8_t)i;
        v.character = 3; /* the widest name */
        for (x = 0; x < STRIDE * ROWS; ++x) guarded[x] = 0xBEEF;
        m3ds_view_draw(&v, &c.snapshot, guarded + 8 * STRIDE + 8, STRIDE);
        for (y = 0; y < ROWS; ++y)
            for (x = 0; x < STRIDE; ++x)
                if (x < 8 || y < 8 || x >= 8 + M3DS_WIDTH || y >= 8 + M3DS_HEIGHT)
                    assert(guarded[y * STRIDE + x] == 0xBEEF);
    }
    v.page = M3DS_PAGE_PARTY;
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "party", a);

    /* Hidden HP leaves no trace in the picture. */
    battle();
    run(&c, 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    character(LIVE, 2, "Hero", 34, 3, 245, 5, 120);
    run(&c, 100);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a) == 0);
    dump(dir, "battle", a);
    field();
    run(&c, 60);

    /* Tap opens, tap closes; sliding off, cancelling and outside do nothing. */
    assert(m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 260, 70) && v.pressed == 1);
    assert(m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 260, 70));
    assert(v.page == M3DS_PAGE_MEMBER && v.character == 3);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "member", a);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 5, 5);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 300, 200);
    assert(v.page == M3DS_PAGE_PARTY);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 260, 70);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 100, 200);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 260, 70);
    assert(v.page == M3DS_PAGE_PARTY && v.pressed == -1);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 260, 70);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_CANCEL, 260, 70);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 260, 70);
    assert(v.page == M3DS_PAGE_PARTY);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, -5, 70);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, -5, 70);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 100, 1000);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 100, 1000);
    assert(v.page == M3DS_PAGE_PARTY);

    /* The open character leaves the party: back to the list, not garbage. */
    v.page = M3DS_PAGE_MEMBER;
    v.character = 3;
    memcpy(ewram + PARTY, "\2\0\0\0\0", 5);
    run(&c, 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    v.page = M3DS_PAGE_PARTY;
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a) == 0);

    /* The windows follow the colour the player chose, at once. */
    ewram[PARTY + 0x81E] = 4;
    put16(rom_palette + 4 * 6 * 32 + 2, 0x001F);
    assert(m3ds_view_frame(&v, &c.snapshot) && v.flavor == 4 && v.palette[1] == 0xF800 && v.rhythm.colors.back == 0xF800);
    assert(!m3ds_view_frame(&v, &c.snapshot));
    ewram[PARTY + 0x81E] = 200;
    assert(m3ds_view_frame(&v, &c.snapshot) && v.flavor == 0);

    /* A font whose 'I' is as wide as 'M' is not our alphabet. */
    memcpy(saved, rom_font + ('I' - ' ') * 32, 32);
    memcpy(rom_font + ('I' - ' ') * 32, rom_font + ('M' - ' ') * 32, 32);
    assert(!m3ds_view_init(&v, memory) && !v.ready);
    memcpy(rom_font + ('I' - ' ') * 32, saved, 32);
}

/* A made-up map: 48x32 cells, every cell a different mix of tiles, flips and
 * palettes, shown through the background ring the way the game does it. */
enum { MW = 48, MH = 32, L1 = 0x30000, L2 = L1 + MW * MH * 2, DEFS = 0x3A000 };

static unsigned cell_of(int layer, int x, int y) {
    if (layer == 1 && (x + y) % 5) return 0x3FF; /* mostly empty upper layer */
    return (unsigned)((x * 7 + y * 13 + layer) % 200 + 1) | (unsigned)((x + y) % 16) << 10 | (unsigned)((x * y) % 4) << 14;
}

/* What the game would put in VRAM, worked out here on its own, 8 pixels at a time. */
static unsigned entry_of(int layer, int tx, int ty) {
    unsigned cell, tile, part;
    int qx = tx & 1, qy = ty & 1;
    if (tx < 0 || ty < 0 || tx >= 2 * MW || ty >= 2 * MH) return 0;
    cell = cell_of(layer, tx / 2, ty / 2);
    tile = cell & 0x3FF;
    if (tile >= 0x300) return 0;
    if (cell & 0x4000) qx = !qx;
    if (cell & 0x8000) qy = !qy;
    part = ewram[DEFS + tile * 8 + 4 + (unsigned)(qy * 2 + qx)];
    return (tile / 64 * 64 + (part & 63)) | (((part & 0x40) != 0) != ((cell & 0x4000) != 0) ? 0x400u : 0) |
           (((part & 0x80) != 0) != ((cell & 0x8000) != 0) ? 0x800u : 0) | ((cell >> 10) & 15) << 12;
}

static void camera_to(int cx, int cy) {
    int bg, x, y;
    put16(ewram + 0x1004, (unsigned)cx);
    put16(ewram + 0x1006, (unsigned)cy);
    for (bg = 2; bg <= 3; ++bg) {
        put16(io + 0x10 + 4 * bg, (unsigned)cx & 0x1FF);
        put16(io + 0x12 + 4 * bg, (unsigned)cy & 0x1FF);
        for (y = 0; y < 21; ++y)
            for (x = 0; x < 31; ++x) {
                const int tx = (cx >> 3) + x, ty = (cy >> 3) + y;
                put16(vram + (bg == 2 ? 20 : 21) * 0x800 + ((ty & 31) * 32 + (tx & 31)) * 2, entry_of(bg - 1, tx, ty));
            }
    }
}

static void load_map(int id) {
    int i, x, y, layer;
    unsigned random = 12345;
    fresh();
    memset(io, 0, sizeof io);
    put16(io, 0x0C00);
    put16(io + 0x0A, 0x1601);
    put16(io + 0x0C, 0x1402);
    put16(io + 0x0E, 0x1503);
    for (i = 0; i < 0xA000; ++i) { random = random * 1103515245u + 12345u; vram[i] = (uint8_t)(random >> 16); }
    for (i = 0; i < 256; ++i) put16(palette + 2 * i, (unsigned)(i * 0x1357 + 0x2108) & 0x7FFF);
    for (i = 0; i < 0x300; ++i) {
        put16(ewram + DEFS + i * 8 + 2, 15);
        for (x = 0; x < 4; ++x) ewram[DEFS + i * 8 + 4 + x] = (uint8_t)(i * 5 + x * 67 + 1);
    }
    for (layer = 1; layer <= 2; ++layer)
        for (y = 0; y < MH; ++y)
            for (x = 0; x < MW; ++x) put16(ewram + (layer == 1 ? L1 : L2) + (y * MW + x) * 2, cell_of(layer, x, y));
    put32(ewram + 0x5C5C, 0);
    put32(ewram + 0x5C60, 0x02000000u + L1);
    put32(ewram + 0x5C64, 0x02000000u + L2);
    put32(ewram + 0x9C88, 0x02000000u + DEFS);
    ewram[0x5C1C + 4] = 2 | 1 << 3; /* 3 x 2 blocks of 256 pixels */
    ewram[0x5C11] = 0;
    put16(ewram + 0xC3AC, (unsigned)id);
    camera_to(100, 60);
}

static void walk(int frames) { while (frames--) m3ds_map_frame(&map, M3DS_SCENE_FIELD); }

static void test_map(void) {
    static uint8_t before[sizeof ewram];
    int i;
    load_map(7);
    memcpy(before, ewram, sizeof ewram);
    m3ds_map_init(&map, memory);
    walk(20);
    assert(map.valid && !map.live && map.id == 7 && map.width == MW && map.height == MH && map.layers == 6);
    walk(60); /* faded in */
    assert(map.live && map.camera_x == 100 && map.camera_y == 60);
    assert(memcmp(ewram, before, sizeof ewram) == 0); /* reads only */
    camera_to(528, 352);
    walk(1);
    assert(map.live && map.camera_x == 528 && map.camera_y == 352);

    /* Fades and spotlights: the player may not be in control. */
    put16(io + 0x50, 0x00FF);
    io[0x54] = 16;
    walk(100);
    assert(!map.live);
    put16(io + 0x50, 0);
    io[0x54] = 0;
    walk(100);
    assert(map.live);

    /* A battle keeps the map, a new one replaces it. */
    m3ds_map_frame(&map, M3DS_SCENE_BATTLE);
    assert(!map.live && map.valid && map.id == 7);
    load_map(8);
    walk(1);
    assert(map.valid && !map.live && map.id == 8);

    /* A map that does not explain the screen is not taken. */
    for (i = 0; i < MW * MH; ++i) ewram[L2 + 2 * i] ^= 0x55;
    m3ds_map_init(&map, memory);
    walk(200);
    assert(!map.valid);

    /* Broken pointers must not read outside memory. */
    load_map(7);
    for (i = 0; i < 100; ++i) {
        put32(ewram + 0x5C60, 0x02000000u + (unsigned)(i * 1311) % 0x40000u);
        put32(ewram + 0x5C64, 0x02000000u + (unsigned)(i * 7177) % 0x40000u);
        walk(17);
    }
}

/* Items: a whole made-up ROM, because the name search walks through it. */
enum { NAMES_AT = 0x01A21000, LENGTH = 21, ITEM_DATA_AT = 0xE5108, NAME_CODE_AT = 0x64980 };
static uint8_t *rom;

static int read_rom(void *context, uint32_t a, void *out, uint32_t n) {
    if (read_fake(context, a, out, n)) return 1;
    if (a < 0x08000000u || a - 0x08000000u + (uint64_t)n > 0x02000000u) return 0;
    memcpy(out, rom + (a - 0x08000000u), n);
    return 1;
}
static const m3ds_memory rom_memory = {read_rom, 0};

static void item(int id, const char *name, int type, int offense, int defense) {
    uint8_t *data = rom + ITEM_DATA_AT + id * 0x6C, *text = rom + NAMES_AT + id * LENGTH * 2;
    int i;
    put32(data, (unsigned)id);
    put32(data + 4, (unsigned)type);
    data[0x18] = (uint8_t)offense;
    data[0x19] = (uint8_t)defense;
    for (i = 0; i < LENGTH; ++i) put16(text + 2 * i, *name ? (unsigned)(*name++ - ' ') : 0xFFFFu);
}

static void item_rom(int english) {
    int i;
    memset(rom, 0, 0x02000000);
    for (i = 0; i < 256; ++i) {
        char name[40];
        snprintf(name, sizeof name, "Thing %d%s", i, i % 7 ? "" : " with long name");
        item(i, i ? name : "", i >= 180 ? M3DS_KEY_ITEM : i % 8, 0, 0);
    }
    if (!english) return;
    item(1, "Stick", M3DS_WEAPON, 5, 0);
    item(60, "Rough Shirt", M3DS_BODY, 0, 12);
    item(100, "Nut", M3DS_FOOD, 0, 0);
    item(101, "Beef Jerky", M3DS_FOOD, 0, 0);
    item(102, "Nut Bread", M3DS_FOOD, 0, 0);
    put16(rom + ITEM_DATA_AT + 100 * 0x6C + 0x10, 5);
    put16(rom + ITEM_DATA_AT + 101 * 0x6C + 0x10, 60);
    put16(rom + ITEM_DATA_AT + 102 * 0x6C + 0x10, 30);
    item(130, "Antidote", M3DS_MEDICINE, 0, 0);
}

/* A list as the game keeps it: a count, then where each entry is. */
static void list_entry(int list, int i, int at) { put32(rom + list + 4 * (i + 1), (unsigned)(at - list)); }

/* The text list, EXP steps, item pictures and descriptions, all made up. */
enum { TEXT_LIST_AT = 0xD1EE78, TEXTS_AT = 0x1B00000, ICONS_AT = 0x14383E4, LEVELS_AT = 0xD0000 };
static void full_rom(void) {
    static const char *const words = "Made up for this test. It fills a few lines, so that the breaks between them can be seen. It is no item of the game.";
    int i, k, at = 0;
    put32(rom + 0x1D28, 0x08000000u + TEXT_LIST_AT);
    put32(rom + TEXT_LIST_AT, 17);
    list_entry(TEXT_LIST_AT, 2, NAMES_AT - 4);
    list_entry(TEXT_LIST_AT, 3, TEXTS_AT);
    list_entry(TEXT_LIST_AT, 4, TEXTS_AT + 0x200);
    put16(rom + NAMES_AT - 4, LENGTH);
    for (i = 0; i < 256; ++i) { /* two texts, one with a line end and a typed-in name */
        const char *text = i % 2 ? "Short one." : words;
        put16(rom + TEXTS_AT + 2 * i, (unsigned)at);
        for (; *text; ++text, at += 2) put16(rom + TEXTS_AT + 0x200 + at, *text == '.' && i % 2 == 0 ? 0xFF01u : (unsigned)(*text - ' '));
        if (i == 5) { put16(rom + TEXTS_AT + 0x200 + at, 0xFF45); at += 2; }
        put16(rom + TEXTS_AT + 0x200 + at, 0xFFFF);
        at += 2;
        if (at > 0xF000) at = 0;
    }
    put32(rom + ICONS_AT, 1100);
    list_entry(ICONS_AT, 1000, ICONS_AT + 0x2000);
    for (i = 0; i < 256 * 0x120; ++i) rom[ICONS_AT + 0x2000 + i] = i / 32 % 9 == 4 ? 0x22 : 0x11;
    put32(rom + 0x1433D7C, 1);
    list_entry(0x1433D7C, 0, 0x1433D7C + 16);
    for (i = 0; i < 256; ++i) rom[0x1433D7C + 16 + (720 + i) * 12 + 1] = (uint8_t)(0xF0 | (i & 3));
    put32(rom + 0x1A41548, 1);
    list_entry(0x1A41548, 0, 0x1A41548 + 16);
    for (i = 0; i < 4; ++i) {
        put16(rom + 0x1A41548 + 16 + i * 32 + 2, 0x7C00u >> (5 * (i % 3)));
        put16(rom + 0x1A41548 + 16 + i * 32 + 4, 0x7FFF);
    }
    put32(rom + 0x5C1C0, 0x08000000u + LEVELS_AT);
    for (i = 0; i < 16; ++i) {
        put32(rom + LEVELS_AT + i * 400, (unsigned)i);
        for (k = 0; k < 99; ++k) put32(rom + LEVELS_AT + i * 400 + 4 + 4 * k, (unsigned)(k * 5));
    }
}

/* A made-up small picture, 16x16, for the words of item 130: number 4 in plain tiles,
 * number 5 in packed ones made of two halves, number 6 without anything usable. */
enum { MENU_AT = 0x1B8FFC0, SIGNS_AT = 0xC6490, SIGN_TEXT = 0xF800 };
static void small_pictures(int number, const char *before, const char *after) {
    static const char *const art[16] = {
        "................", "....22222222....", "..222222222222..", ".22222222222222.", ".22222222222222.", ".22112222221122.",
        ".21111222211112.", ".21111222211112.", ".22112222221122.", "..222221122222..", "...2222222222...", "....21212121....",
        "....22222222....", ".....222222.....", ".......22.......", "................"};
    uint8_t *text = rom + TEXTS_AT + 0x200 + SIGN_TEXT, *packed = rom + MENU_AT + 0x8000;
    int x, y, i;
    put16(rom + 0x1B8FD84, 1); put16(rom + 0x1B8FD86, 0xFFE1);
    put16(rom + 0x1B8FD88, 0); put16(rom + 0x1B8FD8A, 0xFFFF);
    put32(rom + MENU_AT, 92);
    list_entry(MENU_AT, 25, MENU_AT + 0x3000);
    list_entry(MENU_AT, 26, MENU_AT + 0x8000);
    memset(rom + MENU_AT + 0x3000 + 32 * 8, 0, 128);
    for (y = 0; y < 16; ++y)
        for (x = 0; x < 16; ++x)
            rom[MENU_AT + 0x3000 + 32 * (8 + y / 8 * 2 + x / 8) + (y & 7) * 4 + (x & 7) / 2] |=
                (uint8_t)((art[y][x] == '.' ? 0 : art[y][x] - '0') << (4 * (x & 1)));
    put32(packed, 0x10 | 128 << 8);
    for (i = 0, packed += 4; i < 128; ++i) { /* halves: the left one's tiles, then the right one's */
        static const int from[4] = {0, 2, 1, 3};
        if (i % 8 == 0) *packed++ = 0;
        *packed++ = rom[MENU_AT + 0x3000 + 32 * (8 + from[i / 32]) + i % 32];
    }
    for (i = 0; i < 7; ++i) {
        list_entry(MENU_AT, 28 + i, MENU_AT + 0x2000 + 0x120 * i);
        put16(rom + MENU_AT + 0x2000 + 0x120 * i + 2 * 32 + 2, 0x1084);
        put16(rom + MENU_AT + 0x2000 + 0x120 * i + 2 * 32 + 4, i ? 0x7FFFu : 0x7FDEu);
    }
    for (i = 4; i < 7; ++i) {
        uint8_t *s = rom + SIGNS_AT + 20 * i;
        memset(s, 0, 20);
        put16(s, i == 5 ? 2 : 1);
        put16(s + 2, i == 4 ? 0x188 : i == 5 ? 0x380 : 0x100);
        put16(s + 4, 7);
        s[10] = i == 5 ? 2 : 0;
        s[11] = i == 5 ? 0 : 1;
        if (i == 5) s[6] = 2, s[8] = 8;
    }
    put16(rom + TEXTS_AT + 2 * 130, SIGN_TEXT);
    for (; *before; ++before, text += 2) put16(text, (unsigned)(*before - ' '));
    put16(text, 0xFFE1); put16(text + 2, (unsigned)number); text += 4;
    for (; *after; ++after, text += 2) put16(text, (unsigned)(*after - ' '));
    put16(text, 0xFFFF);
}

/* A made-up character: a head and a body, each one part of 16x16. The body is
 * stored mirrored. Its shape is the second frame of the first animation. */
enum { SHAPES_AT = 0x1A442A4, DOLL_AT = 0x1500000, DOLL_SHAPE_AT = 0x1B80000 };
static void doll(int number, int palette_row) {
    static const char *const art[32] = {
        "................", "................", ".....111111.....", "...1111111111...", "..111111111111..", "..111111111111..",
        ".11122222222111.", ".11222222222211.", ".11222222222211.", ".11223222232211.", "..122322223221..", "..122222222221..",
        "...2222332222...", "....22222222....", "......2222......", "....44444444....", "...4444444444...", "..444444444444..",
        "..445444444544..", "..445444444544..", "..225444444522..", "..225555555522..", "....44444444....", "....55555555....",
        "....55555555....", "....555..555....", "....555..555....", "....555..555....", "....555..555....", "...3333..3333...",
        "...3333..3333...", "................"};
    uint8_t *shape = rom + DOLL_SHAPE_AT;
    int x, y;
    memset(rom + DOLL_AT, 0, 8 * 32);
    for (y = 0; y < 32; ++y)
        for (x = 0; x < 16; ++x) {
            const int v = art[y][y < 16 ? x : 15 - x] == '.' ? 0 : art[y][y < 16 ? x : 15 - x] - '0';
            rom[DOLL_AT + (y / 16 * 4 + (y / 8 & 1) * 2 + x / 8) * 32 + (y & 7) * 4 + (x & 7) / 2] |= (uint8_t)(v << (4 * (x & 1)));
        }
    put16(shape + 2, 16); put16(shape + 4, 48);
    put16(shape + 18, 1); put32(shape + 20, 0x3FF0000); /* frame 0: another tile */
    put16(shape + 26, 2);                                /* frame 1: body behind, head in front */
    shape[28] = (uint8_t)-32; shape[29] = (uint8_t)-8; put16(shape + 30, 1 << 12);
    shape[32] = (uint8_t)-16; shape[33] = (uint8_t)-8; put16(shape + 34, 1 << 12 | 1 << 10 | 4);
    put16(shape + 50, 0);
    put16(shape + 52, 1); shape[54] = 1; shape[55] = 8;
    list_entry(ICONS_AT, number, DOLL_AT);
    put32(rom + SHAPES_AT, 400);
    list_entry(SHAPES_AT, number, DOLL_SHAPE_AT);
    rom[0x1433D7C + 16 + number * 12 + 1] = (uint8_t)palette_row;
    rom[0x1433D7C + 16 + number * 12 + 4] = 8;
    for (x = 0; x < 5; ++x) {
        static const uint16_t color[5] = {0x0C6A, 0x4B1C, 0x0842, 0x0010, 0x3CE7};
        put16(rom + 0x1A41548 + 16 + palette_row * 32 + 2 + 2 * x, x == 3 ? 0x1FU << (5 * (palette_row % 3)) : color[x]);
    }
}

static void test_sprites(void) {
    static m3ds_sprite s;
    const m3ds_memory from = rom_memory;
    int i;
    rom = calloc(1, 0x02000000);
    assert(rom);
    item_rom(1);
    full_rom();
    assert(!m3ds_sprite_get(&from, 3, &s));
    doll(3, 5);
    assert(m3ds_sprite_get(&from, 3, &s) && s.width == 16 && s.height == 32 && s.color[1] == 0x0C6A);
    assert(s.pixel[2 * 16 + 5] == 1 && s.pixel[2 * 16 + 4] == 0 && s.pixel[18 * 16 + 4] == 5 && s.pixel[29 * 16 + 3] == 3);
    assert(!m3ds_sprite_get(&from, 0, &s) && !m3ds_sprite_get(&from, 256, &s) && !m3ds_sprite_get(&from, 4, &s));
    /* Anything else in its place is refused or drawn, but never read out of range. */
    for (i = 0; i < 20000; ++i) {
        const int at = rand() % 60;
        const uint8_t old = rom[DOLL_SHAPE_AT + at];
        rom[DOLL_SHAPE_AT + at] = (uint8_t)(rand() >> 4);
        if (m3ds_sprite_get(&from, 3, &s)) assert(s.width && s.height && s.width <= M3DS_SPRITE_MAX && s.height <= M3DS_SPRITE_MAX);
        if (i % 5) rom[DOLL_SHAPE_AT + at] = old;
    }
    free(rom);
}

static int find_names(m3ds_items *t) {
    int frames = 0;
    m3ds_items_init(t, rom_memory);
    while (t->names == M3DS_NAMES_SEARCHING) { m3ds_items_frame(t); assert(++frames < 4000); }
    return frames;
}

static void expect_name(const m3ds_items *t, int id, const char *want) {
    uint16_t code[M3DS_ITEM_NAME_MAX];
    const int n = m3ds_items_name(t, id, code);
    int i;
    assert(n == (int)strlen(want));
    for (i = 0; i < n; ++i) assert(code[i] == want[i] - ' ');
}

/* The middle of a place in the bag. */
#define CELL(i) 26 + (i) % 4 * 36, 60 + (i) / 4 * 40

/* Nothing is drawn outside the picture, for one to four people. */
static void view_guard(const m3ds_view *v, const m3ds_snapshot *given) {
    enum { STRIDE = M3DS_WIDTH + 16, ROWS = M3DS_HEIGHT + 16 };
    static uint16_t px[STRIDE * ROWS];
    m3ds_snapshot s = *given;
    int i;
    for (; s.count; --s.count) {
        for (i = 0; i < STRIDE * ROWS; ++i) px[i] = 0xBEEF;
        m3ds_view_draw(v, &s, px + 8 * STRIDE + 8, STRIDE);
        for (i = 0; i < STRIDE * ROWS; ++i)
            assert(px[i] == 0xBEEF || (i % STRIDE >= 8 && i % STRIDE < 8 + M3DS_WIDTH && i / STRIDE >= 8 && i / STRIDE < 8 + M3DS_HEIGHT));
    }
}

static void tap(m3ds_view *v, const m3ds_snapshot *s, int x, int y) {
    m3ds_view_touch(v, s, M3DS_TOUCH_DOWN, x, y);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, x, y);
}

static void test_items(const char *dir) {
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_items t;
    m3ds_item info;
    m3ds_core c;
    m3ds_view v;
    uint8_t *hero = ewram + LIVE + M3DS_BLOCK_SIZE, copy[5];
    int i;
    rom = calloc(1, 0x02000000);
    assert(rom);

    /* The routine's address, straight and with a header in front. */
    for (i = 0; i <= 4; i += 4) {
        item_rom(0);
        put16(rom + NAMES_AT - 4, LENGTH);
        put16(rom + NAMES_AT - 2, 256);
        put32(rom + NAME_CODE_AT + 0x28, 0x08000000u + NAMES_AT - (unsigned)i);
        put32(rom + NAME_CODE_AT + 0x24, 0x08000000u + 0x123456); /* and one that is no table */
        assert(find_names(&t) <= 2 && t.names == M3DS_NAMES_FROM_CODE);
        assert(t.name_table == 0x08000000u + NAMES_AT && t.name_length == LENGTH && t.letter_size == 2);
        expect_name(&t, 7, "Thing 7 with long nam"); /* a name that fills its entry */
        expect_name(&t, 255, "Thing 255");
    }
    /* No address: English is found by its words, other languages are not guessed. */
    item_rom(1);
    find_names(&t);
    assert(t.names == M3DS_NAMES_FROM_WORDS && t.name_table == 0x08000000u + NAMES_AT && t.name_length == LENGTH);
    expect_name(&t, 1, "Stick");
    expect_name(&t, 101, "Beef Jerky");
    assert(!m3ds_items_name(&t, 0, a) && !m3ds_items_name(&t, 256, a) && !m3ds_items_name(&t, -1, a));
    assert(m3ds_items_get(&t, 60, &info) && info.type == M3DS_BODY && info.defense == 12);
    assert(!m3ds_items_get(&t, 0, &info) && !m3ds_items_get(&t, 256, &info));
    /* What the game itself does, with leftovers after the end codes. */
    item_rom(0);
    put32(rom + 0x1D28, 0x08D1EE78);
    put32(rom + 0xD1EE78, 17);
    for (i = 0; i < 3; ++i) put32(rom + 0xD1EE7C + 4 * i, i < 2 ? 0x48u + (unsigned)i * 16 : NAMES_AT - 4 - 0xD1EE78);
    put16(rom + NAMES_AT - 4, LENGTH);
    for (i = 1; i < 256; i += 2) put16(rom + NAMES_AT + (i * LENGTH + LENGTH - 1) * 2, 0x33);
    assert(find_names(&t) == 1 && t.names == M3DS_NAMES_FROM_CODE && t.name_table == 0x08000000u + NAMES_AT);
    expect_name(&t, 101, "Thing 101");
    /* The game's text list and routines that the name routine calls lead there at
     * once, if the item data agrees. */
    for (i = 0; i < 3; ++i) {
        item_rom(1);
        if (i == 0) put32(rom + 0xD1EE78 + 4, 0x08000000u + NAMES_AT - 4);
        if (i == 1) put32(rom + 0xD1EE78 + 4, NAMES_AT - 0xD1EE78 - 4);
        if (i == 2) { /* a call to 0x08065000 at 0x08064988 */
            put16(rom + NAME_CODE_AT + 8, 0xF000);
            put16(rom + NAME_CODE_AT + 10, 0xF800 | (0x65000 - 0x6498C) / 2);
            put32(rom + 0x65010, 0x08000000u + NAMES_AT);
        }
        assert(find_names(&t) <= 3 && t.names == M3DS_NAMES_FROM_CODE && t.name_table == 0x08000000u + NAMES_AT);
        assert(i != 2 || (t.calls == 1 && t.call[0] == 0x08065000u));
        expect_name(&t, 101, "Beef Jerky");
    }
    /* Names of something else are not taken for item names. */
    item_rom(0);
    put32(rom + 0xD1EE78 + 4, 0x08000000u + NAMES_AT);
    find_names(&t);
    assert(t.names == M3DS_NAMES_NOT_FOUND && t.fits == 1);
    /* Odd entries, leftovers of zeros after the end code, item HP deciding between
     * neighbours of the same type, and names that are not the first thing found. */
    item_rom(1);
    for (i = 97; i < 107; ++i) put32(rom + ITEM_DATA_AT + i * 0x6C + 4, M3DS_FOOD);
    for (i = 129; i < 132; ++i) put32(rom + ITEM_DATA_AT + i * 0x6C + 4, M3DS_MEDICINE);
    for (i = 0; i < 3; ++i) put32(rom + ITEM_DATA_AT + i * 0x6C + 4, M3DS_WEAPON);
    for (i = 40; i < 60; ++i) put16(rom + NAMES_AT + i * LENGTH * 2 + 2, 0xEF01);
    for (i = 12; i < LENGTH; ++i) put16(rom + NAMES_AT + (101 * LENGTH + i) * 2, 0);
    for (i = 0; i < 10; ++i) put16(rom + 0x400000 + 2 * i, (unsigned)("Beef Jerky"[i] - ' '));
    find_names(&t);
    assert(t.names == M3DS_NAMES_FROM_WORDS && t.name_table == 0x08000000u + NAMES_AT && t.words == 2);
    expect_name(&t, 101, "Beef Jerky");
    assert(!m3ds_items_name(&t, 45, a) && m3ds_items_name(&t, 61, a));
    /* One byte per letter. */
    item_rom(1);
    for (i = 0; i < 256 * LENGTH; ++i) rom[NAMES_AT + i] = rom[NAMES_AT + 2 * i];
    memset(rom + NAMES_AT + 256 * LENGTH, 0, 256 * LENGTH);
    find_names(&t);
    assert(t.names == M3DS_NAMES_FROM_WORDS && t.name_table == 0x08000000u + NAMES_AT && t.letter_size == 1);
    expect_name(&t, 102, "Nut Bread");
    item_rom(1);
    /* The same words with types that do not fit are some other table. */
    for (i = 100; i < 103; ++i) put32(rom + ITEM_DATA_AT + i * 0x6C + 4, M3DS_WEAPON);
    find_names(&t);
    assert(t.names == M3DS_NAMES_NOT_FOUND && !m3ds_items_name(&t, 101, a));
    item_rom(0);
    find_names(&t);
    assert(t.names == M3DS_NAMES_NOT_FOUND && m3ds_items_get(&t, 4, &info));
    /* Unknown item data: nothing is read from it. */
    put32(rom + ITEM_DATA_AT + 90 * 0x6C, 91);
    assert(find_names(&t) == 0 && !t.usable && !m3ds_items_get(&t, 4, &info));

    /* The page. */
    item_rom(1);
    full_rom();
    fresh();
    memcpy(hero + 0x3C, "\1\74\144\145\146\202\7\145\144\144\145\146\0\1\0\74", 16);
    memcpy(hero + 0x34, "\1\74\0\0", 4);
    put32(hero + 0x38, 1u | 1u << 1 | 1u << 2); /* place 2 is not equipment: ignored */
    put32(ewram + PARTY + 8, 1234);
    for (i = 185; i < 205; ++i) ewram[PARTY + 0x10 + i] = 1;
    ewram[PARTY + 0x10 + 100] = 1; /* not a key item */
    m3ds_core_init(&c, rom_memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.snapshot.member[0].equipped == 3 && !c.snapshot.has_money && !c.snapshot.money);
    ewram[PARTY + 0x383] = 0xFF; /* chapter 4 */
    run(&c, 1);
    assert(c.snapshot.has_money && c.snapshot.money == 1234);
    /* EXP: 0 + 5 + ... + 5 x level, less what the character has. */
    i = hero[0x12];
    put32(hero + 0x14, (unsigned)(5 * i * (i - 1) / 2 + 7));
    run(&c, 1);
    assert(c.level_table == 0x08000000u + LEVELS_AT && c.snapshot.member[0].to_next == (uint32_t)(5 * i - 7));
    assert(m3ds_view_init(&v, rom_memory));
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    for (i = 1; i <= 5; ++i) { doll(i, 4 + i); block(i)[1] = (uint8_t)i; }
    run(&c, 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "party-exp", a);
    assert(memcmp(a, b, sizeof a));
    for (i = 0; i < 2; ++i) { /* one or two members get larger cards */
        memcpy(copy, ewram + PARTY, 5);
        memset(ewram + PARTY + 2 - i, 0, 3 + i);
        run(&c, 1);
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
        dump(dir, i ? "party-one" : "party-two", a);
        memcpy(ewram + PARTY, copy, 5);
    }
    run(&c, 1);
    i = hero[0x12];
    v.page = M3DS_PAGE_MEMBER;
    v.character = 2;
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "member-exp", a);
    hero[0x12] = 99;
    run(&c, 1);
    assert(!c.snapshot.member[0].to_next);
    hero[0x12] = (uint8_t)i;
    run(&c, 1);
    assert(m3ds_view_init(&v, rom_memory));
    tap(&v, &c.snapshot, 260, 225);
    assert(v.page == M3DS_PAGE_ITEMS);
    tap(&v, &c.snapshot, CELL(0));
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "items-types", a);
    while (v.items.names == M3DS_NAMES_SEARCHING) m3ds_items_frame(&v.items);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    dump(dir, "items", b);
    assert(memcmp(a, b, sizeof a));
    /* An item's own page, with the game's picture and words. */
    {
        uint8_t pixel[M3DS_ICON * M3DS_ICON];
        uint16_t color[16], code[M3DS_ITEM_TEXT_MAX];
        m3ds_sign sign;
        assert(m3ds_items_icon(&v.items, 1, pixel, color) && pixel[0] == 1 && pixel[12 * 24 + 12] == 2 && color[1] == 0x03E0);
        assert(m3ds_items_text(&v.items, 3, code, &sign) == 10 && code[0] == 'S' - ' ');
        for (i = 0; i < 5; ++i) put16(ewram + PARTY + 0x6A2 + 2 * i, i < 4 ? (unsigned)("Rice"[i] - ' ') : 0xFFFFu);
        assert(m3ds_items_text(&v.items, 5, code, &sign) == 14 && code[13] == 'e' - ' ');
        assert(!sign.w && !m3ds_items_text(&v.items, 0, code, &sign) && !m3ds_items_text(&v.items, 256, code, &sign));
    }
    tap(&v, &c.snapshot, CELL(1));
    assert(v.page == M3DS_PAGE_ITEMS && v.chosen == 1 && v.item == 60);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "item", a);
    { /* The game's texts have an empty letter of their own for a space: the same breaks, between words. */
        uint8_t before[sizeof rom_font];
        const int at = TEXTS_AT + 0x200 + (rom[TEXTS_AT + 120] | rom[TEXTS_AT + 121] << 8);
        uint16_t text[M3DS_ITEM_TEXT_MAX];
        memcpy(before, rom_font, sizeof before);
        memset(rom_font + 0xF0 * 32, 0, 32);
        for (i = 0; i < 114; ++i) {
            text[i] = (uint16_t)(rom[at + 2 * i] | rom[at + 2 * i + 1] << 8);
            if (!text[i] && text[i - 1] < 0xFF00) put16(rom + at + 2 * i, 0xF0);
        }
        m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
        assert(!memcmp(a, b, sizeof a));
        /* More than the panel holds ends in dots and stays inside. */
        for (i = 0; i < 114; ++i) put16(rom + at + 2 * i, i % 9 == 8 ? 0xF0 : 'M' - ' ');
        m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
        dump(dir, "item-long", b);
        for (i = 0; i < M3DS_WIDTH * M3DS_HEIGHT; ++i)
            if (i % M3DS_WIDTH < 168 || i % M3DS_WIDTH > 311 || i / M3DS_WIDTH < 70) assert(a[i] == b[i]);
        for (i = 0; i < 114; ++i) put16(rom + at + 2 * i, text[i]);
        memcpy(rom_font, before, sizeof before);
    }
    { /* Small pictures inside the words. */
        static m3ds_sign sign, halves;
        static const uint8_t none[32];
        uint16_t code[M3DS_ITEM_TEXT_MAX];
        uint8_t space[32];
        const uint8_t had = hero[0x3C + 1];
        int n;
        memcpy(space, rom_font, 32);
        memcpy(rom_font, none, 32);
        small_pictures(4, "If you feel ill (", "), take this. It works very fast and tastes awful, or so they say.");
        n = m3ds_items_text(&v.items, 130, code, &sign);
        assert(n > 20 && code[16] == '(' - ' ' && code[17] == M3DS_SIGN && code[18] == ')' - ' ');
        assert(sign.w == 14 && sign.h == 14 && !sign.pixel[0] && sign.pixel[7] == (0x8000 | (v.flavor ? 0x7FFF : 0x7FDE)));
        hero[0x3C + 1] = 130;
        run(&c, 1);
        tap(&v, &c.snapshot, CELL(1)); tap(&v, &c.snapshot, CELL(1));
        if (v.chosen != 1) tap(&v, &c.snapshot, CELL(1));
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
        dump(dir, "item-sign", a);
        /* All of it is there: nothing covers it, and it covers nothing. */
        for (n = i = 0; i < M3DS_WIDTH * 160; ++i) {
            int k, same = 1;
            if (i % M3DS_WIDTH < 168 || i % M3DS_WIDTH > 311 - sign.w || i / M3DS_WIDTH < 60) continue;
            for (k = 0; same && k < sign.w * sign.h; ++k) {
                const uint32_t p = sign.pixel[k], g = p >> 5 & 31;
                if (p) same = a[i + k / sign.w * M3DS_WIDTH + k % sign.w] == ((p & 31) << 11 | (g << 1 | g >> 4) << 5 | (p >> 10 & 31));
            }
            n += same;
        }
        assert(n == 1);
        /* The packed one, from two halves, is the same picture. */
        small_pictures(5, "If you feel ill (", "), take this.");
        assert(m3ds_items_text(&v.items, 130, code, &halves) == 31 && !memcmp(&sign, &halves, 2 + sizeof sign.pixel[0] * 14 * 14));
        /* What can't be read leaves no brackets behind, and only what stood in them goes. */
        for (i = 6; i < 0x10000; i += 0x3FFD) {
            small_pictures(i, "Ill (", "), take (it).");
            assert(m3ds_items_text(&v.items, 130, code, &sign) == 15 && !sign.w && code[3] == ',' - ' ' && code[10] == '(' - ' ');
        }
        /* Many lines and a picture: still inside, and the lines apart. */
        small_pictures(4, "WWW WWW WWW WWW WWW WWW WWW WWW (", ") WWW WWW WWW WWW WWW WWW WWW WWW WWW WWW");
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
        dump(dir, "item-sign-long", a);
        small_pictures(4, "(", ") WWW WWW WWW WWW WWW");
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
        dump(dir, "item-sign-first", a);
        memcpy(rom_font, space, 32);
        hero[0x3C + 1] = had;
        run(&c, 1);
        tap(&v, &c.snapshot, CELL(1));
        if (v.chosen != 1) tap(&v, &c.snapshot, CELL(1));
    }
    hero[0x3C + 1] = 0; /* it is gone, and so are its words */
    run(&c, 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    tap(&v, &c.snapshot, CELL(1));
    assert(v.chosen == -1);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(!memcmp(a, b, sizeof a));
    hero[0x3C + 1] = 60;
    run(&c, 1);
    tap(&v, &c.snapshot, CELL(1));
    assert(v.chosen == 1);
    tap(&v, &c.snapshot, CELL(1)); /* again: let go */
    assert(v.chosen == -1);
    tap(&v, &c.snapshot, CELL(12)); /* an empty place */
    assert(v.chosen == -1);
    /* Equipment: only what this character carries and can wear, and the change. */
    item(2, "Better Stick", M3DS_WEAPON, 9, 0);
    item(3, "Dog Bone", M3DS_WEAPON, 7, 0);
    put32(rom + ITEM_DATA_AT + 1 * 0x6C + 0x0C, 1u << 2);
    put32(rom + ITEM_DATA_AT + 2 * 0x6C + 0x0C, 1u << 2 | 1u << 1);
    put32(rom + ITEM_DATA_AT + 3 * 0x6C + 0x0C, 1u << 5);
    put32(rom + ITEM_DATA_AT + 2 * 0x6C + 0x10, (unsigned)-20);
    memcpy(hero + 0x3C + 11, "\2\2\3", 3);
    run(&c, 1);
    tap(&v, &c.snapshot, 30, 225);
    tap(&v, &c.snapshot, 100, 20);
    assert(v.page == M3DS_PAGE_MEMBER && v.character == 2);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "member-gear", a);
    tap(&v, &c.snapshot, 100, 120);
    assert(v.page == M3DS_PAGE_GEAR && v.slot == 0);
    tap(&v, &c.snapshot, 100, 40 + 16 * 2 + 5); /* the bone is for the dog, the second stick a repeat */
    assert(v.chosen == -1);
    tap(&v, &c.snapshot, 100, 40 + 5);
    assert(v.chosen == 0);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    tap(&v, &c.snapshot, 100, 40 + 16 + 5);
    assert(v.chosen == 1);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    dump(dir, "gear", b);
    assert(memcmp(a, b, sizeof a));
    tap(&v, &c.snapshot, 10, 10);
    assert(v.page == M3DS_PAGE_MEMBER);
    tap(&v, &c.snapshot, 100, 185); /* nothing for the arms */
    assert(v.page == M3DS_PAGE_GEAR && v.slot == 3);
    tap(&v, &c.snapshot, 100, 45);
    assert(v.chosen == -1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    tap(&v, &c.snapshot, 260, 225);
    assert(v.page == M3DS_PAGE_ITEMS);
    /* Another character, then key items and their second page. */
    tap(&v, &c.snapshot, 10 + 60 + 5, 16);
    assert(v.owner == 3);
    tap(&v, &c.snapshot, 10 + 4 * 60 + 5, 16);
    assert(v.owner == 0 && v.key_page == 0);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "items-key", a);
    tap(&v, &c.snapshot, CELL(15));
    assert(v.chosen == 15 && v.page == M3DS_PAGE_ITEMS);
    tap(&v, &c.snapshot, 10 + 4 * 60 + 5, 16);
    assert(v.key_page == 1 && v.chosen == -1);
    tap(&v, &c.snapshot, CELL(15));
    assert(v.chosen == -1); /* 20 key items: only four here */
    tap(&v, &c.snapshot, 10 + 4 * 60 + 5, 16);
    assert(v.key_page == 0);
    /* The shown character leaves: the first one is shown, never garbage. */
    tap(&v, &c.snapshot, 10 + 60 + 5, 16);
    memcpy(ewram + PARTY, "\2\0\0\0\0", 5);
    run(&c, 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    tap(&v, &c.snapshot, 15, 16);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(!memcmp(a, b, sizeof a));
    /* Random memory must not read or draw out of range (sanitizers watch). */
    for (i = 0; i < 300; ++i) {
        int k;
        for (k = 0; k < 0x6C; ++k) if (k >= 0x34) hero[k] = (uint8_t)(rand() >> 4);
        for (k = 0; k < 256; ++k) ewram[PARTY + 8 + k] = (uint8_t)(rand() >> 4);
        run(&c, 1);
        tap(&v, &c.snapshot, rand() % 320, rand() % 240);
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    }
    free(rom);
}

/* Item management. The same rules were compared
 * with the game's own routines; here are the cases worth keeping. */
static void write_fake(void *context, uint32_t a, const void *in, uint32_t n) {
    (void)context;
    assert(a >= 0x02000000u && a + n <= 0x02000000u + sizeof ewram);
    memcpy(ewram + (a - 0x02000000u), in, n);
}


static uint32_t sound; /* for the last action */

static void meters(void) { /* the rolling numbers stand still */
    int i, pp;
    for (i = 0; i < 4; ++i)
        for (pp = 0; pp < 2; ++pp) {
            uint8_t *m = ewram + (pp ? 0xDE44 : 0xDE08) + 12 * i;
            const uint8_t *b = block(ewram[PARTY + i]) + (pp ? 0x1C : 0x18);
            memcpy(m + 6, b, 2); memcpy(m + 8, b, 2); memcpy(m + 10, b, 2);
        }
}

static m3ds_result act(const m3ds_core *c, const m3ds_items *t, int what, int who, int place, int other, int to) {
    m3ds_action a = {(uint8_t)what, (uint8_t)who, (uint8_t)place, 0, (uint8_t)other, (uint8_t)to};
    static uint8_t before[sizeof ewram];
    m3ds_result r;
    a.item = block(who)[0x3C + place];
    memcpy(before, ewram, sizeof ewram);
    r = m3ds_action_run(c, t, write_fake, &a, &sound);
    assert(r == M3DS_DONE || !memcmp(before, ewram, sizeof ewram)); /* all or nothing */
    return r;
}

/* The rows a character's picture covers: what changes when it is taken away. */
static void picture_rows(const m3ds_view *v, const m3ds_snapshot *s, int who, int *top, int *bottom) {
    static uint16_t with[M3DS_WIDTH * M3DS_HEIGHT], without[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_snapshot q = *s;
    int k;
    m3ds_view_draw(v, &q, with, M3DS_WIDTH);
    q.member[who].sprite = 0;
    m3ds_view_draw(v, &q, without, M3DS_WIDTH);
    *top = -1;
    for (k = 0; k < 208 * M3DS_WIDTH; ++k) {
        if (with[k] == without[k]) continue;
        if (*top < 0) *top = k / M3DS_WIDTH;
        *bottom = k / M3DS_WIDTH;
    }
    assert(*top >= 0);
}

/* Somebody who only comes along: a picture and a name, and nobody to hand an item to. */
static void test_guests(const char *dir) {
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    enum { FLINT = 1, HERO = 2, ALEC = 11, FUEL = 10, SMALL_AT = DOLL_SHAPE_AT + 0x80 };
    m3ds_core c;
    m3ds_view v;
    uint8_t *hero, *alec;
    int i, top[2], bottom[2];
    rom = calloc(1, 0x02000000);
    assert(rom);
    item_rom(1);
    full_rom();
    for (i = 1; i < 256; ++i) rom[ITEM_DATA_AT + i * 0x6C + 8] = 1;
    fresh();
    hero = block(HERO), alec = block(ALEC);
    character(LIVE, ALEC, "Guest", 1, 1, 1, 0, 0);
    memcpy(ewram + PARTY, "\13\2\3\0\0", 5);
    memcpy(hero + 0x3C, "\1\2\3", 3);
    memset(block(3) + 0x3C, 0, 16);
    memset(alec + 0x3C, 0, 16);
    hero[1] = 2; block(3)[1] = 3; alec[1] = 4;
    for (i = 2; i < 5; ++i) doll(i, 3 + i);
    memcpy(rom + SMALL_AT, rom + DOLL_SHAPE_AT, 0x80); /* half as tall: one of the two parts */
    put16(rom + SMALL_AT + 26, 1);
    list_entry(SHAPES_AT, 4, SMALL_AT);
    m3ds_core_init(&c, rom_memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.count == 3 && c.snapshot.playable == 2 && c.snapshot.bags == 2);
    assert(c.snapshot.member[0].character == HERO && c.snapshot.member[2].character == ALEC && c.snapshot.member[2].guest);
    for (i = 0; i < 16; ++i) assert(m3ds_guest(i) == (i >= 7 && i <= 12));
    assert(m3ds_view_init(&v, rom_memory));
    while (v.items.names == M3DS_NAMES_SEARCHING) m3ds_items_frame(&v.items);
    v.edit = 1;

    /* Their numbers show nowhere, and there is no page behind their card. */
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "guest-party", a);
    {
        m3ds_snapshot q = c.snapshot;
        q.member[2].hp = 77; q.member[2].max_hp = 88; q.member[2].max_pp = 9; q.member[2].level = 5; q.member[2].to_next = 6;
        m3ds_view_draw(&v, &q, b, M3DS_WIDTH);
        assert(!memcmp(a, b, sizeof a));
        q.battle = 1;
        m3ds_view_draw(&v, &q, b, M3DS_WIDTH);
        dump(dir, "guest-battle", b);
        for (i = 0; i < 3; ++i) { /* in a battle the guest's card does nothing */
            v.owner = HERO;
            tap(&v, &q, 50 + i * 105, 30);
            assert(v.owner == (i == 1 ? 3 : HERO));
        }
    }
    v.owner = HERO;
    v.page = M3DS_PAGE_PARTY;
    tap(&v, &c.snapshot, 40, 140);
    assert(v.page == M3DS_PAGE_PARTY);
    tap(&v, &c.snapshot, 40, 40);
    assert(v.page == M3DS_PAGE_MEMBER && v.character == HERO);
    v.page = M3DS_PAGE_PARTY;

    /* One of them half as tall: drawn at the same zoom, on the same ground. */
    picture_rows(&v, &c.snapshot, 1, &top[0], &bottom[0]);
    picture_rows(&v, &c.snapshot, 2, &top[1], &bottom[1]);
    assert(bottom[1] - bottom[0] == 104);
    for (i = 0; i < 2; ++i) { /* rows with something in them */
        static m3ds_sprite p;
        const m3ds_memory from = rom_memory;
        int k, first = -1, last = 0;
        assert(m3ds_sprite_get(&from, c.snapshot.member[1 + i].sprite, &p));
        for (k = 0; k < p.width * p.height; ++k)
            if (p.pixel[k]) { if (first < 0) first = k / p.width; last = k / p.width; }
        assert(last - first < 30 - 8 * i && bottom[i] - top[i] + 1 == 3 * (last - first + 1));
    }

    /* The game's rule holds whatever asks: nothing goes into the bag, or on it. */
    put32(ewram + 0x2014, 0);
    meters();
    assert(act(&c, &v.items, M3DS_DO_GIVE, HERO, 0, ALEC, 0) == M3DS_CANNOT && sound == M3DS_SOUND_NO);
    put32(rom + ITEM_DATA_AT + 2 * 0x6C + 4, M3DS_FOOD);
    assert(act(&c, &v.items, M3DS_DO_USE, HERO, 1, ALEC, 0) == M3DS_CANNOT);
    v.page = M3DS_PAGE_ITEMS;
    v.owner = HERO;
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "guest-items", a);
    tap(&v, &c.snapshot, 10 + 2 * 60 + 20, 16); /* after the two of them come key items */
    assert(v.owner == 0);
    v.owner = HERO;
    for (i = 40; i < 200; ++i) { /* no place beside the bag stands for the guest */
        int x;
        for (x = 160; x < 320; x += 5) {
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, CELL(0));
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, x, i);
            assert(v.over < 2);
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, x, i);
            assert(!v.action.what || v.action.other != ALEC);
            v.action.what = 0;
        }
    }

    /* Something is in the bag from an earlier revision: it can be taken back, and that is all. */
    memcpy(alec + 0x3C, "\5\2", 2);
    memcpy(ewram + PARTY, "\13\12\2\3\0", 5); /* Fuel holds nothing: after Alec */
    character(LIVE, FUEL, "Other", 1, 1, 1, 0, 0);
    memset(block(FUEL) + 0x3C, 0, 16);
    run(&c, 1);
    assert(c.snapshot.count == 4 && c.snapshot.playable == 2 && c.snapshot.bags == 3 && c.snapshot.member[2].character == ALEC);
    meters();
    for (i = M3DS_DO_EQUIP; i <= M3DS_DO_TOSS; ++i)
        if (i != M3DS_DO_GIVE) assert(act(&c, &v.items, i, ALEC, 0, HERO, 1) != M3DS_DONE);
    tap(&v, &c.snapshot, 10 + 2 * 60 + 20, 16);
    assert(v.owner == ALEC);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "guest-bag", a);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, CELL(0)); /* no sorting */
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, CELL(1));
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, CELL(1));
    assert(!v.action.what);
    tap(&v, &c.snapshot, CELL(0));
    assert(v.chosen == 0);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "guest-item", a);
    tap(&v, &c.snapshot, 280, 195); /* toss */
    assert(!v.ask && !v.action.what && v.news == M3DS_CANNOT);
    v.news_frames = 0;
    tap(&v, &c.snapshot, 200, 195); /* give */
    assert(v.ask == M3DS_DO_GIVE);
    tap(&v, &c.snapshot, 200, 90);
    assert(v.action.what == M3DS_DO_GIVE && v.action.character == ALEC && v.action.other == HERO);
    for (i = 0; i < 2; ++i) {
        assert(act(&c, &v.items, M3DS_DO_GIVE, ALEC, 0, HERO, 0) == M3DS_DONE);
        m3ds_view_done(&v, M3DS_DONE);
        run(&c, 1);
        meters();
    }
    assert(!memcmp(hero + 0x3C, "\1\2\3\5\2\0", 6) && !alec[0x3C] && c.snapshot.bags == 2);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH); /* the tab is gone; whoever is first shows */
    view_guard(&v, &c.snapshot);
    free(rom);
    rom = 0;
}

static void test_actions(const char *dir) {
    static uint16_t px[M3DS_WIDTH * M3DS_HEIGHT];
    static uint8_t copy[sizeof ewram];
    m3ds_core c;
    m3ds_view v;
    uint8_t *hero, *thief;
    int i;
    rom = calloc(1, 0x02000000);
    assert(rom);
    item_rom(1);
    full_rom();
    item(2, "Better Stick", M3DS_WEAPON, 9, 0);
    for (i = 1; i < 256; ++i) {
        uint8_t *g = rom + ITEM_DATA_AT + i * 0x6C;
        put32(g + 0x0C, 1u << 2);
        g[8] = i != 100; /* 100 must be kept */
        if (i == 101 || i == 102) { put32(g + 0x40, 3); put16(g + 0x4E, 50); put16(g + 0x50, 70); g[0x6A] = 1; }
    }
    put32(rom + ITEM_DATA_AT + 1 * 0x6C + 0x10, 20); /* the stick adds 20 HP */
    fresh();
    hero = block(2), thief = block(3);
    hero[0x2C] = 50; /* kindness: half as much again */
    memcpy(hero + 0x3C, "\1\2\145\146\144\74", 6);
    for (i = 0; i < 6; ++i) put16(hero + 0x4C + 2 * i, 100u + (unsigned)i);
    hero[0x34] = 1; put32(hero + 0x38, 1); /* the stick is equipped */
    hero[0x35] = 60; put32(hero + 0x38, 1 | 1u << 5);
    memcpy(thief + 0x3C, "\3", 1);
    put32(hero + 0x18, 265);
    m3ds_core_init(&c, rom_memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.snapshot.status == M3DS_LIVE && c.snapshot.member[0].equipped == (1 | 1 << 5));
    assert(m3ds_view_init(&v, rom_memory));
    while (v.items.names == M3DS_NAMES_SEARCHING) m3ds_items_frame(&v.items);

    /* Never outside a quiet moment. */
    meters();
    ewram[0x5C00] = 1; put32(ewram + 0x2014, 0);
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 0, 0, 0) == M3DS_NOT_NOW && !sound);
    ewram[0x5C00] = 0; put32(ewram + 0x2014, 0x02010000u);
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 0, 0, 0) == M3DS_NOT_NOW);
    put32(ewram + 0x2014, 0);
    put16(ewram + 0xDE08 + 8, 200); /* HP is rolling */
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 0, 0, 0) == M3DS_NOT_NOW);
    meters();
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 9, 0, 0) == M3DS_CHANGED);  /* nothing there */
    assert(act(&c, &v.items, M3DS_DO_TOSS, 9, 0, 0, 0) == M3DS_CHANGED);  /* not in the party */
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 4, 0, 0) == M3DS_CANNOT);   /* the game keeps it */
    assert(act(&c, &v.items, M3DS_DO_EQUIP, 3, 0, 0, 0) == M3DS_CANNOT);  /* not for them */
    assert(act(&c, &v.items, M3DS_DO_USE, 2, 0, 2, 0) == M3DS_CANNOT);
    assert(act(&c, &v.items, M3DS_DO_GIVE, 2, 0, 2, 0) == M3DS_CANNOT);

    /* Sorting takes the timer and the equipment mark along, both ways. */
    memcpy(copy, ewram, sizeof ewram);
    assert(act(&c, &v.items, M3DS_DO_MOVE, 2, 0, 0, 3) == M3DS_DONE);
    assert(!memcmp(hero + 0x3C, "\2\145\146\1\144\74\0", 7) && hero[0x4C + 6] == 100 && hero[0x4C] == 101);
    assert(hero[0x38] == (1 << 3 | 1 << 5));
    assert(act(&c, &v.items, M3DS_DO_MOVE, 2, 3, 0, 0) == M3DS_DONE && !memcmp(copy + LIVE, ewram + LIVE, 13 * M3DS_BLOCK_SIZE));
    assert(act(&c, &v.items, M3DS_DO_MOVE, 2, 3, 0, 6) == M3DS_CHANGED);

    /* Another weapon: the old mark goes, and the HP that only the stick allowed. */
    assert(act(&c, &v.items, M3DS_DO_EQUIP, 2, 1, 0, 0) == M3DS_DONE && sound == M3DS_SOUND_EQUIP);
    assert(hero[0x34] == 2 && hero[0x38] == (1 << 1 | 1 << 5) && hero[0x18] == 245);
    assert(ewram[TOTALS] == 245 && ewram[TOTALS + 0x12] == 50 && ewram[0xDE08] == 2 && ewram[0xDE09] == 4 && ewram[0xDE0A] == 5);
    /* Given away while worn: off first, and the others close up with their marks. */
    assert(act(&c, &v.items, M3DS_DO_GIVE, 2, 1, 3, 0) == M3DS_DONE && sound == M3DS_SOUND_OK);
    assert(!hero[0x34] && hero[0x38] == 1 << 4 && !memcmp(hero + 0x3C, "\1\145\146\144\74\0", 6) && hero[0x4C + 2] == 102);
    assert(!memcmp(thief + 0x3C, "\3\2\0", 3) && !thief[0x38] && ewram[TOTALS + 0x12] == 41);
    /* Food: 60 and half of it again, never above the maximum, and it is gone. */
    put32(hero + 0x18, 100); meters();
    assert(act(&c, &v.items, M3DS_DO_USE, 2, 1, 2, 0) == M3DS_DONE && hero[0x18] == 190 && hero[0x38] == 1 << 3 && sound == M3DS_SOUND_HP);
    put32(hero + 0x18, 200); meters();
    assert(act(&c, &v.items, M3DS_DO_USE, 2, 1, 2, 0) == M3DS_DONE && hero[0x18] == 245 && hero[0x3D] == 100);
    hero[0x3D] = 101;
    assert(act(&c, &v.items, M3DS_DO_USE, 2, 1, 2, 0) == M3DS_NO_EFFECT);
    assert(act(&c, &v.items, M3DS_DO_USE, 2, 1, 4, 0) == M3DS_FALLEN);
    assert(act(&c, &v.items, M3DS_DO_TOSS, 2, 0, 0, 0) == M3DS_DONE && !memcmp(hero + 0x3C, "\145\74\0", 3) && hero[0x38] == 1 << 1);
    memset(thief + 0x3C, 1, 16);
    assert(act(&c, &v.items, M3DS_DO_GIVE, 2, 0, 3, 0) == M3DS_BAG_FULL);

    /* The same by touch: the view only asks. */
    memcpy(ewram, copy, sizeof ewram);
    run(&c, 1);
    tap(&v, &c.snapshot, 260, 225);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-off", px);
    tap(&v, &c.snapshot, CELL(0));
    assert(v.chosen == 0 && v.item == 1);
    tap(&v, &c.snapshot, 200, 170);
    assert(!v.action.what); /* off: no buttons */
    v.edit = 1;
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-item", px);
    tap(&v, &c.snapshot, 280, 195);
    assert(v.ask == M3DS_DO_TOSS && !v.action.what);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-toss", px);
    tap(&v, &c.snapshot, 280, 195); /* a second tap in the same place keeps it */
    assert(!v.ask && !v.action.what);
    tap(&v, &c.snapshot, 280, 195);
    tap(&v, &c.snapshot, 200, 170);
    assert(v.action.what == M3DS_DO_TOSS && v.action.character == 2 && v.action.place == 0 && v.action.item == 1);
    assert(m3ds_action_run(&c, &v.items, write_fake, &v.action, &sound) == M3DS_DONE);
    m3ds_view_done(&v, M3DS_DONE);
    run(&c, 1);
    assert(v.chosen == -1 && v.news_frames && !v.action.what && c.snapshot.member[0].item[0] == 2);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-done", px);
    for (i = 0; i < 200; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(!v.news_frames);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-bag", px);
    tap(&v, &c.snapshot, CELL(1)); /* food, for the third member */
    tap(&v, &c.snapshot, 200, 170);
    assert(v.ask == M3DS_DO_USE);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-use", px);
    tap(&v, &c.snapshot, 200, 60 + 2 * 34 + 5);
    assert(v.action.what == M3DS_DO_USE && v.action.place == 1 && v.action.other == 4);
    m3ds_view_done(&v, M3DS_FALLEN);
    assert(v.chosen == 1 && !v.ask && v.news == M3DS_FALLEN);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-refused", px);
    v.news_frames = 0;
    tap(&v, &c.snapshot, 200, 195);
    assert(v.ask == M3DS_DO_GIVE);
    view_guard(&v, &c.snapshot);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-give", px);
    tap(&v, &c.snapshot, 200, 69); /* themselves: nothing */
    assert(!v.action.what);
    tap(&v, &c.snapshot, 200, 45); /* back */
    assert(!v.ask && v.chosen == 1);
    for (i = 1; i < c.snapshot.count; ++i) { /* everyone else by their picture */
        tap(&v, &c.snapshot, 200, 195);
        tap(&v, &c.snapshot, c.snapshot.count > 2 && i % 2 ? 280 : 200, 90 + (c.snapshot.count > 2 ? i / 2 : i) * 74);
        assert(v.action.what == M3DS_DO_GIVE && v.action.place == 1 && v.action.other == c.snapshot.member[i].character);
        m3ds_view_done(&v, M3DS_BAG_FULL);
        assert(v.news == M3DS_BAG_FULL && v.chosen == 1);
        v.news_frames = 0;
    }
    /* Dragging. Past the last item means the end. */
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, CELL(0));
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 30, 62);
    assert(v.drop == -1);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, CELL(2));
    assert(v.drop == 2 && v.chosen == -1);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-drag", px);
    /* Beside the bag it can be handed to somebody: here the second of four. */
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 280, 80);
    assert(v.over == 1 && v.drop == 0);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-hand", px);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 280, 80);
    assert(v.action.what == M3DS_DO_GIVE && v.action.place == 0 && v.action.other == 3 && v.drop == -1 && v.over == -1);
    memset(thief + 0x3C, 1, 16);
    assert(m3ds_action_run(&c, &v.items, write_fake, &v.action, &sound) == M3DS_BAG_FULL && sound == M3DS_SOUND_NO);
    m3ds_view_done(&v, M3DS_BAG_FULL);
    assert(v.news == M3DS_BAG_FULL);
    v.news_frames = 0;
    memset(thief + 0x3D, 0, 15);
    for (i = 0; i < 2; ++i) { /* on themselves, and between two pictures: nothing */
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, CELL(0));
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, i ? 200 : 162, 80);
        assert(v.over == (i ? 0 : -1) && v.drop == 0);
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, i ? 200 : 162, 80);
        assert(!v.action.what);
    }
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, CELL(0));
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 140, 260);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 140, 260);
    assert(v.action.what == M3DS_DO_MOVE && v.action.place == 0 && v.action.to == 4 && v.drop == -1);
    m3ds_view_done(&v, M3DS_DONE);
    assert(!v.news_frames);
    /* The equipment page. */
    tap(&v, &c.snapshot, 30, 225);
    tap(&v, &c.snapshot, 100, 20);
    tap(&v, &c.snapshot, 100, 120);
    tap(&v, &c.snapshot, 100, 45);
    m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
    dump(dir, "act-gear", px);
    tap(&v, &c.snapshot, 280, 10);
    assert(v.page == M3DS_PAGE_GEAR && v.action.what == M3DS_DO_EQUIP && v.action.item == 2);
    m3ds_view_done(&v, M3DS_NOT_NOW);
    /* Random touches and bags: whatever the view asks for, a bag never gains, loses or
     * splits anything it should not (sanitizers watch the rest). */
    for (i = 0; i < 20000; ++i) {
        const int x = rand() % 330 - 5, y = rand() % 250 - 5;
        meters();
        run(&c, 1);
        if (rand() % 3) tap(&v, &c.snapshot, x, y);
        else {
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, x, y);
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, rand() % 320, rand() % 240);
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, rand() % 320, rand() % 240);
        }
        m3ds_view_frame(&v, &c.snapshot);
        if (v.action.what) {
            int before = 0, after = 0, k;
            const int what = v.action.what;
            m3ds_result r;
            for (k = 0; k < 32; ++k) before += (k < 16 ? hero : thief)[0x3C + k % 16] != 0;
            r = m3ds_action_run(&c, &v.items, write_fake, &v.action, &sound);
            for (k = 0; k < 32; ++k) after += (k < 16 ? hero : thief)[0x3C + k % 16] != 0;
            if (r != M3DS_DONE || what == M3DS_DO_MOVE || what == M3DS_DO_EQUIP || what == M3DS_DO_TAKE_OFF) assert(after == before);
            else assert(after >= before - 1 && after <= before + 1);
            m3ds_view_done(&v, r);
            v.news_frames = 0;
        }
        if (i % 50 == 0) m3ds_view_draw(&v, &c.snapshot, px, M3DS_WIDTH);
        if (i % 500 == 0) memcpy(ewram, copy, sizeof ewram);
    }
    free(rom);
}

/* A sound starts on its own player, or nothing at all changes. The comparison with
 * the game's routine is tools/probe/item_actions. */
static void test_sound(void) {
    enum { INFO = 0x30000, TRACKS = 0x30100, NOTE = 0x30300, SONG = 0x150000 };
    static uint8_t before[sizeof ewram];
    uint8_t *info = ewram + INFO, *track = ewram + TRACKS, *note = ewram + NOTE;
    rom = calloc(1, 0x02000000);
    assert(rom);
    memset(ewram, 0, sizeof ewram);
    memcpy(before, ewram, sizeof ewram);
    assert(!m3ds_sound_play(&rom_memory, write_fake, M3DS_SOUND_OK) && !memcmp(before, ewram, sizeof ewram));
    put32(rom + 0x8FA40, 0x08120000); put32(rom + 0x8FA44, 0x08130000);
    put32(rom + 0x130000 + 8 * M3DS_SOUND_OK, 0x08000000 + SONG);
    put32(rom + 0x120000, 0x02000000 + INFO);
    rom[SONG] = 1; rom[SONG + 2] = 5; put32(rom + SONG + 8, 0x08160000);
    put32(info + 0x34, 0x68736D53); put32(info + 0x2C, 0x02000000 + TRACKS); info[8] = 2; info[11] = 1; info[9] = 9; info[4] = 1;
    track[0x50] = 0x80; put32(track + 0x50 + 0x20, 0x02000000 + NOTE);
    note[0] = 0x80; put32(note + 0x2C, 1); put32(note + 0x34, 0x02000000 + NOTE + 0x40);
    put32(note + 0x40 + 0x34, 0x02000000 + NOTE); /* a list that never ends */
    memcpy(before, ewram, sizeof ewram);
    assert(!m3ds_sound_play(&rom_memory, write_fake, M3DS_SOUND_OK) && !memcmp(before, ewram, sizeof ewram));
    put32(note + 0x40 + 0x34, 0);
    assert(m3ds_sound_play(&rom_memory, write_fake, M3DS_SOUND_OK) && !track[0] && note[0] == 0x80); /* less important */
    info[9] = 5;
    assert(m3ds_sound_play(&rom_memory, write_fake, M3DS_SOUND_OK));
    assert(track[0] == 0xC0 && track[0x43] == 8 && track[0x42] == 0x16 && !track[0x50] && !track[0x70] && !note[0] && !note[0x2C]);
    assert(info[4] == 0 && info[0x1C] == 150 && ewram[0x15EC0] == M3DS_SOUND_OK);
    info[0x34] = 0;
    memcpy(before, ewram, sizeof ewram);
    assert(!m3ds_sound_play(&rom_memory, write_fake, M3DS_SOUND_OK) && !memcmp(before, ewram, sizeof ewram));
    free(rom);
}

/* A new game: nothing before the player walks, little in the prologue. */
static void step(m3ds_core *c, int keys, int dx, int dy, int frames, int on_map) {
    put16(io + 0x130, 0x3FFu & ~(unsigned)keys);
    while (frames--) {
        put16(ewram + 0x1004, (unsigned)(ewram[0x1004] | ewram[0x1005] << 8) + (unsigned)dx);
        put16(ewram + 0x1006, (unsigned)(ewram[0x1006] | ewram[0x1007] << 8) + (unsigned)dy);
        m3ds_core_frame(c, on_map);
    }
    put16(io + 0x130, 0x3FF);
}

static void new_game(m3ds_core *c, const char *party) {
    fresh();
    ewram[CHAPTER_1] = 1;
    memcpy(ewram + PARTY, party, 5);
    m3ds_core_init(c, memory);
    run(c, 2 * SEARCH_FRAMES);
    assert(c->snapshot.status == M3DS_LIVE && c->snapshot.stage == M3DS_STAGE_START);
}

static void test_start(const char *dir) {
    enum { RIGHT = 0x10, LEFT = 0x20, UP = 0x40, DOWN = 0x80 };
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_core c;
    m3ds_view v;
    m3ds_snapshot nothing;
    int i;
    assert(m3ds_view_init(&v, memory));
    strcpy(v.build, "Revision 1");
    memset(&nothing, 0, sizeof nothing);
    m3ds_view_draw(&v, &nothing, b, M3DS_WIDTH);
    dump(dir, "start", b);

    /* Naming menus: Flint is filled in, buttons are used, the camera stands still. */
    new_game(&c, "\1\0\0\0\0");
    for (i = 0; i < 20; ++i) { step(&c, RIGHT, 0, 0, 30, 0); step(&c, DOWN, 0, 0, 30, 0); }
    assert(c.snapshot.stage == M3DS_STAGE_START);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a) == 0);
    /* No page can be opened there. */
    for (i = 0; i < M3DS_WIDTH * M3DS_HEIGHT; i += 37) {
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, i % M3DS_WIDTH, i / M3DS_WIDTH);
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, i % M3DS_WIDTH, i / M3DS_WIDTH);
    }
    assert(v.page == M3DS_PAGE_PARTY);
    /* Scenes: the camera moves by itself, against the buttons, or jumps. */
    step(&c, 0, 1, 0, 200, 0);
    step(&c, LEFT, 1, 0, 200, 0);
    step(&c, RIGHT, 40, 0, 20, 0);
    step(&c, UP | DOWN, 0, 1, 200, 0);
    assert(c.snapshot.stage == M3DS_STAGE_START);
    /* Walking in a menu's settings does not count either. */
    menu(); step(&c, RIGHT, 1, 0, 100, 0); field();
    assert(!c.walked);

    /* Walking as Lucas: a name and HP, no tabs and no pages. */
    memcpy(ewram + PARTY, "\2\0\0\0\0", 5);
    step(&c, RIGHT, 1, 0, 10, 0);
    assert(c.snapshot.stage == M3DS_STAGE_START);
    step(&c, RIGHT, 1, 0, 10, 0);
    assert(c.snapshot.stage == M3DS_STAGE_PROLOGUE);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "prologue", a);
    assert(!m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 200, 230));
    ewram[LIVE + M3DS_BLOCK_SIZE + 0x24] = 100; /* PP must not be readable from it */
    ewram[LIVE + M3DS_BLOCK_SIZE + 0x12] = 3;
    run(&c, 2);
    assert(c.snapshot.member[0].max_pp == 100 && c.snapshot.member[0].level == 3);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a) == 0);
    /* Chapter 1: Flint leads, everything is there. */
    memcpy(ewram + PARTY, "\1\0\0\0\0", 5);
    run(&c, 1);
    assert(c.snapshot.stage == M3DS_STAGE_PLAY);

    /* A room that does not scroll: only with a map on screen, and not at once. */
    new_game(&c, "\2\0\0\0\0");
    step(&c, UP, 0, 0, 400, 0);
    step(&c, UP, 0, 0, 100, 1);
    assert(c.snapshot.stage == M3DS_STAGE_START);
    step(&c, LEFT, 0, 0, 100, 1);
    assert(c.snapshot.stage == M3DS_STAGE_PROLOGUE);

    /* A loaded game shows at once; a new game started after it hides again. */
    fresh();
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    step(&c, RIGHT, 1, 0, 100, 1);
    assert(c.snapshot.stage == M3DS_STAGE_PLAY);
    ewram[CHAPTER_1] = 0;
    memcpy(ewram + PARTY, "\1\0\0\0\0", 5);
    run(&c, 5);
    assert(c.snapshot.stage == M3DS_STAGE_START);
}

/* The title screen and its lists, with a save already in memory. */
static void test_title(void) {
    enum { MODE = 0x4848, OPEN = 0x4100, KIND = 0x47D0 };
    static const uint8_t at_title[][2] = {{10, 0}, {12, 0}, {13, 0}, {14, 0}, {9, 8}, {9, 9}, {9, 10}, {9, 11}};
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_core c;
    m3ds_view v;
    m3ds_snapshot nothing;
    int i, k;
    assert(m3ds_view_init(&v, memory));
    strcpy(v.build, "Revision 1");
    memset(&nothing, 0, sizeof nothing);
    m3ds_view_draw(&v, &nothing, a, M3DS_WIDTH);

    /* Turning the game on: the save is in memory, but nobody has opened it. */
    fresh();
    ewram[MODE] = 10;
    ewram[KIND] = 1;
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(c.title && c.snapshot.stage == M3DS_STAGE_START && !c.snapshot.count);

    for (i = 0; i < (int)(sizeof at_title / sizeof *at_title); ++i) {
        /* A game runs, in the field and in its own menus (0 to 7, 12, and 13 after a defeat). */
        ewram[MODE] = 6;
        run(&c, 100);
        assert(!c.title && c.snapshot.stage == M3DS_STAGE_PLAY && c.snapshot.count == 4 && c.snapshot.status == M3DS_LIVE);
        ewram[MODE] = 9;
        for (k = 0; k < 14; ++k) {
            if (k >= 8 && k <= 11) continue;
            ewram[OPEN] = (uint8_t)k;
            run(&c, 2);
            assert(!c.title && c.snapshot.count == 4);
        }
        /* Back to the title with an item picked: only the revision is left. */
        v.page = M3DS_PAGE_ITEMS;
        v.chosen = 2;
        v.ask = 1;
        ewram[MODE] = at_title[i][0];
        ewram[OPEN] = at_title[i][1];
        run(&c, 1);
        m3ds_view_frame(&v, &c.snapshot);
        assert(c.title && !c.snapshot.count && v.page == M3DS_PAGE_PARTY && v.chosen < 0 && !v.ask);
        m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
        assert(memcmp(a, b, sizeof a) == 0);
        for (k = 0; k < M3DS_WIDTH * M3DS_HEIGHT; k += 37) {
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, k % M3DS_WIDTH, k / M3DS_WIDTH);
            assert(v.pressed == M3DS_ON_NOTHING);
            m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, k % M3DS_WIDTH, k / M3DS_WIDTH);
        }
        assert(v.page == M3DS_PAGE_PARTY);
    }

    /* The logo in the middle of the story is not the main menu. */
    ewram[MODE] = 6;
    run(&c, 100);
    ewram[MODE] = 10;
    ewram[KIND] = 2;
    run(&c, 10);
    assert(!c.title && c.snapshot.count == 4);
}

/* After the story's last battle the screen stays dark until the title screen. */
static void test_ending(void) {
    enum { MODE = 0x4848, KIND = 0x47D0, FIGHT = 0x47E0, NUMBER = FIGHT + 0xA, RESULT = FIGHT + 0x3C, FIELD_MODE = 5, CREDITS = 11, LAST = 0x3A };
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_core c;
    m3ds_view v;
    int i, k;
#define FRAMES(n) for (k = 0; k < (n); ++k) m3ds_core_frame(&c, 0), m3ds_view_frame(&v, &c.snapshot)
    fresh();
    ewram[KIND] = 1;
    m3ds_core_init(&c, memory);
    assert(m3ds_view_init(&v, memory));
    ewram[MODE] = 10;
    ewram[FIGHT] = 1;
    ewram[NUMBER] = LAST; /* left over, as after going back to the title screen */
    FRAMES(600);
    ewram[MODE] = FIELD_MODE;
    FRAMES(200);
    assert(!c.snapshot.black && !v.dark && c.snapshot.stage == M3DS_STAGE_PLAY);
    /* Every other battle, the two before it included; a chance one with the same number in that place. */
    for (i = 0; i <= 0x40; ++i) {
        ewram[FIGHT] = i != LAST;
        ewram[NUMBER] = (uint8_t)i;
        ewram[RESULT] = 1;
        ewram[MODE] = 8;
        battle();
        FRAMES(20);
        ewram[MODE] = FIELD_MODE;
        field();
        FRAMES(80);
        assert(!c.snapshot.black && !v.dark);
    }
    /* The last one: nothing before it or during it, and not after losing it. */
    ewram[FIGHT] = 1;
    ewram[NUMBER] = LAST;
    FRAMES(60);
    assert(!v.dark);
    ewram[MODE] = 8;
    battle();
    FRAMES(100);
    assert(c.snapshot.battle && !c.snapshot.black && !v.dark);
    ewram[RESULT] = 3;
    ewram[MODE] = 9;
    ewram[0x4100] = 13;
    FRAMES(60);
    ewram[MODE] = FIELD_MODE;
    field();
    FRAMES(100);
    assert(!c.snapshot.black && !v.dark);
    for (i = 1; i < 3; ++i) { /* it can end in two ways */
        ewram[MODE] = 8;
        ewram[KIND] = 1;
        battle();
        FRAMES(100);
        ewram[RESULT] = (uint8_t)i;
        ewram[MODE] = FIELD_MODE;
        FRAMES(M3DS_DARK);
        assert(c.snapshot.black == M3DS_BLACK_ENDING && v.dark == M3DS_DARK);
        field();
        FRAMES(2000); /* walking freely, too */
        /* A tap does nothing. */
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 30, 225);
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 30, 225);
        FRAMES(60);
        assert(v.dark == M3DS_DARK && v.page == M3DS_PAGE_PARTY);
        ewram[0x5C00] = 12; /* the credits, while the party's place in memory holds something else */
        ewram[MODE] = CREDITS;
        memset(ewram + LIVE, 0xFF, 0x800);
        FRAMES(3000);
        assert(c.snapshot.black == M3DS_BLACK_ENDING && v.dark == M3DS_DARK);
        m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
        for (k = 0; k < M3DS_WIDTH * M3DS_HEIGHT; ++k) assert(!a[k]);
        ewram[KIND] = 2; /* the logo */
        ewram[MODE] = 10;
        FRAMES(100);
        assert(c.snapshot.black == M3DS_BLACK_ENDING && v.dark == M3DS_DARK);
        /* The title screen shows the revision, and another save or a new game everything again. */
        ewram[KIND] = 1;
        FRAMES(100);
        assert(c.title && !c.snapshot.black && !v.dark);
        game(LIVE);
        ewram[0x5C00] = 0;
        ewram[MODE] = FIELD_MODE;
        FRAMES(600);
        assert(!c.snapshot.black && !v.dark && c.snapshot.count == 4);
    }
    /* Chapter 6: black from the end of chapter 5 to its own end, in the field, in battles and in menus. */
    for (i = 0; i < 4; ++i) ewram[0x4BF5 + i] = 0;
    ewram[0x4BF5] = 0xFE;
    FRAMES(100);
    assert(!c.snapshot.black && !v.dark);
    ewram[0x4BF5] = 0xFF;
    FRAMES(M3DS_DARK);
    assert(c.snapshot.black == M3DS_BLACK_CHAPTER_6 && v.dark == M3DS_DARK);
    for (i = 0; i < 3; ++i) {
        ewram[0x4BF6] = (uint8_t)(i * 100);
        v.guide = M3DS_GUIDE_ON; /* the combo guide and its calibration stay away, and take no buttons */
        if (i == 1) battle(); else if (i == 2) menu();
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 30, 225);
        m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 30, 225);
        FRAMES(300);
        assert(v.dark == M3DS_DARK && !v.adjust.state);
    }
    v.guide = M3DS_GUIDE_OFF;
    field();
    ewram[MODE] = 10; /* the title screen still shows the revision */
    FRAMES(60);
    assert(c.title && !c.snapshot.black && !v.dark);
    ewram[MODE] = FIELD_MODE;
    FRAMES(100);
    assert(v.dark == M3DS_DARK);
    /* Chapter 7, chapter 8 and after: on. */
    for (i = 1; i < 4; ++i) {
        ewram[0x4BF5 + i] = 0xFF;
        FRAMES(100);
        assert(!c.snapshot.black && !v.dark && c.snapshot.count == 4);
    }
#undef FRAMES
}

/* Town maps: a made-up one with a checked background, roads and a frame. */
enum { TOWN_LIST = 0x1B18308, SIZE_AT = 0xC2AF8, ROOM_AT = 0xC2BE8, PLACE_AT = 0xC5AC8 };

static void town_rom(void) {
    static const uint16_t color[4] = {0x2A8A, 0x4F9C, 0x5EF7, 0x294A};
    int i, x, y;
    for (i = 0; i < 20; ++i) {
        put16(rom + SIZE_AT + 12 * i, 0);
        put16(rom + SIZE_AT + 12 * i + 2, 480);
        put16(rom + SIZE_AT + 12 * i + 4, 320);
        put16(rom + PLACE_AT + 12 * i, 0x800);
    }
    put32(rom + TOWN_LIST, 60);
    for (i = 0; i < 60; ++i) put32(rom + TOWN_LIST + 4 + 4 * i, 0x1000u + (unsigned)(i % 3) * 0x5000);
    for (i = 0; i < 4; ++i) { /* tile i is all colour i + 1, tile 4 half and half */
        memset(rom + TOWN_LIST + 0x1000 + 32 * i, 0x11 * (i + 1), 32);
        put16(rom + TOWN_LIST + 0x6000 + 2 * (i + 1), color[i]);
    }
    for (i = 0; i < 32; ++i) rom[TOWN_LIST + 0x1000 + 4 * 32 + i] = i % 4 < 2 ? 0x11 : 0x22;
    for (y = 0; y < 40; ++y)
        for (x = 0; x < 60; ++x) {
            const int road = y == 20 || x == 25 || x == 48, edge = !x || !y || x == 59 || y == 39;
            put16(rom + TOWN_LIST + 0xB000 + ((x >> 5) + 2 * (y >> 5)) * 0x800 + 2 * ((y & 31) * 32 + (x & 31)),
                  edge ? 3u : road ? 1u : (x * 7 + y * 13) % 23 == 0 ? 2u : 0u);
        }
    /* Room 5 is on map 0xF1, room 6 on none. Places: one there, one on 0xF2. */
    put16(rom + ROOM_AT + 12 * 5, 0xF1);
    put16(rom + ROOM_AT + 12 * 5 + 2, 100);
    put16(rom + ROOM_AT + 12 * 5 + 4, 100);
    put16(rom + ROOM_AT + 12 * 5 + 6, 200);
    put16(rom + ROOM_AT + 12 * 5 + 8, 180);
    put16(rom + PLACE_AT, 0x123);
    put16(rom + PLACE_AT + 2, 0xF1);
    put16(rom + PLACE_AT + 4, 390);
    put16(rom + PLACE_AT + 6, 160);
    put16(rom + PLACE_AT + 12, 0x124);
    put16(rom + PLACE_AT + 14, 0xF2);
    put16(rom + PLACE_AT + 16, 40);
    put16(rom + PLACE_AT + 18, 40);
}

static void town_frames(m3ds_view *v, int n) { while (n--) m3ds_town_frame(&v->town, 1); }

/* The player's room as the game keeps it, 512 pixels each way. */
static void enter(int room) {
    put16(ewram + 0xC3AC, (unsigned)room);
    ewram[0x5C0E] = 1 << 6; /* the main layer is the second */
    ewram[0x5C1C] = 7 | 7 << 3;
    ewram[0x5C20] = 1 | 1 << 3;
}

static void look_from(int x, int y) { put16(ewram + 0x1004, (unsigned)x); put16(ewram + 0x1006, (unsigned)y); }

/* ---- Using an item in a battle ----
 * The game's three menus as its code works them: a small copy that takes
 * buttons every other frame, so that every button m3ds_battle.c presses has its effect. */
enum { FOCUS = 0x3F000, FOCUS_PTRS = 0x3F080, CMD = 0x3E000, CMD_LIST = 0x3E400, BAGM = 0x3D000, BAG_LIST = 0x3D800,
       TGT = 0x7A00 /* on the stack: small work RAM */, TGT_SEL = 0x3C400, ACT = 0x3C500, UNITS = 0x3A000, UNIT = 0x400 };
static struct { int menus, slow, busy, frame, before, at, page, row, col, target, party, user, items, order[16], refuse, all; int used, on; } g_menus;

static void put_menus(void) {
    static const uint32_t focus[3] = {CMD + 0x140, BAGM + 0x698, TGT + 0x160};
    int i;
    put32(ewram + 0x1FAC, 0x02000000u + FOCUS);
    put32(ewram + FOCUS + 0x24, (unsigned)g_menus.menus);
    put32(ewram + FOCUS + 0x28, 0x02000000u + FOCUS_PTRS);
    for (i = 0; i < 3; ++i) put32(ewram + FOCUS_PTRS + 4 * i, (i == 2 ? 0x03000000u : 0x02000000u) + focus[i]);
    put32(ewram + CMD + 0x1C, 0x09F82990u); put32(ewram + BAGM + 0x1C, 0x09F827A8u); put32(iwram + TGT + 0x1C, 0x09F81BF0u);
    put32(ewram + CMD + 0x24, 0x02000000u + UNITS + UNIT * (unsigned)g_menus.user);
    put32(ewram + BAGM + 0x24, 0x02000000u + UNITS + UNIT * (unsigned)g_menus.user);
    put32(iwram + TGT + 0x28, 0x02000000u + UNITS + UNIT * (unsigned)g_menus.user);
    put32(ewram + CMD + 0x2C, 4); put32(ewram + CMD + 0x30, 0x02000000u + CMD_LIST);
    for (i = 0; i < 4; ++i) put16(ewram + CMD_LIST + 2 * i, (unsigned)"\5\6\7\15"[i]);
    put16(ewram + CMD + 0x34, (unsigned)g_menus.at);
    ewram[CMD + 0x3C] = ewram[BAGM + 0x3C] = iwram[TGT + 0x5C] = (uint8_t)(g_menus.busy > 0);
    put32(ewram + CMD + 0x40, g_menus.menus > 1);
    put32(ewram + BAGM + 0x2C, (unsigned)g_menus.items); put32(ewram + BAGM + 0x30, 0x02000000u + BAG_LIST);
    for (i = 0; i < 16; ++i) put16(ewram + BAG_LIST + 2 * i, (unsigned)g_menus.order[i]);
    ewram[BAGM + 0x34] = (uint8_t)g_menus.page; ewram[BAGM + 0x35] = (uint8_t)g_menus.row; ewram[BAGM + 0x36] = (uint8_t)g_menus.col;
    put32(ewram + BAGM + 0x40, g_menus.menus > 2 ? 2 : 1);
    put32(ewram + BAGM + 0x38, 0x02000000u + ACT);
    put32(iwram + TGT + 0x60, 1);
    put32(iwram + TGT + 0x3C, g_menus.all ? 3 : 1); put32(iwram + TGT + 0x40, 0x02000000u + TGT_SEL);
    put32(ewram + TGT_SEL, 0x02000000u + UNITS + UNIT * (unsigned)g_menus.target);
}

/* The bag's place under the cursor, or -1: no item there. */
static int bag_at(int page, int row, int col) {
    const int i = (page + row) * 2 + col;
    return page < 0 || row < 0 || row > 2 || col < 0 || col > 1 || i >= g_menus.items ? -1 : g_menus.order[i];
}

static void menus_frame(int keys) {
    const int fresh = keys & ~g_menus.before;
    if (g_menus.busy) --g_menus.busy;
    if (g_menus.frame++ & 1) return;
    g_menus.before = keys;
    if (!g_menus.on || g_menus.busy) return;
    if (g_menus.menus == 1) {
        if (fresh & 0x10) g_menus.at = g_menus.at < 3 ? g_menus.at + 1 : 0;
        if (fresh & 0x20) g_menus.at = g_menus.at ? g_menus.at - 1 : 3;
        if ((fresh & 1) && g_menus.at == 2) g_menus.menus = 2, g_menus.busy = g_menus.slow, g_menus.page = g_menus.row = g_menus.col = 0;
    } else if (g_menus.menus == 2) {
        if (fresh & 0x40) {
            if (bag_at(g_menus.page, g_menus.row - 1, g_menus.col) >= 0) --g_menus.row;
            else if (bag_at(g_menus.page - 1, g_menus.row, g_menus.col) >= 0) --g_menus.page;
        }
        if (fresh & 0x80) {
            if (bag_at(g_menus.page, g_menus.row + 1, g_menus.col) >= 0) ++g_menus.row;
            else if (bag_at(g_menus.page + 1, g_menus.row, g_menus.col) >= 0) ++g_menus.page;
            else if (bag_at(g_menus.page + 1, 2, 0) >= 0) ++g_menus.page, g_menus.col = 0;
        }
        if ((fresh & 0x20) && bag_at(g_menus.page, g_menus.row, g_menus.col - 1) >= 0) --g_menus.col;
        if ((fresh & 0x10) && bag_at(g_menus.page, g_menus.row, g_menus.col + 1) >= 0) ++g_menus.col;
        if ((fresh & 1) && !g_menus.refuse) {
            const int place = bag_at(g_menus.page, g_menus.row, g_menus.col);
            put32(ewram + ACT + 0x48, 0x080E5108u + 0x6Cu * ewram[UNITS + UNIT * g_menus.user + 0x188 + 8 * place]);
            g_menus.menus = 3;
            g_menus.busy = g_menus.slow;
            g_menus.target = 0;
        }
    } else {
        if (fresh & 0x10) g_menus.target = (g_menus.target + 1) % g_menus.party;
        if (fresh & 0x20) g_menus.target = (g_menus.target + g_menus.party - 1) % g_menus.party;
        if (fresh & 1) {
            g_menus.used = 1 + bag_at(g_menus.page, g_menus.row, g_menus.col);
            g_menus.on = g_menus.menus = 0;
        }
    }
}

static void battle_menus(int items, int user) {
    int i, k;
    memset(&g_menus, 0, sizeof g_menus);
    g_menus.menus = g_menus.on = 1;
    g_menus.party = 4;
    g_menus.items = items;
    g_menus.user = user;
    for (i = 0; i < 4; ++i) {
        uint8_t *const unit = ewram + UNITS + UNIT * i;
        put32(unit + 0x100, 0x080CC4E8u + 0x144u * (unsigned)(i + 2));
        rom[0xCC4E8 + 0x144 * (i + 2)] = (uint8_t)(i + 2); /* characters 2 to 5 */
        put32(unit + 0x184, (unsigned)items);
        for (k = 0; k < items; ++k) put16(unit + 0x188 + 8 * k, 0x10u + (unsigned)k), put16(unit + 0x18A + 8 * k, (unsigned)k);
    }
    for (i = 0; i < items; ++i) g_menus.order[i] = i;
}

/* Until it stops; returns its result. */
static int run_menus(m3ds_battle *b) {
    int n;
    for (n = 0; b->on && n < 2000; ++n) {
        put_menus();
        menus_frame(m3ds_battle_frame(b, 0));
    }
    assert(!b->on && !m3ds_battle_frame(b, 0));
    return b->result;
}

static void test_battle_use(void) {
    m3ds_battle b;
    int items, place, who, i;
    rom = calloc(1, 0x02000000);
    assert(rom);
    memset(ewram, 0, sizeof ewram);
    m3ds_battle_init(&b, rom_memory);
    assert(!m3ds_battle_turn(&rom_memory) && !m3ds_battle_use(&b, 2, 0, 0x10, 2) && b.result == M3DS_PICK_NOT_TURN);
    /* Every place in every size of bag, for everyone, in any order and at any speed. */
    for (items = 1; items <= 16; ++items)
        for (place = 0; place < items; ++place)
            for (who = 0; who < 4; ++who) {
                battle_menus(items, (items + who) & 3);
                for (i = items - 1; i > 0; --i) {
                    const int k = rand() % (i + 1), t = g_menus.order[i];
                    g_menus.order[i] = g_menus.order[k];
                    g_menus.order[k] = t;
                }
                g_menus.at = rand() & 3;
                g_menus.slow = rand() % 40;
                g_menus.frame = rand() & 1;
                put_menus();
                assert(m3ds_battle_turn(&rom_memory) == g_menus.user + 2);
                assert(m3ds_battle_use(&b, g_menus.user + 2, place, 0x10 + place, who + 2));
                assert(run_menus(&b) == M3DS_PICK_DONE && g_menus.used == place + 1 && g_menus.target == who);
            }
    /* From inside the bag, too, where the player left the cursor. */
    battle_menus(7, 0);
    g_menus.menus = 2; g_menus.page = 1; g_menus.row = 2;
    put_menus();
    assert(m3ds_battle_use(&b, 2, 0, 0x10, 5) && run_menus(&b) == M3DS_PICK_DONE && g_menus.used == 1 && g_menus.target == 3);
    /* The target is left to the player, or everybody is one. */
    battle_menus(5, 1); put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 0) && run_menus(&b) == M3DS_PICK_TARGET && g_menus.menus == 3 && !g_menus.used);
    battle_menus(5, 1); g_menus.all = 1; put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 3) && run_menus(&b) == M3DS_PICK_TARGET && !g_menus.used);
    battle_menus(5, 1); g_menus.party = 2; put_menus(); /* somebody who cannot be chosen */
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 5) && run_menus(&b) == M3DS_PICK_TARGET && !g_menus.used);
    /* Somebody else's turn, an item that is gone, and one the game refuses. */
    battle_menus(5, 1); put_menus();
    assert(!m3ds_battle_use(&b, 2, 0, 0x10, 2) && b.result == M3DS_PICK_NOT_TURN);
    assert(m3ds_battle_use(&b, 3, 4, 0x33, 2) && run_menus(&b) == M3DS_PICK_CANNOT && !g_menus.used);
    battle_menus(5, 1); g_menus.refuse = 1; put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 2) && run_menus(&b) == M3DS_PICK_CANNOT && !g_menus.used);
    /* The player's own buttons end it at once, and a menu that never gets ready in the end. */
    battle_menus(5, 1); put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 2) && m3ds_battle_frame(&b, 0) && !m3ds_battle_frame(&b, 2));
    assert(!b.on && b.result == M3DS_PICK_STOPPED);
    /* A button of the player's while the target is being confirmed: the game has the choice, so it is no failure. */
    for (i = 0; i < 10; ++i) {
        int n, after = -1;
        battle_menus(5, 1);
        g_menus.frame = i & 1;
        put_menus();
        assert(m3ds_battle_use(&b, 3, 4, 0x14, 2));
        for (n = 0; b.on && n < 2000; ++n) {
            int keys;
            put_menus();
            if (b.sent) ++after;
            keys = m3ds_battle_frame(&b, b.sent && after >= i ? 1 : 0);
            menus_frame(keys);
        }
        assert(b.result == M3DS_PICK_DONE && g_menus.used == 5 && g_menus.target == 0);
    }
    /* If the game did not take it, the player's button ends it. */
    battle_menus(5, 1); put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 2));
    for (i = 0; b.on && i < 2000; ++i) {
        const int keys = m3ds_battle_frame(&b, b.sent ? 1 : 0);
        put_menus();
        if (!b.sent) menus_frame(keys);
    }
    assert(b.result == M3DS_PICK_STOPPED && b.player == 1 && i < 200);
    battle_menus(5, 1); g_menus.busy = 100000; put_menus();
    assert(m3ds_battle_use(&b, 3, 4, 0x14, 2) && run_menus(&b) == M3DS_PICK_STOPPED && !g_menus.used);
    /* Memory that is something else: nothing is read outside it, nothing is confirmed. */
    for (i = 0; i < 20000; ++i) {
        int k;
        battle_menus(1 + rand() % 16, 0);
        g_menus.menus = 1 + rand() % 3;
        put_menus();
        for (k = 0; k < 3; ++k) put32(ewram + 0x3A000 + (rand() % 0x5400 & ~3), (unsigned)rand() * 5u);
        if (m3ds_battle_use(&b, 2, 0, 0x10, 3))
            for (k = 0; k < 40; ++k) m3ds_battle_frame(&b, 0);
    }
    free(rom);
}

/* The same from the bottom screen: tapping, dragging, and what stops it. */
static void battle_run(m3ds_view *v, m3ds_core *c) {
    int n;
    for (n = 0; n < 1000; ++n) {
        if (g_menus.on) put_menus(); else put32(ewram + FOCUS + 0x24, 0);
        menus_frame(m3ds_battle_frame(&v->battle, 0));
        m3ds_view_frame(v, &c->snapshot);
        if (!v->battle.on) break;
    }
    assert(!v->battle.on && !v->busy);
}

static void battle_turn(m3ds_view *v, m3ds_core *c, int user) {
    const m3ds_member *m = &c->snapshot.member[user];
    int i, n = 0;
    while (n < 16 && m->item[n]) ++n;
    battle_menus(n, user);
    for (i = 0; i < n; ++i) put16(ewram + UNITS + UNIT * user + 0x188 + 8 * i, m->item[i]);
    put_menus();
    v->news_frames = 0;
    m3ds_view_frame(v, &c->snapshot);
    assert(v->turn == user + 2 && v->owner == user + 2);
}

static void drag_to(m3ds_view *v, const m3ds_snapshot *s, int x, int y) {
    m3ds_view_touch(v, s, M3DS_TOUCH_DOWN, 95, 90); /* the third item */
    m3ds_view_touch(v, s, M3DS_TOUCH_MOVE, 97, 92);
    assert(v->drop < 0); /* a shaky tap is no drag */
    m3ds_view_touch(v, s, M3DS_TOUCH_MOVE, (95 + x) / 2, (90 + y) / 2);
    m3ds_view_touch(v, s, M3DS_TOUCH_MOVE, x, y);
}

/* Every shape of the battle page stays inside the picture. */
static void battle_guard(m3ds_view v, m3ds_snapshot s) {
    enum { STRIDE = M3DS_WIDTH + 16, ROWS = M3DS_HEIGHT + 16 };
    static uint16_t px[STRIDE * ROWS];
    int state, i;
    v.edit = 1;
    v.owner = s.member[0].character;
    v.item = s.member[0].item[2];
    for (state = 0; state < 4 * 3 * 6; ++state) {
        const int how = state % 6;
        s.count = (uint8_t)(1 + state / 6 % 4);
        v.guide = (uint8_t)(state / 24);
        v.chosen = how == 0 ? -1 : 2;
        v.ask = how == 2 ? M3DS_DO_USE : 0;
        v.news = M3DS_STOPPED;
        v.news_frames = how == 3;
        v.battle.on = how == 4;
        v.drop = how == 5 ? 2 : -1;
        v.over = how == 5 ? 0 : -1;
        v.pressed = how == 5 ? M3DS_ON_ITEM + 2 : M3DS_ON_DO;
        v.touch_x = (int16_t)(state & 1 ? 0 : M3DS_WIDTH - 1);
        v.touch_y = (int16_t)(state & 2 ? 0 : M3DS_HEIGHT - 1);
        for (i = 0; i < STRIDE * ROWS; ++i) px[i] = 0xBEEF;
        m3ds_view_draw(&v, &s, px + 8 * STRIDE + 8, STRIDE);
        for (i = 0; i < STRIDE * ROWS; ++i)
            assert(px[i] == 0xBEEF || (i % STRIDE >= 8 && i % STRIDE < 8 + M3DS_WIDTH && i / STRIDE >= 8 && i / STRIDE < 8 + M3DS_HEIGHT));
    }
}

/* The latency calibration: asked for before the first lines, later a button under the
 * guide. Never while an attack needs it. */
static void test_adjust(const char *dir, m3ds_view *v, m3ds_core *c) {
    static uint16_t px[M3DS_WIDTH * M3DS_HEIGHT], part[M3DS_WIDTH * M3DS_HEIGHT];
    const m3ds_rhythm before = v->rhythm;
    int i, at;
    /* The first time. In an attack it waits, and there are no lines. */
    assert(!v->adjust.is_set);
    v->rhythm.state = M3DS_RHYTHM_LIVE;
    v->rhythm.combo = M3DS_COMBO_WAIT;
    m3ds_view_frame(v, &c->snapshot);
    assert(v->adjust.state == M3DS_ADJUST_OFF);
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "calibration-waits", px);
    v->rhythm.combo = M3DS_COMBO_NONE;
    assert(m3ds_view_frame(v, &c->snapshot) && v->adjust.state == M3DS_ADJUST_ASK);
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "calibration-first", px);
    tap(v, &c->snapshot, 50, 225);
    assert(v->adjust.state == M3DS_ADJUST_RUN);
    tap(v, &c->snapshot, 270, 225); /* stopped: it asks again */
    assert(m3ds_view_frame(v, &c->snapshot) && v->adjust.state == M3DS_ADJUST_ASK && v->guide == M3DS_GUIDE_ON);
    tap(v, &c->snapshot, 270, 225); /* not now: the guide goes off */
    assert(v->adjust.state == M3DS_ADJUST_OFF && v->guide == M3DS_GUIDE_OFF);
    m3ds_view_frame(v, &c->snapshot);
    assert(v->adjust.state == M3DS_ADJUST_OFF);
    tap(v, &c->snapshot, 280, 50);
    assert(m3ds_view_frame(v, &c->snapshot) && v->guide == M3DS_GUIDE_ON && v->adjust.state == M3DS_ADJUST_ASK);
    v->adjust.state = M3DS_ADJUST_DONE; /* saving: not asked again before the platform has stored it */
    tap(v, &c->snapshot, 50, 225);
    m3ds_view_frame(v, &c->snapshot);
    assert(v->adjust.state == M3DS_ADJUST_OFF && v->adjust.wish == M3DS_ADJUST_SAVE);
    v->adjust.wish = M3DS_ADJUST_NOTHING;
    v->adjust.is_set = 1;
    assert(!m3ds_view_frame(v, &c->snapshot) && v->adjust.state == M3DS_ADJUST_OFF);
    v->rhythm = before;
    tap(v, &c->snapshot, 160, 225);
    assert(v->adjust.state == M3DS_ADJUST_OFF); /* no music that the guide knows */
    v->rhythm.state = M3DS_RHYTHM_LIVE;
    v->rhythm.bash = 1;
    tap(v, &c->snapshot, 160, 225);
    assert(v->adjust.state == M3DS_ADJUST_OFF);
    v->rhythm.bash = 0;
    v->rhythm.combo = M3DS_COMBO_WAIT;
    tap(v, &c->snapshot, 160, 225);
    assert(v->adjust.state == M3DS_ADJUST_OFF);
    v->rhythm.combo = M3DS_COMBO_NONE;
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "timing-button", px);
    for (i = 0; i < 6; ++i) { tap(v, &c->snapshot, 300, 170); assert(v->rhythm.size == (i < 3 ? i + 1 : 3)); }
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "guide-largest", px);
    for (i = 0; i < 6; ++i) { tap(v, &c->snapshot, 255, 170); assert(v->rhythm.size == (i < 3 ? 2 - i : 0)); }
    assert(v->guide == M3DS_GUIDE_ON && v->adjust.state == M3DS_ADJUST_OFF);
    tap(v, &c->snapshot, 40, 225); /* beside it */
    assert(v->adjust.state == M3DS_ADJUST_OFF);
    tap(v, &c->snapshot, 160, 225);
    assert(v->adjust.state == M3DS_ADJUST_ASK && !m3ds_view_frame(v, &c->snapshot));
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "timing-ask", px);
    tap(v, &c->snapshot, 50, 150);
    assert(v->adjust.state == M3DS_ADJUST_ASK);
    tap(v, &c->snapshot, 50, 225);
    assert(v->adjust.state == M3DS_ADJUST_RUN);
    for (i = 0; v->adjust.state == M3DS_ADJUST_RUN; ++i) {
        int down = 0;
        for (at = 0; at < M3DS_ADJUST_LINES; ++at) down |= i >= v->adjust.at[at] + 3 && i < v->adjust.at[at] + 8;
        assert(i < 3000 && m3ds_adjust_frame(&v->adjust, down));
        assert(!m3ds_view_frame(v, &c->snapshot));
        if (i == v->adjust.at[3] - 1) {
            m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
            dump(dir, "timing-run", px);
            /* The guide's part drawn alone is the same as the whole page. */
            memcpy(part, px, sizeof part);
            memset(part + M3DS_WIDTH * M3DS_RHYTHM_TOP, 0x5A, sizeof part - 2 * M3DS_WIDTH * M3DS_RHYTHM_TOP);
            m3ds_view_draw_guide(v, part, M3DS_WIDTH);
            assert(!memcmp(part, px, sizeof part));
        }
    }
    assert(v->adjust.state == M3DS_ADJUST_DONE && v->adjust.result == 40);
    m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
    dump(dir, "timing-done", px);
    tap(v, &c->snapshot, 50, 225);
    assert(v->adjust.state == M3DS_ADJUST_OFF && v->adjust.wish == M3DS_ADJUST_SAVE);
    for (i = 0; i < 3; ++i) {
        v->adjust.state = M3DS_ADJUST_FAILED;
        v->adjust.why = (uint8_t)i;
        m3ds_view_draw(v, &c->snapshot, px, M3DS_WIDTH);
        if (!i) dump(dir, "timing-again", px);
    }
    /* An attack, the end of the battle or the guide's switch ends it at once. */
    for (i = 0; i < 4; ++i) {
        v->adjust.state = M3DS_ADJUST_RUN;
        if (i == 0) v->rhythm.combo = M3DS_COMBO_WAIT;
        else if (i == 1) v->rhythm.state = M3DS_RHYTHM_DECIDED;
        else if (i == 2) v->guide = M3DS_GUIDE_OFF;
        else v->rhythm.bash = 1;
        assert(m3ds_view_frame(v, &c->snapshot) && v->adjust.state == M3DS_ADJUST_OFF);
        v->rhythm.combo = M3DS_COMBO_NONE;
        v->rhythm.state = M3DS_RHYTHM_LIVE;
        v->guide = M3DS_GUIDE_ON;
        v->rhythm.bash = 0;
    }
    v->adjust.wish = M3DS_ADJUST_NOTHING;
    v->rhythm = before;
}

static void test_battle_touch(const char *dir, m3ds_view *v, m3ds_core *c) {
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    const m3ds_snapshot *const s = &c->snapshot;
    static uint8_t before[sizeof ewram];
    int third = s->member[0].item[2];
    assert(third);
    put32(rom + ITEM_DATA_AT + third * 0x6C + 4, M3DS_FOOD);
    v->guide = M3DS_GUIDE_OFF;
    v->chosen = -1;
    battle_guard(*v, *s);
    /* For now items can only be looked at in a battle: no tap or drag does anything, whatever the setup says. */
    assert(!v->battle_items);
    for (v->edit = 0; v->edit < 2; ++v->edit) {
        int x, y;
        battle_turn(v, c, 0);
        m3ds_view_draw(v, s, a, M3DS_WIDTH);
        dump(dir, "battle-look", a);
        for (y = 72; y < M3DS_HEIGHT; y += 9)
            for (x = 3; x < M3DS_WIDTH; x += 13) {
                m3ds_view_touch(v, s, M3DS_TOUCH_DOWN, x, y);
                assert(v->pressed == M3DS_ON_NOTHING);
                m3ds_view_touch(v, s, M3DS_TOUCH_MOVE, 200, 20);
                assert(v->drop < 0);
                m3ds_view_touch(v, s, M3DS_TOUCH_UP, 200, 20);
                assert(v->chosen == -1 && !v->ask && !v->battle.on && !v->news_frames && v->owner == 2);
            }
        m3ds_view_draw(v, s, b, M3DS_WIDTH);
        assert(!memcmp(a, b, sizeof a));
    }
    tap(v, s, 100, 20); /* another bag can still be opened */
    assert(v->owner == 3);
    tap(v, s, 20, 20);
    v->battle_items = 1;
    /* Off in the setup: tapping only describes, dragging does nothing. */
    v->edit = 0;
    battle_turn(v, c, 0);
    tap(v, s, 95, 90);
    tap(v, s, 240, 226);
    assert(v->chosen == 2 && !v->ask && !v->battle.on);
    tap(v, s, 95, 90);
    m3ds_view_touch(v, s, M3DS_TOUCH_DOWN, 95, 90);
    m3ds_view_touch(v, s, M3DS_TOUCH_MOVE, 200, 20);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 200, 20);
    assert(v->drop < 0 && !v->battle.on);
    /* Tap, Use, for whom. */
    v->edit = 1;
    battle_turn(v, c, 0);
    memcpy(before, ewram, sizeof ewram);
    tap(v, s, 95, 90);
    assert(v->chosen == 2 && v->item == third);
    m3ds_view_draw(v, s, a, M3DS_WIDTH);
    dump(dir, "battle-use", a);
    tap(v, s, 240, 226);
    assert(v->ask == M3DS_DO_USE && !v->battle.on);
    m3ds_view_draw(v, s, b, M3DS_WIDTH);
    dump(dir, "battle-who", b);
    assert(memcmp(a, b, sizeof a));
    tap(v, s, 240, 226); /* back */
    assert(!v->ask && v->chosen == 2);
    tap(v, s, 240, 226);
    tap(v, s, 100, 20); /* the second of four */
    assert(!v->ask && v->battle.on && v->battle.other == 3 && v->battle.place == 2 && v->owner == 2);
    assert(!memcmp(before, ewram, sizeof ewram)); /* the screen itself changes nothing */
    m3ds_view_draw(v, s, a, M3DS_WIDTH);
    tap(v, s, 95, 90); /* nothing else meanwhile */
    assert(v->chosen == 2);
    battle_run(v, c);
    assert(g_menus.used == 3 && g_menus.target == 1 && !v->news_frames && v->chosen == -1);
    /* Dragged onto somebody, the owner included; dropped elsewhere, nothing. */
    battle_turn(v, c, 0);
    drag_to(v, s, 230, 30);
    assert(v->drop == 2 && v->over == 3);
    m3ds_view_draw(v, s, a, M3DS_WIDTH);
    dump(dir, "battle-drag", a);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 230, 30);
    assert(v->drop < 0 && v->battle.on && v->battle.other == 5);
    battle_run(v, c);
    assert(g_menus.used == 3 && g_menus.target == 3);
    battle_turn(v, c, 0);
    drag_to(v, s, 20, 30);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 20, 30);
    battle_run(v, c);
    assert(g_menus.used == 3 && g_menus.target == 0);
    battle_turn(v, c, 0);
    drag_to(v, s, 290, 30); /* the Combo switch */
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 290, 30);
    assert(v->guide == M3DS_GUIDE_OFF && !v->battle.on);
    drag_to(v, s, 250, 150);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 250, 150);
    assert(!v->battle.on && v->drop < 0 && v->chosen == -1);
    /* For enemies too: the player picks the target on the top screen. */
    put32(rom + ITEM_DATA_AT + third * 0x6C + 4, M3DS_BATTLE_ITEM);
    tap(v, s, 95, 90);
    tap(v, s, 240, 226);
    assert(v->battle.on && !v->battle.other);
    battle_run(v, c);
    assert(v->news == M3DS_CHOOSE_ABOVE && v->news_frames && g_menus.menus == 3 && !g_menus.used);
    /* Equipment is left to the game's menu. */
    put32(rom + ITEM_DATA_AT + third * 0x6C + 4, M3DS_WEAPON);
    battle_turn(v, c, 0);
    tap(v, s, 95, 90);
    tap(v, s, 240, 226);
    assert(v->chosen == 2 && !v->battle.on && !v->ask);
    drag_to(v, s, 230, 30);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 230, 30);
    assert(!v->battle.on && v->news == M3DS_IN_GAME_MENU);
    put32(rom + ITEM_DATA_AT + third * 0x6C + 4, M3DS_FOOD);
    /* Somebody else's turn, and nobody's. */
    battle_turn(v, c, 0);
    battle_turn(v, c, 1);
    tap(v, s, 20, 30);
    assert(v->owner == 2 && v->turn == 3);
    tap(v, s, 95, 90);
    tap(v, s, 240, 226);
    assert(!v->ask && !v->battle.on && v->news == M3DS_NOT_TURN && v->news_frames);
    v->news_frames = 0;
    put32(ewram + FOCUS + 0x24, 0);
    m3ds_view_frame(v, s);
    assert(!v->turn && v->owner == 2);
    drag_to(v, s, 230, 30);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 230, 30);
    assert(!v->battle.on && v->news == M3DS_NOT_TURN);
    /* The player takes over; the battle ends meanwhile. */
    battle_turn(v, c, 0);
    drag_to(v, s, 230, 30);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 230, 30);
    assert(v->battle.on);
    m3ds_battle_frame(&v->battle, 2);
    m3ds_view_frame(v, s);
    assert(!v->battle.on && v->news == M3DS_STOPPED && v->news_frames);
    battle_turn(v, c, 0);
    drag_to(v, s, 230, 30);
    m3ds_view_touch(v, s, M3DS_TOUCH_UP, 230, 30);
    assert(v->battle.on);
    field();
    run(c, 60);
    m3ds_view_frame(v, s);
    assert(!v->battle.on && !v->busy && !v->news_frames && !v->turn);
    put32(ewram + 0x1FAC, 0);
    battle();
    run(c, 3);
    m3ds_view_frame(v, s);
    v->edit = 0;
}

static void test_town(const char *dir) {
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    uint8_t *flags = ewram + PARTY + 0x240, *owned = ewram + PARTY + 0x10;
    m3ds_core c;
    m3ds_view v;
    rom = calloc(1, 0x02000000);
    assert(rom);
    item_rom(1);
    town_rom();
    fresh();
    m3ds_core_init(&c, rom_memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(m3ds_view_init(&v, rom_memory) && v.town.usable);
    enter(5);
    look_from(136, 176);
    put16(ewram + 0x281E4, 6); /* the number that is out of date after a scene */

    /* No map yet: the page says so, and nothing on it can be moved. */
    flags[0x123 >> 3] |= 1 << (0x123 & 7);
    town_frames(&v, 20);
    v.page = M3DS_PAGE_PARTY;
    assert(v.town.here == -1 && !v.town.marks && !m3ds_view_frame(&v, &c.snapshot));
    tap(&v, &c.snapshot, 300, 10);
    assert(v.town.zoom == 1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "no-town", a);
    /* The player gets it; a mark made before is there, but nothing jumps yet. */
    flags[0x123 >> 3] = 0;
    owned[0xF1] = 1;
    town_frames(&v, 20);
    assert(v.town.here == 0 && v.town.player_x == 150 && v.town.player_y == 140);
    tap(&v, &c.snapshot, 260, 10);
    tap(&v, &c.snapshot, 260, 10);
    assert(v.town.zoom == 0); /* the game's own size: never smaller */
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "town-small", a);
    for (int i = 0; i < 5; ++i) tap(&v, &c.snapshot, 300, 10);
    assert(v.town.zoom == M3DS_ZOOM_MAX);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "town-large", a);
    assert(a[M3DS_TOWN_HEIGHT / 2 * M3DS_WIDTH + M3DS_WIDTH - M3DS_TOWN_WIDTH / 2] == 0xFFE0); /* the player stays in the middle */
    /* Every step shows: 512 pixels of room are 100 of the map. */
    {
        const uint32_t before = v.town.version;
        look_from(142, 176);
        town_frames(&v, 1);
        assert(v.town.player_x == 151 && v.town.version > before);
        look_from(136, 176);
        town_frames(&v, 1);
    }
    tap(&v, &c.snapshot, 260, 10);
    tap(&v, &c.snapshot, 260, 10);
    assert(v.town.zoom == 1);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a) && b[M3DS_WIDTH - M3DS_TOWN_WIDTH] != 0);
    /* Dragging stops at the edge, and back answers at once. */
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 200, 100);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 319, 100);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 318, 100);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(memcmp(a, b, sizeof a));
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 318, 100);
    /* A tap, even a slightly unsteady one, goes back to the player. */
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 200, 100);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 160, 100);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 160, 100);
    assert(v.town.zoom == 1 && v.town.pan_x);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 200, 100);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_MOVE, 202, 99);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 202, 99);
    assert(!v.town.pan_x && !v.town.pan_y);

    /* Mapson marks a place: the map opens with the mark on it. */
    v.page = M3DS_PAGE_PARTY;
    town_frames(&v, 10);
    assert(!m3ds_view_frame(&v, &c.snapshot));
    flags[0x123 >> 3] |= 1 << (0x123 & 7);
    town_frames(&v, 10);
    assert(m3ds_view_frame(&v, &c.snapshot) && v.page == M3DS_PAGE_PARTY && v.town.marks == 1);
    assert(!m3ds_view_frame(&v, &c.snapshot));
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "town", a);
    {   /* its ring is in sight, with nothing zoomed out */
        int k, seen = 0;
        for (k = 0; k < M3DS_TOWN_HEIGHT * M3DS_WIDTH; ++k) seen += a[k] == 0xF9E7;
        assert(seen > 60 && v.town.zoom == 1);
    }
    {   /* With the game's own picture: that one, centred on the place, as large as the map. */
        enum { UI_AT = 0x1AF3790, SHAPE = 0xC1E50 + 24 * 4 };
        static const uint16_t white = 0xFFDF;
        m3ds_sign sign;
        int k, zoom;
        put32(rom + UI_AT, 40);
        list_entry(UI_AT, 10, UI_AT + 0x1000);
        list_entry(UI_AT, 11, UI_AT + 0x2000);
        put16(rom + UI_AT + 0x2000 + 2, 0x7FFF);
        for (k = 0; k < 32 * 32; ++k) { /* a rough circle with a gap */
            const int x = k % 32, y = k / 32, dx = 2 * x - 31, dy = 2 * y - 31, d = dx * dx + dy * dy * 5 / 4;
            if (d >= 25 * 25 && d <= 29 * 29 && !(y > 24 && x > 13 && x < 18))
                rom[UI_AT + 0x1000 + 32 * (0x10 + y / 8 * 4 + x / 8) + (y & 7) * 4 + (x & 7) / 2] |= (uint8_t)(1 << (4 * (x & 1)));
        }
        rom[PLACE_AT + 8] = 4;
        put16(rom + SHAPE, 1);
        put16(rom + SHAPE + 2, 0x390);
        put16(rom + SHAPE + 4, 12);
        rom[SHAPE + 11] = 2;
        assert(m3ds_town_mark(&v.town, 0, &sign) && sign.w > 26 && sign.w < 32 && sign.h > 22 && sign.x == (32 - sign.w) / 2);
        for (zoom = 1; zoom <= 3; ++zoom) {
            int seen = 0, ring = 0;
            if (zoom > 1) m3ds_town_zoom(&v.town, 1);
            m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
            for (k = 0; k < M3DS_TOWN_HEIGHT * M3DS_WIDTH; ++k) if (k % M3DS_WIDTH >= M3DS_WIDTH - M3DS_TOWN_WIDTH) seen += a[k] == white, ring += a[k] == 0xF9E7;
            assert(!ring && seen > 40);
            if (zoom == 1) dump(dir, "town-mark", a);
            if (zoom == 2) dump(dir, "town-mark-2", a);
        }
        while (v.town.zoom > 1) m3ds_town_zoom(&v.town, 0);
        put16(rom + SHAPE + 4, 9); /* colors nobody knows */
        assert(!m3ds_town_mark(&v.town, 0, &sign) && !m3ds_town_mark(&v.town, 20, &sign));
        put16(rom + SHAPE + 4, 12);
    }
    /* The party beside the map: a tap opens that character's page, and the tab leads back. */
    tap(&v, &c.snapshot, 30, 20);
    assert(v.page == M3DS_PAGE_MEMBER);
    tap(&v, &c.snapshot, 30, 225);
    assert(v.page == M3DS_PAGE_PARTY);
    /* Wide characters show in every box, cut at its edge if need be: a picture two
     * pixels wider than its box was left out once. */
    {
        static const int wide[3] = {4, 8, 24};
        m3ds_snapshot q = c.snapshot;
        int k, n;
        full_rom();
        doll(2, 5);
        q.count = 1;
        for (n = 0; n < 3; ++n) {
            int seen = 0, outside = 0;
            rom[DOLL_SHAPE_AT + 33] = (uint8_t)(-8 + wide[n]); /* the head, off to the side */
            q.member[0].sprite = 0;
            m3ds_view_draw(&v, &q, a, M3DS_WIDTH);
            q.member[0].sprite = 2;
            m3ds_view_draw(&v, &q, b, M3DS_WIDTH);
            for (k = 0; k < 208 * M3DS_WIDTH; ++k) {
                const int x = k % M3DS_WIDTH, y = k / M3DS_WIDTH, in = x >= 6 && x < 31 && y >= 7 && y < 51;
                seen += in && a[k] != b[k];
                outside += !in && a[k] != b[k];
            }
            assert(seen > 100 && !outside);
        }
    }
    /* A mark on a map the player does not have stays secret. */
    flags[0x124 >> 3] |= 1 << (0x124 & 7);
    town_frames(&v, 10);
    assert(v.town.marks == 1 && !m3ds_view_frame(&v, &c.snapshot));
    /* A room that is on no town map. */
    enter(6);
    town_frames(&v, 10);
    assert(v.town.shown == -1);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    /* Loading a save turns on several at once: no jump. Neither right after a start. */
    flags[0x123 >> 3] = 0;
    town_frames(&v, 10);
    owned[0xF2] = 1;
    flags[0x123 >> 3] = 0xFF;
    town_frames(&v, 10);
    assert(v.town.marks == 3 && !v.town.fresh);
    /* Tables that are something else: town maps stay off. */
    put32(rom + TOWN_LIST + 8, 0xF0000000u);
    assert(m3ds_view_init(&v, rom_memory) && !v.town.usable);
    town_frames(&v, 10);
    /* Odd sizes and marks that lie on no map are no reason to refuse the maps: the
     * real ROM has some. */
    town_rom();
    put16(rom + SIZE_AT + 2, 5000);
    put16(rom + PLACE_AT + 24, 0x125);
    put16(rom + PLACE_AT + 26, 0xEE);
    flags[0x125 >> 3] |= 1 << (0x125 & 7);
    assert(m3ds_view_init(&v, rom_memory) && v.town.usable);
    enter(5);
    town_frames(&v, 10);
    assert(v.town.here == 0 && !(v.town.marks & 4));
    v.page = M3DS_PAGE_PARTY;
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);

    /* The battle page: bags but no HP, no tabs, and the switch for the guide. */
    town_rom();
    fresh();
    memcpy(ewram + LIVE + M3DS_BLOCK_SIZE + 0x3C, "\1\74\144\145\146\202\7\145\144\144\145\146\0\1\0\74", 16);
    memcpy(ewram + LIVE + M3DS_BLOCK_SIZE + 0x34, "\1\74\0\0", 4);
    put32(ewram + LIVE + M3DS_BLOCK_SIZE + 0x38, 3);
    m3ds_core_init(&c, rom_memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(m3ds_view_init(&v, rom_memory));
    while (v.items.names == M3DS_NAMES_SEARCHING) m3ds_items_frame(&v.items);
    v.page = M3DS_PAGE_PARTY;
    battle();
    run(&c, 3);
    assert(c.snapshot.battle && c.snapshot.status == M3DS_HIDDEN);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    tap(&v, &c.snapshot, 280, 50); /* removed in the setup: no switch, more room for the party */
    assert(v.guide == M3DS_GUIDE_NONE && v.owner == 5);
    v.owner = 2;
    v.guide = M3DS_GUIDE_OFF;
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    dump(dir, "battle", b);
    assert(memcmp(a, b, sizeof a));
    m3ds_view_frame(&v, &c.snapshot);
    test_battle_touch(dir, &v, &c);
    ewram[LIVE + M3DS_BLOCK_SIZE + 0x3C + 2] = 0; /* used up */
    run(&c, 1);
    assert(!c.snapshot.member[0].item[2] && !c.snapshot.member[0].hp);
    tap(&v, &c.snapshot, 20, 90);
    assert(v.chosen == 0);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "battle-item", a);
    assert(memcmp(a, b, sizeof a));
    tap(&v, &c.snapshot, 95, 90); /* the empty place */
    assert(v.chosen == 0);
    tap(&v, &c.snapshot, 100, 20);
    assert(v.owner == 3 && v.chosen == -1);
    tap(&v, &c.snapshot, 200, 225); /* beside the bag */
    assert(v.chosen == -1);
    v.battle_items = 0;
    tap(&v, &c.snapshot, 30, 225); /* no tabs here */
    assert(v.page == M3DS_PAGE_PARTY);
    v.chosen = -1;
    tap(&v, &c.snapshot, 280, 50);
    assert(v.guide == M3DS_GUIDE_ON && m3ds_view_guide_shown(&v, &c.snapshot));
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    dump(dir, "battle-guide", a);
    tap(&v, &c.snapshot, 100, 85); /* the items are covered */
    assert(v.chosen == -1);
    test_adjust(dir, &v, &c);
    field();
    run(&c, 60);
    assert(!c.snapshot.battle && !m3ds_view_guide_shown(&v, &c.snapshot));
    free(rom);
}

/* ---- Dark in the story's scenes ---- */
static void field_is(int mode, int runs, int kind) {
    ewram[0x5C00] = (uint8_t)mode;
    ewram[0xE094] = (uint8_t)runs;
    put16(ewram + 0xE05A, (unsigned)kind);
}
static void keys_are(unsigned held) { put16(io + 0x130, 0x3FFu & ~held); }

static int story_run(m3ds_story *t, int frames) {
    int on = 0;
    while (frames--) on = m3ds_story_frame(t, 1);
    return on;
}

static void leader_by(int pixels) { put16(ewram + 0xC3C8, (unsigned)(ewram[0xC3C8] | ewram[0xC3C9] << 8) + 16u * (unsigned)pixels); }

static void test_story(void) {
    static uint16_t a[M3DS_WIDTH * M3DS_HEIGHT], b[M3DS_WIDTH * M3DS_HEIGHT];
    m3ds_story t;
    m3ds_core c;
    m3ds_view v;
    int i, k;
    fresh();
    m3ds_story_init(&t, memory);
    put16(ewram + 0x1004, 100);
    put16(ewram + 0x1006, 100);
    keys_are(0);
    field_is(0, 0, 0);
    assert(!story_run(&t, 100));
    /* By itself: dark after a moment, through a fade and into another room. */
    field_is(1, 1, 5);
    assert(!story_run(&t, 119) && story_run(&t, 1) && story_run(&t, 500));
    field_is(6, 1, 5);
    assert(story_run(&t, 60));
    field_is(7, 0, 5);
    assert(story_run(&t, 60));
    field_is(0, 0, 5); /* the next scene follows at once */
    assert(story_run(&t, 3));
    keys_are(1); /* also when the last text was closed with A */
    field_is(1, 1, 5);
    assert(story_run(&t, 100));
    keys_are(0);
    field_is(0, 0, 5);
    assert(story_run(&t, 7) && !story_run(&t, 1) && t.count == 1 && t.last_dark && !t.last_talk);
    /* Somebody was asked: on, however long it takes and whatever is pressed. */
    keys_are(1);
    assert(!story_run(&t, 2));
    field_is(1, 1, 5);
    for (i = 0; i < 40; ++i) { keys_are(i & 1); assert(!story_run(&t, 20)); }
    keys_are(0);
    /* Half a minute is no plain talk. */
    assert(!story_run(&t, 999) && story_run(&t, 1));
    field_is(0, 0, 5);
    assert(!story_run(&t, 8) && t.last_talk && !t.last_moved && t.last_dark);
    /* Nor is one in which the player's character walks. A step aside is. */
    keys_are(1);
    story_run(&t, 1);
    field_is(1, 1, 5);
    assert(!story_run(&t, 40));
    put16(ewram + 0xC3CA, (unsigned)(ewram[0xC3CA] | ewram[0xC3CB] << 8) + 16 * 15);
    assert(!story_run(&t, 2));
    put16(ewram + 0xC3CA, (unsigned)(ewram[0xC3CA] | ewram[0xC3CB] << 8) + 16);
    assert(story_run(&t, 1));
    keys_are(0);
    field_is(0, 0, 5);
    /* It was as short as a hop, so the next one may follow; not for long. */
    assert(story_run(&t, 179) && !story_run(&t, 1) && t.last_moved == M3DS_PLAYER_MOVED);
    /* One too short to be worth it. */
    field_is(1, 1, 5);
    assert(!story_run(&t, 115));
    field_is(0, 0, 5);
    assert(!story_run(&t, 20) && !t.last_talk && !t.last_dark);
    keys_are(1);
    story_run(&t, 1);
    field_is(1, 1, 5);
    story_run(&t, 40);
    keys_are(0);
    /* Unless the camera leaves. */
    put16(ewram + 0x1004, 131);
    assert(!story_run(&t, 2));
    put16(ewram + 0x1004, 132);
    assert(story_run(&t, 1));
    field_is(0, 0, 5);
    assert(!story_run(&t, 8) && t.last_talk && t.last_moved);
    /* L works as A does; A held for long before is no question. */
    keys_are(0x200);
    story_run(&t, 1);
    field_is(1, 1, 5);
    assert(!story_run(&t, 200));
    field_is(0, 0, 5);
    story_run(&t, 20);
    field_is(1, 1, 5);
    assert(story_run(&t, 200));
    keys_are(0);
    /* Shops, menus and battles need the screen; memory that cannot be read, too. */
    field_is(10, 1, 5);
    assert(!story_run(&t, 1));
    field_is(1, 1, 5);
    assert(story_run(&t, 200) && !m3ds_story_frame(&t, 0));
    /* A found item or a call. */
    field_is(0, 0, 5);
    story_run(&t, 20);
    field_is(1, 1, 9);
    assert(!story_run(&t, 500));
    /* Another room under the same talk moves the camera, but not away. */
    field_is(0, 0, 5);
    story_run(&t, 20);
    keys_are(1);
    story_run(&t, 1);
    field_is(1, 1, 5);
    story_run(&t, 50);
    put16(ewram + 0xC3AC, 77);
    put16(ewram + 0x1004, 900);
    assert(!story_run(&t, 100) && t.running && !t.moved);
    keys_are(0);

    /* A river of lily pads: each hop is a press left or right, and the player may wait as long as
     * they like before the next one. Black all the way, until they walk on the other side. */
    {
        static const int wait[5] = {10, 30, 90, 400, 9};
        field_is(0, 0, 5);
        story_run(&t, 100);
        for (i = 0; i < 5; ++i) {
            field_is(1, 1, 5);
            assert(story_run(&t, 20) == (i > 0));
            leader_by(24);
            for (k = 0; k < 75; ++k) assert(story_run(&t, 1) == (i > 0 || k >= 9));
            field_is(0, 0, 5);
            for (k = 0; k < wait[i]; ++k) {
                if (k < 10) leader_by(1); /* to the edge of the pad */
                assert(story_run(&t, 1));
            }
        }
        k = t.count;
        for (i = 0; i < 15; ++i) { leader_by(1); assert(story_run(&t, 1)); }
        leader_by(1);
        assert(!story_run(&t, 1) && t.count == k + 1 && !story_run(&t, 500));
    }
    /* A crossing seen in the real game (room 20): the first two began with A. */
    {
        static const int length[8] = {67, 82, 66, 66, 66, 37, 82, 60}, asked[8] = {1, 1, 0, 0, 0, 0, 0, 1};
        field_is(0, 0, 5);
        story_run(&t, 100);
        for (i = 0; i < 8; ++i) {
            if (asked[i]) { keys_are(1); assert(story_run(&t, 1) == (i > 0)); }
            field_is(1, 1, 5);
            assert(story_run(&t, 10) == (i > 0));
            leader_by(24);
            for (k = 10; k < length[i]; ++k) assert(story_run(&t, 1) == (i > 0 || k >= 29));
            keys_are(0);
            field_is(0, 0, 5);
            for (k = 0; k < 30; ++k) assert(story_run(&t, 1));
        }
        for (i = 0; i < 24; ++i) { leader_by(1); story_run(&t, 1); }
        assert(!t.on && !story_run(&t, 100));
    }
    /* A talk on the far side: the screen is back as soon as it is no hop. */
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    story_run(&t, 40);
    field_is(0, 0, 5);
    assert(story_run(&t, 50));
    keys_are(1);
    story_run(&t, 1);
    field_is(1, 1, 5);
    assert(story_run(&t, 29) && !story_run(&t, 1) && !story_run(&t, 600));
    keys_are(0);
    field_is(0, 0, 5);
    assert(!story_run(&t, 100));
    /* Landing and standing still: back after ten seconds, even so. */
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    assert(story_run(&t, 60));
    field_is(0, 0, 5);
    assert(story_run(&t, 599) && !story_run(&t, 1));
    /* A longer scene in which the player's character walks: back at once. */
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    assert(story_run(&t, 200));
    field_is(0, 0, 5);
    assert(story_run(&t, 7) && !story_run(&t, 1));
    /* A tap between two hops: awake for the rest of the way. */
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    assert(story_run(&t, 60));
    field_is(0, 0, 5);
    assert(story_run(&t, 20));
    t.woken = 1;
    assert(!story_run(&t, 10));
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    assert(!story_run(&t, 60));
    /* After a hop the player talks to somebody: that is not dark. */
    field_is(0, 0, 5);
    story_run(&t, 1);
    leader_by(30);
    story_run(&t, 10);
    field_is(1, 1, 5);
    story_run(&t, 20);
    leader_by(24);
    assert(story_run(&t, 60));
    field_is(0, 0, 5);
    assert(story_run(&t, 20));
    keys_are(1);
    story_run(&t, 1);
    field_is(1, 1, 5);
    assert(!story_run(&t, 300) && t.talk);
    keys_are(0);

    /* The picture: fades, is black, wakes with a tap that does nothing else. */
    field_is(0, 0, 5);
    m3ds_core_init(&c, memory);
    run(&c, 2 * SEARCH_FRAMES);
    assert(m3ds_view_init(&v, memory) && c.snapshot.stage == M3DS_STAGE_PLAY);
    for (i = 0; i < 20; ++i) m3ds_view_frame(&v, &c.snapshot);
    m3ds_view_draw(&v, &c.snapshot, a, M3DS_WIDTH);
    field_is(1, 1, 5);
    for (i = 0; i < 130; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(v.dark > 0 && v.dark < M3DS_DARK);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    for (i = k = 0; i < M3DS_WIDTH * M3DS_HEIGHT; ++i) {
        assert((b[i] & 31) <= (a[i] & 31) && (b[i] >> 5 & 63) <= (a[i] >> 5 & 63) && b[i] >> 11 <= a[i] >> 11);
        k += b[i] != 0;
    }
    assert(k && memcmp(a, b, sizeof a));
    for (i = 0; i < 60; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(v.dark == M3DS_DARK && !m3ds_view_frame(&v, &c.snapshot));
    memset(b, 0xAA, sizeof b);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    for (i = 0; i < M3DS_WIDTH * M3DS_HEIGHT; ++i) assert(!b[i]);
    k = v.page;
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_DOWN, 260, 70);
    for (i = 0; i < 30; ++i) m3ds_view_frame(&v, &c.snapshot);
    m3ds_view_touch(&v, &c.snapshot, M3DS_TOUCH_UP, 260, 70);
    assert(!v.dark && v.page == k);
    m3ds_view_draw(&v, &c.snapshot, b, M3DS_WIDTH);
    assert(!memcmp(a, b, sizeof a));
    for (i = 0; i < 300; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(!v.dark);
    field_is(0, 0, 5);
    for (i = 0; i < 20; ++i) m3ds_view_frame(&v, &c.snapshot);
    field_is(1, 1, 5); /* the next one is dark again; a battle in it is not */
    for (i = 0; i < 200; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(v.dark == M3DS_DARK);
    c.snapshot.battle = 1;
    m3ds_view_frame(&v, &c.snapshot);
    assert(!v.dark);
    c.snapshot.battle = 0;
    for (i = 0; i < 200; ++i) m3ds_view_frame(&v, &c.snapshot);
    v.town.fresh = 1; /* Mapson's mark */
    for (i = 0; i < 200; ++i) m3ds_view_frame(&v, &c.snapshot);
    assert(!v.dark);
    field_is(0, 0, 0);
}

int main(int argc, char **argv) {
    make_rom();
    test_finding();
    test_battle_use();
    test_story();
    test_battle_hides_hp();
    test_reads_only();
    test_view(argc > 1 ? argv[1] : 0);
    test_map();
    test_start(argc > 1 ? argv[1] : 0);
    test_title();
    test_ending();
    test_actions(argc > 1 ? argv[1] : 0);
    test_guests(argc > 1 ? argv[1] : 0);
    test_sound();
    test_items(argc > 1 ? argv[1] : 0);
    test_sprites();
    test_town(argc > 1 ? argv[1] : 0);
    puts("second screen: all tests passed");
    return 0;
}
