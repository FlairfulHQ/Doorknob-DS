/* Plays the shared second screen at random: hours of frames, taps and drags, first
 * on sensible made-up memory, then on memory with rubbish in it. Built with memory
 * checks (see CMakeLists.txt), so a read or write out of bounds ends the test.
 *
 * On sensible memory it also counts the items: whatever is tapped, none may be lost,
 * doubled or left behind a gap, except those that were used or thrown away.
 *
 * Usage: second_screen_stress_test [runs] [first seed] */
#define main second_screen_test_main
#include "second_screen_test.c"
#undef main

#include <time.h>

enum { FRAMES = 6000, PIXELS = M3DS_WIDTH * M3DS_HEIGHT, EDGE = 4096 };

static uint32_t seed;
static uint32_t any(void) { /* xorshift: the same on every machine */
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return seed;
}
static uint32_t below(uint32_t n) { return any() % n; }

static int rubbish; /* also in what is read from the ROM */
static int read_any(void *context, uint32_t a, void *out, uint32_t n) {
    if (!read_rom(context, a, out, n)) return 0;
    if (rubbish && a >= 0x08000000u && !below(400)) {
        uint32_t i;
        for (i = 0; i < n; ++i) ((uint8_t *)out)[i] = (uint8_t)any();
    }
    return 1;
}
static const m3ds_memory any_memory = {read_any, 0};

static void count_items(int bags[256]) {
    int who, i;
    memset(bags, 0, 256 * sizeof *bags);
    for (who = 1; who <= M3DS_CHARACTERS; ++who)
        for (i = 0; i < M3DS_BAG; ++i) {
            const uint8_t *b = block(who) + 0x3C;
            assert(!b[i] || !i || b[i - 1]); /* no gap */
            ++bags[b[i]];
        }
    bags[0] = 0;
}

static void act_and_count(m3ds_core *c, m3ds_view *v, int *done) {
    static uint8_t before[sizeof ewram];
    const m3ds_action a = v->action;
    int was[256], is[256], i, gone = 0, extra = 0;
    m3ds_result r;
    memcpy(before, ewram, sizeof ewram);
    if (!rubbish) count_items(was);
    r = m3ds_action_run(c, &v->items, write_fake, &a, &sound);
    m3ds_view_done(v, r);
    assert(!v->action.what);
    assert(r == M3DS_DONE || !memcmp(before, ewram, sizeof ewram));
    if (rubbish || r != M3DS_DONE) return;
    ++done[a.what];
    count_items(is);
    for (i = 0; i < 256; ++i) {
        if (is[i] < was[i]) gone += was[i] - is[i];
        if (is[i] > was[i]) extra += is[i] - was[i];
    }
    assert(!extra);
    assert(gone == 0 || (gone == 1 && is[a.item] == was[a.item] - 1 && (a.what == M3DS_DO_USE || a.what == M3DS_DO_TOSS)));
    assert(gone == 1 || a.what != M3DS_DO_TOSS);
}

static void world(void) {
    int i, k;
    item_rom(1);
    town_rom();
    full_rom();
    for (i = 1; i < 256; ++i) {
        uint8_t *g = rom + ITEM_DATA_AT + i * 0x6C;
        put32(g + 0x0C, any());
        g[8] = below(8) != 0;
        put32(g + 0x40, below(7)); put32(g + 0x48, below(5));
        put16(g + 0x4E, below(80)); put16(g + 0x50, below(200));
        g[0x52] = (uint8_t)below(18); g[0x54] = (uint8_t)below(3); g[0x6A] = below(3) != 0;
        for (k = 0x10; k < 0x1D; ++k) g[k] = below(4) ? 0 : (uint8_t)any();
    }
    memset(iwram, 0, sizeof iwram);
    fresh();
    battle_menus(6, (int)below(4));
    put_menus();
    for (i = 1; i <= M3DS_CHARACTERS; ++i) {
        const int items = (int)below(M3DS_BAG + 1);
        for (k = 0; k < items; ++k) block(i)[0x3C + k] = (uint8_t)(1 + below(255));
        block(i)[1] = (uint8_t)below(8);
    }
    if (!below(3)) ewram[PARTY + 3] = 11; /* a guest */
    for (i = 0; i < 256; ++i) ewram[PARTY + 0x10 + i] = (uint8_t)below(2);
    ewram[CHAPTER_1 + 2] = below(2) ? 0xFF : 0;
    enter(5);
}

/* One change to the game: a scene, a room, a step, a turn, or rubbish. */
static void something(void) {
    int i;
    switch (rubbish ? below(17) : below(2) ? 0u : below(9)) {
    case 0: case 1: case 2: case 14: case 15: case 16: field(); put32(ewram + 0x2014, 0); break;
    case 3: battle(); put32(ewram + 0x2014, 0x02010000u); break;
    case 4: menu(); break;
    case 5: enter((int)below(1200)); break;
    case 6: look_from((int)below(600) - 40, (int)below(600) - 40); break;
    case 7: battle_menus((int)below(17), (int)below(4)); put_menus(); break;
    case 8: ewram[PARTY + 0x240 + below(256)] ^= (uint8_t)(1u << below(8)); break;
    case 9: for (i = 0; i < 64; ++i) ewram[below(sizeof ewram)] = (uint8_t)any(); break;
    case 10: put32(ewram + 4 * below(sizeof ewram / 4), (2u + below(2)) << 24 | below(0x40000)); break;
    case 11: for (i = 0; i < 64; ++i) ewram[LIVE + below(M3DS_CHARACTERS * M3DS_BLOCK_SIZE)] = (uint8_t)any(); break;
    case 12: for (i = 0; i < 32; ++i) ewram[(below(2) ? 0x2000 : 0x5C00) + below(0x100)] = (uint8_t)any(); break;
    case 13: for (i = 0; i < 16; ++i) io[below(0x60)] = (uint8_t)any(); break;
    }
}

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

int main(int argc, char **argv) {
    static uint16_t px[EDGE + PIXELS + EDGE];
    const int runs = argc > 1 ? atoi(argv[1]) : 20;
    const uint32_t first = argc > 2 ? (uint32_t)atoi(argv[2]) : 1;
    int run_at, i, done[8] = {0};
    long pictures = 0;
    double worst = 0;
    rom = calloc(1, 0x02000000);
    assert(rom);
    make_rom();
    for (i = 0; i < EDGE; ++i) px[i] = px[EDGE + PIXELS + i] = 0xA55A;
    for (run_at = 0; run_at < runs; ++run_at) {
        static m3ds_core c;
        static m3ds_view v;
        int f, x = 0, y = 0;
        seed = (first + (uint32_t)run_at) * 2654435761u | 1u;
        rubbish = 0;
        world();
        m3ds_core_init(&c, any_memory);
        assert(m3ds_view_init(&v, any_memory));
        m3ds_map_init(&map, any_memory);
        v.edit = 1;
        v.guide = (uint8_t)below(3);
        v.battle_items = (uint8_t)below(2); /* off in the app for now, but kept */
        run(&c, 2 * SEARCH_FRAMES);
        for (f = 0; f < FRAMES; ++f) {
            const double begun = now();
            rubbish = run_at % 2 && f > 500;
            if (!below(40)) something();
            m3ds_core_frame(&c, map.live);
            m3ds_items_frame(&v.items);
            m3ds_battle_frame(&v.battle, below(50) ? 0 : (uint16_t)below(0x400));
            m3ds_map_frame(&map, (m3ds_scene)c.scene);
            m3ds_town_frame(&v.town, c.scene == M3DS_SCENE_FIELD && c.snapshot.stage == M3DS_STAGE_PLAY);
            m3ds_rhythm_frame(&v.rhythm);
            m3ds_adjust_frame(&v.adjust, !below(30));
            if (!below(200)) { /* any part of the latency calibration, whatever the battle does */
                v.adjust.state = M3DS_ADJUST_ASK;
                if (below(3)) m3ds_adjust_tap(&v.adjust, 0);
                if (!below(3)) v.adjust.state = (uint8_t)(M3DS_ADJUST_DONE + below(2));
                v.adjust.why = (uint8_t)below(3);
                v.rhythm.state = M3DS_RHYTHM_LIVE;
            }
            /* Most taps miss, so ask for something directly now and then. */
            if (!v.action.what && !below(20)) {
                const m3ds_member *m = &c.snapshot.member[below(M3DS_PARTY_MAX)];
                v.action.what = (uint8_t)(1 + below(6));
                v.action.character = m->character;
                v.action.place = (uint8_t)below(M3DS_BAG + 1);
                v.action.item = v.action.place < M3DS_BAG ? m->item[v.action.place] : 1;
                v.action.other = c.snapshot.member[below(M3DS_PARTY_MAX)].character;
                v.action.to = (uint8_t)below(M3DS_BAG + 1);
            }
            if (!below(100)) v.page = M3DS_PAGE_ITEMS;
            if (v.action.what && !below(3)) {
                if (!rubbish) meters();
                act_and_count(&c, &v, done);
            }
            m3ds_view_frame(&v, &c.snapshot);
            for (i = (int)below(3); i > 0; --i) {
                const int phase = below(12) ? (int)below(3) : M3DS_TOUCH_CANCEL;
                if (phase != M3DS_TOUCH_UP || !below(4)) x = (int)below(340) - 10, y = (int)below(260) - 10;
                m3ds_view_touch(&v, &c.snapshot, (m3ds_touch)phase, x, y);
            }
            if (!below(4)) {
                m3ds_view_draw(&v, &c.snapshot, px + EDGE, M3DS_WIDTH);
                if (m3ds_view_guide_shown(&v, &c.snapshot)) m3ds_view_draw_guide(&v, px + EDGE, M3DS_WIDTH);
                ++pictures;
            }
            if (now() - begun > worst) worst = now() - begun;
        }
        for (i = 0; i < EDGE; ++i) assert(px[i] == 0xA55A && px[EDGE + PIXELS + i] == 0xA55A);
    }
    printf("second screen: %d runs of %d frames, %ld pictures; items put on %d, off %d, given %d, moved %d, used %d, thrown away %d; "
           "longest frame %.1f ms\n", runs, FRAMES, pictures, done[M3DS_DO_EQUIP], done[M3DS_DO_TAKE_OFF], done[M3DS_DO_GIVE],
           done[M3DS_DO_MOVE], done[M3DS_DO_USE], done[M3DS_DO_TOSS], worst);
    return 0;
}
