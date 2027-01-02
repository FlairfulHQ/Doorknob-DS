#include "m3ds_record.h"

#include <stdlib.h>
#include <string.h>

int m3ds_record_read(const m3ds_memory *memory, const m3ds_rhythm *guide, m3ds_record_frame out) {
    m3ds_judging j;
    uint8_t keys[2];
    memset(out, 0, sizeof(m3ds_record_frame));
    if (!m3ds_rhythm_judging(memory, &j)) return 0;
    out[M3DS_REC_TIME] = (int32_t)j.time;
    out[M3DS_REC_CLOCK] = (int32_t)j.clock;
    out[M3DS_REC_FRAMES] = (int32_t)j.frames;
    out[M3DS_REC_TICK] = (int32_t)j.tick;
    out[M3DS_REC_LAST] = (int32_t)j.last;
    out[M3DS_REC_START] = (int32_t)j.start;
    out[M3DS_REC_LENGTH] = (int32_t)j.length;
    out[M3DS_REC_INSIDE] = (int32_t)j.inside;
    out[M3DS_REC_TEMPO] = (int32_t)j.tempo;
    out[M3DS_REC_SUM] = (int32_t)j.tempo_sum;
    if (memory->read(memory->context, 0x04000130u, keys, 2)) out[M3DS_REC_KEYS] = (~keys[0] & 1) | (~keys[1] & 2);
    out[M3DS_REC_COMBO] = j.combo;
    out[M3DS_REC_HITS] = (int32_t)j.hits;
    out[M3DS_REC_ALLOWANCE] = (int32_t)j.allowance;
    out[M3DS_REC_GREAT] = out[M3DS_REC_OWN_GREAT] = j.great;
    out[M3DS_REC_OKAY] = out[M3DS_REC_OWN_OKAY] = j.okay;
    out[M3DS_REC_SONG] = j.song;
    if (!guide) return 1;
    if (guide->timing) out[M3DS_REC_LATER] = guide->timing->later;
    out[M3DS_REC_LEAD] = guide->lead;
    out[M3DS_REC_GREEN] = m3ds_rhythm_green(guide);
    return 1;
}

static char *number(char *p, int32_t v) {
    char digits[12];
    uint32_t left = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    int n = 0;
    do digits[n++] = (char)('0' + left % 10); while (left /= 10);
    if (v < 0) *p++ = '-';
    while (n) *p++ = digits[--n];
    return p;
}

/* `before` NULL writes everything. Zeros at the end are left out. */
static void line(const int32_t *before, const int32_t *now, char *p) {
    int i, last = 0;
    if (!before) *p++ = 'K';
    for (i = 0; i < M3DS_REC_FIELDS; ++i) if (now[i] != (before ? before[i] : 0)) last = i;
    for (i = 0; i <= last; ++i) {
        if (i) *p++ = ' ';
        p = number(p, (int32_t)((uint32_t)now[i] - (before ? (uint32_t)before[i] : 0u)));
    }
    *p++ = '\n';
    *p = 0;
}

static void put(m3ds_recorder *r, int first, const int32_t *now, void (*write)(void *, const char *), void *context) {
    char text[M3DS_REC_LINE + 1];
    line(first ? 0 : r->last, now, text);
    memcpy(r->last, now, sizeof r->last);
    write(context, text);
}

int m3ds_recorder_frame(m3ds_recorder *r, int live, const m3ds_record_frame now,
                        void (*write)(void *context, const char *line), void *context) {
    const int combo = live && now[M3DS_REC_COMBO] != M3DS_COMBO_NONE;
    if (!live) { r->count = r->writing = 0; return 0; }
    if (combo && !r->writing) {
        int i;
        for (i = 0; i < r->count; ++i)
            put(r, i == 0, r->kept[(r->next + M3DS_REC_BEFORE - r->count + i) % M3DS_REC_BEFORE], write, context);
        put(r, r->count == 0, now, write, context);
        r->count = 0;
        r->writing = M3DS_REC_AFTER;
        return 1;
    }
    if (r->writing) {
        put(r, 0, now, write, context);
        r->writing = combo ? M3DS_REC_AFTER : (uint8_t)(r->writing - 1);
        return r->writing != 0;
    }
    memcpy(r->kept[r->next], now, sizeof r->kept[0]);
    r->next = (uint8_t)((r->next + 1) % M3DS_REC_BEFORE);
    if (r->count < M3DS_REC_BEFORE) ++r->count;
    return 0;
}

int m3ds_record_parse(const char *text, m3ds_record_frame frame) {
    const int first = *text == 'K';
    m3ds_record_frame now;
    int i = 0;
    text += first;
    memcpy(now, frame, sizeof now);
    if (first) memset(now, 0, sizeof now);
    for (;; ++i) {
        char *end;
        const long long v = strtoll(text, &end, 10);
        if (end == text) break;
        if (i >= M3DS_REC_FIELDS || v < -0x7FFFFFFFLL - 1 || v > 0x7FFFFFFFLL) return 0;
        now[i] = (int32_t)((uint32_t)now[i] + (uint32_t)(int32_t)v);
        text = end;
    }
    while (*text == '\r' || *text == '\n' || *text == ' ') ++text;
    if (!i || *text) return 0;
    memcpy(frame, now, sizeof now);
    return first ? 2 : 1;
}
