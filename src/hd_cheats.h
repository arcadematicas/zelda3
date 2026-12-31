// Cheats chosen in the settings menu (saves/hd2d_settings.txt, all off to
// start). The key ones (walk through walls, kill Link, refill, give key) only
// work when turned on; the others count while the game runs.
#ifndef ZELDA3_HD_CHEATS_H_
#define ZELDA3_HD_CHEATS_H_

#include "types.h"

// before and after every game frame (ZeldaRunFrame): the resources with the
// "infinite" cheat that went down during the frame come back as they were
void Cheats_BeforeFrame(void);
void Cheats_AfterFrame(void);

// the "Kill Link" key: the death arrives at the next Link control
void Cheats_RequestKill(void);
// Link_ControlHandler: true once if Link is to be killed now
bool Cheats_TakeKill(void);

// Link does not lose hearts (enemy damage, pits)
bool Cheats_InfiniteLife(void);
// any hit kills the enemy
bool Cheats_OneHitKill(void);

#endif  // ZELDA3_HD_CHEATS_H_