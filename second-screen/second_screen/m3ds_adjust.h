/* Shared second screen, latency calibration: measures how late a press on the bottom screen's
 * picture reaches the game. Lines with uneven gaps cross the combo guide's lane, and the
 * player presses A when each is in the middle. The combo guide asks for it once, before its
 * first use. Nothing is learned from playing. Same rules as m3ds_core.h. */
#ifndef M3DS_ADJUST_H
#define M3DS_ADJUST_H

#include "m3ds_rhythm.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { M3DS_ADJUST_WARM = 2, M3DS_ADJUST_LINES = 18, /* the first two do not count */
       M3DS_ADJUST_TOP = 208 /* the buttons, down to the bottom edge */ };

typedef enum {
    M3DS_ADJUST_OFF = 0,
    M3DS_ADJUST_ASK,    /* what it is, and a way back; the player's buttons still go to the game */
    M3DS_ADJUST_RUN,
    M3DS_ADJUST_DONE,   /* `result` waits for the player's yes */
    M3DS_ADJUST_FAILED  /* `why` says what to do differently */
} m3ds_adjust_state;

typedef enum { M3DS_ADJUST_FEW = 0, M3DS_ADJUST_UNEVEN, M3DS_ADJUST_SLOW } m3ds_adjust_why;

/* What the player decided, for the platform, which then sets it back to NOTHING. */
typedef enum { M3DS_ADJUST_NOTHING = 0, M3DS_ADJUST_SAVE } m3ds_adjust_wish;

typedef struct {
    uint8_t state, why, wish;
    uint8_t is_set;         /* set by the platform: a result was saved before */
    uint8_t held;
    uint8_t presses;        /* that count so far */
    uint16_t frame;
    uint16_t at[M3DS_ADJUST_LINES];  /* when each line is in the middle */
    int8_t off[M3DS_ADJUST_LINES];   /* frames from there to its press */
    uint8_t pressed[M3DS_ADJUST_LINES];
    int16_t result;         /* tenths of a frame from the picture to the frame in which the press was seen */
    uint32_t seed;
} m3ds_adjust;

/* Once per game frame, with whether A or L is down. Returns 1 when the picture changed. */
int m3ds_adjust_frame(m3ds_adjust *a, int down);

/* The buttons at the bottom, from the left: 0 to 2. Returns 1 when that one does something now. */
int m3ds_adjust_tap(m3ds_adjust *a, int button);
int m3ds_adjust_button(int x); /* which one is there */
const char *m3ds_adjust_label(const m3ds_adjust *a, int button); /* "" when there is none now */

/* Draws lines M3DS_RHYTHM_TOP to the bottom of a 320x240 RGB565 picture, without the
 * buttons. While `state` is OFF: that the calibration comes first. From RUN on the platform keeps
 * the player's buttons from the game. */
void m3ds_adjust_draw(const m3ds_adjust *a, const m3ds_rhythm *look, uint16_t *pixels, int stride);

#ifdef __cplusplus
}
#endif
#endif
