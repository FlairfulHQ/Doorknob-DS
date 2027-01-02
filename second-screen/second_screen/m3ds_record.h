/* Combo recording: what the game's combo system does in each frame, as lines of numbers,
 * so that tools/combo_check.c can play it back against the guide. It only reads. No text,
 * picture, music or save of the game is in it. Same rules as m3ds_core.h. */
#ifndef M3DS_RECORD_H
#define M3DS_RECORD_H

#include "m3ds_rhythm.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One frame, as the guide sees it: before the game gets this frame's buttons. */
typedef enum {
    M3DS_REC_TIME = 0, /* the battle's clock: buttons are read when it turns even */
    M3DS_REC_CLOCK,    /* the music's */
    M3DS_REC_FRAMES, M3DS_REC_TICK, M3DS_REC_LAST, M3DS_REC_START, M3DS_REC_LENGTH, M3DS_REC_INSIDE, /* the judging */
    M3DS_REC_TEMPO, M3DS_REC_SUM,
    M3DS_REC_KEYS,     /* A = 1, L = 2, given to the game one frame before */
    M3DS_REC_COMBO, M3DS_REC_HITS, M3DS_REC_ALLOWANCE, /* the attack; COMBO 0 = none */
    M3DS_REC_GREAT, M3DS_REC_OKAY,           /* the windows */
    M3DS_REC_OWN_GREAT, M3DS_REC_OWN_OKAY,   /* the same. Other numbers only with Easier Combos, */
    M3DS_REC_EASIER, /* a setting up to revision 29 that widened them; 0 since */
    M3DS_REC_LATER, M3DS_REC_SONG,
    M3DS_REC_LEAD, M3DS_REC_GREEN, M3DS_REC_SHOWN, /* the guide: frames ahead, green, on the screen */
    M3DS_REC_GAP, M3DS_REC_WAIT,             /* tenths of ms: since the last frame, and from the picture to the judging */
    M3DS_REC_FIELDS
} m3ds_record_field;

typedef int32_t m3ds_record_frame[M3DS_REC_FIELDS];

enum { M3DS_REC_BEFORE = 90, M3DS_REC_AFTER = 60, /* frames kept around each combo */
       M3DS_REC_LINE = 12 * M3DS_REC_FIELDS + 3 };

typedef struct {
    m3ds_record_frame kept[M3DS_REC_BEFORE]; /* the last ones, while no combo runs */
    m3ds_record_frame last;                  /* the last one written */
    uint8_t next, count, writing;            /* writing: frames still to go */
} m3ds_recorder;

/* Reads one frame. `guide` may be NULL. GAP, WAIT and SHOWN are the platform's to fill in.
 * Returns 0 when no battle music plays. */
int m3ds_record_read(const m3ds_memory *memory, const m3ds_rhythm *guide, m3ds_record_frame out);

/* Once per game frame, after m3ds_record_read, whose answer is `live`. Hands complete lines to
 * `write`, and returns whether a combo is being recorded. */
int m3ds_recorder_frame(m3ds_recorder *r, int live, const m3ds_record_frame now,
                        void (*write)(void *context, const char *line), void *context);

/* A line starts with K and has all numbers, or has only what changed since the line before.
 * Returns 1 when `frame` now holds the next frame, 2 when it begins a recording, else 0. */
int m3ds_record_parse(const char *line, m3ds_record_frame frame);

#ifdef __cplusplus
}
#endif
#endif
