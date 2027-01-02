#include "m3ds_battle.h"

#include <string.h>

#define FOCUS_POINTER 0x02001FACu /* the battle's list of open menus */
#define COMMAND_KIND 0x09F82990u  /* what a menu is: the commands, */
#define GOODS_KIND 0x09F827A8u    /* the bag, */
#define TARGET_KIND 0x09F81BF0u   /* and for whom */
#define ITEM_DATA 0x080E5108u
enum {
    LIST_COUNT = 4, LIST_ITEMS = 8,                  /* in any list of the battle's */
    FOCUS_LIST = 0x20, MENUS = 16,
    KIND = 0x1C, USER = 0x24,                        /* in the first two menus */
    COMMAND_FOCUS = 0x140, COMMANDS = 0x28, COMMAND_AT = 0x34, COMMAND_GOODS = 7,
    GOODS_FOCUS = 0x698, GOODS = 0x28, GOODS_PAGE = 0x34, GOODS_ACTION = 0x38,
    MENU_BUSY = 0x3C, MENU_STATE = 0x40, COMMAND_OPEN = 0, GOODS_OPEN = 1,
    TARGET_FOCUS = 0x160, TARGET_USER = 0x28, TARGET_SELECTED = 0x38, TARGET_BUSY = 0x5C, TARGET_STATE = 0x60, TARGET_OPEN = 1,
    PLAYER_NUMBER = 0x100, PLAYER_BAG = 0x184, BAG_ENTRY = 8,
    ACTION_INFO = 0x48, ITEM_SIZE = 0x6C,
    NUMBERS_SIZE = 0x144, CHARACTERS = 16,
    KEY_A = 1, KEY_RIGHT = 0x10, KEY_LEFT = 0x20, KEY_UP = 0x40, KEY_DOWN = 0x80, KEYS = 0x3FF,
    HOLD = 4, REST = 6,        /* the game looks at the buttons every other frame */
    STILL = 90, LONGEST = 900, /* frames without anything to press, and in all */
    MOST_TURNS = 12, MOST_REFUSED = 2
};
#define NUMBERS 0x080CC4E8u /* the ROM's facts about each character, by number */

static uint32_t get16(const uint8_t *p) { return p[0] | ((uint32_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | (get16(p + 2) << 16); }

static int fetch(const m3ds_memory *m, uint32_t at, void *out, uint32_t size) {
    return m->read(m->context, at, out, size);
}

static uint32_t word_at(const m3ds_memory *m, uint32_t at) {
    uint8_t b[4];
    return fetch(m, at, b, 4) ? get32(b) : 0;
}

/* A pointer to something of the battle's, or 0. Most is in the large work RAM, but the choice
 * of a target lives on the stack, in the small one. */
static uint32_t object_at(const m3ds_memory *m, uint32_t at) {
    const uint32_t p = word_at(m, at);
    return ((p >> 24) == 2 || (p >> 24) == 3) && !(p & 3) ? p : 0;
}

/* The entry of a list, or 0. */
static uint32_t entry(const m3ds_memory *m, uint32_t list, uint32_t i) {
    const uint32_t items = object_at(m, list + LIST_ITEMS);
    return items && i < word_at(m, list + LIST_COUNT) ? object_at(m, items + 4 * i) : 0;
}

typedef enum { NO_MENU = 0, COMMAND_MENU, GOODS_MENU, TARGET_MENU } menu_kind;

static menu_kind kind_of(const m3ds_memory *m, uint32_t focus, uint32_t *menu) {
    static const struct { uint32_t offset, kind; } known[3] = {
        {COMMAND_FOCUS, COMMAND_KIND}, {GOODS_FOCUS, GOODS_KIND}, {TARGET_FOCUS, TARGET_KIND}};
    int i;
    for (i = 0; focus && i < 3; ++i)
        if (word_at(m, focus - known[i].offset + KIND) == known[i].kind) {
            *menu = focus - known[i].offset;
            return (menu_kind)(COMMAND_MENU + i);
        }
    return NO_MENU;
}

/* The menu that gets the buttons. */
static menu_kind top_menu(const m3ds_memory *m, uint32_t *menu) {
    const uint32_t list = object_at(m, FOCUS_POINTER) + FOCUS_LIST, count = word_at(m, list + LIST_COUNT);
    return count && count <= MENUS ? kind_of(m, entry(m, list, count - 1), menu) : NO_MENU;
}

/* What `top_menu` saw, for the log if it stops. */
static void note(m3ds_battle *b, menu_kind kind, uint32_t menu) {
    const m3ds_memory *m = &b->memory;
    const uint32_t list = object_at(m, FOCUS_POINTER) + FOCUS_LIST, count = word_at(m, list + LIST_COUNT);
    uint8_t busy = 0;
    b->top = (uint8_t)kind;
    b->focus = count && count <= MENUS ? word_at(m, object_at(m, list + LIST_ITEMS) + 4 * (count - 1)) : 0;
    b->state = kind ? word_at(m, menu + (kind == TARGET_MENU ? TARGET_STATE : MENU_STATE)) : 0;
    if (kind) fetch(m, menu + (kind == TARGET_MENU ? TARGET_BUSY : MENU_BUSY), &busy, 1);
    b->busy = busy;
}

/* The newest open menu of one kind, whatever is on top of it. */
static uint32_t open_menu(const m3ds_memory *m, menu_kind kind) {
    const uint32_t list = object_at(m, FOCUS_POINTER) + FOCUS_LIST;
    uint32_t count = word_at(m, list + LIST_COUNT), menu = 0;
    if (count > MENUS) return 0;
    while (count--)
        if (kind_of(m, entry(m, list, count), &menu) == kind) return menu;
    return 0;
}

/* Which character somebody in the battle is; 0 for anyone else. */
static int player_number(const m3ds_memory *m, uint32_t unit) {
    const uint32_t at = unit ? word_at(m, unit + PLAYER_NUMBER) - NUMBERS : NUMBERS_SIZE * CHARACTERS;
    uint8_t number;
    if (at >= NUMBERS_SIZE * CHARACTERS || at % NUMBERS_SIZE || !fetch(m, NUMBERS + at, &number, 1)) return 0;
    return number;
}

void m3ds_battle_init(m3ds_battle *b, m3ds_memory memory) {
    memset(b, 0, sizeof *b);
    b->memory = memory;
}

int m3ds_battle_turn(const m3ds_memory *m) {
    const uint32_t menu = open_menu(m, COMMAND_MENU);
    return menu ? player_number(m, object_at(m, menu + USER)) : 0;
}

int m3ds_battle_use(m3ds_battle *b, int character, int place, int item, int other) {
    const m3ds_memory memory = b->memory;
    const int turn = m3ds_battle_turn(&memory);
    m3ds_battle_init(b, memory);
    b->character = (uint8_t)character;
    b->place = (uint8_t)place;
    b->item = (uint8_t)item;
    b->other = (uint8_t)other;
    b->on = turn && turn == character;
    b->result = b->on ? M3DS_PICK_RUNNING : M3DS_PICK_NOT_TURN;
    return b->on;
}

static uint16_t end(m3ds_battle *b, m3ds_pick result) {
    b->on = 0;
    b->result = (uint8_t)result;
    return 0;
}

static uint16_t press(m3ds_battle *b, int key) {
    b->key = (uint16_t)key;
    b->hold = HOLD - 1;
    b->rest = REST;
    b->still = 0;
    return b->key;
}

/* Nothing to press until the menu is ready. */
static uint16_t wait(m3ds_battle *b) {
    return ++b->still > STILL ? end(b, M3DS_PICK_STOPPED) : 0;
}

static uint16_t in_commands(m3ds_battle *b, uint32_t menu) {
    const m3ds_memory *m = &b->memory;
    const uint32_t count = word_at(m, menu + COMMANDS + LIST_COUNT), list = object_at(m, menu + COMMANDS + LIST_ITEMS);
    uint8_t raw[2], busy;
    uint32_t i, at;
    if (!fetch(m, menu + MENU_BUSY, &busy, 1) || busy || word_at(m, menu + MENU_STATE) != COMMAND_OPEN) return wait(b);
    if (b->picked) return end(b, M3DS_PICK_STOPPED); /* back from the bag */
    if (!list || count > MENUS || !fetch(m, menu + COMMAND_AT, raw, 2)) return end(b, M3DS_PICK_STOPPED);
    at = get16(raw);
    for (i = 0; i < count; ++i)
        if (fetch(m, list + 2 * i, raw, 2) && get16(raw) == COMMAND_GOODS) break;
    if (i >= count) return end(b, M3DS_PICK_CANNOT);
    if (at == i) return press(b, KEY_A);
    return ++b->turns > MOST_TURNS ? end(b, M3DS_PICK_STOPPED) : press(b, at < i ? KEY_RIGHT : KEY_LEFT);
}

/* Where the item is in the menu, which lists what works in a battle first. */
static int item_place(const m3ds_battle *b, uint32_t menu, uint32_t user) {
    const m3ds_memory *m = &b->memory;
    const uint32_t count = word_at(m, menu + GOODS + LIST_COUNT), list = object_at(m, menu + GOODS + LIST_ITEMS);
    uint8_t raw[4];
    uint32_t i;
    int found = -1;
    if (!list || count > M3DS_BAG) return -1;
    for (i = 0; i < count; ++i) {
        if (!fetch(m, list + 2 * i, raw, 2) || get16(raw) >= M3DS_BAG ||
            !fetch(m, user + PLAYER_BAG + 4 + BAG_ENTRY * get16(raw), raw, 4) || get16(raw) != b->item)
            continue;
        if (get16(raw + 2) == b->place) return (int)i; /* of several, the one that was tapped */
        if (found < 0) found = (int)i;
    }
    return found;
}

static uint16_t in_goods(m3ds_battle *b, uint32_t menu, uint32_t user) {
    const m3ds_memory *m = &b->memory;
    uint8_t busy, at[3];
    int place, row;
    if (!fetch(m, menu + MENU_BUSY, &busy, 1) || busy || word_at(m, menu + MENU_STATE) != GOODS_OPEN) return wait(b);
    if (b->picked && ++b->refused > MOST_REFUSED) return end(b, M3DS_PICK_CANNOT);
    b->picked = 0;
    place = item_place(b, menu, user);
    if (place < 0) return end(b, M3DS_PICK_CANNOT);
    if (!fetch(m, menu + GOODS_PAGE, at, 3)) return end(b, M3DS_PICK_STOPPED);
    row = at[0] + at[1]; /* the first line on screen, and the line below it */
    if (row == place / 2 && at[2] == place % 2) {
        b->picked = 1;
        b->turns = 0;
        return press(b, KEY_A);
    }
    if (++b->turns > MOST_TURNS + M3DS_BAG / 2) return end(b, M3DS_PICK_STOPPED);
    /* The game does not go down to a place that is not there. */
    if (row < place / 2 && at[2] && 2u * (uint32_t)row + 3 >= word_at(m, menu + GOODS + LIST_COUNT)) return press(b, KEY_LEFT);
    return press(b, row < place / 2 ? KEY_DOWN : row > place / 2 ? KEY_UP : at[2] ? KEY_LEFT : KEY_RIGHT);
}

static uint16_t in_targets(m3ds_battle *b, uint32_t menu) {
    const m3ds_memory *m = &b->memory;
    const uint32_t goods = open_menu(m, GOODS_MENU);
    const uint32_t item = goods ? word_at(m, object_at(m, goods + GOODS_ACTION) + ACTION_INFO) : 0;
    uint8_t busy;
    if (item != ITEM_DATA + ITEM_SIZE * (uint32_t)b->item) return end(b, M3DS_PICK_STOPPED);
    if (!fetch(m, menu + TARGET_BUSY, &busy, 1) || busy || word_at(m, menu + TARGET_STATE) != TARGET_OPEN) return wait(b);
    if (b->sent) return wait(b);
    if (!b->other || word_at(m, menu + TARGET_SELECTED + LIST_COUNT) != 1) return end(b, M3DS_PICK_TARGET);
    if (player_number(m, entry(m, menu + TARGET_SELECTED, 0)) == b->other) {
        b->sent = 1;
        return press(b, KEY_A);
    }
    return ++b->turns > MOST_TURNS ? end(b, M3DS_PICK_TARGET) : press(b, KEY_RIGHT);
}

uint16_t m3ds_battle_frame(m3ds_battle *b, uint16_t player) {
    const m3ds_memory *m = &b->memory;
    uint32_t menu = 0, user;
    menu_kind kind;
    if (!b->on) return 0;
    player &= KEYS;
    if (player) b->player = player;
    if (++b->frames > LONGEST) return end(b, M3DS_PICK_STOPPED);
    /* Once the last button is down it is too late to stop: the game may have the choice already. */
    if (player && !b->sent) return end(b, M3DS_PICK_STOPPED);
    if (b->hold) { --b->hold; return b->key; }
    if (b->rest) { --b->rest; return 0; }
    kind = top_menu(m, &menu);
    note(b, kind, menu);
    /* Once the target is confirmed, the menus close; the next one may open at once. */
    if (b->sent && !(kind == TARGET_MENU && word_at(m, menu + TARGET_STATE) == TARGET_OPEN)) return end(b, M3DS_PICK_DONE);
    if (player) return end(b, M3DS_PICK_STOPPED);
    if (kind == NO_MENU) return b->picked && !open_menu(m, COMMAND_MENU) ? end(b, M3DS_PICK_DONE) : wait(b); /* no target to ask for */
    user = object_at(m, menu + (kind == TARGET_MENU ? TARGET_USER : USER));
    if (player_number(m, user) != b->character) return end(b, b->picked ? M3DS_PICK_DONE : M3DS_PICK_NOT_TURN);
    if (kind == COMMAND_MENU) return in_commands(b, menu);
    return kind == GOODS_MENU ? in_goods(b, menu, user) : in_targets(b, menu);
}
