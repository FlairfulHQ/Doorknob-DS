/* Shared second screen, sound: starts one of the game's own short sounds, so that a
 * change made here sounds as it does in the game's menu. Same rules as m3ds_core.h. */
#ifndef M3DS_SOUND_H
#define M3DS_SOUND_H

#include "m3ds_actions.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Numbers of the game's sounds, as its item menu uses them. */
enum {
    M3DS_SOUND_NONE = 0,
    M3DS_SOUND_OK = 0xD2,
    M3DS_SOUND_NO = 0xD6,
    M3DS_SOUND_NOTHING = 0x3E6, /* used, and nothing came of it */
    M3DS_SOUND_PP = 0x426,
    M3DS_SOUND_CURED = 0x427,
    M3DS_SOUND_HP = 0x428,
    M3DS_SOUND_EQUIP = 0x429
};

/* Call at the same moment as m3ds_action_run. `write` must also reach the game's
 * fast memory and the four plain sound channels (0x04000060 to 0x0400007F, one byte
 * at a time). Returns 0, with nothing changed, when anything looks unexpected. */
int m3ds_sound_play(const m3ds_memory *memory, m3ds_write_fn write, uint32_t sound);

#ifdef __cplusplus
}
#endif
#endif
