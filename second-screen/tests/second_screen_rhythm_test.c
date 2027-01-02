/* Tests the rhythm guide against made-up memory: a made-up song played by a
 * small stand-in for the game, which knows the tempo from a list and never
 * looks at the song's commands. Nothing comes from a game.
 *
 * Usage: second_screen_rhythm_test [dump-directory]   (writes .ppm pictures)
 *        second_screen_rhythm_test --record FILE [1|2]   (a combo recording for combo_check; 1 and 2: of a
 *        game that reads the buttons in the wrong frames, or has other windows than its table says) */
#include "m3ds_adjust.h"
#include "m3ds_record.h"
#include "m3ds_rhythm.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

enum { ROM_SONG = 0x1000, ROM_TABLE = 0x2000, ROM_PLAYERS = 0x3000, ROM_SIZE = 0x4000, FRAMES = 1500,
       BATTLE = 0x8000, LIST = 0x8100, LIST_ITEM = 0x8200, MUSIC = 0x8300, EVENTS = 0x8400,
       LISTENERS = 0x8500, LISTENER = 0x8600, ATTACK = 0x8700, PLAYER = 0x2D20, TRACKS = 0x4000 };

enum { FOCUS = 0x8800, FOCUS_LIST = 0x8900, MENU = 0x8A00, HERO = 0x9000, SKILL = 0x9800, CLOCK = 0x9900 }; /* menus; HERO: two of 0x300 */

static uint8_t ewram[0x40000], iwram[0x8000], rom[ROM_SIZE], font[0x100 * 32], skills[0xB00];

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned keys = 0x3FF; /* a pressed button is 0 */

static int read_fake(void *context, uint32_t a, void *out, uint32_t n) {
    const struct { uint32_t start, size; const uint8_t *data; } part[] = {
        {0x02000000u, sizeof ewram, ewram}, {0x03000000u, sizeof iwram, iwram},
        {0x08000000u, sizeof rom, rom}, {0x08CE39F8u, sizeof font, font},
        {0x080CF728u, sizeof skills, skills}};
    size_t i;
    (void)context;
    if (a == 0x04000130u && n == 2) { put16(out, keys); return 1; }
    for (i = 0; i < sizeof part / sizeof *part; ++i)
        if (a >= part[i].start && a - part[i].start + (uint64_t)n <= part[i].size) {
            memcpy(out, part[i].data + (a - part[i].start), n);
            return 1;
        }
    return 0;
}
static const m3ds_memory memory = {read_fake, 0};

static void put32(uint8_t *p, unsigned v) { put16(p, v); put16(p + 2, v >> 16); }

/* The song: parts of so many beats at a tempo, then from the start again. */
typedef struct { int beats, bpm; } part;
static const part *song;
static int parts;
static uint32_t at_tick[4096]; /* where the track reads next once this tick is over */
static uint8_t wait_at[4096];
static int ticks; /* before it starts again */

static void write_song(const part *p, int n) {
    uint8_t *c = rom + ROM_SONG;
    int i, b;
    song = p; parts = n; ticks = 0;
    for (i = 0; i < n; ++i) {
        *c++ = 0xBB; *c++ = (uint8_t)(p[i].bpm / 2);
        for (b = 0; b < p[i].beats; ++b) {
            int k;
            *c++ = 0xBE; *c++ = 100;                        /* volume */
            *c++ = 0xD4; *c++ = 60; *c++ = 100; *c++ = 3;   /* a note with all its values */
            *c++ = 0x8C;                                    /* rest 12 */
            for (k = 0; k < 12; ++k) { at_tick[ticks] = (uint32_t)(c - rom); wait_at[ticks++] = (uint8_t)(11 - k); }
            *c++ = 64;                                      /* the same note again, short form */
            *c++ = 0x8C;
            for (k = 0; k < 12; ++k) { at_tick[ticks] = (uint32_t)(c - rom); wait_at[ticks++] = (uint8_t)(11 - k); }
        }
    }
    *c++ = 0xB2; put32(c, 0x08000000u + ROM_SONG);
}

static int bpm_at(int tick) {
    int i;
    for (i = 0; i < parts; ++i) {
        if (tick < song[i].beats * 24) return song[i].bpm;
        tick -= song[i].beats * 24;
    }
    abort();
}

/* The stand-in game, one frame at a time. */
static struct { unsigned clock, sum, tempo, frames, tick, last, start, length, inside; } g;

static void game_start(int great, int okay) {
    memset(ewram, 0, sizeof ewram); memset(iwram, 0, sizeof iwram);
    memset(&g, 0, sizeof g);
    g.tempo = 150; g.inside = 2;
    put32(ewram + 0x2014, 0x02000000u + BATTLE);
    put32(ewram + BATTLE + 0x34, 0x02000000u + LIST);
    put32(ewram + LIST + 0x24, 1);
    put32(ewram + LIST + 0x28, 0x02000000u + LIST_ITEM);
    put32(ewram + LIST_ITEM, 0x02000000u + MUSIC);
    put16(ewram + MUSIC + 0x20, 1960);
    put32(ewram + MUSIC + 0x24, 0x08000000u + ROM_PLAYERS);
    put32(ewram + MUSIC + 0x3C, 0x08000000u + ROM_TABLE + 8 * 5);
    memset(rom + ROM_TABLE, 0, 8 * 119);
    rom[ROM_TABLE + 4] = 1; rom[ROM_TABLE + 5] = 3;
    put16(rom + ROM_TABLE + 40, 5); put16(rom + ROM_TABLE + 42, 1960);
    rom[ROM_TABLE + 44] = (uint8_t)great; rom[ROM_TABLE + 45] = (uint8_t)okay;
    put32(rom + ROM_PLAYERS, 0x03000000u + PLAYER);
    /* An attack, found through the music's list of listeners. */
    put32(ewram + ATTACK + 0x4C, 100);
}

static void attack(int state, int hits) {
    put32(ewram + MUSIC + 8, state >= 0);
    put32(ewram + MUSIC + 0x0C, 0x02000000u + EVENTS);
    put32(ewram + EVENTS + 8, 1);
    put32(ewram + EVENTS + 12, 0x02000000u + LISTENERS);
    put32(ewram + LISTENERS, 0x02000000u + LISTENER);
    put32(ewram + LISTENER + 8, 0x02000000u + ATTACK);
    put32(ewram + ATTACK + 0x58, (unsigned)state);
    put32(ewram + ATTACK + 0x50, (unsigned)hits);
}

static void game_store(void) {
    uint8_t *p = iwram + PLAYER, *t = iwram + TRACKS, *m = ewram + MUSIC;
    put32(p + 4, 1); p[8] = 2; put32(p + 0x0C, g.clock);
    put16(p + 0x1E, 0x100); put16(p + 0x20, g.tempo); put16(p + 0x22, g.sum);
    put32(p + 0x2C, 0x03000000u + TRACKS);
    if (g.clock == 0) {
        t[0] = 0xC0; put32(t + 0x40, 0x08000000u + ROM_SONG);
    } else {
        const int k = (int)((g.clock - 1) % (unsigned)ticks);
        t[0] = 0x80; t[1] = wait_at[k]; t[7] = 0xD4;
        put32(t + 0x40, 0x08000000u + at_tick[k]);
    }
    put32(m + 0x40, g.frames); put32(m + 0x44, g.tick); m[0x48] = (uint8_t)g.last;
    put32(m + 0x4C, g.start); put16(m + 0x50, g.length); put32(m + 0x58, g.inside);
}

/* Returns 1 on the frame a beat starts. `inside` is when a press counts. */
static m3ds_timing timing; /* later 0: the original timing */
static int game_judge(int great, int okay) {
    unsigned n;
    int beat;
    g.tick = (m3ds_timing_judge(&timing, g.clock) + 1) % 24; ++g.frames;
    beat = g.tick < g.last;
    if (beat) { g.length = g.frames - g.start; g.start = g.frames; }
    g.last = g.tick;
    n = g.length ? g.length : 1;
    g.inside = g.tick * n <= 24u * (unsigned)great || g.tick * n >= 24u * (n - (unsigned)great) ? 0
               : g.tick * n <= 24u * (unsigned)okay || g.tick * n >= 24u * (n - (unsigned)okay) ? 1 : 2;
    return beat;
}

static void game_music(void) {
    g.sum += g.tempo;
    while (g.sum >= 150) {
        g.tempo = (unsigned)bpm_at((int)(g.clock % (unsigned)ticks)) / 2 * 2;
        ++g.clock; g.sum -= 150;
    }
}

/* Every beat and window foretold must be what the game then does. */
static void check_later(const char *what, const part *p, int n, int great, int okay, int later) {
    static uint8_t beat[FRAMES + 200], inside[FRAMES + 200];
    static uint8_t started[FRAMES + 200], original[FRAMES + 200];
    static m3ds_rhythm seen[FRAMES];
    m3ds_rhythm r;
    int f, i, checked = 0;
    write_song(p, n);
    game_start(great, okay);
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, later);
    if (later) r.timing = &timing;
    for (f = 0; f < FRAMES + 200; ++f) {
        game_store();
        if (f < FRAMES) {
            assert(m3ds_rhythm_frame(&r) == 1);
            assert(r.state == M3DS_RHYTHM_LIVE && r.great == great && r.okay == okay);
            seen[f] = r;
        }
        beat[f] = (uint8_t)game_judge(great, okay);
        inside[f] = g.inside < 2;
        game_music();
    }
    for (f = 0; f < FRAMES; ++f) {
        int k = 0;
        assert(seen[f].open == inside[f]);
        for (i = 0; i < M3DS_RHYTHM_AHEAD && k < M3DS_BEATS; ++i) {
            if (!beat[f + i]) continue;
            assert(k < seen[f].count && seen[f].beat[k].at == i);
            assert(inside[f + seen[f].beat[k].open] && inside[f + seen[f].beat[k].close]);
            assert(seen[f].beat[k].open == 0 || !inside[f + seen[f].beat[k].open - 1]);
            assert(seen[f].beat[k].close == M3DS_RHYTHM_AHEAD - 1 || !inside[f + seen[f].beat[k].close + 1]);
            { /* the note arrives in the middle of the whole window, past frames included */
                int lo = f + i, hi = f + i;
                while (lo > 0 && inside[lo - 1]) --lo;
                while (hi + 1 < FRAMES + 200 && inside[hi + 1]) ++hi;
                if (seen[f].beat[k].close < M3DS_RHYTHM_AHEAD - 1) assert(seen[f].beat[k].middle == lo + hi - 2 * f);
            }
            ++k; ++checked;
        }
        assert(k == seen[f].count);
    }
    /* The same windows as the original, only later. The first beat starts the
     * same, so its length is the one difference, and it is over by then. */
    if (later) {
        for (f = 200; f + later < FRAMES; ++f) assert(inside[f + later] == original[f] && beat[f + later] == started[f]);
    } else {
        memcpy(original, inside, sizeof original);
        memcpy(started, beat, sizeof started);
    }
    printf("%s, %d frames later: %d foretold beats right\n", what, later, checked);
}

static void check_song(const char *what, const part *p, int n, int great, int okay) {
    static const int later[] = {0, 1, 11, 14, M3DS_TIMING_MOST};
    size_t i;
    for (i = 0; i < sizeof later / sizeof *later; ++i) check_later(what, p, n, great, okay, later[i]);
}

static void check_combo(void) {
    static const part steady[] = {{4, 120}};
    m3ds_rhythm r;
    write_song(steady, 1); game_start(2, 4); game_store();
    m3ds_rhythm_init(&r, memory);
#define STEP(state, hits, in) (attack(state, hits), put32(ewram + MUSIC + 0x58, in), m3ds_rhythm_frame(&r))
    STEP(-1, 1, 2); assert(r.combo == M3DS_COMBO_NONE && !r.ended);
    STEP(1, 1, 2); assert(r.combo == M3DS_COMBO_WAIT && r.hits == 1);
    STEP(2, 1, 0); STEP(3, 2, 1); assert(r.combo == M3DS_COMBO_HIT && r.clean && r.hits == 2 && r.hit_frames);
    STEP(1, 2, 2); STEP(2, 2, 1); STEP(3, 3, 0); assert(!r.clean);
    STEP(4, 3, 1); assert(r.ended == M3DS_END_TWICE);
    STEP(-1, 3, 2); assert(r.ended == M3DS_END_TWICE && r.hits == 3);
    STEP(1, 1, 2); assert(!r.ended);
    STEP(4, 1, 2); assert(r.ended == M3DS_END_EARLY);
    STEP(2, 1, 1); STEP(4, 1, 2); assert(r.ended == M3DS_END_MISSED);
    /* A press just after it is a late one. One held since before, or long after, is not. */
    keys = 0x3FE; STEP(4, 1, 2); assert(r.ended == M3DS_END_LATE);
    STEP(1, 1, 2); STEP(2, 1, 1); STEP(4, 1, 2); STEP(4, 1, 2); assert(r.ended == M3DS_END_MISSED);
    keys = 0x3FF; for (int i = 0; i < 30; ++i) STEP(4, 1, 2);
    keys = 0x1FF; STEP(4, 1, 2); assert(r.ended == M3DS_END_MISSED);
    keys = 0x3FF;
    STEP(2, 15, 1); STEP(4, 16, 0); assert(r.ended == M3DS_END_DONE && r.hits == 16);
    /* A press at the edge that ends a combo is too early. Only one on the beat that the
     * attack landed in is too soon. The label comes a few frames after the press. */
    for (int landed = 0; landed < 2; ++landed) {
        STEP(-1, 1, 2);
        if (landed) { STEP(1, 1, 0); }
        else { STEP(1, 1, 2); STEP(2, 1, 1); STEP(3, 2, 0); STEP(1, 2, 2); }
        keys = 0x3FE; STEP(4, 2 - landed, landed ? 0 : 2); keys = 0x3FF;
        for (int i = 0; i < 4; ++i) STEP(4, 2 - landed, 1);
        assert(r.ended == (landed ? M3DS_END_BEFORE : M3DS_END_EARLY) && r.press.ended == r.ended);
    }
    /* Unlikely numbers are not an attack. */
    STEP(2, 40, 1); assert(r.combo == M3DS_COMBO_NONE);
#undef STEP
}

/* The A must be green in exactly those frames in which a press, arriving `lead`
 * frames later, counts. The player presses every beat, some frames after the
 * window opens, or never; `land` is when the attack starts, also in the middle of a window. */
static void check_press(const part *p, int n, int lead, int after, int land) {
    static uint8_t green[700], counts[700], pressed[700];
    m3ds_rhythm r;
    int f, state = -1, open_for = 0, greens = 0;
    write_song(p, n); game_start(2, 4);
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, 11);
    r.timing = &timing; r.lead = (uint8_t)lead;
    for (f = 0; f < 700; ++f) {
        unsigned before = g.inside;
        game_store(); attack(state, 1);
        m3ds_rhythm_frame(&r);
        green[f] = (uint8_t)m3ds_rhythm_press_now(&r);
        game_judge(2, 4); game_music();
        if (f == land) state = M3DS_COMBO_WAIT;
        else if (state == M3DS_COMBO_WAIT && before == 2 && g.inside < 2) { state = M3DS_COMBO_OPEN; open_for = 0; }
        else if (state != -1 && g.inside == 2) state = M3DS_COMBO_WAIT; /* unpressed: as if attacking again */
        counts[f] = state == M3DS_COMBO_OPEN;
        pressed[f] = 0;
        if (state == M3DS_COMBO_OPEN && open_for++ == after) { state = M3DS_COMBO_HIT; pressed[f] = 1; }
    }
    for (f = land + 1; f + lead < 700; ++f) {
        int k, meanwhile = 0;
        for (k = 0; k < lead; ++k) meanwhile |= pressed[f + k]; /* nobody can foresee that press */
        if (meanwhile) continue;
        assert(green[f] == counts[f + lead]);
        greens += green[f];
    }
    assert(greens > 20);
}

/* Which skill an action is; 0 takes the action away. */
static void choose(uint32_t at, int skill) {
    static uint32_t next;
    const uint32_t action = SKILL + 0x80 * (next++ % 8);
    put32(ewram + at, skill ? 0x02000000u + action : 0);
    put32(ewram + action + 0x48, 0x080CF728u + 44u * (unsigned)skill);
}

/* hero: whose menu is open, or -1. target: a list on top of it. */
static void menus(int hero, int target) {
    int n = 0;
    put32(ewram + 0x1FAC, 0x02000000u + FOCUS);
    put32(ewram + FOCUS + 0x28, 0x02000000u + FOCUS_LIST);
    put32(ewram + FOCUS_LIST, 0x02000000u + BATTLE + 0x60);
    n = 1;
    if (hero >= 0) {
        put32(ewram + FOCUS_LIST + 4u * n++, 0x02000000u + MENU + 0x140);
        put32(ewram + MENU + 0x1C, 0x09F82990u);
        put32(ewram + MENU + 0x24, 0x02000000u + HERO + 0x300u * (unsigned)hero);
        choose(MENU + 0x38, 0);
    }
    if (target) put32(ewram + FOCUS_LIST + 4u * n++, 0x02000000u + LISTENER);
    put32(ewram + FOCUS + 0x24, (unsigned)n);
}

/* The timing shows from choosing Bash to the end of the turn, and never without it. */
static void check_bash(void) {
    static const part steady[] = {{4, 120}};
    const uint32_t first = HERO + 0x20C, second = HERO + 0x300 + 0x20C;
    m3ds_rhythm r;
    int i, greens = 0;
    for (i = 0; i < 0xB00 / 44; ++i) skills[44 * i] = (uint8_t)i;
    write_song(steady, 1); game_start(2, 4); game_store();
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, 0);
#define LOOK() (m3ds_rhythm_frame(&r), r.bash)
    attack(-1, 1);
    menus(-1, 0); assert(!LOOK());
    menus(0, 0); assert(!LOOK());                               /* the cursor alone is not a choice */
    menus(0, 1); choose(MENU + 0x38, 1); assert(LOOK());        /* Bash: which enemy? */
    menus(0, 0); assert(!LOOK());                               /* changed their mind */
    menus(0, 1); choose(MENU + 0x38, 2); assert(!LOOK());       /* Guard */
    menus(0, 0); choose(first, 1); menus(-1, 0); assert(LOOK());
    menus(1, 0); assert(LOOK());                                /* the next one's menu */
    choose(first, 0); menus(0, 0); assert(!LOOK());             /* back to the first */
    choose(first, 2); menus(1, 0); assert(!LOOK());
    choose(second, 1); menus(-1, 0); assert(LOOK());
    choose(second, 0); assert(LOOK());                          /* their attack begins */
    attack(1, 1); assert(LOOK()); attack(-1, 1); assert(LOOK()); /* and is over; others follow */
    for (i = 0; i < 300; ++i) {
        game_store(); m3ds_rhythm_frame(&r);
        game_judge(2, 4); game_music();
        assert(!m3ds_rhythm_press_now(&r));
        greens += m3ds_rhythm_green(&r);
    }
    assert(greens > 30 && greens < 60); /* 5 of every 30 frames */
    put32(ewram + BATTLE + 0x3C, 1); assert(!LOOK() && !m3ds_rhythm_green(&r)); /* the next turn */
    menus(0, 0); assert(!LOOK());
    /* A combo that is waiting for presses is Bash, even if no menu was recognised. */
    menus(-1, 0); attack(1, 1); assert(LOOK());
    put32(ewram + 0x2014, 0); assert(!LOOK());
#undef LOOK
}

/* A battle played by a made-up player who presses at any moment while green is on the
 * screen, and never otherwise. The picture is visible `picture` ms after its frame, give or
 * take a third of a frame, while the guide was told `told` ms. As in the app, the buttons are
 * taken WAIT_MS after the guide's turn, just before the game's, so the guide sees them a frame
 * later than the game. The game reads them every other frame and judges by the frame before. Attacks land at any moment. Returns how
 * many of 1000 presses count, from the first one on. */
enum { WAIT_MS = 10 };
static int inner; /* and how many of 1000 in the inner window */
/* A recording of the battle, and what is wrong with the game in it. */
static FILE *recording;
static int wrong;
static void write_line(void *context, const char *line) { fputs(line, context); }

static int with_clock = 1;
static int off_clean; /* hits whose "Great!" was not what the game used */
static int play(const part *p, int n, int great, int okay, double picture, double told, int parity) {
    enum { FRAMES_PLAYED = 24000 };
    static uint8_t down[FRAMES_PLAYED + 64];
    const double ms = 59.7275 / 1000;
    m3ds_rhythm r;
    static m3ds_recorder recorder;
    int f, state = -1, hits = 1, wait = 300, allowance = 100, held = 0, tries = 0, good = 0, was_green = 0, run = 0, length = 0, seen = 0, logged = 0, marked = 0, was_inner = -1;
    memset(down, 0, sizeof down);
    write_song(p, n); game_start(great, okay); menus(-1, 0);
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, 5);
    r.timing = &timing;
    r.lead = (uint8_t)m3ds_rhythm_lead(told - WAIT_MS, 10);
    inner = 0;
    put32(ewram + 0x1FAC, 0x02000000u + FOCUS);
    for (f = 0; f < FRAMES_PLAYED; ++f) {
        const int before = (int)g.inside;
        int now = held, green, i, fresh, left;
        game_store(); attack(state, hits);
        put32(ewram + ATTACK + 0x4C, (unsigned)allowance);
        /* Another party member picks Bash, waits, and swings half a second before it lands. */
        if (state == -1 && wait == 80) { menus(0, 0); }
        if (state == -1 && wait == 79) { menus(-1, 0); }
        choose(HERO + 0x20C, state == -1 && wait <= 80 && wait > 30);
        put32(ewram + 0x1CC8, with_clock ? 0x02000000u + CLOCK : 0);
        put32(ewram + CLOCK + 0x20, (unsigned)(f + parity + 1)); /* read when it turns even */
        keys = f && down[f - 1] ? 0x3FE : 0x3FF;
        m3ds_rhythm_frame(&r);
        if (was_inner >= 0) { off_clean += r.combo == M3DS_COMBO_HIT && r.clean != was_inner; was_inner = -1; }
        green = m3ds_rhythm_green(&r);
        if (recording) {
            m3ds_record_frame now_is;
            const int live = m3ds_record_read(&memory, &r, now_is);
            now_is[M3DS_REC_SHOWN] = 1;
            m3ds_recorder_frame(&recorder, live, now_is, write_line, recording);
        }
        if (state == -1 && wait <= 30) assert(!green); /* it may land in this beat */
        for (i = 0, left = 0; i < r.count + r.is_passing && !left; ++i) { /* green frames left: fewer when it lands just now */
            const m3ds_beat *const b = i < r.count ? &r.beat[i] : &r.passing;
            const int middle = b->press - 2 * r.lead;
            if (abs(middle) <= b->length) left = (middle + b->length) / 2 + 1;
        }
        if (green && !was_green && f > 150 && state > 0 && state != M3DS_COMBO_OVER) {
            const double at = f + picture * ms + (rand() % 100 - 50) / 150.0 + left * (rand() % 1000) / 1000.0 + (2 - WAIT_MS) * ms;
            for (i = 0; i < 5; ++i) down[(int)at + 1 + i] = 1;
        }
        if (green) ++run;
        else if (run) { if (f > 150 && run > length) length = run; run = 0; } /* the first beats are not known yet */
        was_green = green;
        /* The game reads the buttons after the guide. */
        if ((f + parity + (wrong == 1)) % 2 == 0) now = down[f];
        fresh = now && !held;
        held = now;
        if (fresh) ++tries; /* also one that comes when the combo is over already */
        if (fresh && state == M3DS_COMBO_OPEN) { state = M3DS_COMBO_HIT; ++hits; ++good; allowance -= before ? 5 : 0; inner += before == 0; was_inner = before == 0; }
        else if (fresh && (state == M3DS_COMBO_WAIT || state == M3DS_COMBO_HIT)) state = M3DS_COMBO_OVER;
        game_judge(great, okay + (wrong == 2)); game_music();
        if (state == M3DS_COMBO_WAIT && before == 2 && g.inside < 2) state = M3DS_COMBO_OPEN;
        else if (state == M3DS_COMBO_OPEN && g.inside == 2) state = M3DS_COMBO_OVER;
        else if (state == M3DS_COMBO_HIT && g.inside == 2) state = M3DS_COMBO_WAIT;
        if (hits == 16) state = M3DS_COMBO_OVER;
        if (state == M3DS_COMBO_OVER && !--wait) { state = -1; wait = 90 + rand() % 40; hits = 1; allowance = 100; }
        else if (state == -1 && !--wait) { state = M3DS_COMBO_WAIT; wait = 60; }
        if (r.presses != seen) { seen = r.presses; ++logged; marked += r.press.seen; }
    }
    keys = 0x3FF;
    if (getenv("PLAY")) printf("bpm %d win %d picture %.0f told %.0f lead %d par %d: %d of %d, green %d, seen %d of %d, inner %d\n", p->bpm, okay, picture, told, r.lead, parity, good, tries, length, marked, logged, inner);
    if (getenv("PLAY")) printf("checked %u wrong %u\n", r.checked, r.wrong);
    assert(wrong || (tries > 50 && logged > 50 && r.wrong * 500 < r.checked));
    inner = inner * 1000 / tries;
    return good * 1000 / tries;
}

static void check_player(const part *p, int n, int great, int okay) {
    int picture, parity;
    for (parity = 0; parity < 2; ++parity)
        for (picture = 25; picture <= 95; picture += 7) {
            /* The platform assumes a slow panel, 8 ms on the long side. The true time may differ. */
            const int told = picture + 8;
            const int right = play(p, n, great, okay, picture, told, parity);
            const int late = play(p, n, great, okay, picture + 16, told, parity), early = play(p, n, great, okay, picture - 8, told, parity);
            if (!getenv("PLAY")) assert(right == 1000 && late >= 995 && early == 1000);
        }
    /* Without the battle's clock the green is still safe. */
    with_clock = 0;
    assert(play(p, n, great, okay, 50, 58, 0) == 1000 && play(p, n, great, okay, 50, 58, 1) == 1000);
    with_clock = 1;
    assert(!off_clean);
}

/* Every press in the green must get the best the game gives on that beat: nothing to pay
 * where that is possible, and else only a hit. Once in a while the game takes a frame too long. */
static void check_best(const char *what, const part *p, int n, int great, int okay) {
    enum { LONG = 3000 };
    static uint8_t judged[LONG + 200], read[LONG + 200];
    static m3ds_rhythm seen[LONG];
    m3ds_rhythm r;
    unsigned time = 7;
    int f, i, k, perfect = 0, beats = 0, frames = 0;
    write_song(p, n); game_start(great, okay);
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, 5);
    r.timing = &timing;
    put32(ewram + 0x1CC8, 0x02000000u + CLOCK);
    for (f = 0; f < LONG + 200; ++f) {
        game_store();
        put32(ewram + CLOCK + 0x20, time);
        if (f < LONG) { m3ds_rhythm_frame(&r); seen[f] = r; }
        read[f] = f % 701 != 700 && ++time % 2 == 0; /* or the clock stands still */
        judged[f] = (uint8_t)(f ? g.inside : 2); /* by the frame before */
        game_judge(great, okay); game_music();
    }
    for (f = 20; f < LONG; ++f)
        for (i = 0; i < seen[f].count; ++i) {
            const m3ds_beat *const b = &seen[f].beat[i];
            const int from = f + (b->press - b->length) / 2, to = f + (b->press + b->length) / 2;
            int stood = b->close > 100 || b->open == 0, best = 2;
            for (k = f - 1; k <= f + b->close + 3; ++k) stood |= k % 701 == 700; /* nobody can foresee that */
            if (stood) continue;
            assert((b->press + b->length) % 2 == 0 && to >= from);
            for (k = f + b->open; k <= f + b->close + 1; ++k) if (read[k] && judged[k] < best) best = judged[k];
            assert(b->perfect == (best == 0));
            for (k = from; k <= to; ++k) assert(judged[read[k] ? k : k + 1] == best);
            if (best == 0) assert(judged[read[from - 1] ? from - 1 : from] && judged[read[to + 1] ? to + 1 : to + 2]); /* and it is all of them */
            ++beats; perfect += b->perfect; frames += to - from + 1;
        }
    assert(beats > 1000 && r.exact + 60 > r.checked);
    printf("%s: green %.1f frames on average, %d%% of the beats have a perfect press\n", what, (double)frames / beats, perfect * 100 / beats);
}

/* The latency calibration, for a made-up player whose presses come `habit` ms after the middle
 * line's picture is halfway through its frame, give or take `spread`. Every `skip`th line gets
 * no press. Returns the state it ends in. */
static int adjust(m3ds_adjust *a, double picture, double habit, int spread, int skip) {
    enum { LONG = 2200 };
    static uint8_t down[LONG];
    const double ms = 59.7275 / 1000;
    int f, i;
    a->state = M3DS_ADJUST_ASK;
    assert(m3ds_adjust_tap(a, 0) && a->state == M3DS_ADJUST_RUN);
    memset(down, 0, sizeof down);
    for (i = 0; i < M3DS_ADJUST_LINES; ++i) {
        const int off = spread ? (rand() % spread + rand() % spread + rand() % spread) * 2 / 3 - spread : 0;
        const double at = a->at[i] + 0.5 + (picture + habit + off + 2 - WAIT_MS) * ms;
        assert(i == 0 || a->at[i] - a->at[i - 1] >= 40);
        for (f = 0; f < 6 && !(skip && i % skip == 0); ++f) down[(int)at + 1 + f] = 1;
    }
    for (f = 1; a->state == M3DS_ADJUST_RUN; ++f) {
        assert(f < LONG);
        m3ds_adjust_frame(a, down[f - 1]); /* as in play(): a frame after the game */
    }
    return a->state;
}

/* With its result a press on green counts, whatever the screen's delay is. */
static void check_adjust(const part *p, int n, int great, int okay) {
    m3ds_adjust a = {0};
    int picture, spread, count = 0, all = 0, worst = 1000;
    for (picture = 12; picture <= 140; picture += 8)
        for (spread = 0; spread <= 60; spread += 30) {
            int right;
            if (adjust(&a, picture, 0, spread, 0) != M3DS_ADJUST_DONE) { assert(spread == 60); continue; }
            right = play(p, n, great, okay, picture, m3ds_rhythm_delay(a.result) + WAIT_MS - 10, picture / 8 % 2);
            assert(spread || right == 1000);
            if (right < worst) worst = right;
            all += right; ++count;
        }
    printf("latency calibration, window %d: %d of 1000 presses on green count, %d in the worst of %d tries\n", okay, all / count, worst, count);
    assert(count > 40 && worst >= 950 && all >= 995 * count);
}

static void check_adjust_ends(void) {
    m3ds_adjust a = {0};
    int f;
    /* Nothing at all, too few, all over the place, and reactions to the line. */
    assert(adjust(&a, 60, 0, 0, 1) == M3DS_ADJUST_FAILED && a.why == M3DS_ADJUST_FEW && !a.wish);
    assert(adjust(&a, 60, 0, 0, 2) == M3DS_ADJUST_FAILED && a.why == M3DS_ADJUST_FEW);
    assert(adjust(&a, 60, 0, 0, 4) == M3DS_ADJUST_DONE);
    assert(adjust(&a, 60, 40, 500, 0) == M3DS_ADJUST_FAILED && a.why == M3DS_ADJUST_UNEVEN);
    assert(adjust(&a, 60, 200, 0, 0) == M3DS_ADJUST_FAILED && a.why == M3DS_ADJUST_SLOW);
    /* Mashing gives no result to save. */
    a.state = M3DS_ADJUST_ASK; m3ds_adjust_tap(&a, 0);
    for (f = 0; a.state == M3DS_ADJUST_RUN; ++f) m3ds_adjust_frame(&a, f / 5 % 2);
    assert(a.state == M3DS_ADJUST_FAILED);
    /* The buttons. */
    assert(!m3ds_adjust_tap(&a, 1) && m3ds_adjust_tap(&a, 0) && a.state == M3DS_ADJUST_RUN);
    assert(!m3ds_adjust_tap(&a, 0) && !m3ds_adjust_tap(&a, 1) && m3ds_adjust_tap(&a, 2) && a.state == M3DS_ADJUST_OFF && !a.wish);
    adjust(&a, 60, 0, 0, 0);
    assert(m3ds_adjust_tap(&a, 0) && a.wish == M3DS_ADJUST_SAVE && a.state == M3DS_ADJUST_OFF);
    a.wish = 0; a.state = M3DS_ADJUST_ASK;
    assert(!m3ds_adjust_tap(&a, 1) && m3ds_adjust_tap(&a, 2) && a.state == M3DS_ADJUST_OFF && !a.wish);
    assert(!m3ds_adjust_tap(&a, 3) && !m3ds_adjust_tap(&a, -1));
}

/* Once the battle is won, lost or left, its music goes on without the guide. */
static void check_decided(void) {
    static const part steady[] = {{4, 120}};
    m3ds_rhythm r;
    int i, result;
    for (result = 0; result <= 5; ++result) {
        write_song(steady, 1); game_start(2, 4); menus(-1, 0);
        m3ds_rhythm_init(&r, memory);
        for (i = 0; i < 100; ++i) {
            game_store(); attack(i < 50 ? 2 : 4, 2);
            put32(ewram + BATTLE + 0x40, i < 60 ? 1 : (unsigned)result);
            m3ds_rhythm_frame(&r);
            if (i < 60 || result < 2) assert(r.drawn);
            else assert(!r.drawn && !r.bash && !m3ds_rhythm_green(&r));
            game_judge(2, 4); game_music();
        }
    }
}

/* Random memory must never crash, hang or be taken for music for long. */
static void check_damage(void) {
    static const part steady[] = {{4, 120}};
    static uint16_t px[320 * 240];
    m3ds_rhythm r;
    int i, k;
    srand(3);
    for (i = 0; i < 3000; ++i) {
        write_song(steady, 1); game_start(2, 4); g.clock = 30; game_store(); attack(2, 3); menus(0, 1); choose(MENU + 0x38, 1);
        for (k = 0; k < 6; ++k) {
            uint8_t *where[] = {ewram + 0x2014, ewram + 0x8000, iwram + PLAYER, iwram + TRACKS, rom + ROM_SONG, rom + ROM_TABLE};
            const int size[] = {4, 0x2000, 0x40, 0xA0, 0x60, 0x40};
            const int w = rand() % 6;
            where[w][rand() % size[w]] = (uint8_t)rand();
        }
        m3ds_rhythm_init(&r, memory);
        m3ds_rhythm_frame(&r); m3ds_rhythm_frame(&r);
        m3ds_rhythm_draw(&r, px, 320);
    }
    memset(ewram, 0, sizeof ewram);
    m3ds_rhythm_init(&r, memory);
    assert(m3ds_rhythm_frame(&r) == 0 && r.state == M3DS_RHYTHM_NO_BATTLE);
}

/* The guide must stay inside its own lines. */
static void check_picture(const char *dir) {
    static const part steady[] = {{4, 120}};
    static uint16_t px[320 * 240];
    m3ds_rhythm r;
    int i, shot;
    for (shot = 0; shot < 3; ++shot) {
        write_song(steady, 1); game_start(2, 4);
        m3ds_rhythm_init(&r, memory);
        for (i = 0; i < 100 + shot * 11; ++i) {
            game_store();
            attack(shot == 0 ? -1 : i < 95 ? 1 : shot == 1 ? 2 : 4, 1 + shot * 4);
            m3ds_rhythm_frame(&r);
            game_judge(2, 4); game_music();
        }
        for (i = 0; i < 320 * 240; ++i) px[i] = 0xF81F;
        m3ds_rhythm_draw(&r, px, 320);
        for (i = 0; i < 320 * 240; ++i) assert((px[i] == 0xF81F) == (i < 320 * M3DS_RHYTHM_TOP));
        if (dir) {
            char name[512];
            FILE *f;
            snprintf(name, sizeof name, "%s/rhythm%d.ppm", dir, shot);
            f = fopen(name, "wb");
            assert(f);
            fprintf(f, "P6 320 240 255\n");
            for (i = 0; i < 320 * 240; ++i) {
                fputc((px[i] >> 11) << 3, f); fputc(((px[i] >> 5) & 63) << 2, f); fputc((px[i] & 31) << 3, f);
            }
            fclose(f);
        }
    }
}

/* A thin line is inside the thick one exactly while A is green. Both are looked for
 * in the picture, on a row that no dot reaches: white, the thick line, white. */
static void check_lines(const part *parts, int n, int great, int okay, int late, int size) {
    static const int line[] = {3, 5, 5, 7};
    enum { MIDDLE = 110, ROW = M3DS_RHYTHM_TOP + 27, FULL = 0xFFFF };
    static uint16_t px[320 * 240];
    const uint16_t *row = px + 320 * ROW;
    m3ds_rhythm r;
    int f, greens = 0;
    write_song(parts, n); game_start(great, okay);
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, late);
    if (late) r.timing = &timing;
    r.size = (uint8_t)size;
    menus(0, 1);
    for (f = 0; f < 600; ++f) {
        int half = 0, x, inside = 0;
        game_store(); attack(-1, 1); choose(MENU + 0x38, 1);
        m3ds_rhythm_frame(&r);
        m3ds_rhythm_draw(&r, px, 320);
        game_judge(great, okay); game_music();
        if (f < 240) continue; /* the music has settled */
        /* A line right beside the thick one may cover one of its white edges. */
        while (half < 40 && row[MIDDLE - half - 1] != FULL && row[MIDDLE + half + 1] != FULL) ++half;
        assert(half >= 2 && half < 40);
        for (x = MIDDLE - half; x + line[size] - 1 <= MIDDLE + half; ++x) {
            int dark = 0;
            while (dark < 8 && !row[x + dark]) ++dark;
            if (dark == line[size] && row[x - 1]) inside = 1;
        }
        assert(inside == m3ds_rhythm_green(&r));
        greens += inside;
    }
    assert(greens > 12);
}

/* A mistake is red for a quarter of a second. The lines to follow are there all the time. */
static void check_why(int state, int press_at, int first) {
    enum { LIVE_LINE = 0, MIDDLE = 110, TOP_ROW = M3DS_RHYTHM_TOP + 18, RED = 0xE945 };
    static const part steady[] = {{8, 120}};
    static uint16_t px[320 * 240];
    m3ds_rhythm r;
    int f, x, red = 0, from = -1, lines = 0;
    write_song(steady, 1); game_start(2, 4);
    m3ds_rhythm_init(&r, memory);
    menus(-1, 0);
    for (f = 0; f < 400; ++f) {
        game_store();
        attack(f < 200 ? -1 : f < 230 ? state : 4, 1);
        keys = press_at >= 0 && f >= press_at && f < press_at + 5 ? 0x3FE : 0x3FF;
        m3ds_rhythm_frame(&r);
        m3ds_rhythm_draw(&r, px, 320);
        game_judge(2, 4); game_music();
        if (f < 230) continue;
        if (px[320 * TOP_ROW + MIDDLE - 4] == RED || px[320 * TOP_ROW + MIDDLE + 4] == RED) { if (from < 0) from = f; ++red; assert(f < from + 15); }
        for (x = 140; x < 300; ++x) lines += px[320 * (M3DS_RHYTHM_TOP + 20) + x] == LIVE_LINE;
        if (f >= 232) assert(px[320 * (M3DS_RHYTHM_TOP + 20) + 312] != 0x52D0); /* never dark */
    }
    keys = 0x3FF;
    assert(red == (first ? 15 : 0) && (!first || from == first));
    assert(lines > 300);
}

int main(int argc, char **argv) {
    static const part steady[] = {{8, 120}}, quick[] = {{4, 150}}, slow[] = {{4, 60}}, fast[] = {{4, 220}};
    static const part uneven[] = {{2, 96}, {3, 144}}, jumps[] = {{1, 180}, {1, 90}, {3, 132}, {1, 200}};
    if (argc > 2 && !strcmp(argv[1], "--record")) {
        recording = fopen(argv[2], "w");
        assert(recording);
        wrong = argc > 3 ? atoi(argv[3]) : 0;
        fputs("# made up\n", recording);
        play(steady, 1, 1, 3, 50, 58, 0);
        play(jumps, 4, 2, 4, 50, 80, 1); /* the picture comes earlier than the guide was told */
        play(steady, 1, 1, 3, 50, 58, 1);
        return fclose(recording);
    }
    check_song("steady", steady, 1, 2, 4);
    check_song("slow", slow, 1, 3, 5);
    check_song("fast", fast, 1, 1, 3);
    check_song("two tempos in turn", uneven, 2, 2, 4);
    check_song("tempo jumps", jumps, 4, 1, 3);
    m3ds_timing_start(&timing, 0);
    for (int land = 300; land < 340; ++land) {
        check_press(steady, 1, 0, 3, land); check_press(steady, 1, 4, 5, land);
        check_press(steady, 1, 0, 99, land); check_press(steady, 1, 4, 99, land); check_press(jumps, 4, 1, 99, land);
        check_press(uneven, 2, 5, 2, land); check_press(jumps, 4, 3, 5, land);
    }
    m3ds_timing_start(&timing, 0);
    check_combo();
    check_bash();
    check_damage();
    check_why(1, -1, 230);   /* ended between beats: too early */
    check_why(2, 245, 245);  /* not pressed, and then too late */
    check_why(2, -1, 0);     /* not pressed at all is no mistake */
    for (int late = 0; late <= 14; late += 7) for (int size = 0; size < M3DS_RHYTHM_SIZES; ++size) {
        check_lines(steady, 1, 1, 3, late, size);
        check_lines(steady, 1, 2, 4, late, size);
        check_lines(slow, 1, 3, 5, late, size);
        check_lines(fast, 1, 1, 3, late, size);
        check_lines(uneven, 2, 2, 4, late, size);
        check_lines(jumps, 4, 1, 3, late, size);
    }
    m3ds_timing_start(&timing, 0);
    check_decided();
    check_player(steady, 1, 1, 3);
    check_player(steady, 1, 2, 4);
    check_player(quick, 1, 1, 3);
    check_player(slow, 1, 3, 5);
    check_best("120, 1 and 3", steady, 1, 1, 3);
    check_best("120, 2 and 4", steady, 1, 2, 4);
    check_best("150, 1 and 3", quick, 1, 1, 3);
    check_best("220, 1 and 3", fast, 1, 1, 3);
    check_best("60, 3 and 5", slow, 1, 3, 5);
    check_best("tempo jumps, 1 and 3", jumps, 4, 1, 3);
    check_adjust(steady, 1, 1, 3);
    check_adjust(steady, 1, 2, 4);
    check_adjust_ends();
    check_picture(argc > 1 ? argv[1] : 0);
    puts("second_screen_rhythm_test: ok");
    return 0;
}
