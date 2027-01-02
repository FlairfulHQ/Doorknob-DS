/* Shared second screen, view: draws the 320x240 bottom screen from a snapshot
 * and handles one touch point. Same rules as m3ds_core.h.
 *
 * All art is read from the loaded ROM while running: the font, so every fan
 * translation shows its own letters, and the menu window frame. */
#ifndef M3DS_VIEW_H
#define M3DS_VIEW_H

#include "m3ds_actions.h"
#include "m3ds_adjust.h"
#include "m3ds_battle.h"
#include "m3ds_core.h"
#include "m3ds_items.h"
#include "m3ds_map.h"
#include "m3ds_rhythm.h"
#include "m3ds_story.h"
#include "m3ds_town.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_WIDTH = 320, M3DS_HEIGHT = 240 };

typedef enum { M3DS_TOUCH_DOWN = 0, M3DS_TOUCH_MOVE, M3DS_TOUCH_UP, M3DS_TOUCH_CANCEL } m3ds_touch;

/* The first page is the map with the party on its left, or the party alone while the
 * player has no map of the area. */
typedef enum { M3DS_PAGE_PARTY = 0, M3DS_PAGE_MEMBER, M3DS_PAGE_ITEMS, M3DS_PAGE_GEAR } m3ds_page;

/* What a finger went down on, besides party cards 0 to 3. */
enum { M3DS_ON_NOTHING = -1,
       M3DS_ON_WHO = 4,   /* for whom an item is, and the next three */
       M3DS_ON_BACK = 8, M3DS_ON_MAP, M3DS_ON_FARTHER, M3DS_ON_CLOSER, M3DS_ON_GUIDE,
       M3DS_ON_DO = 13,   /* the buttons beside an item, and the next two */
       M3DS_ON_TAB = 16,  /* and the next one */
       M3DS_ON_EMPTY = 19, /* an empty place in the bag */
       M3DS_ON_ADJUST = 20, /* the buttons of the latency calibration, and the next two */
       M3DS_ON_OWNER = 24, /* whose items: party places, then key items */
       M3DS_ON_ITEM = 32, /* and the next fifteen */
       M3DS_ON_SLOT = 48, /* and the next three */
       M3DS_ON_GEAR = 64, /* and the next fifteen */
       M3DS_ON_SMALLER = 80, M3DS_ON_LARGER /* the combo guide's lines */ };

/* The combo guide in battle. NONE: removed in the setup, and then there is no
 * switch either. */
enum { M3DS_DARK = 24 };
typedef enum { M3DS_GUIDE_NONE = 0, M3DS_GUIDE_OFF, M3DS_GUIDE_ON } m3ds_guide;

typedef struct {
    m3ds_memory memory;
    uint16_t palette[16]; /* RGB565 */
    uint16_t ink, dim;    /* text colours that read on this window */
    uint8_t tiles[35 * 32]; /* the ROM's window tiles, 4bpp */
    uint8_t ready;
    uint8_t flavor;       /* the window colour the player chose in the game, 0 to 6 */
    uint8_t page;         /* m3ds_page */
    uint8_t character;    /* whose page is open */
    int8_t pressed;       /* what the finger is on: a party card or M3DS_ON_... */
    int16_t touch_x, touch_y; /* where a drag on the map was last counted */
    uint8_t dragged;
    m3ds_items items;     /* call m3ds_items_frame on it once per frame */
    m3ds_town town;       /* call m3ds_town_frame, then m3ds_view_frame */
    m3ds_rhythm rhythm;   /* call m3ds_rhythm_frame on it once per frame */
    m3ds_adjust adjust;   /* call m3ds_adjust_frame on it once per frame */
    uint8_t guide;        /* m3ds_guide, set by the platform and by the switch */
    uint8_t owner;        /* items page: character, or 0 for key items */
    uint8_t key_page;
    char build[24];       /* shown on the start screen, set by the platform */
    int8_t chosen;        /* place on the items or equipment page, -1 = none */
    uint8_t item;         /* what was at that place when it was tapped */
    uint8_t slot;         /* equipment page: weapon, body, head, arms */
    /* Item management (m3ds_actions.h). The view only asks: the platform runs
     * `action` at a quiet moment and reports back with m3ds_view_done. */
    uint8_t edit;         /* set by the platform: the player turned it on */
    m3ds_action action;   /* what = 0: nothing asked */
    uint8_t ask;          /* asked beside the item: M3DS_DO_USE, _GIVE or _TOSS */
    int8_t drop;          /* where a dragged item would land, -1 = nothing dragged */
    int8_t over;          /* or in whose hands: a place in the snapshot, -1 = nobody's */
    m3ds_battle battle;   /* using an item in a battle; call m3ds_battle_frame every frame */
    m3ds_story story;     /* the screen goes dark in the story's scenes */
    uint8_t dark;         /* how dark it is, up to M3DS_DARK = black */
    uint8_t battle_items; /* items can be picked in a battle; off until that works better */
    uint8_t turn;         /* who is choosing in the battle, 0 = nobody */
    uint8_t fighting;     /* the last frame was in a battle */
    uint8_t busy;         /* the battle's menus were being worked in the last frame */
    uint8_t news;         /* m3ds_result of the last action */
    uint8_t news_frames;  /* how long it stays on screen */
} m3ds_view;

/* Returns 0 when the ROM does not have the expected art; the second screen then
 * stays off. */
int m3ds_view_init(m3ds_view *view, m3ds_memory memory);

/* Once per game frame. Returns 1 when the picture changed: the windows take the
 * colour the player chose in the game, and when Mapson marks a place, its map
 * opens by itself. */
int m3ds_view_frame(m3ds_view *view, const m3ds_snapshot *snapshot);

/* Draws a whole frame of RGB565 pixels. `stride` is in pixels. */
void m3ds_view_draw(const m3ds_view *view, const m3ds_snapshot *snapshot,
                    uint16_t *pixels, int stride);

/* Is the combo guide in the picture? Then its part can be drawn alone. */
int m3ds_view_guide_shown(const m3ds_view *view, const m3ds_snapshot *snapshot);
void m3ds_view_draw_guide(const m3ds_view *view, uint16_t *pixels, int stride);

/* Position in 320x240 pixels. Returns 1 when the picture changed. */
int m3ds_view_touch(m3ds_view *view, const m3ds_snapshot *snapshot, m3ds_touch phase,
                    int x, int y);

/* Tells the player how `action` went, and clears it. */
void m3ds_view_done(m3ds_view *view, m3ds_result result);

#ifdef __cplusplus
}
#endif
#endif
