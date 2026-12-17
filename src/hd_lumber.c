// The third lumberjack brother (HurricaneSpin). On GBA a third brother sits in
// the House of Lumberjacks (room 0x11F, GBA-only sprite 0xF7 at x 0x58, y
// 0x140 in the room) and teaches the Hurricane Spin. Here he is only there to
// be seen: the spin comes with the Bug-Catching Net (player.c), not from him.
// His two texts are ours: before Link has the spin and after.
// The sign of the house names him too.
// He is the head of a lumberjack as in the ending (sprite sheet 15, 16x16
// tile 0x0E, facing the screen) on the sitting legs of the bottle vendor
// (0x88 of sheet 74, that the room loads), drawn with one palette so the legs
// take his colors. The head goes in the place of the profile head of sheet 74
// (0xA8), used only by the lumberjacks outdoors.
#include <string.h>
#include "hd_lumber.h"
#include "zelda_rtl.h"
#include "variables.h"
#include "config.h"
#include "messaging.h"
#include "sprite.h"
#include "load_gfx.h"

enum {
  kLumberRoom = 0x11f,
  kLumberType = 0x2c,   // the lumberjacks: outdoors only in the game
  kLumberSignMsg = 0x48,
  kHeadChar = 0x1a8,    // second name table, sheet slot 2
};

static bool LumberOn(void) {
  return g_config.hurricane_spin;
}

// y 0x14, x 0x05 (SpritePrep_MagicBat adds 8 to x: 0x58 as on GBA)
const uint8 *HdLumber_Sprites(int room, const uint8 *p, uint8 *buf, int size) {
  static const uint8 kEntry[3] = { 0x14, 0x05, kLumberType };
  if (room != kLumberRoom || !LumberOn())
    return p;
  int n = 1;
  while (p[n] != 0xff && n + 6 < size)
    n += 3;
  memcpy(buf, p, n);
  memcpy(buf + n, kEntry, 3);
  buf[n + 3] = 0xff;
  return buf;
}

// The head of the ending (top and bottom row of the 16x16 tile 0x0E)
static void LoadHeadTiles(void) {
  static uint8 tiles[2][64];
  static bool ready;
  if (!ready) {
    static uint8 sheet[0x600];
    Decomp_spr(sheet, 15);
    Do3To4Low16Bit(tiles[0], sheet + 0x0e * 24, 2);
    Do3To4Low16Bit(tiles[1], sheet + 0x1e * 24, 2);
    ready = true;
  }
  memcpy(&g_zenv.vram[0x4000 + kHeadChar * 16], tiles[0], 64);
  memcpy(&g_zenv.vram[0x4000 + (kHeadChar + 16) * 16], tiles[1], 64);
}

static void Draw(int k) {
  static const DrawMultipleData kDmd[2] = {
    {0, -10, kHeadChar & 0xff, 2},
    {0,   0, 0x0088, 2},
  };
  PrepOamCoordsRet info;
  LoadHeadTiles();
  Sprite_DrawMultiplePlayerDeferred(k, kDmd, 2, &info);
  SpriteDraw_Shadow(k, &info);
}

bool HdLumber_Npc(int k) {
  if (!player_is_indoors || sprite_type[k] != kLumberType)
    return false;
  if (!LumberOn() || dungeon_room_index != kLumberRoom) {
    sprite_state[k] = 0;
    return true;
  }
  // as the bottle vendor: two characters and the shadow, his hit box
  sprite_flags2[k] = 0x82;
  sprite_flags4[k] = 0x0a;
  Draw(k);
  if (Sprite_ReturnIfInactive(k))
    return true;
  Sprite_BehaveAsBarrier(k);
  // the spin comes with the net (HurricaneSpin_Unlocked in player.c)
  uint16 msg = link_item_bug_net ? kMsg_LumberSpin : kMsg_LumberNoSpin;
  if (Dialogue_HasMessage(msg))
    Sprite_ShowSolicitedMessage(k, msg);
  return true;
}

uint16 HdLumber_SignText(uint16 msg) {
  if (msg == kLumberSignMsg && LumberOn() && Dialogue_HasMessage(kMsg_LumberSign))
    return kMsg_LumberSign;
  return msg;
}

bool HdLumber_IsSignText(int msg) {
  return msg == kMsg_LumberSign;
}
