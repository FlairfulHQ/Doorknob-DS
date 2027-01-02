/* Plays a combo recording (second_screen/m3ds_record.h) back against what we believe about
 * the game and against the guide itself. No game needed, and there is none in a recording.
 *
 *     cc -std=c99 -O2 -Isecond_screen tools/combo_check.c second_screen/m3ds_r*.c \
 *        second_screen/m3ds_timing.c -o combo_check
 *     combo_check RECORDING.txt [-v]        (- reads standard input; -v lists every press)
 *
 * From "Copy" in the app: put the text after "combo recording:" through  base64 -d | gunzip  first.
 * Returns 0 when the game did what the guide expects, 1 when not, 2 without a recording. */
#include "m3ds_record.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WARM = 45, /* frames until the guide and the judging clock know the past */
       SLOW = 4,  /* frames after a press in which its result must show */
       BATTLE = 0x8000, LIST = 0x8100, LIST_ITEM = 0x8200, MUSIC = 0x8300, EVENTS = 0x8400, LISTENERS = 0x8500,
       LISTENER = 0x8600, ATTACK = 0x8700, CLOCK = 0x9900, PLAYER = 0x2D20, TRACKS = 0x4000, PLAYERS = 0x3000, TABLE = 0x2000 };
#define SONG 0x08100000u
#define F(i, name) (frames[i][M3DS_REC_##name])

/* The recorded state, put where the guide looks for it. */
static uint8_t ewram[0x10000], iwram[0x8000], rom[0x4000], *song;
static size_t song_size;

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, unsigned v) { put16(p, v); put16(p + 2, v >> 16); }
static unsigned keys;

static int read_replay(void *context, uint32_t a, void *out, uint32_t n) {
    const struct { uint32_t start; size_t size; const uint8_t *data; } part[] = {
        {0x02000000u, sizeof ewram, ewram}, {0x03000000u, sizeof iwram, iwram}, {0x08000000u, sizeof rom, rom}, {SONG, song_size, song}};
    size_t i;
    (void)context;
    if (a == 0x04000130u && n == 2) { put16(out, 0x3FFu & ~((keys & 1) | (keys & 2) << 8)); return 1; }
    for (i = 0; i < sizeof part / sizeof *part; ++i)
        if (a >= part[i].start && a - part[i].start + (uint64_t)n <= part[i].size) {
            memcpy(out, part[i].data + (a - part[i].start), n);
            return 1;
        }
    return 0;
}
static const m3ds_memory memory = {read_replay, 0};

/* A song without notes, that has the recorded changes of tempo at the recorded times. */
static uint32_t *at_tick;
static unsigned scale;
static int write_song(m3ds_record_frame *frames, int n) {
    const uint32_t first = (uint32_t)F(0, CLOCK), ticks = (uint32_t)F(n - 1, CLOCK) - first;
    uint16_t *tempo;
    uint32_t i, at = 0;
    if (ticks > 1000000u) return 0;
    tempo = calloc(ticks + 1, sizeof *tempo);
    song = realloc(song, 3 * (size_t)ticks + 16);
    at_tick = realloc(at_tick, (ticks + 1) * sizeof *at_tick);
    if (!tempo || !song || !at_tick) exit(2);
    scale = 0x80;
    for (i = 0; i < (uint32_t)n; ++i) if (F(i, TEMPO) > 255) scale = 0x100;
    for (i = 1; i < (uint32_t)n; ++i) {
        const uint32_t clock = (uint32_t)F(i, CLOCK) - first;
        if (clock > ticks) { free(tempo); return 0; }
        if (F(i, TEMPO) != F(i - 1, TEMPO) && clock) tempo[clock - 1] = (uint16_t)F(i, TEMPO);
    }
    for (i = 0; i < ticks; ++i) {
        at_tick[i] = at;
        if (tempo[i]) { song[at++] = 0xBB; song[at++] = (uint8_t)(scale == 0x80 ? tempo[i] : tempo[i] / 2); }
        song[at++] = 0x81; /* rest 1 */
    }
    at_tick[ticks] = at;
    song[at++] = 0x81; song[at++] = 0xB2; put32(song + at, SONG + at - 2);
    song_size = at + 4;
    free(tempo);
    return 1;
}

static void restore(m3ds_record_frame *frames, int i) {
    uint8_t *const m = ewram + MUSIC, *const p = iwram + PLAYER, *const t = iwram + TRACKS, *const a = ewram + ATTACK;
    memset(ewram, 0, sizeof ewram); memset(iwram, 0, sizeof iwram); memset(rom, 0, sizeof rom);
    put32(ewram + 0x2014, 0x02000000u + BATTLE);
    put32(ewram + 0x1CC8, 0x02000000u + CLOCK); put32(ewram + CLOCK + 0x20, (unsigned)F(i, TIME));
    put32(ewram + BATTLE + 0x34, 0x02000000u + LIST);
    put32(ewram + LIST + 0x24, 1); put32(ewram + LIST + 0x28, 0x02000000u + LIST_ITEM);
    put32(ewram + LIST_ITEM, 0x02000000u + MUSIC);
    put32(m + 8, F(i, COMBO) != M3DS_COMBO_NONE); put32(m + 12, 0x02000000u + EVENTS);
    put32(ewram + EVENTS + 8, 1); put32(ewram + EVENTS + 12, 0x02000000u + LISTENERS);
    put32(ewram + LISTENERS, 0x02000000u + LISTENER); put32(ewram + LISTENER + 8, 0x02000000u + ATTACK);
    put32(a + 0x4C, (unsigned)F(i, ALLOWANCE)); put32(a + 0x50, (unsigned)F(i, HITS)); put32(a + 0x58, (unsigned)F(i, COMBO));
    put16(m + 0x20, (unsigned)F(i, SONG)); put32(m + 0x24, 0x08000000u + PLAYERS); put32(m + 0x3C, 0x08000000u + TABLE + 8);
    put32(m + 0x40, (unsigned)F(i, FRAMES)); put32(m + 0x44, (unsigned)F(i, TICK)); m[0x48] = (uint8_t)F(i, LAST);
    put32(m + 0x4C, (unsigned)F(i, START)); put16(m + 0x50, (unsigned)F(i, LENGTH)); put32(m + 0x58, (unsigned)F(i, INSIDE));
    put16(rom + TABLE + 8, 1); put16(rom + TABLE + 10, (unsigned)F(i, SONG));
    rom[TABLE + 12] = (uint8_t)F(i, GREAT); rom[TABLE + 13] = (uint8_t)F(i, OKAY);
    put32(rom + PLAYERS, 0x03000000u + PLAYER);
    put32(p + 4, 1); p[8] = 1; put32(p + 0x0C, (unsigned)F(i, CLOCK));
    put16(p + 0x1E, scale); put16(p + 0x20, (unsigned)F(i, TEMPO)); put16(p + 0x22, (unsigned)F(i, SUM));
    put32(p + 0x2C, 0x03000000u + TRACKS);
    t[0] = 0x80; put32(t + 0x40, SONG + at_tick[(uint32_t)F(i, CLOCK) - (uint32_t)F(0, CLOCK)]);
    keys = (unsigned)F(i, KEYS);
}

/* What was found, in all recordings together. */
static struct {
    int runs, frames, long_frames, skipped;
    int clock_wrong, judged, judge_wrong, replayed, green_wrong;
    int presses, on_time, wrong, spent, unread, no_press, hit_at[2], fits[5], decided;
    int seen, seen_hit, seen_free, hits, free_hits, shifted[7];
    int cost[17], cost_count[17], cost_differs;
} all;
static int verbose;

/* Does the game judge every frame as we think? */
static void check_judging(m3ds_record_frame *frames, int n) {
    m3ds_timing timing;
    int i;
    m3ds_timing_start(&timing, F(0, LATER));
    for (i = 0; i + 1 < n; ++i) {
        const int32_t step = F(i + 1, TIME) - F(i, TIME);
        uint32_t tick, frame, length, start, now, great = (uint32_t)F(i, GREAT), okay = (uint32_t)F(i, OKAY);
        int inside;
        if (step == 0) ++all.long_frames;
        else if (step != 1) ++all.clock_wrong;
        if (F(i + 1, FRAMES) == F(i, FRAMES)) continue; /* not judged in this one */
        tick = (m3ds_timing_judge(&timing, (uint32_t)F(i, CLOCK)) + 1) % 24;
        if (i < WARM) continue;
        frame = (uint32_t)F(i, FRAMES) + 1;
        length = (uint32_t)F(i, LENGTH); start = (uint32_t)F(i, START);
        if (tick < (uint32_t)F(i, LAST)) { length = (frame - start) & 0xFFFF; start = frame; }
        now = tick * (length ? length : 1);
        inside = now <= great * 24 || now >= ((length ? length : 1) - great) * 24 ? 0
                 : now <= okay * 24 || now >= ((length ? length : 1) - okay) * 24 ? 1 : 2;
        ++all.judged;
        if (tick != (uint32_t)F(i + 1, TICK) || length != (uint32_t)F(i + 1, LENGTH) || inside != F(i + 1, INSIDE)) {
            if (++all.judge_wrong <= 5)
                printf("  frame %d: judged %d at tick %d of a %d frame beat, expected %d at %u of %u\n", i + 1, F(i + 1, INSIDE), F(i + 1, TICK),
                       F(i + 1, LENGTH), inside, tick, length);
        }
    }
}

/* The guide's code of today, on the recorded battle. */
static void check_guide(m3ds_record_frame *frames, int n) {
    m3ds_rhythm r;
    m3ds_timing timing;
    int i;
    /* Easier Combos is gone, and the guide no longer knows its windows. */
    if (F(0, EASIER) || !write_song(frames, n)) { ++all.skipped; return; }
    m3ds_rhythm_init(&r, memory);
    m3ds_timing_start(&timing, F(0, LATER));
    r.timing = &timing;
    for (i = 0; i < n; ++i) {
        restore(frames, i);
        r.lead = (uint8_t)F(i, LEAD);
        m3ds_rhythm_frame(&r);
        if (i + 1 < n && F(i + 1, FRAMES) != F(i, FRAMES)) m3ds_timing_judge(&timing, (uint32_t)F(i, CLOCK));
        if (i < WARM || i + WARM > n || F(i, COMBO) == M3DS_COMBO_NONE || F(i, COMBO) == M3DS_COMBO_OVER) continue;
        ++all.replayed;
        if (m3ds_rhythm_green(&r) != F(i, GREEN) && ++all.green_wrong <= 5)
            printf("  frame %d: green was %s, the guide now says %s\n", i, F(i, GREEN) ? "on" : "off", F(i, GREEN) ? "off" : "on");
    }
}

/* Every press: the game reads it when the battle's clock turns even, and judges by the window of the
 * frame before. The guide sees buttons and window one frame after the game. */
static void check_presses(m3ds_record_frame *frames, int n) {
    int i, k, s;
    for (i = 1; i < n; ++i) {
        int read, before, inside, waiting, result = -1, paid, right, seen;
        if (F(i, HITS) > F(i - 1, HITS) && F(i - 1, COMBO) != M3DS_COMBO_NONE && F(i, COMBO) != M3DS_COMBO_NONE) ++all.hit_at[F(i, TIME) & 1];
        if (!F(i, KEYS) || F(i - 1, KEYS)) continue;
        for (read = i - 1; read + 1 < n && !(F(read, TIME) & 1); ++read) {}
        if (read + SLOW >= n) continue;
        before = F(read, COMBO);
        waiting = before == M3DS_COMBO_WAIT || before == M3DS_COMBO_OPEN || before == M3DS_COMBO_HIT;
        if (!waiting) continue;
        ++all.presses;
        if (!F(read + 1, KEYS)) ++all.unread; /* let go before the game looked */
        inside = F(read, INSIDE);
        for (k = read + 1; k <= read + SLOW && result < 0; ++k) {
            if (F(k, HITS) > F(read, HITS)) result = k;
            else if (F(k, COMBO) == M3DS_COMBO_OVER || F(k, COMBO) == M3DS_COMBO_NONE) break;
        }
        paid = result >= 0 ? F(read, ALLOWANCE) - F(result, ALLOWANCE) : 0;
        if (before == M3DS_COMBO_HIT) right = result < 0;
        else right = inside == 0 ? result >= 0 && !paid : inside == 1 ? result >= 0 : result < 0;
        if (inside == 1 && result < 0 && before != M3DS_COMBO_HIT) { ++all.spent; right = 1; } /* no allowance left? listed below */
        if (!F(read + 1, KEYS)) right = result < 0;
        if (right) ++all.on_time; else ++all.wrong;
        if (before != M3DS_COMBO_HIT) { /* would another frame's window explain it better? */
            ++all.decided;
            for (s = -2; s <= 2; ++s) {
                const int other = read + s >= 0 && read + s < n ? F(read + s, INSIDE) : 2;
                all.fits[s + 2] += result < 0 ? other == 2 : paid ? other == 1 : other == 0;
            }
        }
        if (result >= 0) {
            const int hit = F(result, HITS) & 15 ? F(result, HITS) & 15 : 16;
            ++all.hits; all.free_hits += !paid;
            if (paid) {
                if (all.cost_count[hit]++ && all.cost[hit] != paid) ++all.cost_differs;
                all.cost[hit] = paid;
            }
        }
        seen = i - 1 - F(i, LEAD) >= 0 && F(i - 1 - F(i, LEAD), GREEN) && F(i - 1 - F(i, LEAD), SHOWN);
        if (seen) { ++all.seen; all.seen_hit += result >= 0; all.seen_free += result >= 0 && !paid; }
        for (s = -3; s <= 3; ++s) {
            const int at = i - 1 - F(i, LEAD) - s;
            all.shifted[s + 3] += at >= 0 && at < n && F(at, GREEN) && F(at, SHOWN);
        }
        if (verbose || !right)
            printf("  frame %d: press in the %s window, hits %d, allowance %d: %s%s, paid %d, green on the screen %s%s\n", i,
                   inside == 0 ? "inner" : inside == 1 ? "outer" : "closed", F(read, HITS), F(read, ALLOWANCE), result >= 0 ? "counted" : "not counted",
                   before == M3DS_COMBO_HIT ? " (second press of the beat)" : "", paid, seen ? "yes" : "no", right ? "" : "  <- UNEXPECTED");
        if (read > i) i = read;
    }
    for (i = 1; i < n; ++i) { /* hits without a press that the rule above knows */
        int press = 0;
        if (F(i, HITS) <= F(i - 1, HITS) || F(i - 1, COMBO) == M3DS_COMBO_NONE || F(i, COMBO) == M3DS_COMBO_NONE) continue;
        for (k = i > SLOW + 1 ? i - SLOW - 1 : 1; k <= i + 1 && k < n; ++k) press |= F(k, KEYS) && !F(k - 1, KEYS);
        all.no_press += !press;
    }
}

static void check_run(m3ds_record_frame *frames, int n) {
    if (n < 2) return;
    ++all.runs;
    all.frames += n;
    if (verbose) printf("recording %d: %d frames, song %d, windows %d and %d%s, lead %d, judged %d frames later\n", all.runs, n, F(0, SONG), F(0, GREAT),
                        F(0, OKAY), F(0, EASIER) ? " (Easier Combos)" : "", F(0, LEAD), F(0, LATER));
    check_judging(frames, n);
    check_guide(frames, n);
    check_presses(frames, n);
}

int main(int argc, char **argv) {
    static char text[4096];
    m3ds_record_frame *frames = 0, now;
    int n = 0, room = 0, i, bad = 0;
    double wait = 0, gap_most = 0;
    FILE *f;
    if (argc < 2) { fputs("usage: combo_check RECORDING.txt [-v]\n", stderr); return 2; }
    verbose = argc > 2 && !strcmp(argv[2], "-v");
    f = strcmp(argv[1], "-") ? fopen(argv[1], "r") : stdin;
    if (!f) { perror(argv[1]); return 2; }
    memset(now, 0, sizeof now);
    while (fgets(text, sizeof text, f)) {
        int got;
        if (*text == '#') { fputs(text, stdout); continue; }
        got = m3ds_record_parse(text, now);
        if (!got) { bad += *text != '\n'; continue; }
        /* The start of the file may be cut off, and another song or judging starts over. */
        if (got == 2 || (n && (now[M3DS_REC_SONG] != frames[n - 1][M3DS_REC_SONG] || now[M3DS_REC_LATER] != frames[n - 1][M3DS_REC_LATER] ||
                               now[M3DS_REC_FRAMES] < frames[n - 1][M3DS_REC_FRAMES]))) { check_run(frames, n); n = 0; }
        else if (!n) continue;
        if (n == room && !(frames = realloc(frames, (size_t)(room = room ? 2 * room : 4096) * sizeof *frames))) return 2;
        memcpy(frames[n++], now, sizeof now);
        wait += now[M3DS_REC_WAIT];
        if (now[M3DS_REC_GAP] > gap_most) gap_most = now[M3DS_REC_GAP];
    }
    check_run(frames, n);
    free(frames); free(song); free(at_tick);
    if (!all.runs) { fputs("no combo recording in this file\n", stderr); return 2; }
    printf("%d recordings, %d frames, %d of them took the game too long, longest %.1f ms, picture to judging %.1f ms; %d unreadable lines\n", all.runs,
           all.frames, all.long_frames, gap_most / 10, wait / 10 / all.frames, bad);
    printf("the game\n  battle clock jumped %d times\n  judged as expected in %d of %d frames\n", all.clock_wrong, all.judged - all.judge_wrong, all.judged);
    printf("  %d of %d presses did what the rules say; %d outer ones did not count (allowance?), %d let go unread, %d hits without a press\n",
           all.on_time, all.presses, all.spent, all.unread, all.no_press);
    printf("  hits appear with the battle clock even %d, odd %d\n  window that explains the results, by frame (0 is ours):", all.hit_at[0], all.hit_at[1]);
    for (i = 0; i < 5; ++i) printf("  %+d: %d", i - 2, all.fits[i]);
    printf("  of %d\n  cost of an outer press, by hit:", all.decided);
    for (i = 1; i <= 16; ++i) if (all.cost_count[i]) printf("  %d: %d", i, all.cost[i]);
    printf("%s\n", all.cost_differs ? "  (not always the same)" : "");
    printf("the guide\n  same green as today's code in %d of %d frames%s\n", all.replayed - all.green_wrong, all.replayed, all.skipped ? "; some not replayed" : "");
    printf("  %d presses with green on the screen: %d counted, %d of them free; %d counted in all, %d free\n", all.seen, all.seen_hit, all.seen_free, all.hits, all.free_hits);
    printf("  presses on green if the picture came this many frames later than assumed:");
    for (i = 0; i < 7; ++i) printf("  %+d: %d", i - 3, all.shifted[i]);
    putchar('\n');
    return all.wrong || all.no_press || all.judge_wrong * 200 > all.judged || all.clock_wrong || all.hit_at[1] > all.hit_at[0] / 20;
}
