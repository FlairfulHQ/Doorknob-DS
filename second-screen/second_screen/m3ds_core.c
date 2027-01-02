#include "m3ds_core.h"

#include <string.h>

/* Addresses. English v1.3. */
#define GUESTS 0x1F80u              /* bit per character: the game's own list */
#define EWRAM_START 0x02000000u
#define EWRAM_SIZE 0x40000u
#define SAVE_PARTY 0x02004860u      /* gSave.party, u8[5] (decompilation) */
#define PARTY_SLOTS 5
#define SAVE_MONEY 0x02004868u      /* gSave: u32 carried, u32 bank, then key items */
#define SAVE_KEY_ITEMS 0x02004870u  /* u8[256], not 0 = owned */
/* gCharStats + one block (decompilation). Looked at first. A search follows only
 * if they are not there. */
#define EXPECTED_BLOCKS 0x0200417Cu
#define ENGINE_MODE 0x02004848u     /* u8: which part of the game runs; 10 = title, 9 = a menu */
#define MENU_OPEN 0x02004100u       /* u8: which menu; 8 to 11 are the title screen's */
#define ENCOUNTER 0x020047E0u       /* +0 u8: 1 = a battle of the story, +0xA u16: which, +0x3C u8: how it ended */
#define TITLE_KIND 0x020047D0u      /* u8: 2 = the logo in the middle of the story */
#define CHAPTER_1 0x02004BE1u       /* gSave: over 1 once chapter 1 has begun, 0xFF after it */
#define CHAPTER_5 0x02004BF5u       /* gSave: 0xFF once chapter 5 is over; the next bytes are chapters 6, 7 and 8 */
#define CHAPTER_3 0x02004BE3u       /* gSave: 0xFF once chapter 3 is over */
#define LEVEL_CODE 0x0805C178u      /* the game's own sum of EXP, and the next few routines */
#define TOTALS 0x0200D818u          /* per place in the party: numbers with equipment */
#define TOTALS_SIZE 0x30
#define BATTLE 0x02002014u          /* pointer, 0 outside battle */
#define IO_BASE 0x04000000u
#define IO_KEYS 0x04000130u /* a held button reads 0 */
#define CAMERA 0x02001004u  /* gCameraPos, s16 x and y */

/* Offsets in a stat block (save file layout, Data Crystal). */
enum {
    B_NUMBER = 0x00, B_SPRITE = 0x01, B_NAME = 0x02, B_LEVEL = 0x12, B_EXP = 0x14, B_HP = 0x18, B_PP = 0x1C,
    B_MAX_HP = 0x20, B_MAX_PP = 0x24, B_OFFENSE = 0x28, B_DEFENSE = 0x29,
    B_IQ = 0x2A, B_SPEED = 0x2B, B_EQUIPPED = 0x34 /* 4 item numbers */,
    B_EQUIPPED_PLACES = 0x38 /* bit per place in the bag */, B_ITEMS = 0x3C
};

enum {
    LEVEL_CODE_SIZE = 0x90, LEVEL_ROW = 400, LEVELS = 99, MOST_EXP = 999999,
    BLOCKS_SIZE = M3DS_CHARACTERS * M3DS_BLOCK_SIZE,
    SCAN_STEP = 1024,    /* bytes searched per frame: all of EWRAM in 4.3 s */
    FIELD_SETTLE = 60,   /* frames of field before HP shows again */
    BAD_LIMIT = 120,     /* frames of nonsense before searching again */
    WALK_PIXELS = 16,    /* camera movement that counts as walking */
    WALK_FRAMES = 180    /* for rooms where the camera stands still */
};

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }

/* The character a stat block belongs to. HP is not compared with its maximum: the
 * block keeps the maximum without equipment, which HP may exceed. */
static int block_fits(const uint8_t *b, int character) {
    return b[B_NUMBER] == character && b[B_LEVEL] <= 99 && u32_at(b + B_MAX_HP) <= 999 &&
           u16_at(b + B_MAX_PP) <= 999 && u32_at(b + B_EXP) <= 9999999u;
}

/* The game numbers all 13 when a new game starts, and saves the numbers. */
static int blocks_fit(const uint8_t *b) {
    int i;
    for (i = 0; i < M3DS_CHARACTERS; ++i)
        if (!block_fits(b + i * M3DS_BLOCK_SIZE, i + 1)) return 0;
    return 1;
}

/* One slice of the search. Accepts a place only after all of EWRAM was seen:
 * a copy must not be mistaken for the live values. */
static void search(m3ds_core *c) {
    /* Not on the stack: the 3DS port's threads have small ones. */
    static uint8_t window[SCAN_STEP + BLOCKS_SIZE];
    const uint32_t last = EWRAM_SIZE - BLOCKS_SIZE;
    uint32_t size = sizeof window, off;
    if (c->memory.read(c->memory.context, EXPECTED_BLOCKS, window, BLOCKS_SIZE) && blocks_fit(window)) {
        c->blocks = EXPECTED_BLOCKS;
        c->matches = 1;
        return;
    }
    if (size > EWRAM_SIZE - c->scan_at) size = EWRAM_SIZE - c->scan_at;
    if (c->memory.read(c->memory.context, EWRAM_START + c->scan_at, window, size)) {
        for (off = 0; off < SCAN_STEP && c->scan_at + off <= last; off += 4) {
            const uint32_t address = EWRAM_START + c->scan_at + off;
            if (!blocks_fit(window + off)) continue;
            c->scan_found = address;
            ++c->matches;
        }
    }
    c->scan_at += SCAN_STEP;
    if (c->scan_at <= last) return;
    if (c->matches == 1) c->blocks = c->scan_found;
    if (!c->blocks) c->matches = 0;
    c->scan_at = 0;
}

/* The main menu. The game already has a save in its memory there. */
static int at_title(m3ds_core *c) {
    uint8_t mode, menu, kind;
    if (!c->memory.read(c->memory.context, ENGINE_MODE, &mode, 1) || !c->memory.read(c->memory.context, MENU_OPEN, &menu, 1) ||
        !c->memory.read(c->memory.context, TITLE_KIND, &kind, 1)) return 0;
    return (mode == 10 && kind != 2) || (mode >= 12 && mode <= 14) || (mode == 9 && menu >= 8 && menu <= 11);
}

/* The last battle has a number of its own, so the earlier ones against the same enemy do not
 * count. The number stays in memory until the next battle, also on the title screen, so the
 * battle must have been seen and the title screen forgets it. */
static void watch_last_fight(m3ds_core *c) {
    enum { BATTLE_MODE = 8, OF_THE_STORY = 1, LAST = 0x3A, LOST = 3 };
    uint8_t mode, kind, number[2], result;
    const m3ds_memory *m = &c->memory;
    if (c->title || !m->read(m->context, ENGINE_MODE, &mode, 1) || !m->read(m->context, ENCOUNTER, &kind, 1) ||
        !m->read(m->context, ENCOUNTER + 0xA, number, 2) || !m->read(m->context, ENCOUNTER + 0x3C, &result, 1) ||
        kind != OF_THE_STORY || number[0] != LAST || number[1]) c->last_fight = 0;
    else if (mode == BATTLE_MODE) c->last_fight = 1;
    else if (c->last_fight == 1) c->last_fight = result == LOST ? 0 : 2;
}

/* Same tests as src/m3_widescreen.cpp. Battle is tested first, so a field that
 * happens to use the battle's settings hides HP instead of leaking it. */
static m3ds_scene scene_of(m3ds_core *c) {
    uint8_t r[16];
    uint32_t mode, bg1, bg2, bg3;
    if (!c->memory.read(c->memory.context, IO_BASE, r, sizeof r)) return M3DS_SCENE_OTHER;
    mode = u16_at(r);
    bg1 = u16_at(r + 0x0A), bg2 = u16_at(r + 0x0C), bg3 = u16_at(r + 0x0E);
    if ((mode & 7) || (mode & 0x0C00) != 0x0C00) return M3DS_SCENE_OTHER;
    if (((bg2 >> 8) & 31) == 29 && ((bg3 >> 8) & 31) == 28 && !(bg2 >> 14) && !(bg3 >> 14))
        return M3DS_SCENE_BATTLE;
    if ((bg1 >> 14) || (bg2 >> 14) || (bg3 >> 14) || ((bg1 | bg2 | bg3) & 0x80))
        return M3DS_SCENE_OTHER;
    return M3DS_SCENE_FIELD;
}

static uint32_t most(int32_t v, int32_t limit) { return (uint32_t)(v > limit ? limit : v < 0 ? 0 : v); }

int m3ds_guest(int character) { return character >= 0 && character < 16 && (GUESTS >> character & 1); }

static void read_member(m3ds_member *m, const uint8_t *b, uint8_t character) {
    int i;
    m->character = character;
    m->guest = (uint8_t)m3ds_guest(character);
    m->sprite = b[B_SPRITE];
    for (i = 0; i < M3DS_NAME_MAX; ++i) {
        const uint32_t code = u16_at(b + B_NAME + 2 * i);
        if (code >= 0xFF00u) break; /* end marker */
        m->name[i] = (uint16_t)code;
        m->name_length = (uint8_t)(i + 1);
    }
    m->level = b[B_LEVEL];
    m->experience = u32_at(b + B_EXP);
    m->hp = (uint16_t)most((int32_t)u32_at(b + B_HP), 999);
    m->pp = (uint16_t)u16_at(b + B_PP);
    m->max_hp = (uint16_t)u32_at(b + B_MAX_HP);
    m->max_pp = (uint16_t)u16_at(b + B_MAX_PP);
    m->offense = b[B_OFFENSE];
    m->defense = b[B_DEFENSE];
    m->iq = b[B_IQ];
    m->speed = b[B_SPEED];
}

/* The table of EXP per level: a character number, then 99 steps, 400 bytes each.
 * Its address is one of those the routine keeps between its instructions. */
static void find_levels(m3ds_core *c) {
    uint8_t code[LEVEL_CODE_SIZE], row[LEVEL_ROW];
    uint32_t i, k, who;
    if (!c->memory.read(c->memory.context, LEVEL_CODE, code, sizeof code)) return;
    for (i = 0; i < LEVEL_CODE_SIZE; i += 4) {
        const uint32_t at = u32_at(code + i);
        if (at < 0x08000000u || at >= 0x0A000000u || (at & 3)) continue;
        for (who = 1; who <= M3DS_CHARACTERS; ++who) {
            if (!c->memory.read(c->memory.context, at + who * LEVEL_ROW, row, sizeof row) || u32_at(row) != who || u32_at(row + 4)) break;
            for (k = 2; k <= LEVELS && u32_at(row + 4 * k) && u32_at(row + 4 * k) <= MOST_EXP; ++k) {}
            if (k <= LEVELS) break;
        }
        if (who > M3DS_CHARACTERS) { c->level_table = at; return; }
    }
}

/* As the game's status menu counts it: the steps up to the next level, less what
 * the character has. */
static uint32_t to_next(const m3ds_core *c, const m3ds_member *m) {
    uint8_t row[LEVEL_ROW];
    uint32_t sum = 0, k;
    if (!c->level_table || !m->level || m->level >= LEVELS ||
        !c->memory.read(c->memory.context, c->level_table + m->character * (uint32_t)LEVEL_ROW, row, sizeof row))
        return 0;
    for (k = 1; k <= m->level + 1u; ++k) sum += u32_at(row + 4 * k);
    return sum <= m->experience ? 0 : sum - m->experience > MOST_EXP ? MOST_EXP : sum - m->experience;
}

/* The game marks the places of equipped items and also keeps their numbers. A
 * place counts when both agree. */
static void read_bag(m3ds_member *m, const uint8_t *b) {
    const uint32_t places = u32_at(b + B_EQUIPPED_PLACES);
    int i, k;
    memcpy(m->item, b + B_ITEMS, M3DS_BAG);
    for (i = 0; i < M3DS_BAG; ++i)
        for (k = 0; k < 4; ++k)
            if (m->item[i] && m->item[i] == b[B_EQUIPPED + k] && ((places >> i) & 1))
                m->equipped |= (uint16_t)(1u << i);
}

/* Can the player move yet? Naming menus and scenes also run with field settings
 * and a filled-in Flint, so neither proves anything. The camera following the
 * held direction does. In a room too small to scroll, holding a direction on a
 * map for a while is taken as walking. */
static void watch_walking(m3ds_core *c, int on_map) {
    uint8_t raw[4], keys[2];
    int axis, matches = 0, against = 0;
    int moved = 0;
    if (c->scene != M3DS_SCENE_FIELD || !c->memory.read(c->memory.context, IO_KEYS, keys, 2) ||
        !c->memory.read(c->memory.context, CAMERA, raw, 4)) {
        c->steps = 0;
        return;
    }
    for (axis = 0; axis < 2; ++axis) {
        const int plus = !(keys[0] & (axis ? 0x80 : 0x10)); /* down, right */
        const int minus = !(keys[0] & (axis ? 0x40 : 0x20)); /* up, left */
        const int now = (int16_t)u16_at(raw + 2 * axis), by = now - c->camera[axis];
        c->camera[axis] = (int16_t)now;
        if (!by) continue;
        if (by >= -8 && by <= 8 && (by > 0 ? plus && !minus : minus && !plus)) { ++matches; moved += by > 0 ? by : -by; }
        else ++against;
    }
    if (against) c->steps = 0;
    else if (matches && (c->steps = (uint8_t)(c->steps + moved)) >= WALK_PIXELS) c->walked = 1;
    if (on_map && (keys[0] & 0xF0) != 0xF0 && ++c->held_frames >= WALK_FRAMES) c->walked = 1;
}

/* Once chapter 1 has begun, nothing is hidden. The characters' levels cannot tell:
 * Flint starts at level 7, also while the names are being typed in. */
static m3ds_stage stage_of(m3ds_core *c, const m3ds_snapshot *s) {
    uint8_t chapter = 0;
    if (c->memory.read(c->memory.context, CHAPTER_1, &chapter, 1) && chapter > 1) {
        c->walked = c->steps = c->held_frames = 0; /* for a new game after this one */
        return M3DS_STAGE_PLAY;
    }
    if (!c->walked) return M3DS_STAGE_START;
    /* 2 = Lucas, 13 = Claus: they lead only before Flint does, and much later. */
    return s->member[0].character == 2 || s->member[0].character == 13 ? M3DS_STAGE_PROLOGUE : M3DS_STAGE_PLAY;
}

/* The game's menu shows the numbers with equipment, and keeps them per place in the
 * party: the total, then what the equipment adds. Taken only if the sum is right;
 * the block's own number stays otherwise. */
static void read_totals(m3ds_core *c, m3ds_member *m, int place) {
    static const uint8_t at[4] = {0x12, 0x18, 0x1E, 0x24}; /* offense, defense, IQ, speed */
    uint8_t *const own[4] = {&m->offense, &m->defense, &m->iq, &m->speed};
    uint8_t t[TOTALS_SIZE];
    uint32_t hp, total;
    int i;
    if (!c->memory.read(c->memory.context, TOTALS + (uint32_t)place * TOTALS_SIZE, t, sizeof t)) return;
    hp = most((int32_t)(m->max_hp + u32_at(t + 4)), 999);
    if (!hp || u32_at(t) != hp) return;
    for (i = 0; i < 4; ++i) {
        total = most(*own[i] + (int16_t)u16_at(t + at[i] + 2), 255);
        if (u16_at(t + at[i]) != total) return;
    }
    m->max_hp = (uint16_t)hp;
    for (i = 0; i < 4; ++i) *own[i] = t[at[i]];
    /* 0 for everyone without PSI, whatever their block says. */
    if (u16_at(t + 0x0C) <= 999) m->max_pp = (uint16_t)u16_at(t + 0x0C);
    if (m->pp > m->max_pp) m->pp = m->max_pp;
}

/* Returns 0 when memory does not hold a sensible party. */
static int read_party(m3ds_core *c, m3ds_snapshot *s) {
    static uint8_t blocks[BLOCKS_SIZE];
    uint8_t party[PARTY_SLOTS];
    uint32_t seen = 0;
    int i, turn;
    /* memset, not = {0}: snapshots are compared with memcmp. */
    memset(s, 0, sizeof *s);
    if (!c->memory.read(c->memory.context, c->blocks, blocks, sizeof blocks) ||
        !blocks_fit(blocks) ||
        !c->memory.read(c->memory.context, SAVE_PARTY, party, sizeof party))
        return 0;
    for (i = 0; i < PARTY_SLOTS; ++i) {
        const uint8_t id = party[i];
        const uint8_t *b;
        if (id == 0 || id > M3DS_CHARACTERS) continue; /* empty, or somebody without a block */
        if (seen & (1u << id)) return 0;
        seen |= 1u << id;
        b = blocks + (id - 1) * M3DS_BLOCK_SIZE;
        if (!m3ds_guest(id) && (!b[B_LEVEL] || !u32_at(b + B_MAX_HP))) return 0;
    }
    for (turn = 0; turn < 3; ++turn) { /* the order of the snapshot */
        for (i = 0; i < PARTY_SLOTS && s->count < M3DS_PARTY_MAX; ++i) {
            const uint8_t id = party[i];
            m3ds_member *const m = &s->member[s->count];
            const uint8_t *b;
            if (id == 0 || id > M3DS_CHARACTERS) continue;
            b = blocks + (id - 1) * M3DS_BLOCK_SIZE;
            if (turn != (m3ds_guest(id) ? b[B_ITEMS] ? 1 : 2 : 0)) continue; /* a bag has no gaps */
            read_member(m, b, id);
            m->to_next = to_next(c, m);
            read_totals(c, m, i);
            read_bag(m, b);
            ++s->count;
        }
        if (turn == 0) s->playable = s->count;
        if (turn == 1) s->bags = s->count;
    }
    if (!s->count) return 0;
    s->stage = (uint8_t)stage_of(c, s);
    {
        uint8_t raw[256];
        s->has_money = c->memory.read(c->memory.context, CHAPTER_3, raw, 1) && raw[0] == 0xFF;
        if (s->has_money && c->memory.read(c->memory.context, SAVE_MONEY, raw, 4)) s->money = u32_at(raw);
        if (c->memory.read(c->memory.context, SAVE_KEY_ITEMS, raw, sizeof raw))
            for (i = 0; i < 256; ++i)
                if (raw[i]) s->owned[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    s->status = M3DS_LIVE;
    return 1;
}

/* Items are used up during a battle. Only the bags: HP stays hidden. */
static void refresh_bags(m3ds_core *c) {
    int i;
    for (i = 0; i < c->snapshot.count; ++i) {
        m3ds_member *m = &c->snapshot.member[i];
        uint8_t b[M3DS_BLOCK_SIZE];
        if (c->memory.read(c->memory.context, c->blocks + (m->character - 1u) * M3DS_BLOCK_SIZE, b, sizeof b)) {
            m->equipped = 0;
            read_bag(m, b);
        }
    }
}

void m3ds_core_reset(m3ds_core *c) {
    const m3ds_memory memory = c->memory;
    const uint32_t levels = c->level_table;
    const uint8_t last_fight = c->last_fight;
    memset(c, 0, sizeof *c);
    c->memory = memory;
    c->level_table = levels;
    c->last_fight = last_fight;
}

void m3ds_core_init(m3ds_core *c, m3ds_memory memory) {
    memset(c, 0, sizeof *c);
    c->memory = memory;
    find_levels(c);
}

static void update(m3ds_core *c, int on_map) {
    m3ds_snapshot next;
    c->scene = (uint8_t)scene_of(c);
    c->title = (uint8_t)at_title(c);
    watch_last_fight(c);
    if (c->title) { /* nothing to show, and nothing left of the game before */
        memset(&c->snapshot, 0, sizeof c->snapshot);
        c->field_frames = c->bad_frames = 0;
        c->walked = c->steps = c->held_frames = 0;
        if (!c->blocks) search(c);
        return;
    }
    if (!c->walked) watch_walking(c, on_map);

    /* HP rolls down in battle, and the game shows only the rolling number. The
     * stat block may already hold the final value, so showing it would reveal
     * whether a character survives. Battle effects can also change the screen
     * settings. So once a battle is seen, stay hidden until the field has been
     * back for a moment. */
    if (c->scene == M3DS_SCENE_FIELD) {
        if (c->field_frames < FIELD_SETTLE) ++c->field_frames;
        if (c->field_frames == FIELD_SETTLE) c->revealed = 1, c->snapshot.battle = 0;
    } else {
        c->field_frames = 0;
        if (c->scene == M3DS_SCENE_BATTLE) {
            uint8_t battle[4];
            c->revealed = 0;
            /* A menu with the same picture settings must not open the battle page. */
            if (c->memory.read(c->memory.context, BATTLE, battle, 4) && u32_at(battle)) c->snapshot.battle = 1;
        }
    }

    if (!c->blocks) {
        search(c);
        if (!c->blocks) return;
    }
    if (!c->revealed) {
        if (c->snapshot.status == M3DS_LIVE) {
            /* Clear the numbers too, so no view can show them by mistake. */
            int i;
            for (i = 0; i < c->snapshot.count; ++i)
                c->snapshot.member[i].hp = c->snapshot.member[i].pp = 0;
            c->snapshot.status = M3DS_HIDDEN;
        }
        refresh_bags(c);
        return;
    }
    if (c->scene != M3DS_SCENE_FIELD) return; /* menu or fade: keep the last values */
    if (read_party(c, &next)) {
        c->snapshot = next;
        c->bad_frames = 0;
    } else if (++c->bad_frames >= BAD_LIMIT) {
        m3ds_core_reset(c);
    }
}

/* The same test as the game's own, which looks for the last chapter that is over. */
static int in_chapter_6(const m3ds_core *c) {
    uint8_t over[4];
    return !c->title && c->memory.read(c->memory.context, CHAPTER_5, over, 4) &&
           over[0] == 0xFF && over[1] != 0xFF && over[2] != 0xFF && over[3] != 0xFF;
}

void m3ds_core_frame(m3ds_core *c, int on_map) {
    update(c, on_map);
    c->snapshot.black = (uint8_t)(c->last_fight == 2 ? M3DS_BLACK_ENDING : in_chapter_6(c) ? M3DS_BLACK_CHAPTER_6 : M3DS_BLACK_NEVER);
}
