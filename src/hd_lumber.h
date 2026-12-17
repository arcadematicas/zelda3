// The third lumberjack brother (HurricaneSpin): as on GBA, a third brother sits
// in the House of Lumberjacks and talks about the Hurricane Spin (hd_lumber.c)
#ifndef ZELDA3_HD_LUMBER_H_
#define ZELDA3_HD_LUMBER_H_

#include "types.h"

// Sprite list of room 0x11F with the brother added (HdIce_Sprites), else p
const uint8 *HdLumber_Sprites(int room, const uint8 *p, uint8 *buf, int size);
// Sprite 0x2C indoors is the brother: true if handled
bool HdLumber_Npc(int k);
// Text of the sign of the house, with the third brother
uint16 HdLumber_SignText(uint16 msg);
bool HdLumber_IsSignText(int msg);

#endif  // ZELDA3_HD_LUMBER_H_
