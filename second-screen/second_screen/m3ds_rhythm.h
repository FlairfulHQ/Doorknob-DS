/* Shared second screen, rhythm: works out when the next beats of the battle
 * music are and how an attack's combo is going, and draws the combo guide.
 * Same rules as m3ds_core.h. It only reads: it cannot press a button or change
 * what the game accepts. */
#ifndef M3DS_RHYTHM_H
#define M3DS_RHYTHM_H

#include "m3ds_core.h"
#include "m3ds_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    M3DS_RHYTHM_TOP = 72,     /* the guide's part of the 320x240 picture */
    M3DS_RHYTHM_HEIGHT = 168,
    M3DS_RHYTHM_AHEAD = 144,  /* frames looked ahead */
    M3DS_BEATS = 10,
    M3DS_RHYTHM_SIZES = 4,    /* how large the lines are drawn; 0 is the smallest */
    M3DS_COMBO_MAX = 16,
    M3DS_PARTY = 4
};

/* All in game frames from now. The game's window is open from `open` to `close`, which are
 * never in the past; `middle` is twice the middle of the whole window. The lines follow
 * `press`, twice the middle of the frames in which the button should go down, and `length`,
 * the frames from the first of those to the last. They are the presses that cost nothing,
 * if this beat has any (`perfect`), else the safest ones. */
typedef struct {
    int16_t at, open, close, middle, press;
    uint8_t length, perfect;
} m3ds_beat;

typedef enum {
    M3DS_COMBO_NONE = 0, /* no attack is waiting for a press */
    M3DS_COMBO_WAIT,     /* between beats: a press now ends the combo */
    M3DS_COMBO_OPEN,     /* a press now counts */
    M3DS_COMBO_HIT,      /* pressed on this beat; a second press ends it */
    M3DS_COMBO_OVER
} m3ds_combo;

/* Why the last combo ended, for the player to learn from. */
typedef enum {
    M3DS_END_NONE = 0,
    M3DS_END_EARLY, /* pressed between beats */
    M3DS_END_MISSED, /* no press while the beat was open, nor after it: also a plain attack */
    M3DS_END_BEFORE, /* the same, but there was a press just before the attack landed */
    M3DS_END_LATE,  /* the same, but the press came just after */
    M3DS_END_TWICE, /* pressed twice on one beat */
    M3DS_END_DONE   /* 16 hits, or the game ended it for another reason */
} m3ds_combo_end;

/* How far the search for the music got, for Copy diagnostics. */
typedef enum {
    M3DS_RHYTHM_NO_BATTLE = 0, M3DS_RHYTHM_NO_MUSIC, M3DS_RHYTHM_NOT_RECOGNISED,
    M3DS_RHYTHM_NOT_PLAYING, M3DS_RHYTHM_LIVE,
    M3DS_RHYTHM_DECIDED /* won, lost or left: the guide stops */
} m3ds_rhythm_state;

/* What became of one press of A or L during a combo, or just after it. */
typedef struct {
    uint8_t counted, ended;  /* the game took it, or m3ds_combo_end */
    uint8_t hits, lead;      /* the combo after it; how far ahead the picture was drawn */
    uint8_t seen;            /* A was green on the screen when the button went down */
    uint8_t clean;           /* taken in the inner window: it cost nothing */
    int16_t off, outside;    /* half frames from the middle of the green (+ is late), and out of the game's window */
    int16_t green, dark;     /* frames since A last turned green, and since it last stopped */
} m3ds_press;

/* RGB565, for the space around the lane. The lane itself and the colors that tell
 * the player something (green = press now, red = a wrong press) are fixed. */
typedef struct {
    uint16_t back, line, text, quiet;
} m3ds_rhythm_colors;

typedef struct {
    m3ds_memory memory;
    m3ds_rhythm_colors colors; /* may be changed at any time after init */
    /* The picture shows this many frames ahead, to make up for the device: the time until
     * the picture is visible and until a press reaches the game. The player's own timing has
     * no part in it. Set by the platform with m3ds_rhythm_lead, never during a combo. */
    uint8_t lead;
    /* What the game judges by when it judges in time with the sound, or NULL for
     * the original timing. Set by the platform; the circles then move with it. */
    const m3ds_timing *timing;

    uint8_t size;         /* of the lines in the picture, nothing else. Set by the view and the platform. */

    uint8_t state;        /* m3ds_rhythm_state */
    uint8_t great, okay;  /* the song's windows, frames either side of a beat */
    uint8_t open;         /* a press would count right now */
    uint8_t was_open;     /* and already did a frame ago */
    uint8_t count;
    m3ds_beat beat[M3DS_BEATS];
    m3ds_beat passing;    /* the last beat, while its window is still open */
    uint8_t is_passing;
    uint32_t judged[2];   /* the last 32 frames, the newest in bit 0: inside the window, and in its inner part */
    uint32_t time;        /* the battle's own clock: it reads the buttons when that turns even */
    uint8_t steps;        /* whether that went up by one, the last 8 frames */
    uint8_t opened;       /* frames the window has been open, up to the last one */
    uint16_t song;
    uint16_t since;       /* frames since the last beat */

    uint8_t bash;         /* somebody has chosen Bash this turn: show the timing already */
    uint32_t battle;      /* the battle and the turn that is about */
    uint32_t turn;
    uint32_t party[M3DS_PARTY]; /* the characters whose menu was open this turn */
    uint8_t chosen[M3DS_PARTY]; /* who of them has Bash waiting */
    uint8_t swing;        /* somebody's Bash has begun and can land any moment; frames to go on waiting */

    uint8_t combo;        /* m3ds_combo */
    uint8_t hits;         /* the attack itself is the first */
    uint8_t clean;        /* the last press was in the inner window */
    uint8_t hit_frames;   /* how much longer to show the last hit */
    uint8_t late_frames;  /* how much longer a press counts as just too late */
    uint8_t held;         /* A or L was down a frame ago */
    uint8_t landed;       /* frames from the last such press to the attack landing, 255 = long */
    uint8_t since_idle;   /* frames since the last press outside a combo */
    uint8_t landed_in;    /* the window that is open now was open when the attack landed */
    uint8_t too_soon;     /* and the last press came in that one */
    uint8_t deciding;     /* frames until it is clear what became of the last press */
    uint8_t last_length;  /* the last open window: frames from its first to its last */
    int16_t last_middle;  /* and twice its middle, which is in the past */
    int16_t last_press;   /* the same for `press` */
    int16_t green, dark;  /* frames since A last turned green, and since it last stopped */
    uint8_t is_green;
    uint32_t foretold;    /* what the pictures said about the window, the newest in bit 0 */
    uint32_t checked, wrong; /* frames compared with what the game then did, and how many differed */
    uint32_t exact;       /* of those: the battle's clock said which frames the game reads */
    uint8_t wrong_run, wrong_most; /* how many in a row now, and the most: the green has two to spare */
    uint8_t steady;       /* frames of music so far */
    uint32_t greens;      /* the last 32 pictures, the newest in bit 0 */
    m3ds_press press;     /* the last one */
    uint8_t presses;      /* goes up when `press` is new */
    uint8_t ended;        /* m3ds_combo_end, of the combo that just ended */
    uint8_t ended_frames; /* how much longer to show that */
    uint8_t drawn;
} m3ds_rhythm;

void m3ds_rhythm_init(m3ds_rhythm *r, m3ds_memory memory);

/* The song and the attack as the game judges them now, for m3ds_record.h. */
typedef struct {
    uint32_t entry;       /* the song's own in the table of windows */
    uint8_t great, okay;  /* what stands there */
    uint8_t combo;        /* m3ds_combo */
    uint32_t tick, length, inside; /* inside: 0 inner, 1 outer, 2 outside */
    uint32_t frames, last, start, hits, allowance, time, clock, tempo, tempo_sum; /* time: the battle's clock */
    uint16_t song;
} m3ds_judging;
int m3ds_rhythm_judging(const m3ds_memory *memory, m3ds_judging *out); /* 0: no battle music */

/* Once per game frame, in battle or not. Returns 1 when the picture changed.
 * Whether the guide is shown at all is the caller's choice. */
int m3ds_rhythm_frame(m3ds_rhythm *r);

/* The right `lead` for a device: milliseconds from the moment the game judges (in the
 * VBlank interrupt, after it was given fresh buttons) to that frame's picture being visible,
 * and from the button to the next time the game is given fresh ones. */
int m3ds_rhythm_lead(double picture_ms, double button_ms);

/* The other way round, from a result of m3ds_adjust.h, in tenths of a frame: picture_ms
 * and button_ms together. */
double m3ds_rhythm_delay(int tenths);

/* Whether A should be pressed in the picture shown now: the moment `lead`
 * frames from now is inside a window that still needs a press. */
int m3ds_rhythm_press_now(const m3ds_rhythm *r);

/* Whether A is green in the picture shown now: the middle of that window, two frames less
 * on either side. Also outside an attack while `bash` says to show the timing, but not from
 * the moment a Bash begins until it lands: the beat it lands in never counts. */
int m3ds_rhythm_green(const m3ds_rhythm *r);

/* Draws lines M3DS_RHYTHM_TOP to the bottom of a 320x240 RGB565 picture. */
void m3ds_rhythm_draw(const m3ds_rhythm *r, uint16_t *pixels, int stride);

/* Parts of that picture for m3ds_adjust.h: nothing, the lane with a green box and `count`
 * lines that reach its middle in so many frames, and a line of words centered on x. */
void m3ds_rhythm_clear(const m3ds_rhythm *r, uint16_t *pixels, int stride);
void m3ds_rhythm_lane(const m3ds_rhythm *r, uint16_t *pixels, int stride, const int16_t *frames, int count);
void m3ds_rhythm_words(const m3ds_rhythm *r, uint16_t *pixels, int stride, int x, int y, const char *words, uint16_t ink);

#ifdef __cplusplus
}
#endif
#endif
