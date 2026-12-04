#ifndef ZELDA3_HD_CHIME_H_
#define ZELDA3_HD_CHIME_H_

#include "types.h"

// Sounds of our own (hd_chime.c): HdChime_Play starts one, HdChime_Mix adds
// the ones playing to the game's sound
enum {
  kChime_Achievement,
  kChime_MenuOpen,
  kChime_MenuClose,
  kChime_Count
};
void HdChime_Play(int which);
void HdChime_Mix(int16 *buf, int samples, int channels, int freq);

#endif  // ZELDA3_HD_CHIME_H_
