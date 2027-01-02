/* Combo timing: lets the game judge the beat as much later as the app's sound is
 * late, so that playing by ear is as on a GBA. It only remembers where the music was. Window
 * sizes and combo rules stay the game's own. Same rules as m3ds_core.h. */
#ifndef M3DS_TIMING_H
#define M3DS_TIMING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    M3DS_TIMING_ORIGINAL = 0, /* the game is left alone: Windows, not a choice on Android */
    M3DS_TIMING_MATCH         /* cancels the sound delay the app adds */
} m3ds_timing_choice;

enum { M3DS_TIMING_MOST = 40 };

typedef struct {
    uint8_t later;           /* frames */
    uint8_t next, count;
    uint32_t past[M3DS_TIMING_MOST + 1];
} m3ds_timing;

/* How many frames later to judge, for this much sound delay in milliseconds. */
int m3ds_timing_frames(m3ds_timing_choice choice, double sound_delay_ms);

/* Forgets the music so far. Call when a battle starts. */
void m3ds_timing_start(m3ds_timing *t, int later);

/* Once per judged frame: takes the music's clock and returns the one to judge
 * by. Until the music is known for long enough, that is the oldest one. */
uint32_t m3ds_timing_judge(m3ds_timing *t, uint32_t clock);

/* The clock the game will judge by `ahead` frames from now, 0 being the next
 * time. `clocks` is where the music will be, from that same moment on. */
uint32_t m3ds_timing_ahead(const m3ds_timing *t, const uint32_t *clocks, int ahead);

#ifdef __cplusplus
}
#endif
#endif
