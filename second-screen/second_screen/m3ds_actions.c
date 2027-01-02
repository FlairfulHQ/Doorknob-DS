#include "m3ds_actions.h"
#include "m3ds_sound.h"

#include <string.h>

/* Addresses. English v1.3. */
#define PARTY 0x02004860u     /* gSave.party, u8[5] */
#define GAME_MODE 0x02005C00u /* 0 = the player walks freely */
#define BATTLE 0x02002014u    /* pointer, 0 outside battle */
#define TOTALS 0x0200D818u    /* 0x30 bytes per party place */
#define HP_METERS 0x0200DE08u /* 12 bytes per party place: the numbers that roll */
#define PP_METERS 0x0200DE44u

enum {
    PARTY_SLOTS = 5, TOTALS_SIZE = 0x30, METER_SIZE = 12, LIMIT = 999,
    /* In a stat block. */
    B_LEVEL = 0x12, B_HP = 0x18, B_PP = 0x1C, B_MAX_HP = 0x20, B_MAX_PP = 0x24, B_STATS = 0x28,
    B_KINDNESS = 0x2C, B_AILMENTS = 0x30, B_WORN = 0x34, B_PLACES = 0x38, B_BAG = 0x3C, B_TIMERS = 0x4C,
    /* In a meter: what it shows, and where it is going. */
    M_FROM = 6, M_TARGET = 8, M_SHOWN = 10,
    LUCAS = 2, KUMATORA = 4, BONEY = 5,
    CANNOT_EAT = 0x40 /* an ailment */
};

/* Items with rules of their own in the game's code. */
enum { HALF_LIKED = 0x69, LITTLE_1 = 0x72, LITTLE_2 = 0x73, FOR_ANY_1 = 0x8E, CURE_4TH = 0x8F, REVIVE_1 = 0x93, REVIVE_2 = 0x94 };

typedef struct {
    uint8_t block[M3DS_BLOCK_SIZE];
    uint32_t address;
    int slot; /* in the party */
} person;

typedef struct {
    const m3ds_core *core;
    const m3ds_items *items;
    m3ds_write_fn write;
} game;

static uint32_t u16_at(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t u32_at(const uint8_t *p) { return u16_at(p) | (u16_at(p + 2) << 16); }
static int32_t s16_at(const uint8_t *p) { return (int16_t)u16_at(p); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }
static int32_t smaller(int32_t a, int32_t b) { return a < b ? a : b; }

static int get(const game *g, uint32_t from, void *out, uint32_t size) {
    return g->core->memory.read(g->core->memory.context, from, out, size);
}
static void put(const game *g, uint32_t to, const void *in, uint32_t size) {
    g->write(g->core->memory.context, to, in, size);
}

static int32_t hp(const person *p) { return (int32_t)u32_at(p->block + B_HP); }

static int worn_at(const person *p, int place) { return (int)(u32_at(p->block + B_PLACES) >> place) & 1; }
static void mark(person *p, int place, int worn) {
    const uint32_t bit = 1u << place, places = u32_at(p->block + B_PLACES);
    put32(p->block + B_PLACES, worn ? places | bit : places & ~bit);
}

/* A member of the party with a stat block. */
static int find(const game *g, int character, person *p) {
    uint8_t party[PARTY_SLOTS];
    if (character < 1 || character > M3DS_CHARACTERS || !get(g, PARTY, party, sizeof party)) return 0;
    for (p->slot = 0; p->slot < PARTY_SLOTS && party[p->slot] != character; ++p->slot) {}
    p->address = g->core->blocks + (uint32_t)(character - 1) * M3DS_BLOCK_SIZE;
    return p->slot < PARTY_SLOTS && get(g, p->address, p->block, sizeof p->block) && p->block[0] == character &&
           p->block[B_LEVEL];
}

/* The numbers with equipment, exactly as the game keeps them: for each, the total,
 * what the equipment adds, and the total again. */
static void totals(const game *g, const person *p, uint8_t t[TOTALS_SIZE]) {
    static const uint8_t at[5] = {0x12, 0x18, 0x1E, 0x24, 0x2A}; /* offense, defense, IQ, speed, kindness */
    int32_t add_hp = 0, add_pp = 0, add[5] = {0, 0, 0, 0, 0}, all;
    int i;
    for (i = 0; i < 4; ++i) {
        m3ds_item item;
        if (!m3ds_items_get(g->items, p->block[B_WORN + i], &item)) continue;
        add_hp += item.hp;
        add_pp += item.pp;
        add[0] += item.offense;
        add[1] += item.defense;
        add[2] += item.iq;
        add[3] += item.speed;
        add[4] += item.kindness;
    }
    all = smaller((int32_t)u32_at(p->block + B_MAX_HP) + add_hp, LIMIT);
    if (all < 1) all = 1;
    put32(t, (uint32_t)all);
    put32(t + 4, (uint32_t)add_hp);
    put32(t + 8, (uint32_t)all);
    all = smaller(s16_at(p->block + B_MAX_PP) + add_pp, LIMIT);
    if (p->block[0] != LUCAS && p->block[0] != KUMATORA) all = add_pp = 0; /* no PSI */
    if (all < 0) all = 0;
    put16(t + 0x0C, (uint32_t)all);
    put16(t + 0x0E, (uint32_t)add_pp);
    put16(t + 0x10, (uint32_t)all);
    for (i = 0; i < 5; ++i) {
        all = smaller(p->block[B_STATS + i] + add[i], 255);
        if (all < 0) all = 0;
        put16(t + at[i], (uint32_t)all);
        put16(t + at[i] + 2, (uint32_t)add[i]);
        put16(t + at[i] + 4, (uint32_t)all);
    }
}

/* Puts an item into an equipment slot, or 0 to empty it. HP and PP above the new
 * maximum are lost, as in the game. `place` is where the item is in the bag. */
static void wear(const game *g, person *p, int slot, int place, int id) {
    uint8_t t[TOTALS_SIZE];
    p->block[B_WORN + slot] = (uint8_t)id;
    totals(g, p, t);
    if (hp(p) > (int32_t)u32_at(t + 8)) put32(p->block + B_HP, u32_at(t + 8));
    if (s16_at(p->block + B_PP) > s16_at(t + 0x10)) put16(p->block + B_PP, u16_at(t + 0x10));
    if (place >= 0) mark(p, place, id != 0);
}

static int count(const person *p) {
    int i, n = 0;
    for (i = 0; i < M3DS_BAG; ++i) n += p->block[B_BAG + i] != 0;
    return n;
}

/* Takes one item out and closes the gap: item, timer and equipment mark move together. */
static void take_out(const game *g, person *p, int place, const m3ds_item *item) {
    uint8_t *const bag = p->block + B_BAG, *const timers = p->block + B_TIMERS;
    const uint32_t places = u32_at(p->block + B_PLACES), below = (1u << place) - 1u;
    if (item->type <= M3DS_ARMS && worn_at(p, place) && p->block[B_WORN + item->type] == bag[place])
        wear(g, p, item->type, -1, 0);
    memmove(bag + place, bag + place + 1, (size_t)(M3DS_BAG - 1 - place));
    memmove(timers + 2 * place, timers + 2 * place + 2, (size_t)(M3DS_BAG - 1 - place) * 2);
    bag[M3DS_BAG - 1] = 0;
    put16(timers + 2 * (M3DS_BAG - 1), 0);
    put32(p->block + B_PLACES, (places & below) | ((places & ~below & ~(1u << place)) >> 1));
}

static int put_on(const game *g, person *p, int place, const m3ds_item *item) {
    const int id = p->block[B_BAG + place];
    int i, old;
    if (item->type > M3DS_ARMS || !((item->wearers >> p->block[0]) & 1)) return 0;
    old = p->block[B_WORN + item->type];
    if (old) { /* off first: HP that only the old item allowed is lost, as in the game */
        for (i = 0; i < M3DS_BAG && !(p->block[B_BAG + i] == old && worn_at(p, i)); ++i) {}
        wear(g, p, item->type, i < M3DS_BAG ? i : -1, 0);
    }
    wear(g, p, item->type, place, id);
    return 1;
}

static void move(person *p, int from, int to) {
    uint8_t *const bag = p->block + B_BAG, *const timers = p->block + B_TIMERS;
    const int step = from < to ? 1 : -1;
    for (; from != to; from += step) {
        const uint8_t id = bag[from];
        const uint32_t timer = u16_at(timers + 2 * from);
        const int worn = worn_at(p, from);
        bag[from] = bag[from + step];
        bag[from + step] = id;
        put16(timers + 2 * from, u16_at(timers + 2 * (from + step)));
        put16(timers + 2 * (from + step), timer);
        mark(p, from, worn_at(p, from + step));
        mark(p, from + step, worn);
    }
}

static void heal(person *p, int32_t by, int32_t most) {
    const int32_t now = hp(p) + by;
    put32(p->block + B_HP, (uint32_t)(now < 0 ? 0 : smaller(now, most)));
}

static int name_length(const person *p) {
    int n = 0;
    while (n < M3DS_NAME_MAX && u16_at(p->block + 2 + 2 * n) != 0xFFFF) ++n;
    return n;
}

/* What the item does to `p`. Some have rules of their own in the game's code. */
static m3ds_result apply(const game *g, const person *user, person *p, int id, const m3ds_item *item) {
    uint8_t t[TOTALS_SIZE], before[M3DS_BLOCK_SIZE];
    int32_t most;
    uint32_t ailments = u16_at(p->block + B_AILMENTS);
    const int fallen = hp(p) <= 0;
    if (id != FOR_ANY_1 && id != REVIVE_1 && id != REVIVE_2 && item->type == M3DS_FOOD) {
        if (fallen) return M3DS_FALLEN;
        if (ailments & CANNOT_EAT) return M3DS_CANNOT;
    }
    if (fallen) return id == REVIVE_1 || id == REVIVE_2 || item->target == 2 || item->target == 4 ? M3DS_IN_GAME_MENU : M3DS_FALLEN;
    memcpy(before, p->block, sizeof before);
    totals(g, p, t);
    most = (int32_t)u32_at(t + 8);
    if (id == HALF_LIKED) {
        static const uint8_t by[6] = {60, 0, 60, 20, 20, 20}; /* Lucas's depends on the length of his name */
        const int who = p->block[0];
        heal(p, who > 6 ? 0 : who == LUCAS ? (name_length(p) & 1 ? 60 : 20) : by[who - 1], most);
    } else if ((id == LITTLE_1 || id == LITTLE_2) && p->block[0] != BONEY) {
        heal(p, 6, most);
    } else if (id == CURE_4TH) {
        put16(p->block + B_AILMENTS, ailments & ~8u);
    } else if (id == REVIVE_1 || id == REVIVE_2) {
        put16(p->block + B_AILMENTS, ailments & ~0xFFu);
    } else {
        const int32_t about = (item->least + item->most) >> 1;
        if (item->effect == 3 || item->effect == 4) {
            /* The kinder the user, the more it heals. */
            const int32_t now = hp(p) + about + about * user->block[B_KINDNESS] / 100;
            put32(p->block + B_HP, (uint32_t)smaller(now, most));
        } else if (item->effect == 5) {
            put16(p->block + B_PP, (uint32_t)smaller((int16_t)(s16_at(p->block + B_PP) + about), s16_at(t + 0x10)));
        }
        if (item->ailment >= 1 && item->ailment <= 16) {
            const uint32_t bit = 1u << (item->ailment - 1);
            put16(p->block + B_AILMENTS, item->causes == 1 ? ailments | bit : ailments & ~bit);
        }
    }
    return memcmp(before, p->block, sizeof before) ? M3DS_DONE : M3DS_NO_EFFECT;
}

/* After use the game moves the following items up, but not their timers. */
static void use_up(person *p, int place) {
    uint8_t *const bag = p->block + B_BAG;
    const uint32_t places = u32_at(p->block + B_PLACES), below = (1u << place) - 1u;
    memmove(bag + place, bag + place + 1, (size_t)(M3DS_BAG - 1 - place));
    bag[M3DS_BAG - 1] = 0;
    put16(p->block + B_TIMERS + 2 * count(p), 0); /* the place that is empty now */
    put32(p->block + B_PLACES, (places & below) | ((places & ~below & ~(1u << place)) >> 1));
}

static uint32_t meter_at(int slot, int pp) { return (pp ? PP_METERS : HP_METERS) + (uint32_t)slot * METER_SIZE; }

/* While a number rolls, the game writes it back to the character every frame. */
static int still(const game *g, const person *p) {
    int pp;
    for (pp = 0; pp < 2; ++pp) {
        uint8_t m[METER_SIZE];
        if (!get(g, meter_at(p->slot, pp), m, sizeof m) || u16_at(m + M_TARGET) != u16_at(m + M_SHOWN) ||
            (pp && u16_at(m + M_FROM) != u16_at(m + M_TARGET)))
            return 0;
        if (u16_at(m + M_SHOWN) != u16_at(p->block + (pp ? B_PP : B_HP))) return 0;
    }
    return 1;
}

/* The block, and what the game works out from it when its menu closes. */
static void keep(const game *g, const person *p) {
    uint8_t t[TOTALS_SIZE];
    int pp, i;
    put(g, p->address, p->block, sizeof p->block);
    totals(g, p, t);
    put(g, TOTALS + (uint32_t)p->slot * TOTALS_SIZE, t, sizeof t);
    for (pp = 0; pp < 2; ++pp) {
        const uint32_t now = u16_at(p->block + (pp ? B_PP : B_HP));
        uint8_t m[METER_SIZE];
        m[0] = (uint8_t)(now / 100 % 10);
        m[1] = (uint8_t)(now / 10 % 10);
        m[2] = (uint8_t)(now % 10);
        for (i = 3; i < 6; ++i) m[i] = 0;
        put16(m + M_FROM, now);
        put16(m + M_TARGET, now);
        put16(m + M_SHOWN, now);
        put(g, meter_at(p->slot, pp), m, sizeof m);
    }
}

int m3ds_action_offered(const m3ds_items *items, int id, m3ds_do what) {
    m3ds_item item;
    if (!m3ds_items_get(items, id, &item)) return 0;
    switch (what) {
    case M3DS_DO_EQUIP: case M3DS_DO_TAKE_OFF: return item.type <= M3DS_ARMS;
    case M3DS_DO_USE: return item.type == M3DS_FOOD || item.type == M3DS_MEDICINE;
    case M3DS_DO_TOSS: return item.can_toss;
    case M3DS_DO_GIVE: case M3DS_DO_MOVE: return 1;
    default: return 0;
    }
}

int m3ds_action_in_battle(const m3ds_items *items, int id) {
    m3ds_item item;
    if (!m3ds_items_get(items, id, &item)) return 0;
    if (item.type == M3DS_FOOD || item.type == M3DS_MEDICINE) return 1;
    return item.type == M3DS_BATTLE_ITEM || item.type == M3DS_SPECIAL ? 2 : 0;
}

/* What the game's menu plays after an item was used. */
static uint32_t used_sound(const uint8_t *before, const uint8_t *after, int id, const m3ds_item *item) {
    const int heals = (item->effect == 3 || item->effect == 4) && item->least + item->most > 1;
    if (id == CURE_4TH || id == REVIVE_1 || id == REVIVE_2) return M3DS_SOUND_CURED;
    if (heals || (int32_t)u32_at(after + B_HP) > (int32_t)u32_at(before + B_HP)) return M3DS_SOUND_HP;
    if (item->effect == 5) return s16_at(after + B_PP) > s16_at(before + B_PP) ? M3DS_SOUND_PP : M3DS_SOUND_NOTHING;
    return u16_at(after + B_AILMENTS) != u16_at(before + B_AILMENTS) ? M3DS_SOUND_CURED : M3DS_SOUND_NOTHING;
}

static m3ds_result run(const m3ds_core *core, const m3ds_items *items, m3ds_write_fn write, const m3ds_action *a, uint32_t *sound) {
    const game g = {core, items, write};
    person me, you;
    person *target = &me; /* the same person twice must stay one block */
    m3ds_item item;
    m3ds_result result;
    uint8_t mode, battle[4], before[M3DS_BLOCK_SIZE];
    const int place = a->place;
    int items_held, i;

    if (!core->blocks || !write || core->snapshot.stage != M3DS_STAGE_PLAY || core->snapshot.battle ||
        core->snapshot.status != M3DS_LIVE || core->scene != M3DS_SCENE_FIELD || !get(&g, GAME_MODE, &mode, 1) || mode ||
        !get(&g, BATTLE, battle, 4) || u32_at(battle))
        return M3DS_NOT_NOW;
    if (place >= M3DS_BAG || !a->item || !find(&g, a->character, &me) || me.block[B_BAG + place] != a->item)
        return M3DS_CHANGED;
    if (!m3ds_action_offered(items, a->item, (m3ds_do)a->what) || !m3ds_items_get(items, a->item, &item)) return M3DS_CANNOT;
    /* The game gives nothing to guests and takes nothing from them. Revisions 11 to 21 let the
     * player give them items, so that way back is open: out of their bag, and nothing else. */
    if (m3ds_guest(a->character) && a->what != M3DS_DO_GIVE) return M3DS_CANNOT;
    if ((a->what == M3DS_DO_GIVE || a->what == M3DS_DO_USE) && m3ds_guest(a->other)) return M3DS_CANNOT;
    /* The game never leaves a gap in a bag. With one, nothing here is certain. */
    items_held = count(&me);
    for (i = 0; i < items_held; ++i)
        if (!me.block[B_BAG + i]) return M3DS_NOT_NOW;
    if ((a->what == M3DS_DO_GIVE || a->what == M3DS_DO_USE) && a->other != a->character) {
        if (!find(&g, a->other, &you)) return M3DS_CHANGED;
        target = &you;
        if (!still(&g, target)) return M3DS_NOT_NOW;
    }
    if (!still(&g, &me)) return M3DS_NOT_NOW;

    switch (a->what) {
    case M3DS_DO_EQUIP:
        if (!put_on(&g, &me, place, &item)) return M3DS_CANNOT;
        *sound = M3DS_SOUND_EQUIP;
        break;
    case M3DS_DO_TAKE_OFF:
        if (!worn_at(&me, place) || me.block[B_WORN + item.type] != a->item) return M3DS_CHANGED;
        wear(&g, &me, item.type, place, 0);
        break;
    case M3DS_DO_GIVE: {
        const int free_place = target == &me ? M3DS_BAG : count(target);
        if (target == &me) return M3DS_CANNOT;
        if (free_place >= M3DS_BAG) return M3DS_BAG_FULL;
        if (target->block[B_BAG + free_place]) return M3DS_NOT_NOW; /* a gap, as above */
        take_out(&g, &me, place, &item);
        target->block[B_BAG + free_place] = a->item;
        put16(target->block + B_TIMERS + 2 * free_place, 0);
        mark(target, free_place, 0);
        break;
    }
    case M3DS_DO_MOVE:
        if (a->to >= items_held) return M3DS_CHANGED;
        move(&me, place, a->to);
        break;
    case M3DS_DO_USE:
        if (hp(&me) <= 0) return M3DS_FALLEN;
        memcpy(before, target->block, sizeof before);
        result = apply(&g, &me, target, a->item, &item);
        if (result != M3DS_DONE) return result;
        *sound = used_sound(before, target->block, a->item, &item);
        if (item.used_up) use_up(&me, place);
        break;
    case M3DS_DO_TOSS: take_out(&g, &me, place, &item); break;
    default: return M3DS_CANNOT;
    }
    keep(&g, &me);
    if (target != &me) keep(&g, target);
    return M3DS_DONE;
}

m3ds_result m3ds_action_run(const m3ds_core *core, const m3ds_items *items, m3ds_write_fn write, const m3ds_action *a,
                            uint32_t *sound) {
    uint32_t done = M3DS_SOUND_OK;
    const m3ds_result result = run(core, items, write, a, &done);
    /* While the game does something else, it is not interrupted by a sound either. */
    *sound = result == M3DS_DONE ? done : result == M3DS_NOT_NOW ? M3DS_SOUND_NONE : M3DS_SOUND_NO;
    return result;
}
