#include "m3ds_adjust.h"

#include <string.h>

enum { FIRST = 90, GAP = 40, GAP_MORE = 36, /* frames between lines: 40 to 75, never a beat */
       EARLY = 14, LATE = 22,               /* a press belongs to a line this near */
       ENOUGH = 11, UNEVEN = 6,             /* presses needed; frames that the middle half may be apart */
       SOONEST = 0, LATEST = 110,           /* tenths of a frame: later is a reaction, not a screen */ };

static void start(m3ds_adjust *a) {
    int i, at = FIRST;
    a->state = M3DS_ADJUST_RUN;
    a->frame = 0;
    a->presses = 0;
    memset(a->pressed, 0, sizeof a->pressed);
    if (!a->seed) a->seed = 0x2F6E2B1u;
    for (i = 0; i < M3DS_ADJUST_LINES; ++i) {
        a->at[i] = (uint16_t)at;
        a->seed ^= a->seed << 13; a->seed ^= a->seed >> 17; a->seed ^= a->seed << 5;
        at += GAP + (int)(a->seed % GAP_MORE);
    }
}

/* The average of the middle half, so that a few odd presses do not matter. */
static void finish(m3ds_adjust *a) {
    int8_t v[M3DS_ADJUST_LINES];
    int i, k, n = 0, sum = 0, from, to;
    for (i = M3DS_ADJUST_WARM; i < M3DS_ADJUST_LINES; ++i) {
        if (!a->pressed[i]) continue;
        for (k = n++; k > 0 && v[k - 1] > a->off[i]; --k) v[k] = v[k - 1];
        v[k] = a->off[i];
    }
    a->state = M3DS_ADJUST_FAILED;
    a->why = M3DS_ADJUST_FEW;
    if (n < ENOUGH) return;
    from = n / 4;
    to = n - from;
    a->why = M3DS_ADJUST_UNEVEN;
    if (v[to - 1] - v[from] > UNEVEN) return;
    for (i = from; i < to; ++i) sum += v[i];
    n = to - from;
    a->result = (int16_t)((20 * sum + (sum < 0 ? -n : n)) / (2 * n));
    a->why = M3DS_ADJUST_SLOW;
    if (a->result > LATEST) return;
    a->why = M3DS_ADJUST_UNEVEN;
    if (a->result < SOONEST) return;
    a->state = M3DS_ADJUST_DONE;
}

int m3ds_adjust_frame(m3ds_adjust *a, int down) {
    const int fresh = down && !a->held;
    int i, near = -1;
    a->held = down != 0;
    if (a->state != M3DS_ADJUST_RUN) return 0;
    ++a->frame;
    for (i = 0; fresh && i < M3DS_ADJUST_LINES; ++i) {
        const int off = a->frame - a->at[i];
        if (off >= -EARLY && off <= LATE && (near < 0 || off >= 0)) near = i;
    }
    if (near >= 0 && !a->pressed[near]) { /* a second press on a line says nothing */
        a->pressed[near] = 1;
        a->off[near] = (int8_t)(a->frame - a->at[near]);
        a->presses += near >= M3DS_ADJUST_WARM;
    }
    if (a->frame > a->at[M3DS_ADJUST_LINES - 1] + LATE + 10) finish(a);
    return 1;
}

const char *m3ds_adjust_label(const m3ds_adjust *a, int button) {
    static const char *const text[][3] = {{"", "", ""}, {"Start", "", "Back"}, {"", "", "Stop"}, {"Save", "Again", "Back"}, {"Again", "", "Back"}};
    return text[a->state][button];
}

int m3ds_adjust_button(int x) { return x < 107 ? 0 : x < 213 ? 1 : 2; }

int m3ds_adjust_tap(m3ds_adjust *a, int button) {
    const int state = a->state;
    if (button < 0 || button > 2 || !*m3ds_adjust_label(a, button)) return 0;
    if (button == 2) a->state = M3DS_ADJUST_OFF;
    else if (state == M3DS_ADJUST_DONE && button == 0) { a->wish = M3DS_ADJUST_SAVE; a->state = M3DS_ADJUST_OFF; }
    else start(a);
    return 1;
}

void m3ds_adjust_draw(const m3ds_adjust *a, const m3ds_rhythm *look, uint16_t *pixels, int stride) {
    static const char *const first[] = {"First, a short latency calibration:", "press A when a line is in the middle", "of the green box. Follow the lines,", "not the music."};
    static const char *const say[][3] = {
        {"Latency calibration comes first.", "It opens here as soon as", "no attack is waiting."},
        {"Lines will cross the green box.", "Press A when each one is in the middle.", "Follow the lines, not the music."},
        {"Press A when a line is in the middle", "", ""},
        {"Got it!", "Save it, and the combo lines will", "match your screen and buttons."},
        {"", "", ""}};
    static const char *const again[][3] = {
        {"Some lines had no press.", "Press A once for every line.", ""},
        {"The presses were too far apart.", "Try to press in the middle each time.", ""},
        {"The presses came after the lines.", "Watch a line come in, and press", "as it reaches the middle."}};
    const char *const *line = a->state == M3DS_ADJUST_FAILED ? again[a->why] : say[a->state];
    int16_t x[M3DS_ADJUST_LINES];
    int i, n = 0;
    m3ds_rhythm_clear(look, pixels, stride);
    if (a->state == M3DS_ADJUST_RUN) {
        for (i = M3DS_ADJUST_LINES - 1; i >= 0; --i) {
            const int off = a->at[i] - a->frame;
            if (off > -20 && off < 107) x[n++] = (int16_t)off;
        }
        m3ds_rhythm_lane(look, pixels, stride, x, n);
        m3ds_rhythm_words(look, pixels, stride, 160, M3DS_RHYTHM_TOP + 114, line[0], look->colors.text);
    } else if (a->state == M3DS_ADJUST_ASK && !a->is_set) {
        for (i = 0; i < 4; ++i) m3ds_rhythm_words(look, pixels, stride, 160, M3DS_RHYTHM_TOP + 22 + 24 * i, first[i], look->colors.text);
    } else
        for (i = 0; i < 3; ++i) m3ds_rhythm_words(look, pixels, stride, 160, M3DS_RHYTHM_TOP + 34 + 24 * i, line[i], look->colors.text);
}
