// The rewind: while the key is held the game goes back one frame per frame
// shown, as far as the last minute; released, the game goes on from there.
// Only the state of the SNES is kept; the picture of the HD-2D renderer is
// thrown away and grows back from the loaded state.
#ifndef ZELDA3_HD_REWIND_H_
#define ZELDA3_HD_REWIND_H_

#include "types.h"

// After every game frame (only with a rewind key): the frame is kept, the
// oldest ones go first
void Rewind_Record(void);
// One frame back; false when there is nothing older (the game stays there).
// The first step is a resync: it loads the frame before and plays the current
// one again with its keys, so the game stays where it was
bool Rewind_Step(void);
// Key released: the music goes on from the frame reached
void Rewind_End(void);
// The frames kept belong to the old game: drop them all
void Rewind_Clear(void);

#endif  // ZELDA3_HD_REWIND_H_