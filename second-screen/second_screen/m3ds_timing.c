#include "m3ds_timing.h"

#include <string.h>

enum { KEPT = M3DS_TIMING_MOST + 1 };

int m3ds_timing_frames(m3ds_timing_choice choice, double sound_delay_ms) {
    int frames;
    if (choice != M3DS_TIMING_MATCH) return 0;
    if (!(sound_delay_ms > 0)) sound_delay_ms = 0;
    if (sound_delay_ms > 1000) sound_delay_ms = 1000;
    frames = (int)(sound_delay_ms * 59.7275 / 1000.0 + 0.5);
    return frames < M3DS_TIMING_MOST ? frames : M3DS_TIMING_MOST;
}

void m3ds_timing_start(m3ds_timing *t, int later) {
    memset(t, 0, sizeof *t);
    t->later = (uint8_t)(later < 0 ? 0 : later > M3DS_TIMING_MOST ? M3DS_TIMING_MOST : later);
}

/* The clock of `back` judged frames ago, 1 being the last, or the oldest kept. */
static uint32_t past(const m3ds_timing *t, int back) {
    if (back > t->count) back = t->count;
    return t->past[(t->next + KEPT - back) % KEPT];
}

uint32_t m3ds_timing_judge(m3ds_timing *t, uint32_t clock) {
    t->past[t->next] = clock;
    t->next = (uint8_t)((t->next + 1) % KEPT);
    if (t->count < KEPT) ++t->count;
    return past(t, t->later + 1);
}

uint32_t m3ds_timing_ahead(const m3ds_timing *t, const uint32_t *clocks, int ahead) {
    const int at = ahead - t->later;
    if (at >= 0) return clocks[at];
    return t->count ? past(t, -at) : clocks[0];
}
