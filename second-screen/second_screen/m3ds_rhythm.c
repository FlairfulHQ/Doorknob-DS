#include "m3ds_rhythm.h"

#include <string.h>

#define BATTLE_POINTER 0x02002014u
#define CLOCK_POINTER 0x02001CC8u  /* the battle's clock */
#define FOCUS_POINTER 0x02001FACu  /* the battle's list of open menus */
#define COMMAND_MENU 0x09F82990u   /* what kind of menu it is: the one with Bash */
#define SKILLS 0x080CF728u         /* the characters' skills */
#define SKILLS_SIZE 0xB00u
enum {
    BATTLE_MUSIC = 0x34,                  /* in the battle: its list of music */
    LIST_COUNT = 0x24, LIST_ITEMS = 0x28, /* in that list */
    EVENTS_COUNT = 0x08, EVENTS = 0x0C,   /* in every game object: who listens to it */
    SONG = 0x20, SONG_PLAYER = 0x24, SONG_WINDOWS = 0x3C, SONG_STATE = 0x40,
    ATTACK_STRENGTH = 0x4C, ATTACK_HITS = 0x50, ATTACK_STATE = 0x58,
    WINDOW_ENTRY = 8, WINDOW_ENTRIES = 119,
    TICKS_PER_BEAT = 24, TEMPO_UNIT = 150, TRACKS = 16, TRACK_SIZE = 0x50,
    FOCUS_COUNT = 0x24, FOCUS_ITEMS = 0x28,                /* in the list of open menus */
    MENU_FOCUS = 0x140, MENU_KIND = 0x1C, MENU_PLAYER = 0x24, /* in a command menu */
    MENU_ACTION = 0x38, BATTLE_TURN = 0x3C, BATTLE_RESULT = 0x40,
    PLAYER_ACTION = 0x20C, ACTION_INFO = 0x48, BASH = 1,
    SHOW_END = 75, SHOW_WHY = 15, SHOW_HIT = 18, JUST_LATE = 30, JUST_BEFORE = 45, DECIDE = 3, SWING = 240,
    CLOCK_TIME = 0x20, PAST = 24,
    BUTTONS = 0x04000130, A_OR_L = 0x201
};

static uint32_t get16(const uint8_t *p) { return p[0] | ((uint32_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (get16(p + 2) << 16); }

static int fetch(const m3ds_memory *m, uint32_t at, void *out, uint32_t size) {
    return m->read(m->context, at, out, size);
}

/* A pointer to a game object in work RAM, or 0. */
static uint32_t object_at(const m3ds_memory *m, uint32_t at) {
    uint8_t b[4];
    uint32_t p;
    if (!fetch(m, at, b, 4)) return 0;
    p = get32(b);
    return (p >> 24) == 2 && !(p & 3) ? p : 0;
}

/* ---- The music, played ahead without sound ---- */

typedef struct {
    uint32_t next, stack[3];
    uint8_t playing, wait, level, repeat, running;
} track;

typedef struct {
    const m3ds_memory *memory;
    uint32_t clock, scratch; /* scratch: the few bytes a song can test and jump on */
    uint32_t tempo, tempo_scale, tempo_sum;
    int tracks;
    track t[TRACKS];
} music;

static uint8_t next_byte(const music *p, track *t) {
    uint8_t b = 0xB1; /* unreadable: end of track */
    fetch(p->memory, t->next, &b, 1);
    ++t->next;
    return b;
}

static void jump(const music *p, track *t) {
    uint8_t b[4];
    if (fetch(p->memory, t->next, b, 4)) t->next = get32(b);
    else t->playing = 0;
}

/* A song's test-and-jump command. Values the song changes itself are not
 * followed, because that would need a copy of them; the look-ahead is redone
 * every frame, so it corrects itself. */
static void test_and_jump(const music *p, track *t) {
    const uint8_t op = next_byte(p, t), where = next_byte(p, t);
    uint8_t want = next_byte(p, t), have = 0;
    int yes;
    if (op < 6 || op > 17) return;
    fetch(p->memory, p->scratch + where, &have, 1);
    if (op >= 12) fetch(p->memory, p->scratch + want, &want, 1);
    switch ((op - 6) % 6) {
    case 0: yes = have == want; break;
    case 1: yes = have != want; break;
    case 2: yes = have > want; break;
    case 3: yes = have >= want; break;
    case 4: yes = have <= want; break;
    default: yes = have < want; break;
    }
    if (yes) jump(p, t);
    else t->next += 4;
}

static void command(music *p, track *t) {
    static const uint8_t rest[49] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16,
                                     17, 18, 19, 20, 21, 22, 23, 24, 28, 30, 32, 36, 40, 42, 44, 48, 52,
                                     54, 56, 60, 64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96};
    uint8_t c = next_byte(p, t), b = 0xFF;
    if (c < 0x80) { --t->next; c = t->running; }
    else if (c >= 0xBD) t->running = c;

    if (c >= 0xCF) { /* a note, with up to three values */
        int i;
        for (i = 0; i < 3 && fetch(p->memory, t->next, &b, 1) && b < 0x80; ++i) ++t->next;
        return;
    }
    if (c <= 0xB0) { t->wait = c >= 0x80 ? rest[c - 0x80] : 0; return; }
    switch (c) {
    case 0xB2: jump(p, t); break;
    case 0xB3: /* play a pattern, then come back */
        if (t->level >= 3) { t->playing = 0; break; }
        t->stack[t->level++] = t->next + 4;
        jump(p, t);
        break;
    case 0xB4: if (t->level) t->next = t->stack[--t->level]; break;
    case 0xB5: /* repeat; 0 times means for ever */
        b = next_byte(p, t);
        if (!b || ++t->repeat < b) { jump(p, t); break; }
        t->repeat = 0;
        t->next += 4;
        break;
    case 0xB9: test_and_jump(p, t); break;
    case 0xBB: /* tempo */
        p->tempo = (next_byte(p, t) * 2u * p->tempo_scale) >> 8;
        break;
    case 0xBA: case 0xBC: case 0xBD: case 0xBE: case 0xBF: case 0xC0: case 0xC1:
    case 0xC2: case 0xC3: case 0xC4: case 0xC5: case 0xC8: ++t->next; break;
    case 0xCC: t->next += 2; break;
    case 0xCD:
        b = next_byte(p, t);
        if (b == 0 || b == 3 || b > 11) t->playing = 0;
        else t->next += b == 1 ? 4 : 1;
        break;
    case 0xCE: /* end of a held note, with an optional key */
        if (fetch(p->memory, t->next, &b, 1) && b < 0x80) ++t->next;
        break;
    default: t->playing = 0; break; /* end of track */
    }
}

static int music_read(music *p, const m3ds_memory *memory, uint32_t player) {
    uint8_t b[0x38];
    uint32_t at;
    int i, k, playing = 0;
    memset(p, 0, sizeof *p);
    p->memory = memory;
    /* Bit 31 of the status is set while the song is stopped or paused. */
    if (!fetch(memory, player, b, sizeof b) || (b[7] & 0x80) || b[8] > TRACKS) return 0;
    p->tracks = b[8];
    p->clock = get32(b + 0x0C);
    p->scratch = get32(b + 0x18);
    p->tempo_scale = get16(b + 0x1E);
    p->tempo = get16(b + 0x20);
    p->tempo_sum = get16(b + 0x22);
    at = get32(b + 0x2C);
    for (i = 0; i < p->tracks; ++i) {
        uint8_t s[TRACK_SIZE];
        track *t = &p->t[i];
        if (!fetch(memory, at + (uint32_t)i * TRACK_SIZE, s, sizeof s)) return 0;
        t->playing = s[0] >> 7;
        playing += t->playing;
        t->next = get32(s + 0x40);
        if (s[0] & 0x40) continue; /* not started yet: the rest is reset first */
        t->wait = s[1];
        t->level = s[2] > 3 ? 3 : s[2];
        t->repeat = s[3];
        t->running = s[7];
        for (k = 0; k < 3; ++k) t->stack[k] = get32(s + 0x44 + 4 * k);
    }
    return playing;
}

/* One game frame of music. */
static void music_frame(music *p) {
    p->tempo_sum += p->tempo;
    while (p->tempo_sum >= TEMPO_UNIT) {
        int i;
        for (i = 0; i < p->tracks; ++i) {
            track *t = &p->t[i];
            int guard = 64; /* damaged data must not hang the game */
            while (t->playing && !t->wait) {
                if (!guard--) t->playing = 0;
                else command(p, t);
            }
            if (t->playing) --t->wait;
        }
        ++p->clock;
        p->tempo_sum -= TEMPO_UNIT;
    }
}

/* ---- Beats ---- */

/* The game's own judging, 0 = inner window, 1 = outer window, 2 = outside. */
typedef struct {
    uint32_t frames, tick, last_tick, beat_start, length;
} judge;

static int judge_frame(judge *j, uint32_t clock, uint32_t great, uint32_t okay, int *beat) {
    uint32_t length, now;
    j->tick = (clock + 1) % TICKS_PER_BEAT;
    ++j->frames;
    *beat = j->tick < j->last_tick;
    if (*beat) {
        j->length = (j->frames - j->beat_start) & 0xFFFF;
        j->beat_start = j->frames;
    }
    j->last_tick = j->tick;
    length = j->length ? j->length : 1;
    now = j->tick * length;
    /* Unsigned like the game's: a window longer than the beat never opens late. */
    if (now <= great * TICKS_PER_BEAT || now >= (length - great) * TICKS_PER_BEAT) return 0;
    if (now <= okay * TICKS_PER_BEAT || now >= (length - okay) * TICKS_PER_BEAT) return 1;
    return 2;
}

/* Frames from the first green one to the last: two frames less on either side of a window,
 * one of a short one. A picture that is a frame late or early then still tells the truth. */
static int green_length(int window) { return window < 3 ? window : window < 6 ? window - 2 : window - 4; }

/* Follows the battle's clock. One frame that took the game too long is allowed. */
static void read_clock(m3ds_rhythm *r) {
    const uint32_t clock = object_at(&r->memory, CLOCK_POINTER);
    uint8_t b[4];
    const uint32_t time = clock && fetch(&r->memory, clock + CLOCK_TIME, b, 4) ? get32(b) : r->time;
    r->steps = (uint8_t)(r->steps << 1 | (time == r->time + 1));
    r->time = time;
}

static int clock_known(const m3ds_rhythm *r) {
    const uint8_t missed = (uint8_t)~r->steps;
    return !(missed & (missed - 1));
}

/* When to press for this beat. The game reads the buttons in every other frame and judges
 * by the window of the frame before. So if it judges by frame j, the button must have gone
 * down in j or j + 1, and only every other j is ever used. `inside` starts PAST frames ago. */
static void best_press(const m3ds_rhythm *r, m3ds_beat *b, const uint8_t *inside) {
    const int known = clock_known(r);
    int from = b->middle - b->close, to = b->close, pass, j;
    if (from < -PAST) from = -PAST;
    for (pass = 0; pass < 2 && known; ++pass) {
        int first = 999, last = -999;
        for (j = from; j <= to; ++j) {
            if (inside[PAST + j] > pass || ((r->time + (uint32_t)j) & 1)) continue;
            if (first == 999) first = j;
            last = j;
        }
        if (first == 999) continue;
        b->press = (int16_t)(first + last + 1);
        b->length = (uint8_t)(last - first + 1);
        b->perfect = !pass;
        if (pass) b->length = b->length > 5 ? (uint8_t)(b->length - 4) : 1; /* any press costs the same: the safest */
        return;
    }
    /* Which frames are read is not known: half a frame later on average. */
    b->press = (int16_t)(b->middle + 1);
    b->length = (uint8_t)(to - from > 3 ? green_length(to - from) - 1 : to - from > 0 ? 1 + (to - from) % 2 : 0);
    b->perfect = 0;
}

static void window(const m3ds_rhythm *r, m3ds_beat *b, const uint8_t *all) {
    const uint8_t *const inside = all + PAST;
    b->open = b->close = b->at;
    while (b->open > 0 && inside[b->open - 1] < 2) --b->open;
    while (b->close + 1 < M3DS_RHYTHM_AHEAD && inside[b->close + 1] < 2) ++b->close;
    b->middle = (int16_t)(b->close + (b->open ? b->open : -r->opened));
    best_press(r, b, all);
}

static void look_ahead(m3ds_rhythm *r, music *p, judge j) {
    uint8_t all[PAST + M3DS_RHYTHM_AHEAD], *const inside = all + PAST;
    uint32_t clocks[M3DS_RHYTHM_AHEAD];
    int f;
    r->count = 0;
    for (f = 1; f <= PAST; ++f) inside[-f] = !(r->judged[0] >> (f - 1) & 1) ? 2 : !(r->judged[1] >> (f - 1) & 1);
    for (f = 0; f < M3DS_RHYTHM_AHEAD; ++f) {
        int beat;
        if (f) music_frame(p);
        clocks[f] = p->clock;
        inside[f] = judge_frame(&j, r->timing ? m3ds_timing_ahead(r->timing, clocks, f) : p->clock, r->great, r->okay, &beat);
        if (beat && r->count < M3DS_BEATS) r->beat[r->count++].at = (int16_t)f;
    }
    r->open = inside[0] < 2;
    for (f = 0; f < r->count; ++f) window(r, &r->beat[f], all);
    r->is_passing = r->opened && r->open && !(r->count && r->beat[0].open == 0);
    if (r->is_passing) {
        r->passing.at = 0;
        window(r, &r->passing, all);
        r->passing.at = (int16_t)-(r->since + 1);
    }
}

/* ---- Finding the music and the attack ---- */

/* The game's table of windows. The entry says its own place in the table, so
 * the table can be checked without knowing its address. */
static int read_windows(m3ds_rhythm *r, uint32_t entry) {
    uint8_t e[WINDOW_ENTRY], first[WINDOW_ENTRY];
    uint32_t id, song;
    if ((entry >> 25) != 4 || !fetch(&r->memory, entry, e, sizeof e)) return 0;
    id = get16(e);
    song = get16(e + 2);
    if (id >= WINDOW_ENTRIES || !fetch(&r->memory, entry - id * WINDOW_ENTRY, first, sizeof first)) return 0;
    if (get32(first) != 0 || (song != r->song && id != 0)) return 0;
    if (!e[5] || e[4] > e[5] || e[5] > 30) return 0;
    r->great = e[4];
    r->okay = e[5];
    return 1;
}

/* The attack waiting for presses is the one that listens to the music's beat. */
static uint32_t find_attack(const m3ds_memory *m, uint32_t song) {
    uint8_t b[16];
    uint32_t events, count, i, k;
    if (!fetch(m, song + EVENTS_COUNT, b, 4)) return 0;
    count = get32(b);
    events = object_at(m, song + EVENTS);
    for (i = 0; events && i < count && i < 8; ++i) {
        uint32_t list, listeners;
        if (!fetch(m, events + 16 * i, b, 16)) return 0;
        listeners = get32(b + 8);
        list = get32(b + 12);
        for (k = 0; k < listeners && k < 8; ++k) {
            const uint32_t listener = object_at(m, list + 4 * k);
            const uint32_t who = listener ? object_at(m, listener + 8) : 0;
            uint8_t a[16];
            if (!who || !fetch(m, who + ATTACK_STRENGTH, a, sizeof a)) continue;
            if (get32(a) <= 100 && get32(a + 4) >= 1 && get32(a + 4) <= M3DS_COMBO_MAX &&
                get32(a + 12) >= M3DS_COMBO_WAIT && get32(a + 12) <= M3DS_COMBO_OVER)
                return who;
        }
    }
    return 0;
}

/* The open command menu, also with a target list on top of it, or 0. */
static uint32_t command_menu(const m3ds_memory *m) {
    const uint32_t focus = object_at(m, FOCUS_POINTER);
    uint8_t b[4];
    uint32_t list, count;
    if (!focus || !fetch(m, focus + FOCUS_COUNT, b, 4)) return 0;
    count = get32(b);
    list = object_at(m, focus + FOCUS_ITEMS);
    if (!list || count > 16) return 0;
    while (count--) {
        const uint32_t menu = object_at(m, list + 4 * count) - MENU_FOCUS;
        if (fetch(m, menu + MENU_KIND, b, 4) && get32(b) == COMMAND_MENU) return menu;
    }
    return 0;
}

/* Whether the action stored at an address is Bash. */
static int is_bash(const m3ds_memory *m, uint32_t at) {
    const uint32_t action = object_at(m, at);
    uint8_t b[4];
    uint32_t skill;
    if (!action || !fetch(m, action + ACTION_INFO, b, 4)) return 0;
    skill = get32(b);
    return skill - SKILLS < SKILLS_SIZE && fetch(m, skill, b, 1) && b[0] == BASH;
}

/* From the moment somebody chooses Bash, also while its target is still open, to
 * the end of the turn. Going back in the menus takes it away again. */
static void follow_menu(m3ds_rhythm *r) {
    const m3ds_memory *m = &r->memory;
    const uint32_t battle = object_at(m, BATTLE_POINTER);
    uint32_t menu, player, turn;
    uint8_t b[4];
    int i, chosen = 0;
    if (!battle || !fetch(m, battle + BATTLE_TURN, b, 4)) { r->battle = 0; r->bash = 0; return; }
    turn = get32(b);
    if (battle != r->battle || turn != r->turn) {
        r->bash = 0;
        memset(r->party, 0, sizeof r->party);
        memset(r->chosen, 0, sizeof r->chosen);
        r->swing = 0;
    }
    r->battle = battle;
    r->turn = turn;
    menu = command_menu(m);
    player = menu ? object_at(m, menu + MENU_PLAYER) : 0;
    for (i = 0; i < M3DS_PARTY; ++i) {
        if (player && !r->party[i]) r->party[i] = player;
        if (r->party[i] == player) player = 0;
        if (r->party[i] && is_bash(m, r->party[i] + PLAYER_ACTION)) r->chosen[i] = chosen = 1;
        else if (r->chosen[i]) { /* taken back, or begun */
            r->chosen[i] = 0;
            if (!menu) r->swing = SWING;
        }
    }
    if (r->swing) --r->swing;
    if (menu || r->combo != M3DS_COMBO_NONE) r->swing = 0;
    if (menu) r->bash = (uint8_t)(chosen || is_bash(m, menu + MENU_ACTION));
    else if (chosen || r->combo != M3DS_COMBO_NONE) r->bash = 1; /* a combo is always Bash */
}

/* How far a press that the guide sees in this frame is from the best one, in half frames.
 * The guide runs before fresh buttons come, so the game had this press a frame ago. */
static int off_by(int press) { return -2 - press; }

static int size_of(int x) { return x < 0 ? -x : x; }

/* A or L went down. Notes how far that is from the nearest window. */
static void pressed(m3ds_rhythm *r) {
    const int late = r->late_frames != 0;
    const int waiting = r->combo == M3DS_COMBO_WAIT || r->combo == M3DS_COMBO_OPEN || r->combo == M3DS_COMBO_HIT;
    int i, off = off_by(r->last_press), length = r->last_length;
    if (!late && !waiting) { r->since_idle = 0; return; }
    for (i = 0; !late && i < r->count; ++i) {
        const int o = off_by(r->beat[i].press);
        if (size_of(o) >= size_of(off)) continue;
        off = o;
        length = 2 * r->beat[i].close - r->beat[i].middle;
    }
    r->press.off = (int16_t)off;
    r->press.outside = (int16_t)(size_of(off) > length ? size_of(off) - length : 0);
    r->press.lead = r->lead;
    r->press.seen = r->greens >> (r->lead + 1) & 1; /* the picture on the screen was drawn that long ago */
    r->press.green = r->green;
    r->press.dark = r->dark;
    r->press.hits = r->hits;
    r->press.counted = 0;
    r->deciding = DECIDE;
    r->too_soon = r->landed_in;
    if (late) { r->ended = M3DS_END_LATE; r->ended_frames = SHOW_END + 1; r->late_frames = 0; }
}

/* The game has used the press by now. */
static void decide(m3ds_rhythm *r) {
    if (!r->deciding || --r->deciding) return;
    r->press.ended = r->ended;
    r->press.counted = r->hits > r->press.hits && r->ended != M3DS_END_LATE;
    r->press.clean = r->press.counted && r->clean;
    r->press.hits = r->hits;
    ++r->presses;
    /* On time, but the attack landed in the middle of this beat. Not the player's fault. */
    if (!r->press.counted && r->too_soon && r->ended == M3DS_END_EARLY) r->press.ended = r->ended = M3DS_END_BEFORE;
}

static void follow_combo(m3ds_rhythm *r, uint32_t attack, int inside) {
    const uint8_t before = r->combo, hits = r->hits, held = r->held;
    uint8_t a[16];
    /* The game does not look at a press after the combo is over, so the guide does. */
    r->held = fetch(&r->memory, BUTTONS, a, 2) && (~get16(a) & A_OR_L);
    if (r->late_frames && !--r->late_frames && r->ended == M3DS_END_MISSED) r->ended_frames = SHOW_END + 1; /* now it is sure */
    if (inside == 2) r->landed_in = 0;
    if (r->since_idle < 255) ++r->since_idle;
    if (r->held && !held) pressed(r);
    r->combo = M3DS_COMBO_NONE;
    if (attack && fetch(&r->memory, attack + ATTACK_STRENGTH, a, sizeof a)) {
        r->combo = a[12];
        r->hits = a[4];
    }
    if (r->hit_frames) --r->hit_frames;
    if (r->ended_frames && !--r->ended_frames) r->ended = M3DS_END_NONE;
    if (r->combo != M3DS_COMBO_NONE && r->combo != M3DS_COMBO_OVER) {
        if (before == M3DS_COMBO_NONE || before == M3DS_COMBO_OVER) {
            r->ended = r->ended_frames = r->late_frames = 0;
            r->landed = r->since_idle;
            r->deciding = 0;
            r->landed_in = inside < 2;
        }
        if (r->combo == M3DS_COMBO_HIT && (before != M3DS_COMBO_HIT || hits != r->hits)) {
            r->clean = r->judged[1] >> 1 & 1; /* the game judged by the frame before */
            r->hit_frames = SHOW_HIT;
        }
        return;
    }
    if (before == M3DS_COMBO_NONE || before == M3DS_COMBO_OVER) return;
    r->ended_frames = SHOW_END;
    r->ended = r->hits >= M3DS_COMBO_MAX || hits != r->hits || r->combo == M3DS_COMBO_NONE ? M3DS_END_DONE
               : before == M3DS_COMBO_WAIT                                                ? M3DS_END_EARLY
               : before == M3DS_COMBO_HIT                                                 ? M3DS_END_TWICE
               : inside == 2                                                              ? M3DS_END_MISSED
                                                                                          : M3DS_END_DONE;
    r->late_frames = 0;
    if (r->ended != M3DS_END_MISSED) return;
    if (r->deciding) { r->ended = M3DS_END_LATE; return; } /* pressed, but the game read it too late */
    if (r->hits <= 1 && r->landed < JUST_BEFORE) r->ended = M3DS_END_BEFORE;
    r->late_frames = JUST_LATE + 1;
}

static uint32_t find_song(const m3ds_memory *m, uint32_t battle) {
    uint8_t n[4];
    uint32_t list = object_at(m, battle + BATTLE_MUSIC);
    if (!list || !fetch(m, list + LIST_COUNT, n, 4) || !get32(n)) return 0;
    list = object_at(m, list + LIST_ITEMS);
    return list ? object_at(m, list) : 0;
}

int m3ds_rhythm_judging(const m3ds_memory *m, m3ds_judging *out) {
    const uint32_t battle = object_at(m, BATTLE_POINTER), song = battle ? find_song(m, battle) : 0;
    uint8_t b[0x40], a[16], p[0x24];
    uint32_t attack, clock;
    m3ds_rhythm r;
    memset(out, 0, sizeof *out);
    if (!song || !fetch(m, song + SONG, b, sizeof b)) return 0;
    r.memory = *m;
    r.song = (uint16_t)get16(b);
    out->entry = get32(b + SONG_WINDOWS - SONG);
    if (!read_windows(&r, out->entry)) return 0;
    out->great = r.great;
    out->okay = r.okay;
    out->tick = get32(b + SONG_STATE - SONG + 4);
    out->length = get16(b + SONG_STATE - SONG + 16);
    out->inside = get32(b + SONG_STATE - SONG + 24);
    out->song = r.song;
    out->frames = get32(b + SONG_STATE - SONG);
    out->last = b[SONG_STATE - SONG + 8];
    out->start = get32(b + SONG_STATE - SONG + 12);
    if (fetch(m, get32(b + SONG_PLAYER - SONG), p, 4) && fetch(m, get32(p), p, sizeof p)) {
        out->clock = get32(p + 0x0C);
        out->tempo = get16(p + 0x20);
        out->tempo_sum = get16(p + 0x22);
    }
    clock = object_at(m, CLOCK_POINTER);
    if (clock && fetch(m, clock + CLOCK_TIME, a, 4)) out->time = get32(a);
    attack = find_attack(m, song);
    if (attack && fetch(m, attack + ATTACK_STRENGTH, a, sizeof a)) {
        out->combo = a[12];
        out->hits = a[4];
        out->allowance = a[0];
    }
    return 1;
}

static uint8_t find_music(m3ds_rhythm *r, uint32_t *song, uint8_t b[0x40], music *p) {
    const uint32_t battle = object_at(&r->memory, BATTLE_POINTER);
    uint32_t list, player;
    uint8_t n[4];
    if (!battle) return M3DS_RHYTHM_NO_BATTLE;
    if (fetch(&r->memory, battle + BATTLE_RESULT, n, 4) && get32(n) >= 2 && get32(n) <= 5) return M3DS_RHYTHM_DECIDED;
    list = object_at(&r->memory, battle + BATTLE_MUSIC);
    if (!list || !fetch(&r->memory, list + LIST_COUNT, n, 4)) return M3DS_RHYTHM_NOT_RECOGNISED;
    if (!get32(n)) return M3DS_RHYTHM_NO_MUSIC;
    list = object_at(&r->memory, list + LIST_ITEMS);
    *song = list ? object_at(&r->memory, list) : 0;
    if (!*song) return M3DS_RHYTHM_NO_MUSIC;
    if (!fetch(&r->memory, *song + SONG, b, 0x40)) return M3DS_RHYTHM_NOT_RECOGNISED;
    r->song = (uint16_t)get16(b);
    if (!read_windows(r, get32(b + SONG_WINDOWS - SONG))) return M3DS_RHYTHM_NOT_RECOGNISED;
    if (!fetch(&r->memory, get32(b + SONG_PLAYER - SONG), n, 4)) return M3DS_RHYTHM_NOT_RECOGNISED;
    player = get32(n);
    if ((player >> 24) != 3 && (player >> 24) != 2) return M3DS_RHYTHM_NOT_RECOGNISED;
    return music_read(p, &r->memory, player) ? M3DS_RHYTHM_LIVE : M3DS_RHYTHM_NOT_PLAYING;
}

/* Whether the game will take a press `lead` frames from now, as far as the music goes. */
static int foretell(const m3ds_rhythm *r) {
    int i;
    if (r->is_passing && r->lead <= r->passing.close) return 1;
    for (i = 0; i < r->count; ++i)
        if (r->lead >= r->beat[i].open && r->lead <= r->beat[i].close) return 1;
    return 0;
}

static int showing(const m3ds_rhythm *r) { return r->state == M3DS_RHYTHM_LIVE || r->ended; }

int m3ds_rhythm_frame(m3ds_rhythm *r) {
    const int before = r->drawn;
    uint8_t b[0x40];
    uint32_t song = 0;
    int inside = 2, green;
    music p;
    r->state = find_music(r, &song, b, &p);
    r->count = r->open = 0;
    read_clock(r);
    if (r->state == M3DS_RHYTHM_LIVE) {
        const uint8_t *s = b + SONG_STATE - SONG;
        judge j;
        j.frames = get32(s);
        j.tick = get32(s + 4);
        j.last_tick = s[8];
        j.beat_start = get32(s + 12);
        j.length = get16(s + 16);
        inside = (int)get32(s + 24);
        r->opened = inside < 2 ? (uint8_t)(r->opened + (r->opened < 200)) : 0;
        r->judged[0] = r->judged[0] << 1 | (inside < 2);
        r->judged[1] = r->judged[1] << 1 | (inside < 1);
        look_ahead(r, &p, j);
        r->last_middle = (int16_t)(r->last_middle > -1000 ? r->last_middle - 2 : -1000);
        r->last_press = (int16_t)(r->last_press > -1000 ? r->last_press - 2 : -1000);
        if (r->open && (r->is_passing || r->count)) {
            const m3ds_beat *b = r->is_passing ? &r->passing : &r->beat[0];
            r->last_middle = b->middle;
            r->last_press = b->press;
            r->last_length = (uint8_t)(2 * b->close - b->middle);
        }
        r->since = r->count && r->beat[0].at == 0 ? 0 : (uint16_t)(r->since + (r->since < 999));
    }
    r->was_open = inside < 2;
    if (r->state != M3DS_RHYTHM_LIVE) r->opened = r->is_passing = r->judged[0] = r->judged[1] = 0;
    follow_combo(r, r->state == M3DS_RHYTHM_NOT_PLAYING || r->state == M3DS_RHYTHM_LIVE ? find_attack(&r->memory, song) : 0, inside);
    decide(r);
    follow_menu(r);
    if (r->state == M3DS_RHYTHM_DECIDED) r->ended = r->ended_frames = r->late_frames = r->hit_frames = r->bash = 0;
    green = m3ds_rhythm_green(r);
    r->green = (int16_t)(green && !r->is_green ? 0 : r->green < 999 ? r->green + 1 : 999);
    r->dark = (int16_t)(!green && r->is_green ? 0 : r->dark < 999 ? r->dark + 1 : 999);
    /* Did the game do what the picture said `lead` frames ago? For Copy diagnostics. */
    if (r->state == M3DS_RHYTHM_LIVE && r->steady > r->lead) {
        ++r->checked;
        r->exact += (uint32_t)clock_known(r);
        if ((r->foretold >> r->lead & 1) == (inside < 2)) r->wrong_run = 0;
        else {
            ++r->wrong;
            if (r->wrong_run < 255) ++r->wrong_run;
            if (r->wrong_run > r->wrong_most) r->wrong_most = r->wrong_run;
        }
    }
    r->steady = (uint8_t)(r->state != M3DS_RHYTHM_LIVE ? 0 : r->steady < 99 ? r->steady + 1 : 99);
    r->foretold = r->foretold << 1 | (uint32_t)foretell(r);
    r->is_green = (uint8_t)green;
    r->greens = r->greens << 1 | (uint32_t)green;
    r->drawn = (uint8_t)showing(r);
    return r->drawn || before;
}

/* ---- Picture ---- */

/* Thin black lines travel along a lane to a thick one, from
 * which the A button hangs. A thin line is inside the thick one in the safest part of
 * the time in which the game takes a press, and then the thick one is green. Red only comes after
 * a wrong press. The lane is light while there is something to press or practice. */
enum {
    WIDTH = 320, CARD_X = 6, CARD_Y = M3DS_RHYTHM_TOP + 6, CARD_END = M3DS_RHYTHM_TOP + 138,
    LANE_Y = M3DS_RHYTHM_TOP + 47, LANE_HALF = 32, HEAD = 6, A_END = LANE_Y + LANE_HALF + 32, COUNT_X = 36, LANE_X = 66,
    BUTTON_X = 110, NOTE = 12,
    WORDS_Y = M3DS_RHYTHM_TOP + 122, PIPS_Y = M3DS_RHYTHM_TOP + 153
};
/* The sizes the player can choose. A frame is more pixels in a larger one, so lines, the thick
 * line and the space between them grow together, and a press is right in the same frames. */
static const struct { uint8_t speed, line, head, button, letter, widest; } sizes[M3DS_RHYTHM_SIZES] = {
    {3, 1, 6, 16, 2, 26}, {4, 2, 8, 18, 2, 30}, {5, 2, 10, 20, 2, 34}, {6, 3, 12, 22, 3, 38}}; /* line: either side of the middle pixel */
#define SIZE(r) sizes[(r)->size < M3DS_RHYTHM_SIZES ? (r)->size : 0]
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define WHITE RGB(255, 255, 255)
#define BLACK RGB(0, 0, 0)
#define NIGHT RGB(18, 22, 40)
#define LANE RGB(44, 50, 78)
#define PAPER RGB(222, 226, 238)
#define SLATE RGB(80, 90, 132)
#define EDGE RGB(92, 100, 140)
#define PALE RGB(164, 172, 204)
#define GOLD RGB(250, 196, 52)
#define GREEN RGB(24, 190, 84)
#define RED RGB(236, 40, 44)

typedef struct {
    uint16_t *px;
    int stride;
} picture;

void m3ds_rhythm_init(m3ds_rhythm *r, m3ds_memory memory) {
    memset(r, 0, sizeof *r);
    r->memory = memory;
    r->lead = 4;
    r->since_idle = 255;
    r->last_middle = r->last_press = -1000;
    r->green = r->dark = 999;
    r->colors.back = RGB(18, 22, 44);
    r->colors.line = RGB(48, 56, 92);
    r->colors.text = RGB(244, 240, 224);
    r->colors.quiet = RGB(104, 114, 158);
}

static void box(const picture *p, int x0, int y0, int x1, int y1, uint16_t color) {
    int x, y;
    for (y = y0; y < y1; ++y)
        for (x = x0; x < x1; ++x) p->px[y * p->stride + x] = color;
}

/* Everything between two radii, inside the card; `inner` 0 fills it. */
static void circle(const picture *p, int cx, int cy, int inner, int radius, uint16_t color) {
    int x, y;
    for (y = -radius; y <= radius; ++y)
        for (x = -radius; x <= radius; ++x) {
            const int d = x * x + y * y;
            if (d > radius * radius + radius || (inner && d < inner * inner + inner)) continue;
            if (cx + x < CARD_X || cx + x >= WIDTH - CARD_X || cy + y < CARD_Y) continue;
            p->px[(cy + y) * p->stride + cx + x] = color;
        }
}

/* Our own words in the game's font, centered on x. */
static void words(const m3ds_rhythm *r, const picture *p, int x, int y, const char *s, int size, uint16_t ink) {
    int pass, start = 0, at = 0;
    for (pass = 0; pass < 2; ++pass) {
        const char *c;
        start = pass ? x - (at - size) / 2 : 0;
        at = 0;
        for (c = s; *c; ++c) {
            uint8_t g[32];
            int gx, gy, width = 0;
            if (!fetch(&r->memory, 0x08CE39F8u + 32u * (uint32_t)(*c - ' '), g, sizeof g)) return;
            for (gy = 0; gy < 16; ++gy) {
                const int half = (gy >> 3) * 16 + (gy & 7);
                const unsigned row = ((unsigned)g[half] << 8) | g[half + 8];
                for (gx = 0; gx < 16; ++gx) {
                    const int left = start + at + gx * size;
                    if (!((row << gx) & 0x8000u)) continue;
                    if (gx >= width) width = gx + 1;
                    if (pass && left >= 0 && left + size <= WIDTH)
                        box(p, left, y + gy * size, left + size, y + (gy + 1) * size, ink);
                }
            }
            at += (width ? width + 1 : 4) * size;
        }
    }
}

/* Whether this beat takes a press. A window that is already open only does if the
 * game says so: not after a press, or when the attack landed in the middle of it. */
static int wanted(const m3ds_rhythm *r, const m3ds_beat *b) {
    if (r->combo == M3DS_COMBO_NONE || r->combo == M3DS_COMBO_OVER) return 0;
    return !(r->was_open && b->open == 0) || r->combo == M3DS_COMBO_OPEN;
}

int m3ds_rhythm_press_now(const m3ds_rhythm *r) {
    int i;
    if (r->is_passing && r->lead <= r->passing.close) return wanted(r, &r->passing);
    for (i = 0; i < r->count; ++i)
        if (r->lead >= r->beat[i].open && r->lead <= r->beat[i].close) return wanted(r, &r->beat[i]);
    return 0;
}

/* The reason a combo ended is shown for a quarter of a second, and the lines go on meanwhile. A late press may still come, so "no press" waits for that. */
static int telling(const m3ds_rhythm *r) {
    return r->ended && r->ended_frames > SHOW_END - SHOW_WHY && !(r->ended == M3DS_END_MISSED && r->late_frames);
}

/* Lines to follow outside an attack. */
static int lit(const m3ds_rhythm *r) { return r->bash && (r->combo == M3DS_COMBO_NONE || r->combo == M3DS_COMBO_OVER); }
static int practice(const m3ds_rhythm *r) { return lit(r) && !telling(r); }

int m3ds_rhythm_lead(double picture_ms, double button_ms) {
    const int lead = (int)((picture_ms + button_ms) * 59.7275 / 1000 + 0.5);
    return lead < 0 ? 0 : lead > 12 ? 12 : lead;
}

/* The press was seen a frame after the game had it, and frames are counted from the picture. */
double m3ds_rhythm_delay(int tenths) { return (tenths / 10.0 - 1) * 1000 / 59.7275; }

int m3ds_rhythm_green(const m3ds_rhythm *r) {
    const int all = practice(r) && !r->swing;
    int i;
    for (i = r->is_passing ? -1 : 0; i < r->count; ++i) {
        const m3ds_beat *b = i < 0 ? &r->passing : &r->beat[i];
        const int off = 2 * r->lead - b->press;
        if ((off < 0 ? -off : off) <= b->length) return all || wanted(r, b);
    }
    return 0;
}

/* A pressed note on its way to the count. */
static void note(const picture *p, int x, int y) {
    circle(p, x, y, 0, NOTE, WHITE);
    circle(p, x, y, 0, NOTE - 3, GOLD);
}

static int note_x(const m3ds_rhythm *r, const m3ds_beat *b) {
    return BUTTON_X + (b->press - 2 * r->lead) * SIZE(r).speed / 2;
}

/* Half the thick line: the thin line of the nearest note is on it for every green
 * frame. In slow music the window is a frame or two longer than the song says, because
 * the game counts in ticks, so the window itself is measured. */
static int window_half(const m3ds_rhythm *r) {
    int i, near = 2 * M3DS_RHYTHM_AHEAD, last = green_length(2 * r->okay), half; /* frames from the first to the last */
    for (i = r->is_passing ? -1 : 0; i < r->count; ++i) {
        const m3ds_beat *b = i < 0 ? &r->passing : &r->beat[i];
        const int away = b->press < 2 * r->lead ? 2 * r->lead - b->press : b->press - 2 * r->lead;
        if (away >= near) continue;
        near = away;
        last = b->length;
    }
    half = last * SIZE(r).speed / 2 + SIZE(r).line;
    return half < SIZE(r).widest ? half : SIZE(r).widest;
}

void m3ds_rhythm_clear(const m3ds_rhythm *r, uint16_t *pixels, int stride) {
    const picture p = {pixels, stride};
    box(&p, 0, M3DS_RHYTHM_TOP, WIDTH, M3DS_RHYTHM_TOP + M3DS_RHYTHM_HEIGHT, r->colors.back);
}

void m3ds_rhythm_words(const m3ds_rhythm *r, uint16_t *pixels, int stride, int x, int y, const char *s, uint16_t ink) {
    const picture p = {pixels, stride};
    words(r, &p, x, y, s, 1, ink);
}

/* A line, with a dot to follow that is smaller than the thick line: only the line decides. */
static void thin_line(const m3ds_rhythm *r, const picture *p, int x, int live) {
    const int line = SIZE(r).line, head = SIZE(r).head;
    if (x - line < LANE_X || x + line >= WIDTH - CARD_X) return;
    box(p, x - line, LANE_Y - LANE_HALF + 4, x + line + 1, LANE_Y + LANE_HALF - 4, live ? BLACK : EDGE);
    if (!live) return;
    circle(p, x, LANE_Y, 0, head + 2, BLACK);
    circle(p, x, LANE_Y, 0, head, GOLD);
    box(p, x - line, LANE_Y - head, x + line + 1, LANE_Y + head + 1, BLACK);
}

static void thick_line(const picture *p, int half, uint16_t button, uint16_t edge) {
    box(p, BUTTON_X - half - 2, LANE_Y - LANE_HALF, BUTTON_X + half + 3, LANE_Y + LANE_HALF, edge);
    box(p, BUTTON_X - half, LANE_Y - LANE_HALF, BUTTON_X + half + 1, LANE_Y + LANE_HALF, button);
}

/* The A button hanging from it. A large one covers the end of the lines. */
static void a_button(const m3ds_rhythm *r, const picture *p, uint16_t button, uint16_t edge) {
    const int radius = SIZE(r).button, letter = SIZE(r).letter, y = A_END - radius;
    circle(p, BUTTON_X, y, 0, radius, edge);
    circle(p, BUTTON_X, y, 0, radius - 2, button);
    words(r, p, BUTTON_X, y - 8 * letter, "A", letter, edge);
}

static void lane(const picture *p, uint16_t paper, uint16_t rim, int thick) {
    box(p, CARD_X, CARD_Y, WIDTH - CARD_X, CARD_END, NIGHT);
    box(p, LANE_X, LANE_Y - LANE_HALF, WIDTH - CARD_X, LANE_Y + LANE_HALF, paper);
    box(p, LANE_X, LANE_Y - LANE_HALF, WIDTH - CARD_X, LANE_Y - LANE_HALF + thick, rim);
    box(p, LANE_X, LANE_Y + LANE_HALF - thick, WIDTH - CARD_X, LANE_Y + LANE_HALF, rim);
}

/* The box stays green: a color that changes would be a second thing to react to. */
void m3ds_rhythm_lane(const m3ds_rhythm *r, uint16_t *pixels, int stride, const int16_t *frames, int count) {
    const picture p = {pixels, stride};
    int i;
    lane(&p, PAPER, EDGE, 2);
    thick_line(&p, SIZE(r).speed + SIZE(r).line, GREEN, WHITE);
    for (i = 0; i < count; ++i) thin_line(r, &p, BUTTON_X + frames[i] * SIZE(r).speed, 1);
    a_button(r, &p, GREEN, WHITE);
    box(&p, CARD_X, CARD_Y, LANE_X, CARD_END, NIGHT);
}

void m3ds_rhythm_draw(const m3ds_rhythm *r, uint16_t *pixels, int stride) {
    static const char *const why[] = {"", "Too early!", "No press!", "Too soon!", "Too late!", "Only once!", "Combo over"};
    const picture p = {pixels, stride};
    const int attacking = r->combo != M3DS_COMBO_NONE && r->combo != M3DS_COMBO_OVER;
    const int press = m3ds_rhythm_green(r), ready = lit(r), told = telling(r), flying = r->hit_frames ? SHOW_HIT - r->hit_frames : -1;
    const int wrong = told && r->ended != M3DS_END_MISSED && r->ended != M3DS_END_DONE;
    const int counting = attacking || r->ended;
    const char *say = "Choose Bash to see when to press A";
    uint16_t ink = PALE, button = SLATE, edge = attacking || ready ? WHITE : PALE;
    const uint16_t rim = attacking ? GOLD : EDGE;
    const int thick = attacking ? 4 : 2;
    char hits[3] = "0";
    int i;
    box(&p, 0, M3DS_RHYTHM_TOP, WIDTH, M3DS_RHYTHM_TOP + M3DS_RHYTHM_HEIGHT, r->colors.back);
    if (!showing(r)) return;

    lane(&p, attacking || ready ? PAPER : SLATE, rim, thick);

    if (press) { button = GREEN; edge = WHITE; }
    else if (wrong) { button = RED; edge = WHITE; }
    else if (attacking && flying >= 0 && flying < 6) { button = GOLD; edge = WHITE; }
    else button = BLACK;
    thick_line(&p, window_half(r), button, edge);

    /* Later lines first, so the next one is on top. A pressed one has left the lane. */
    for (i = r->count - 1; i >= (r->is_passing ? -1 : 0); --i) {
        const m3ds_beat *b = i < 0 ? &r->passing : &r->beat[i];
        const int pressed = r->combo == M3DS_COMBO_HIT && r->was_open && b->open == 0;
        if (!pressed) thin_line(r, &p, note_x(r, b), ready || wanted(r, b));
    }

    a_button(r, &p, button, edge);

    /* The count, which a pressed note flies to. */
    box(&p, CARD_X, CARD_Y, LANE_X, CARD_END, NIGHT);
    if (counting) {
        hits[0] = (char)('0' + (r->hits >= 10 ? r->hits / 10 % 10 : r->hits));
        if (r->hits >= 10) hits[1] = (char)('0' + r->hits % 10);
    }
    if (ready && !r->ended) {
        words(r, &p, COUNT_X, LANE_Y - 18, "Get", 1, WHITE);
        words(r, &p, COUNT_X, LANE_Y, "ready", 1, WHITE);
    } else {
        words(r, &p, COUNT_X, LANE_Y - 30, hits, 3, counting ? GOLD : EDGE);
        words(r, &p, COUNT_X, LANE_Y + 16, r->hits == 1 && counting ? "hit" : "hits", 1, counting ? WHITE : EDGE);
    }
    if (attacking && flying >= 0) {
        const int left = SHOW_HIT - flying;
        note(&p, COUNT_X + (BUTTON_X - COUNT_X) * left / SHOW_HIT,
             LANE_Y - 120 * flying * left / (SHOW_HIT * SHOW_HIT));
    }

    if (told) { say = why[r->ended]; ink = wrong ? RED : WHITE; }
    else if (attacking && flying >= 0) { say = r->clean ? "Great!" : "Good!"; ink = GOLD; }
    else if (attacking) { say = "Now! Press A on every green"; ink = WHITE; }
    else if (ready && r->swing) { say = "Wait for the hit"; ink = WHITE; }
    else if (ready) { say = "Line in the green: press A in the attack"; ink = WHITE; }
    words(r, &p, WIDTH / 2, WORDS_Y - 8, say, 1, ink);
    for (i = 0; i < M3DS_COMBO_MAX; ++i) {
        circle(&p, 17 + i * 19, PIPS_Y, 0, 6, r->colors.text);
        circle(&p, 17 + i * 19, PIPS_Y, 0, 4, counting && i < r->hits ? GOLD : r->colors.back);
    }
}
