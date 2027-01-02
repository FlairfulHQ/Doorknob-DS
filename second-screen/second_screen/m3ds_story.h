/* Is the game showing a story scene? The second screen goes dark then, so that it does
 * not distract. Talking to somebody is no scene. Reads memory only. In doubt the answer is no. */
#ifndef M3DS_STORY_H
#define M3DS_STORY_H

#include "m3ds_core.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_CAMERA_MOVED = 1, M3DS_PLAYER_MOVED = 2 };

typedef struct {
    m3ds_memory memory;
    uint8_t on;      /* a scene: the screen should be dark */
    uint8_t woken;   /* the player tapped: stay on until the scene is over */
    uint8_t running; /* a script of the room has the controls, or had them just now */
    uint8_t talk;    /* it began with a press of A or L: somebody or something was asked */
    uint8_t moved;   /* the camera went elsewhere, or the player's character walked by itself: no plain talk does that */
    uint8_t held;    /* A or L in the frame before */
    uint8_t pressed; /* frames since such a press, up to a limit */
    uint8_t hop;     /* the last script was short and moved the player: another may follow */
    uint8_t asked;   /* it was dark after a hop, and A or L was pressed: another hop, or a talk? */
    uint8_t steady;  /* the frame before was the same script in the same room */
    uint16_t frames, room;
    uint16_t free;   /* frames in a row in which the player had control, up to a limit */
    uint16_t steps;  /* and in which not */
    int16_t camera[2], player[2];
    /* The last one that is over, for the platform's log. */
    uint16_t count, last_frames, last_room;
    uint8_t last_talk, last_moved, last_dark, dark;
} m3ds_story;

void m3ds_story_init(m3ds_story *story, m3ds_memory memory);

/* Once per game frame; `allowed` is 0 in battles and before the player could walk.
 * Returns story->on. */
int m3ds_story_frame(m3ds_story *story, int allowed);

#ifdef __cplusplus
}
#endif
#endif
