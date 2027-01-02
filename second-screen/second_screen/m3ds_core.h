/* Shared second screen, core: reads the running game into a small fixed-size
 * snapshot. Used unchanged by Android and, later, the 3DS port.
 *
 * Plain C, no platform or engine headers, no heap, no threads. Call everything
 * from the game thread at vblank, when the game's memory is consistent.
 * This version only reads. Nothing here can change the game. */
#ifndef M3DS_CORE_H
#define M3DS_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    M3DS_CHARACTERS = 13, /* stat blocks the game keeps, Flint first */
    M3DS_PARTY_MAX = 4,   /* playable members shown at once */
    M3DS_NAME_MAX = 8,
    M3DS_BAG = 16,        /* items one character carries */
    M3DS_BLOCK_SIZE = 0x6C
};

/* Copies `size` bytes at a GBA address (work RAM, I/O registers or ROM) into
 * `out`. Returns 0 when the range is not readable. */
typedef int (*m3ds_read_fn)(void *context, uint32_t address, void *out, uint32_t size);

typedef struct {
    m3ds_read_fn read;
    void *context;
} m3ds_memory;

typedef enum {
    M3DS_NO_DATA = 0, /* title screen, or the stats have not been found */
    M3DS_LIVE,        /* values are current */
    M3DS_HIDDEN       /* battle: HP must not be shown (see m3ds_core.c) */
} m3ds_status;

typedef struct {
    uint16_t name[M3DS_NAME_MAX]; /* the game's own character codes */
    uint8_t name_length;
    uint8_t character; /* 1 = Flint, 2 = Lucas, ... */
    uint8_t sprite;    /* the number of their picture in the field */
    uint8_t level, offense, defense, iq, speed;
    uint16_t hp, max_hp, pp, max_pp;
    uint32_t experience;
    uint32_t to_next;       /* EXP missing for the next level, 0 = none or not known */
    uint8_t item[M3DS_BAG]; /* 0 = empty */
    uint16_t equipped;      /* bit per place in the bag */
    uint8_t guest;          /* only comes along: the game gives them no items and no stats of their own */
} m3ds_member;

/* How much may be shown without giving the story away. */
typedef enum {
    M3DS_STAGE_START = 0, /* title, naming, opening scenes: nothing but our name */
    M3DS_STAGE_PROLOGUE,  /* a name and HP */
    M3DS_STAGE_PLAY
} m3ds_stage;

typedef enum {
    M3DS_BLACK_NEVER = 0,
    M3DS_BLACK_CHAPTER_6,
    M3DS_BLACK_ENDING /* from the end of the story's last battle until the title screen */
} m3ds_black;

typedef struct {
    uint8_t stage;  /* m3ds_stage */
    uint8_t status; /* m3ds_status */
    uint8_t battle; /* 1 from the first battle picture until the field is back */
    uint8_t black;  /* m3ds_black: parts of the story with nothing on this screen at all */
    /* In this order: who can be played, guests who hold something, other guests. */
    uint8_t playable; /* the first ones */
    uint8_t bags;     /* the first ones, with the guests who hold something */
    uint8_t count;
    m3ds_member member[M3DS_PARTY_MAX];
    uint8_t has_money;    /* the story has reached chapter 4: nobody knows DP before */
    uint32_t money;       /* DP carried, not the bank; 0 until then */
    uint8_t owned[256 / 8]; /* key items: bit per item number */
} m3ds_snapshot;

typedef enum { M3DS_SCENE_OTHER = 0, M3DS_SCENE_FIELD, M3DS_SCENE_BATTLE } m3ds_scene;

typedef struct {
    m3ds_memory memory;
    m3ds_snapshot snapshot;
    /* Where the stat blocks are; 0 while searching. */
    uint32_t blocks;
    uint32_t matches;     /* places that fit in the last full search */
    uint32_t scan_at, scan_found;
    uint32_t level_table; /* the ROM's EXP per level, 0 = not found */
    uint16_t field_frames, bad_frames;
    uint8_t scene;        /* m3ds_scene */
    uint8_t last_fight;   /* 1 = the story's last battle runs, 2 = it is over and the ending plays */
    uint8_t title;        /* the title screen, or the lists of saves and names behind it: no game runs */
    uint8_t walked;       /* the player has moved the character themselves */
    uint8_t held_frames;  /* direction held while a map was on screen */
    uint8_t steps;        /* pixels the camera followed a held direction */
    int16_t camera[2];
    uint8_t revealed;     /* 0 from battle start until the field is back */
} m3ds_core;

/* 1 for the characters the game does not let the player use, whoever is in the party. */
int m3ds_guest(int character);

void m3ds_core_init(m3ds_core *core, m3ds_memory memory);

/* Once per game frame. `on_map` is 1 while a map is known to be fully on screen
 * (m3ds_map.live); 0 is always safe. */
void m3ds_core_frame(m3ds_core *core, int on_map);

/* Forget everything found, e.g. after a save state was loaded. */
void m3ds_core_reset(m3ds_core *core);

#ifdef __cplusplus
}
#endif
#endif
