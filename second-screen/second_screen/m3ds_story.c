#include "m3ds_story.h"

#include <string.h>

#define GAME_MODE 0x02005C00u    /* what the field does: 0 = the player walks freely */
#define SCRIPT_RUNS 0x0200E094u  /* bit 0 */
#define SCRIPT_KIND 0x0200E05Au  /* u16: 5 = one of the room's own; 9 = found items, calls and the like */
#define ROOM 0x0200C3ACu         /* u16 */
#define CAMERA 0x02001004u       /* s16 x and y */
#define LEADER 0x0200C3C8u       /* s16 x and y of the character the player leads, in 1/16 pixel */
#define IO_KEYS 0x04000130u      /* a held button reads 0 */
enum {
    MODE_FREE = 0, MODE_SCRIPT = 1, MODE_FADE = 6, MODE_ROOM = 7, /* 3 to 5: chapter titles */
    KIND_ROOM = 5, KEY_A = 1, KEY_L = 0x200,
    PRESS = 6,      /* a talk begins at most this many frames after the press */
    SETTLE = 30,    /* shorter scripts only open a door or set something up */
    SHORT = 120,    /* going dark for less than this would only flicker */
    LONG = 1800,    /* half a minute: more than anybody on the street has to say */
    FREE = 8,       /* one scene often follows another with a frame or two between */
    HOP = 180,      /* a script no longer than this that moved the player, as from one lily pad to the next */
    STANDING = 600, /* after a hop the player has control but may only be waiting for the next one */
    ASKED = 180,    /* the same after a hop that began with A, which may have been a short talk */
    ASHORE = 24,    /* pixels walked freely: more than a lily pad has room for */
    ELSEWHERE = 32, /* pixels, the camera */
    WALKED = 16     /* pixels, the player's character */
};

static int get16(const m3ds_story *s, uint32_t at, uint16_t *value) {
    uint8_t b[2];
    if (!s->memory.read(s->memory.context, at, b, 2)) return 0;
    *value = (uint16_t)(b[0] | b[1] << 8);
    return 1;
}

void m3ds_story_init(m3ds_story *s, m3ds_memory memory) {
    memset(s, 0, sizeof *s);
    s->memory = memory;
    s->pressed = PRESS + 1;
}

static void over(m3ds_story *s) {
    if (s->running) {
        ++s->count;
        s->last_frames = s->frames;
        s->last_room = s->room;
        s->last_talk = s->talk;
        s->last_moved = s->moved;
        s->last_dark = s->dark;
    }
    s->on = s->woken = s->running = s->talk = s->moved = s->asked = s->steady = s->dark = 0;
    s->frames = 0;
}

static int is_far(int a, int b, int limit) { return a - b >= limit || b - a >= limit; }

/* The player's character is this many pixels from where it was. */
static int walked(const m3ds_story *s, uint16_t x, uint16_t y, int pixels) {
    return is_far((int16_t)x, s->player[0], 16 * pixels) || is_far((int16_t)y, s->player[1], 16 * pixels);
}

int m3ds_story_frame(m3ds_story *s, int allowed) {
    uint16_t keys, kind, room, x, y, px, py;
    uint8_t mode, runs;
    uint16_t before;
    int over_now;
    if (!get16(s, IO_KEYS, &keys) || !get16(s, SCRIPT_KIND, &kind) || !get16(s, ROOM, &room) ||
        !get16(s, CAMERA, &x) || !get16(s, CAMERA + 2, &y) ||
        !get16(s, LEADER, &px) || !get16(s, LEADER + 2, &py) ||
        !s->memory.read(s->memory.context, GAME_MODE, &mode, 1) || !s->memory.read(s->memory.context, SCRIPT_RUNS, &runs, 1)) {
        over(s);
        return 0;
    }
    keys = (uint16_t)(~keys & (KEY_A | KEY_L));
    if (keys && !s->held) s->pressed = 0;
    else if (s->pressed <= PRESS) ++s->pressed;
    s->held = keys != 0;

    before = s->free;
    s->free = (uint16_t)(mode != MODE_FREE ? 0 : before < STANDING ? before + 1 : STANDING);
    if (!s->free && before >= FREE && s->pressed <= PRESS) { /* the player went and asked somebody */
        const uint8_t dark = s->on && s->hop;
        over(s);
        s->asked = dark;
    }
    if (s->free == 1) {
        s->hop = (s->on || s->woken) && s->steps <= HOP && walked(s, px, py, WALKED);
        s->player[0] = (int16_t)px; /* where it came down */
        s->player[1] = (int16_t)py;
    }
    s->steps = (uint16_t)(s->free ? 0 : s->steps < 0xFFFF ? s->steps + 1 : s->steps);
    over_now = s->free >= FREE && (!s->hop || s->free >= (s->talk ? ASKED : STANDING) || walked(s, px, py, ASHORE));
    /* Control is back, or a battle, a shop, a map or a menu that needs the player. */
    if (!allowed || over_now || mode > MODE_ROOM) {
        over(s);
        return 0;
    }
    if (mode == MODE_SCRIPT && (runs & 1) && kind == KIND_ROOM) {
        if (!s->running) {
            s->running = 1;
            s->talk = s->pressed <= PRESS;
        }
        if (!s->steady || room != s->room) {
            s->camera[0] = (int16_t)x;
            s->camera[1] = (int16_t)y;
            s->player[0] = (int16_t)px;
            s->player[1] = (int16_t)py;
        } else {
            if (is_far((int16_t)x, s->camera[0], ELSEWHERE) || is_far((int16_t)y, s->camera[1], ELSEWHERE)) s->moved |= M3DS_CAMERA_MOVED;
            if (walked(s, px, py, WALKED)) s->moved |= M3DS_PLAYER_MOVED;
        }
        s->room = room;
        s->steady = 1;
    } else s->steady = 0; /* a fade, another room or a title: what was, goes on */
    if (!s->running) return 0;
    if (s->frames < 0xFFFF) ++s->frames;
    if (s->free) return s->on = s->on && !s->woken; /* over, or the next one is about to begin */
    s->on = !s->woken && ((s->asked && s->frames < SETTLE) || (s->frames >= SETTLE && s->moved) || s->frames >= (s->talk ? LONG : SHORT));
    s->dark |= s->on;
    return s->on;
}
