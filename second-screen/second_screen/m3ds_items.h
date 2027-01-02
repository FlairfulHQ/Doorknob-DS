/* Shared second screen, items: what an item is and what it is called, read from
 * the loaded ROM. Same rules as m3ds_core.h.
 *
 * Item data is at a known address and is checked before use. The address of the
 * names is not known, so they are searched for (see m3ds_items.c). Until they
 * are found, or if they are not, items are shown by their type. */
#ifndef M3DS_ITEMS_H
#define M3DS_ITEMS_H

#include "m3ds_core.h"
#include "m3ds_sign.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    M3DS_ITEMS = 256, M3DS_ITEM_NAME_MAX = 40,
    M3DS_ITEM_TEXT_MAX = 200, M3DS_ICON = 24,
    M3DS_SIGN = 0xFF00, /* stands where a text has a small picture */
    M3DS_NAME_PLACES = 64, M3DS_NAME_CALLS = 6, M3DS_NAME_WORDS = 4,
    M3DS_OTHER_CODES = 8
};

typedef enum {
    M3DS_WEAPON = 0, M3DS_BODY, M3DS_HEAD, M3DS_ARMS, M3DS_FOOD, M3DS_MEDICINE,
    M3DS_BATTLE_ITEM, M3DS_SPECIAL, M3DS_KEY_ITEM, M3DS_KEY_UNUSED, M3DS_ITEM_TYPES
} m3ds_item_type;

typedef enum {
    M3DS_NAMES_SEARCHING = 0,
    M3DS_NAMES_FROM_CODE,  /* the game's own code or text list points at them */
    M3DS_NAMES_FROM_WORDS, /* found by known English item names */
    M3DS_NAMES_NOT_FOUND
} m3ds_names;

typedef struct {
    uint8_t type; /* m3ds_item_type */
    int8_t offense, defense, iq, speed;
    int16_t hp, pp;
    uint32_t wearers; /* bit per character number: who can equip it */
    uint8_t can_toss; /* the game lets the player throw it away */
    uint8_t used_up;  /* gone after use */
    int16_t kindness;
    /* What using it on someone does. */
    uint8_t effect;   /* 3, 4: HP; 5: PP */
    uint8_t target;   /* 2, 4: also works on the fallen */
    uint16_t least, most;
    uint8_t ailment, causes; /* an ailment's number, 0 = none; 1 = causes it, else cures it */
} m3ds_item;

typedef struct {
    m3ds_memory memory;
    uint8_t usable;       /* the item data is where it should be */
    uint8_t names;        /* m3ds_names */
    uint8_t name_length;  /* letters per name in the table */
    uint8_t letter_size;  /* bytes per letter */
    uint8_t loose;        /* entries may hold leftovers after the end code */
    uint32_t name_table;
    uint32_t text_offsets, texts; /* descriptions; 0 = not recognised */
    uint32_t icons, icon_info, icon_colors; /* pictures; 0 = not recognised */
    uint8_t signs, signs_lost; /* descriptions with a small picture; those where it can't be read */
    uint16_t other_code[M3DS_OTHER_CODES]; /* control codes left out of descriptions */
    /* The search. Kept afterwards so that a failed one can be written down. */
    uint32_t text_list, name_block; /* where the game's own way led */
    uint16_t block_length;          /* the letters per name written there */
    uint32_t scan_at;
    uint8_t places, tried, calls;
    uint16_t words;       /* times a known name was seen */
    uint32_t place[M3DS_NAME_PLACES]; /* addresses to try */
    uint64_t sure, fits;  /* bit per place: used by the name routine; holds some names */
    uint32_t call[M3DS_NAME_CALLS];   /* routines the name routine calls */
    uint32_t word[M3DS_NAME_WORDS];   /* the first places of a known name */
} m3ds_items;

void m3ds_items_init(m3ds_items *items, m3ds_memory memory);

/* Once per game frame. Returns 1 when the names were just found. */
int m3ds_items_frame(m3ds_items *items);

/* Returns 0 when there is no such item. */
int m3ds_items_get(const m3ds_items *items, int id, m3ds_item *item);

/* Letters as positions in the ROM's font. Returns their count, 0 if unknown. */
int m3ds_items_name(const m3ds_items *items, int id, uint16_t code[M3DS_ITEM_NAME_MAX]);

/* The game's own description, as one paragraph. Returns its letters, 0 if unknown.
 * Like the game, it shows one small picture at most, where the letter is M3DS_SIGN. */
int m3ds_items_text(const m3ds_items *items, int id, uint16_t code[M3DS_ITEM_TEXT_MAX], m3ds_sign *sign);

/* The game's own picture: 24x24 color numbers, 0 = clear, and 16 colors (BGR555).
 * Returns 0 if there is none. */
int m3ds_items_icon(const m3ds_items *items, int id, uint8_t pixel[M3DS_ICON * M3DS_ICON], uint16_t color[16]);

#ifdef __cplusplus
}
#endif
#endif
