#include "m3ds_sound.h"

#include <string.h>

/* The routine that starts a song keeps the addresses of its two tables behind it. */
#define TABLES 0x0808FA40u
#define DRIVER 0x03007FF0u        /* pointer to the sound driver's state */
#define NOW_PLAYING 0x02015EC0u   /* s16 per player: its song, the one before, its volume */
#define BEFORE 0x02015ED8u
#define VOLUME 0x02015EF0u
#define RESTING 0x68736D53u       /* a player's or the driver's mark while nothing works on it */

enum {
    PLAYERS = 10, PLAYER_ROW = 12, SONG_ROW = 8, SONGS = 1968, FULL_VOLUME = 0x100,
    MOST_TRACKS = 16, MOST_NOTES = 32,
    PLAYER_SIZE = 0x40, P_SONG = 0, P_STATUS = 4, P_TRACKS = 8, P_PRIORITY = 9, P_RANKED = 11, P_CLOCK = 12,
    P_TEMPO = 0x1C, P_TEMPO_SCALE = 0x1E, P_TEMPO_NOW = 0x20, P_TEMPO_COUNT = 0x22, P_FADE = 0x24, P_TRACK = 0x2C,
    P_VOICES = 0x30, P_MARK = 0x34,
    TRACK_SIZE = 0x50, T_FLAGS = 0, T_NOTES = 0x20, T_COMMANDS = 0x40, T_USED = 0x80, T_START = 0x40,
    N_STATUS = 0, N_TYPE = 1, N_TRACK = 0x2C, N_NEXT = 0x34,
    D_ECHO = 5
};

typedef struct {
    const m3ds_memory *memory;
    m3ds_write_fn write;
} game;

static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (get16(p + 2) << 16); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

static int get(const game *g, uint32_t from, void *out, uint32_t size) {
    return g->memory->read(g->memory->context, from, out, size);
}
static uint32_t word(const game *g, uint32_t from) {
    uint8_t b[4];
    return get(g, from, b, 4) ? get32(b) : 0;
}
static void put(const game *g, uint32_t to, const void *in, uint32_t size) { g->write(g->memory->context, to, in, size); }
static void put_byte(const game *g, uint32_t to, uint8_t v) { put(g, to, &v, 1); }

static int in_ram(uint32_t at) { return !(at & 3) && (at >> 24 == 2 || at >> 24 == 3); }
static int in_rom(uint32_t at) { return at >> 25 == 4; }

/* A plain channel is told to be silent; the mixed ones only lose their mark. */
static void silence(const game *g, int type) {
    static const uint8_t at[5][2] = {{0, 0}, {0x63, 0x65}, {0x69, 0x6D}, {0x70, 0}, {0x79, 0x7D}};
    const int n = type > 4 ? 4 : type;
    put_byte(g, 0x04000000u + at[n][0], n == 3 ? 0 : 8);
    if (n != 3) put_byte(g, 0x04000000u + at[n][1], 0x80);
}

/* Every note of a track: is the list as it should be, or, with `stop`, end them. */
static int notes(const game *g, uint32_t track, int stop) {
    uint32_t at = word(g, track + T_NOTES);
    int i;
    for (i = 0; at; ++i) {
        uint8_t b[N_NEXT + 4];
        uint32_t next;
        if (i == MOST_NOTES || !in_ram(at) || !get(g, at, b, sizeof b)) return 0;
        next = get32(b + N_NEXT);
        if (stop) {
            static const uint8_t none[4] = {0, 0, 0, 0};
            if (b[N_STATUS]) {
                if (b[N_TYPE] & 7) silence(g, b[N_TYPE] & 7);
                put_byte(g, at + N_STATUS, 0);
            }
            put(g, at + N_TRACK, none, 4);
            if (next == at) put(g, at + N_NEXT, none, 4);
        }
        at = next == at ? 0 : next;
    }
    return 1;
}

int m3ds_sound_play(const m3ds_memory *memory, m3ds_write_fn write, uint32_t sound) {
    const game g = {memory, write};
    uint8_t row[SONG_ROW], header[8 + 4 * MOST_TRACKS], p[PLAYER_SIZE], b[4];
    uint32_t players, songs, player, song, tracks, driver;
    int i, count, index;
    if (!sound || sound >= SONGS || !write) return 0;
    players = word(&g, TABLES);
    songs = word(&g, TABLES + 4);
    if (!in_rom(players) || !in_rom(songs) || !get(&g, songs + SONG_ROW * sound, row, sizeof row)) return 0;
    song = get32(row);
    if (get16(row + 4) >= PLAYERS || !in_rom(song) || !get(&g, song, header, 8) || header[0] > MOST_TRACKS ||
        !get(&g, song, header, 8u + 4u * header[0]))
        return 0;
    player = word(&g, players + PLAYER_ROW * get16(row + 4));
    if (!in_ram(player) || !get(&g, player, p, sizeof p) || get32(p + P_MARK) != RESTING) return 0;
    count = p[P_TRACKS];
    tracks = get32(p + P_TRACK);
    if (count > MOST_TRACKS || !in_ram(tracks)) return 0;
    for (i = 0; i < count; ++i) {
        if (!get(&g, tracks + (uint32_t)i * TRACK_SIZE, b, 1)) return 0;
        if ((b[0] & T_USED) && !notes(&g, tracks + (uint32_t)i * TRACK_SIZE, 0)) return 0;
    }

    /* The game notes what each player has, also when something more important plays on. */
    for (index = 0; word(&g, players + PLAYER_ROW * (uint32_t)index) != player; ++index) {}
    if (!get(&g, NOW_PLAYING + 2u * (uint32_t)index, b, 2)) return 0;
    put(&g, BEFORE + 2u * (uint32_t)index, b, 2);
    put16(b, sound);
    put(&g, NOW_PLAYING + 2u * (uint32_t)index, b, 2);
    put16(b, FULL_VOLUME);
    put(&g, VOLUME + 2u * (uint32_t)index, b, 2);

    if (p[P_RANKED] && p[P_PRIORITY] > header[2]) {
        const uint32_t status = get32(p + P_STATUS);
        uint8_t first = 0;
        const int idle = !(status & 0xFFFFu) || status >> 31;
        if (get32(p + P_SONG) && !get(&g, tracks, &first, 1)) return 0;
        if (!idle || (first & T_START)) return 1; /* as in the game: the other one goes on */
    }
    put32(p + P_SONG, song);
    put32(p + P_STATUS, 0);
    p[P_PRIORITY] = header[2];
    put32(p + P_CLOCK, 0);
    put16(p + P_TEMPO, 150);
    put16(p + P_TEMPO_SCALE, 0x100);
    put16(p + P_TEMPO_NOW, 150);
    put16(p + P_TEMPO_COUNT, 0);
    put16(p + P_FADE, 0);
    put32(p + P_VOICES, get32(header + 4));
    for (i = 0; i < count; ++i) {
        const uint32_t track = tracks + (uint32_t)i * TRACK_SIZE;
        static const uint8_t none[4] = {0, 0, 0, 0};
        if (get(&g, track, b, 1) && (b[0] & T_USED)) {
            notes(&g, track, 1);
            put(&g, track + T_NOTES, none, 4);
        }
        put_byte(&g, track + T_FLAGS, i < header[0] ? T_USED | T_START : 0);
        if (i >= header[0]) continue;
        put(&g, track + T_NOTES, none, 4);
        put(&g, track + T_COMMANDS, header + 8 + 4 * i, 4);
    }
    put(&g, player, p, sizeof p);
    driver = word(&g, DRIVER);
    if ((header[3] & 0x80) && in_ram(driver) && word(&g, driver) == RESTING) put_byte(&g, driver + D_ECHO, header[3] & 0x7F);
    return 1;
}
