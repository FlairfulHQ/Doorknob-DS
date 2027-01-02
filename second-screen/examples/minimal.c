/* The calls in order, with an empty memory in place of a game. Connect read_game,
 * show and the touches to your own emulator or port. */
#include "m3ds_core.h"
#include "m3ds_map.h"
#include "m3ds_view.h"

#include <stdio.h>

static m3ds_core core;
static m3ds_map map;
static m3ds_view view;
static uint16_t pixels[M3DS_WIDTH * M3DS_HEIGHT];

/* Copy `size` bytes from a GBA address (work RAM, I/O registers, video memory, palette
 * or ROM) to `out`. Return 0 if the range is not there. */
static int read_game(void *context, uint32_t address, void *out, uint32_t size) {
    (void)context;
    (void)address;
    (void)out;
    (void)size;
    return 0;
}

/* Put RGB565 pixels on your second screen. */
static void show(const uint16_t *picture) { (void)picture; }

/* Once, after the ROM is loaded. 0 means this ROM does not have the expected art. */
static int start(void) {
    const m3ds_memory memory = {read_game, 0};
    m3ds_core_init(&core, memory);
    m3ds_map_init(&map, memory);
    if (!m3ds_view_init(&view, memory)) return 0;
    view.guide = M3DS_GUIDE_NONE; /* the combo guide also needs m3ds_adjust_frame and the player's buttons */
    return 1;
}

/* At every vblank, from the thread the game runs on. */
static void frame(void) {
    m3ds_core_frame(&core, map.live);
    m3ds_items_frame(&view.items);
    m3ds_map_frame(&map, (m3ds_scene)core.scene);
    m3ds_town_frame(&view.town, core.scene == M3DS_SCENE_FIELD && core.snapshot.stage == M3DS_STAGE_PLAY);
    m3ds_view_frame(&view, &core.snapshot);
    /* For a touch: m3ds_view_touch(&view, &core.snapshot, M3DS_TOUCH_DOWN, x, y); */
    m3ds_view_draw(&view, &core.snapshot, pixels, M3DS_WIDTH);
    show(pixels);
}

int main(void) {
    if (!start()) {
        puts("No game connected: fill in read_game first.");
        return 0;
    }
    frame();
    return 0;
}
