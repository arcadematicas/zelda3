// The scenes the GBA version adds to the ending after the Palace of the Four
// Swords. The GBA runs them with the engine of the SNES ending (scenes 0x14
// and up of its tables, steps 0x28-0x4B of module 0x1A): first the outside of
// the eight dungeons of the Dark World and the Pyramid, then their nine
// bosses. Unlike the SNES scenes, the characters are the game's enemies with
// their own rules (their main routine every frame, with the step of the game
// set to 0), and some of them are given a place to look at as if Link were
// there. Numbers and rules from the GBA code; the places, sprites and
// graphics are the SNES ones.
#include <string.h>
#include "hd_fsending.h"
#include "zelda_rtl.h"
#include "variables.h"
#include "load_gfx.h"
#include "dungeon.h"
#include "overworld.h"
#include "sprite.h"
#include "sprite_main.h"
#include "tagalong.h"
#include "overlord.h"
#include "ending.h"
#include "hd_fx.h"
#include "misc.h"

// One scene: the exit (outdoors) or the entrance (the boss rooms), its
// sprite set and palette, the camera (target and speed per 2 frames) and its
// length in frames, as in the GBA tables
typedef struct FsEndScene {
  uint16 tab1;
  uint8 sprite_pack, sprite_pal;
  uint16 target_y, target_x;
  int8 yvel, xvel;
  uint16 duration;
} FsEndScene;

static const FsEndScene kFsEndScenes[kFsEnding_Scenes] = {
  { 0x1800, 0x17, 0x0d, 0x0600, 0x0000, -1, 0, 0x280 },  // Palace of Darkness
  { 0x1802, 0x13, 0x0e, 0x0000, 0x0700,  0, 1, 0x280 },  // Swamp Palace (1)
  { 0x1804, 0x13, 0x0e, 0x0089, 0x0000, -1, 0, 0x2a0 },  // Skull Woods
  { 0x1806, 0x15, 0x10, 0x0777, 0x0000, -1, 0, 0x280 },  // Thieves' Town
  { 0x1808, 0x19, 0x0e, 0x0d54, 0x0000, -1, 0, 0x300 },  // Ice Palace
  { 0x180a, 0x16, 0x0f, 0x0c88, 0x0000, -1, 0, 0x280 },  // Misery Mire
  { 0x180c, 0x14, 0x0c, 0x0110, 0x0000,  1, 0, 0x280 },  // Turtle Rock
  { 0x180e, 0x14, 0x0c, 0x0008, 0x0000, -1, 0, 0x2a0 },  // Ganon's Tower
  { 0x1810, 0x26, 0x0e, 0x061c, 0x0000, -1, 0, 0x300 },  // Pyramid
  { 0x98, 0x55, 0x10, 0, 0, 0, 0, 0x2a0 },  // Helmasaur King
  { 0x99, 0x54, 0x08, 0, 0, 0, 0, 0x2a0 },  // Arrghus
  { 0x9a, 0x5a, 0x0e, 0, 0, 0, 0, 0x2a0 },  // Mothula
  { 0x9b, 0x60, 0x17, 0, 0, 0, 0, 0x300 },  // Blind
  { 0x9c, 0x56, 0x14, 0, 0, 0, 0, 0x2a0 },  // Kholdstare
  { 0x9d, 0x56, 0x12, 0, 0, 0, 0, 0x2a0 },  // Vitreous
  { 0x9e, 0x57, 0x19, 0, 0, 0, 0, 0x320 },  // Trinexx
  { 0x9f, 0x58, 0x1b, 0, 0, 0, 0, 0x300 },  // Agahnim
  { 0xa0, 0x62, 0x21, 0, 0, 0, 0, 0x320 },  // Ganon
};
// (1) the GBA goes on to 0x705, past the right edge of the small area for
// the SNES screen, 16 pixels wider

// The exits of the outdoor scenes as the GBA has them, for its screen of
// 240x160: area, scroll, Link, camera, the counters of the scroll within a
// map16 tile and where the tile map starts loading
typedef struct FsEndExit {
  uint8 area;
  uint16 scroll_y, scroll_x, link_y, link_x, cam_y, cam_x;
  int8 unk1, unk3;
  uint16 map16;
} FsEndExit;

static const FsEndExit kFsEndExits[9] = {
  { 0x5e, 0x06d1, 0x0ee1, 0x0710, 0x0f50, 0x071b, 0x0f5b, 0, -6, 0x0c60 },
  { 0x7b, 0x0ea4, 0x0622, 0x0ee7, 0x0695, 0x0ef6, 0x069c, 0, -6, 0x0120 },
  { 0x40, 0x0141, 0x0012, 0x0180, 0x0081, 0x018b, 0x008c, 0, -6, 0x0c60 },
  { 0x58, 0x082b, 0x01a3, 0x086e, 0x0212, 0x087d, 0x021d, 0, -6, 0x0060 },
  { 0x75, 0x0eb8, 0x0c49, 0x0efb, 0x0cb8, 0x0f0a, 0x0cc3, 7, -6, 0x0340 },
  { 0x70, 0x0d7f, 0x00b5, 0x0dc2, 0x0128, 0x0dd1, 0x012f, 7, -6, 0x1000 },
  { 0x47, 0x0007, 0x0e98, 0x0048, 0x0f07, 0x0053, 0x0f12, 11, 0, 0x1860 },
  { 0x43, 0x0129, 0x0885, 0x016a, 0x08f8, 0x0175, 0x08ff, 11, 0, 0x1820 },
  { 0x5b, 0x077e, 0x0780, 0x07bd, 0x07f3, 0x07c8, 0x07fa, 0, -6, 0x0c00 },
};

// The SNES screen is 64 rows higher than the GBA one: the view starts 32
// rows higher (in steps of a map16 tile, so the scroll counters stay right),
// as far as the top of the area allows, and keeps the GBA scene in the middle
static int FsEndShiftY(int scene) {
  const FsEndExit *e = &kFsEndExits[scene];
  int top = (e->area & 0x38) << 6;
  int rel = e->scroll_y - top;
  // a camera going up must reach its GBA goal as high as it started (Ganon's
  // Tower ends 8 rows under the top of the world): otherwise it stops early
  if (kFsEndScenes[scene].yvel < 0 && kFsEndScenes[scene].target_y - top < rel)
    rel = kFsEndScenes[scene].target_y - top;
  return rel >= 32 ? 32 : rel & ~15;
}

// The boss rooms as the GBA entrances have them: the quadrant shown (x 1 =
// right, y 2 = lower), Link and the camera, the blockset and the bounds of
// the quadrant (the high bytes of the GBA relative coordinates)
typedef struct FsEndRoom {
  uint16 room;
  uint8 quadrant;
  uint16 link_y, link_x, cam_y, cam_x;
  uint8 blockset;
  uint8 rel[8];
} FsEndRoom;

static const FsEndRoom kFsEndRooms[9] = {
  { 0x5a, 0x12, 0x0bc0, 0x1578, 0x1a8, 0x187, 7, { 0x0b, 0x0a, 0x0b, 0x0b, 0x15, 0x14, 0x15, 0x15 } },
  { 0x06, 0x02, 0x01c0, 0x0c78, 0x1a8, 0x087, 8, { 0x01, 0x00, 0x01, 0x01, 0x0c, 0x0c, 0x0c, 0x0d } },
  { 0x29, 0x12, 0x05c0, 0x1378, 0x1a8, 0x187, 9, { 0x05, 0x04, 0x05, 0x05, 0x13, 0x12, 0x13, 0x13 } },
  { 0xac, 0x12, 0x15c0, 0x1978, 0x1a8, 0x17f, 10, { 0x15, 0x14, 0x15, 0x15, 0x19, 0x18, 0x19, 0x19 } },
  { 0xde, 0x10, 0x1ab0, 0x1d40, 0x0a8, 0x17f, 11, { 0x1a, 0x1a, 0x1a, 0x1b, 0x1d, 0x1c, 0x1d, 0x1d } },
  { 0x90, 0x02, 0x13c0, 0x0078, 0x1a8, 0x089, 12, { 0x13, 0x12, 0x13, 0x13, 0x00, 0x00, 0x00, 0x01 } },
  { 0xa4, 0x02, 0x15c0, 0x0878, 0x1a8, 0x087, 13, { 0x15, 0x14, 0x15, 0x15, 0x08, 0x08, 0x08, 0x09 } },
  { 0x0d, 0x02, 0x01c0, 0x1a78, 0x1a8, 0x087, 14, { 0x01, 0x00, 0x01, 0x01, 0x1a, 0x1a, 0x1a, 0x1b } },
  { 0x00, 0x10, 0x007f, 0x0178, 0x08a, 0x17f, 19, { 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x01, 0x01 } },
};

// Where the characters of each scene start, from the area or the room
typedef struct FsEndPos { int16 x, y; } FsEndPos;
static const FsEndPos kPos14[] = { {0x303,0xb0}, {0x314,0xb0}, {0x325,0xb0}, {0x336,0xb0}, {0x347,0xb0}, {0x358,0xb0}, {0x369,0xb0}, {0x37a,0xb0}, {0x38b,0xb0}, {0x39c,0xb0}, {0x350,0x28} };
static const FsEndPos kPos15[] = { {0x140,0x100}, {0x150,0xd8}, {0x178,0xc8}, {0x1a0,0xd8}, {0x1b0,0x100}, {0x1a0,0x128}, {0x178,0x138}, {0x150,0x128}, {0x170,0x110}, {0x178,0x118} };
static const FsEndPos kPos16[] = { {0x70,0x220}, {0x90,0x220}, {0x78,0x240}, {0x88,0x240}, {0x78,0x1a0} };
static const FsEndPos kPos17[] = { {0x1c0,0x214}, {0x260,0x214}, {0x200,0x180}, {0x1b0,0x1a0} };
static const FsEndPos kPos18[] = { {0x278,0x1e8}, {0x298,0x1f0}, {0x2b8,0x1f8}, {0x2d8,0x1f0}, {0x2f8,0x1e8}, {0x298,0x2bc}, {0x2a8,0x2bc}, {0x2b8,0x2bc} };
static const FsEndPos kPos19[] = { {0xcc,0x1a0}, {0x18c,0x160}, {0xcc,0x120}, {0x18c,0xe0}, {0xcc,0x80}, {0x18c,0x40} };
static const FsEndPos kPos1A[] = { {0x100,0xd8}, {0xa0,0x130}, {0xd0,0x158}, {0x108,0x168}, {0x140,0x158}, {0x170,0x130} };
static const FsEndPos kPos1B[] = { {0x300,0x130}, {0x330,0x140} };
static const FsEndPos kPos1C[] = { {0x1d0,0x1e0}, {0x220,0x1e0}, {0x1d0,0x170}, {0x220,0x170}, {0x1f0,0xa8} };
static const FsEndPos kPos1D[] = { {0x170,0x160} };
static const FsEndPos kPos1E[] = { {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170}, {0x70,0x170} };
static const FsEndPos kPos1F[] = { {0x180,0x160} };
static const FsEndPos kPos20[] = { {0x190,0x150} };
static const FsEndPos kPos21[] = { {0x170,0x50}, {0x170,0x50}, {0x170,0x50} };
static const FsEndPos kPos22[] = { {0x70,0x150} };
static const FsEndPos kPos23[] = { {0x70,0x150}, {0x70,0x150}, {0x70,0x150} };
static const FsEndPos kPos24[] = { {0x70,0x150} };
static const FsEndPos kPos25[] = { {0x170,0x50} };

static const struct { const FsEndPos *p; int n; } kFsEndPos[kFsEnding_Scenes] = {
#define P(a) { a, (int)(sizeof(a) / sizeof(a[0])) }
  P(kPos14), P(kPos15), P(kPos16), P(kPos17), P(kPos18), P(kPos19), P(kPos1A), P(kPos1B), P(kPos1C),
  P(kPos1D), P(kPos1E), P(kPos1F), P(kPos20), P(kPos21), P(kPos22), P(kPos23), P(kPos24), P(kPos25),
#undef P
};

bool FsEnding_IsScene(int k) {
  return k >= kFsEnding_FirstScene && k < kFsEnding_FirstScene + kFsEnding_Scenes;
}

bool FsEnding_InScenes(void) {
  return main_module_index == 0x1a && submodule_index >= kFsEnding_FirstStep &&
         submodule_index < kFsEnding_CreditsStep;
}

bool Credits_StepIsScene(int step) {
  return step < 0x20 || (step >= kFsEnding_FirstStep && step < kFsEnding_CreditsStep);
}

bool Credits_SceneIndoors(int step) {
  return step == 2 || step == 3 || (step >= 20 && step <= 23) ||
         (step >= kFsEnding_FirstStep + 18 && step < kFsEnding_CreditsStep);
}

static const FsEndScene *Scene(int k) {
  return &kFsEndScenes[k - kFsEnding_FirstScene];
}

uint16 FsEnding_Tab1(int k) { return Scene(k)->tab1; }
uint8 FsEnding_SpritePack(int k) { return Scene(k)->sprite_pack; }
uint8 FsEnding_SpritePal(int k) { return Scene(k)->sprite_pal; }
int8 FsEnding_Yvel(int k) { return Scene(k)->yvel; }
int8 FsEnding_Xvel(int k) { return Scene(k)->xvel; }
uint16 FsEnding_Duration(int k) { return Scene(k)->duration; }

uint16 FsEnding_TargetScrollY(int k) {
  int i = k - kFsEnding_FirstScene;
  if (i >= 9)
    return 0;
  // as much higher as the start, never past the top of the area: where the
  // start could not go higher (Turtle Rock, at the top of the world) the
  // camera goes as far as the GBA one, for as long
  int top = (kFsEndExits[i].area & 0x38) << 6;
  int t = Scene(k)->target_y - FsEndShiftY(i);
  return t < top ? top : t;
}

uint16 FsEnding_TargetScrollX(int k) { return Scene(k)->target_x; }

bool FsEnding_LoadExit(void) {
  if (main_module_index != 0x1a || dungeon_room_index < 0x1800 || dungeon_room_index > 0x1810)
    return false;
  int i = (dungeon_room_index - 0x1800) >> 1;
  const FsEndExit *e = &kFsEndExits[i];
  int shift = FsEndShiftY(i);
  BG1VOFS_copy2 = BG2VOFS_copy2 = BG1VOFS_copy = BG2VOFS_copy = e->scroll_y - shift;
  BG1HOFS_copy2 = BG2HOFS_copy2 = BG1HOFS_copy = BG2HOFS_copy = e->scroll_x;
  link_y_coord = e->link_y;
  link_x_coord = e->link_x;
  // The map16 position from the scroll, as the SNES exits have it (one row
  // below the top of the view, Map16ToMap8 draws from 8 rows above to 23
  // below it). The GBA one is not used so: on the GBA screen it is up to 10
  // rows lower and the top of the view stayed undrawn
  int rel_y = BG2VOFS_copy2 - ((e->area & 0x38) << 6);
  int rel_x = BG2HOFS_copy2 - ((e->area & 7) << 9);
  map16_load_src_off = ((rel_y + 0x10) >> 4 << 7 | rel_x >> 4 << 1) & 0x1fff;
  map16_load_var2 = (map16_load_src_off - 0x400 & 0xf80) >> 7;
  map16_load_dst_off = (map16_load_src_off - 0x10 & 0x3e) >> 1;
  camera_y_coord_scroll_low = e->cam_y - shift;
  camera_y_coord_scroll_hi = camera_y_coord_scroll_low - 2;
  camera_x_coord_scroll_low = e->cam_x;
  camera_x_coord_scroll_hi = camera_x_coord_scroll_low - 2;
  WORD(link_direction_facing) = 2;
  ow_entrance_value = 0;
  big_rock_starting_address = 0;
  overworld_area_index = overworld_screen_index = e->area;
  overworld_unk1 = e->unk1;
  overworld_unk3 = e->unk3;
  overworld_unk1_neg = -overworld_unk1;
  overworld_unk3_neg = -overworld_unk3;
  savegame_is_darkworld = 0x40;
  return true;
}

bool FsEnding_LoadEntrance(int i) {
  if (main_module_index != 0x1a || i < kFsEnding_FirstEntrance || i >= kFsEnding_FirstEntrance + 9)
    return false;
  const FsEndRoom *r = &kFsEndRooms[i - kFsEnding_FirstEntrance];
  const uint16 base_x = (r->room & 0xf) << 9, base_y = (r->room & 0x1f0) << 5;
  // the quadrant of the SNES screen (the GBA one is smaller, inside it)
  int qx = r->quadrant >> 4, qy = r->quadrant & 0xf;
  dungeon_room_index = dungeon_room_index2 = r->room;
  BG1VOFS_copy = BG2VOFS_copy = BG1VOFS_copy2 = BG2VOFS_copy2 = base_y + (qy ? 0x110 : 0);
  BG1HOFS_copy = BG2HOFS_copy = BG1HOFS_copy2 = BG2HOFS_copy2 = base_x + (qx ? 0x100 : 0);
  link_y_coord = r->link_y;
  link_x_coord = r->link_x;
  camera_y_coord_scroll_low = r->cam_y;
  camera_y_coord_scroll_hi = camera_y_coord_scroll_low + 2;
  camera_x_coord_scroll_low = r->cam_x;
  camera_x_coord_scroll_hi = camera_x_coord_scroll_low + 2;
  tilemap_location_calc_mask = 0x1f8;
  ow_entrance_value = 0;
  big_rock_starting_address = 0;
  up_down_scroll_target = 0;
  up_down_scroll_target_end = 0x110;
  left_right_scroll_target = 0;
  left_right_scroll_target_end = 0x100;
  room_bounds_y.a0 = r->rel[0] << 8;
  room_bounds_y.b0 = r->rel[1] << 8;
  room_bounds_y.a1 = r->rel[2] << 8 | 0x10;
  room_bounds_y.b1 = r->rel[3] << 8 | 0x10;
  room_bounds_x.a0 = r->rel[4] << 8;
  room_bounds_x.b0 = r->rel[5] << 8;
  room_bounds_x.a1 = r->rel[6] << 8;
  room_bounds_x.b1 = r->rel[7] << 8;
  link_direction_facing = 0;
  main_tile_theme_index = r->blockset;
  dung_cur_floor = 0xff;
  BYTE(cur_palace_index_x2) = 0xff;
  is_standing_in_doorway = 0;
  link_is_on_lower_level = 0;
  link_is_on_lower_level_mirror = 0;
  quadrant_fullsize_x = 0;
  quadrant_fullsize_y = 0;
  link_quadrant_x = qx;
  link_quadrant_y = qy;
  return true;
}

// The rooms as the GBA shows them: as before the boss was beaten, so that
// the room draws what goes with the boss (Kholdstare's shell, Vitreous'
// slime, Trinexx's shell); in Blind's room the hole of the attic above is
// open, so that the light falls on the floor (the room draws it only so),
// and the light is see-through as in the game. The bits of the save are only
// lent for the drawing. The other rooms keep the color math the scenes had
static uint16 g_fsend_attic, g_fsend_room;

void FsEnding_BeforeRoom(int k) {
  g_fsend_attic = save_dung_info[101];
  g_fsend_room = save_dung_info[dungeon_room_index];
  save_dung_info[dungeon_room_index] &= ~0x800;
  if (k == 0x20)
    save_dung_info[101] |= 0x100;
}

void FsEnding_AfterRoom(int k) {
  save_dung_info[dungeon_room_index] = g_fsend_room;
  save_dung_info[101] = g_fsend_attic;
  uint8 p = dung_hdr_bg2_properties;
  // the screens of the layers as the game sets them entering the room
  // (Dungeon_ResetTorchBackgroundAndPlayer); the scene before may have
  // changed them (Kholdstare's shell takes BG1 off the subscreen as it
  // melts, and Vitreous' slime was gone)
  TM_copy = p == 3 ? 0x17 : 0x16;
  TS_copy = p == 2 ? 3 : p == 0 || p == 3 ? 0 : 1;
  // as the game in the room (Dungeon_HandleTranslucencyAndPalette): the
  // see-through layer on the subscreen added to the floor, as the GBA
  // blends it for its entrances 0x9B-0x9D (Blind's light, Kholdstare's
  // shell, Vitreous' slime), the rooms whose layer property is 7 or 4
  CGWSEL_copy = p == 7 || p == 4 ? 2 : 0x82;
  CGADSUB_copy = p == 7 ? 0x32 : p == 4 ? 0x62 : 0x20;
}

// As the game entering Agahnim's room on top of Ganon's Tower
// (Dungeon_HandleTranslucencyAndPalette, after the room's palettes): his
// colors for him and his two copies, and their shadow filters from the start
void FsEnding_AfterPalettes(int k) {
  if (BYTE(dungeon_room_index) == 13) {
    for (int i = 0; i < 6; i++)
      agahnim_pal_setting[i] = 0;
    Palette_LoadAgahnim();
  }
}

// ---------------------------------------------------------------------------
// The characters

// A character that would talk (Agahnim, Ganon: Sprite_ShowMessageMinimal)
// would take the game to the dialogues in the middle of the ending: the
// scenes have no text box, the ending goes on
static void StayInEnding(void) {
  if (main_module_index != 0x1a) {
    main_module_index = 0x1a;
    dialogue_message_index = 0;
  }
}

// The scenes run the enemies without Sprite_TimersAndOam, which gives each
// one the priority of its floor: with priority 0 the SNES draws them under
// the backgrounds (the GBA shows them). One without its own priority (the
// preparations of some bosses set 0x30 in obj_prio, Kiki in his flags: the
// two are xored) takes that of its floor
static void FloorPrio(int k) {
  static const uint8 kFloorPrios[2] = { 0x20, 0x10 };
  if (!((sprite_obj_prio[k] | sprite_oam_flags[k]) & 0x30))
    sprite_obj_prio[k] |= kFloorPrios[sprite_floor[k] & 1];
}

// The soft shadows' rule of the game (sprite.c marks them in its loop of the
// enemies, which the scenes do not use): one that hops keeps the game's
// shadow, without it the plants and the Pikits had the soft one between
// their jumps and the game's oval in the air
static void Run(int k) {
  FloorPrio(k);
  Credits_SpriteDraw_ActivateAndRunSprite(k, ((sprite_flags2[k] & 0x1f) + 1) * 4);
  HdFx_SpriteHopStep(k);
  StayInEnding();
}

static void RunModule(int k, void (*fn)(int k)) {
  FloorPrio(k);
  Credits_RunSpriteModule(k, fn);
  HdFx_SpriteHopStep(k);
  StayInEnding();
}

static void New(int k, uint8 type) {
  sprite_type[k] = type;
  SpritePrep_LoadProperties(k);
}

// New, and still running while the game is paused (as the GBA marks them)
static void NewAwake(int k, uint8 type) {
  New(k, type);
  sprite_defl_bits[k] |= 0x80;
}

static void PlaceAll(int k) {
  int i = k - kFsEnding_FirstScene;
  uint16 bx, by;
  if (i < 9) {
    bx = (swap16(overworld_area_index << 1) & 0xf00);
    by = (swap16(overworld_area_index >> 2) & 0xe00);
  } else {
    byte_7E0FB1 = dungeon_room_index2 >> 3 & 254;
    byte_7E0FB0 = (dungeon_room_index2 & 15) << 1;
    bx = byte_7E0FB0 << 8;
    by = byte_7E0FB1 << 8;
  }
  for (int j = kFsEndPos[i].n - 1; j >= 0; j--) {
    Sprite_SetX(j, bx + kFsEndPos[i].p[j].x);
    Sprite_SetY(j, by + kFsEndPos[i].p[j].y);
  }
}

// Extra graphics of a follower (Kiki, the big bomb, the maiden), loaded as
// the game loads them for the one following Link. It unpacks them where the
// outdoor scenes keep, for the NMI of this frame, the places of the tile map
// just built (word_7F4000): they are kept
static void LoadFollower(uint8 f) {
  uint8 places[0x80], old = follower_indicator;
  memcpy(places, &word_7F4000, sizeof(places));
  follower_indicator = f;
  LoadFollowerGraphics();
  follower_indicator = old;
  memcpy(&word_7F4000, places, sizeof(places));
}

static void Tick(uint8 *t) {
  if (*t)
    (*t)--;
}

void FsEnding_PrepSprites(int k) {
  // as the GBA (F_80BE930 there): no character left from the room before;
  // the scenes run every slot with a type, and the leftovers of the palace
  // filled OAM region A, so that the last ones flickered
  memset(sprite_state, 0, 16);
  memset(sprite_type, 0, 16);
  memset(garnish_type, 0, 30);
  // the bosses are beaten in the save: their preparation would take them away
  dung_savegame_state_bits = 0;
  switch (k) {
  case 0x14:  // Palace of Darkness: ten Ropas and Kiki
    for (int j = 9; j >= 0; j--) {
      New(j, 0x22);
      sprite_delay_main[j] = j << 2;
      sprite_subtype2[j] = j;
    }
    New(10, 0xb6);
    LoadFollower(10);
    sprite_subtype2[10] = 4;
    sprite_oam_flags[10] |= 0x30;  // as his mode sets it every frame, from the first one
    PlaceAll(k);
    break;
  case 0x15:  // Swamp Palace: two Moblins, eight Zirros around a point
    for (int j = 9; j > 7; j--)
      NewAwake(j, 0x12);
    for (int j = 7; j >= 0; j--) {
      NewAwake(j, 0xa8);
      SpritePrep_ByType(j);
      sprite_defl_bits[j] |= 0x80;
    }
    PlaceAll(k);
    break;
  case 0x16:  // Skull Woods: four Pikits after a Moblin
    for (int j = 4; j >= 0; j--)
      NewAwake(j, j == 4 ? 0x12 : 0xaa);
    PlaceAll(k);
    sprite_head_dir[4] = 3;
    break;
  case 0x17:  // Thieves' Town: two thieves and two Poes
    for (int j = 3; j >= 0; j--) {
      NewAwake(j, j > 1 ? 0x19 : 0xc4);
      if (j <= 1)
        sprite_delay_main[j] = 0x60;
    }
    PlaceAll(k);
    SpritePrep_ByType(2);
    SpritePrep_ByType(3);
    break;
  case 0x18:  // Ice Palace: three Zoras and five Octoroks
    for (int j = 7; j >= 0; j--)
      NewAwake(j, j > 4 ? 0x55 : 0x08);
    PlaceAll(k);
    for (int j = 7; j >= 0; j--) {
      SpritePrep_ByType(j);
      if (sprite_type[j] == 0x08) {  // the GBA octoroks of the ending
        sprite_D[j] = (j & 1) | 2;
        sprite_delay_main[j] = 0x3f;
      }
    }
    for (int j = 15; j >= 0; j--)
      if (sprite_type[j])
        sprite_state[j] = 9;
    break;
  case 0x19:  // Misery Mire: five Swamolas one after the other
    for (int j = 4; j >= 0; j--)
      New(j, 0xcf);
    PlaceAll(k);
    for (int j = 4; j >= 0; j--) {
      SpritePrep_ByType(j);
      sprite_delay_main[j] = 0xfa - (4 - j) * 0x32;
    }
    break;
  case 0x1a:  // Turtle Rock: five Lynels
    for (int j = 5; j >= 0; j--)
      NewAwake(j, j == 0 ? 0x41 : 0xd0);
    PlaceAll(k);
    {
      // as the GBA: the soldier's preparation on the first Lynel, which runs
      // it twice as a Lynel (with the soldier's type it ran the soldier);
      // the GBA then gives back its deflection bits as they were
      uint8 defl = sprite_defl_bits[1];
      SpritePrep_StandardGuard(1);
      sprite_defl_bits[1] = defl;
    }
    break;
  case 0x1b:  // Ganon's Tower: the bully and his ball
    New(1, 0xb9);
    New(0, 0xb9);
    PlaceAll(k);
    sprite_subtype2[1] = 2;
    sprite_head_dir[1] = 0;
    break;
  case 0x1c: {  // Pyramid: five Hinoxes, the big bomb's graphics
    static const uint8 kDir[5] = { 0, 1, 0, 1, 2 };
    for (int j = 4; j >= 0; j--) {
      NewAwake(j, 0x11);
      if (j == 1 || j == 2 || j == 4) {
        sprite_ai_state[j] = 1;
        sprite_delay_main[j] = 0x40;
      }
      sprite_D[j] = kDir[j];
    }
    PlaceAll(k);
    LoadFollower(13);
    break;
  }
  case 0x1d:  // Helmasaur King
    New(0, 0x92);
    PlaceAll(k);
    SpritePrep_ByType(0);
    sprite_delay_aux2[0] = 0x7f;
    break;
  case 0x1e:  // Arrghus and his thirteen puffs
    New(0, 0x8c);
    for (int j = 1; j <= 13; j++)
      sprite_type[j] = 0x8d;
    for (int j = 13; j >= 1; j--)
      SpritePrep_LoadProperties(j);
    PlaceAll(k);
    SpritePrep_ByType(0);
    for (int j = 13; j > 0; j--)
      SpritePrep_ByType(j);
    for (int j = 15; j >= 0; j--)
      if (sprite_type[j])
        sprite_state[j] = 9;
    overlord_x_lo[3] = 3;
    break;
  case 0x1f:  // Mothula, on the moving floor
    New(0, 0x88);
    PlaceAll(k);
    SpritePrep_ByType(0);
    overlord_gen1[0] = overlord_gen2[0] = overlord_x_lo[0] = 0;
    break;
  case 0x20:  // Blind, out of the maiden
    PlaceAll(k);
    Blind_SpawnFromMaiden(0x1978, 0x1568);
    sprite_delay_aux2[0] = 0x50;
    LoadFollower(6);
    break;
  case 0x21:  // Kholdstare in its shell
    New(0, 0xa3);
    New(1, 0xa4);
    New(2, 0xa2);
    PlaceAll(k);
    SpritePrep_ByType(0);
    SpritePrep_ByType(2);
    break;
  case 0x22:  // Vitreous
    New(0, 0xbd);
    PlaceAll(k);
    SpritePrep_ByType(0);
    sprite_state[0] = 9;
    sprite_A[0] = 0x30;
    break;
  case 0x23:  // Trinexx
    New(2, 0xcd);
    New(1, 0xcc);
    New(0, 0xcb);
    PlaceAll(k);
    sprite_state[0] = sprite_state[1] = sprite_state[2] = 9;
    SpritePrep_ByType(0);
    SpritePrep_ByType(1);
    SpritePrep_ByType(2);
    sprite_delay_main[1] = sprite_delay_main[2] = 2;
    break;
  case 0x24:  // Agahnim, in his Dark World colors
    New(0, 0x7a);
    PlaceAll(k);
    is_in_dark_world = 1;
    SpritePrep_ByType(0);
    sprite_ai_state[0] = 6;
    sprite_delay_main[0] = 0x20;
    break;
  case 0x25: {  // Ganon (his preparation starts his music: the ending's goes on)
    uint8 music = music_control;
    New(0, 0xd6);
    PlaceAll(k);
    SpritePrep_ByType(0);
    byte_7E04C5 = 1;
    sprite_delay_main[0] = 0xff;
    sprite_ai_state[0] = 7;
    music_control = music;
    break;
  }
  }
}

// The GBA's sine table is the SNES one (kSinusLookupTable); angle a of 512
static int Sine512(int a) {
  a &= 0x1ff;
  return a < 0x100 ? kSinusLookupTable[a] : a == 0x100 ? 0 : -kSinusLookupTable[0x200 - a];
}

// Kiki (subtype2 4, a mode only the GBA has): he faces down, swaps two
// frames every 8, and every 16 frames throws up a green rupee from his
// side with the sound of a throw; a rupee falling back to the ground is
// gone, with the sound of a green rupee taken (both from where Kiki is)
void FsEnding_KikiRupees(int k) {
  sprite_D[k] = 1;
  sprite_graphics[k] = frame_counter >> 3 & 1;
  sprite_oam_flags[k] |= 0x30;
  Kiki_Draw(k);
  if (Sprite_ReturnIfInactive(k))
    return;
  if (!sprite_delay_main[k]) {
    SpriteSpawnInfo info;
    int j = Sprite_SpawnDynamically(k, 0xd9, &info);
    if (j >= 0) {
      Sprite_SetX(j, Sprite_GetX(k) + 16);
      Sprite_SetY(j, Sprite_GetY(k) - 8);
      sprite_x_vel[j] = 0xf8;
      sprite_z_vel[j] = 0x28;
      sprite_delay_aux3[j] = 0xff;
      sprite_flags3[j] &= ~0x10;
      sprite_oam_flags[j] |= 0x30;
      sprite_delay_main[k] = 0x10;
      SpriteSfx_QueueSfx3WithPan(k, 0x13);
    }
  }
  for (int j = 15; j >= 0; j--) {
    if (sprite_type[j] == 0xd9 && sign8(sprite_z_vel[j]) && sprite_z[j] <= 1) {
      sprite_type[j] = sprite_state[j] = 0;
      SpriteSfx_QueueSfx3WithPan(k, kAbsorptionSfx[1]);
    }
  }
}

// Each character in the state it is in: active, dying, drowning, exploding
static void RunStates(int j) {
  switch (sprite_state[j]) {
  case 9: Run(j); break;
  case 6: RunModule(j, SpriteModule_Die); break;
  case 3: RunModule(j, SpriteModule_Drown); break;
  case 4:
    sprite_obj_prio[j] |= 0x30;
    RunModule(j, SpriteModule_Explode);
    break;
  default: sprite_state[j] = sprite_type[j] = 0; break;
  }
}

// Active, and the slot freed at once if the game took the character away
static void RunAndFree(int j) {
  Run(j);
  if (!sprite_state[j])
    sprite_type[j] = 0;
}

// The timers some scenes count down themselves (the GBA scene, not the enemy)
enum { kTick_Aux1 = 1, kTick_Aux2 = 2, kTick_Aux3 = 4, kTick_Aux4 = 8 };

// Every slot with a character, from the last one: its timers of the scene go
// down, then before(j) if any (where it looks, its priority) and run(j)
static void RunEach(uint8 ticks, void (*before)(int j), void (*run)(int j)) {
  for (int j = 15; j >= 0; j--) {
    if (!sprite_type[j])
      continue;
    if (ticks & kTick_Aux1)
      Tick(&sprite_delay_aux1[j]);
    if (ticks & kTick_Aux2)
      Tick(&sprite_delay_aux2[j]);
    if (ticks & kTick_Aux3)
      Tick(&sprite_delay_aux3[j]);
    if (ticks & kTick_Aux4)
      Tick(&sprite_delay_aux4[j]);
    if (before)
      before(j);
    run(j);
  }
}

// As the GBA, after all of them ran: the ones the game has taken away go
// (also those taken by a character that ran after them, as a bomb a Hinox
// catches)
static void FreeTaken(void) {
  for (int j = 15; j >= 0; j--) {
    if (!sprite_state[j])
      sprite_type[j] = 0;
  }
}

static void RunAll(bool remove) {
  RunEach(0, NULL, Run);
  if (remove)
    FreeTaken();
}

// The GBA scales the size of the sine, then gives it its sign
static int ScaleSine(int s) {
  return s < 0 ? -(-s * 7 >> 5) : s * 7 >> 5;
}

// Swamp Palace: the Zirros turn around the point, 56 pixels away
static void ZirroCircle(int j) {
  if (sprite_type[j] == 0xa8 && !sprite_A[j]) {
    int a = ((j << 5) + frame_counter) << 1;
    Sprite_SetX(j, link_x_coord + ScaleSine(Sine512(a)));
    Sprite_SetY(j, link_y_coord + ScaleSine(Sine512(a + 0x80)));
    sprite_x_vel[j] = sprite_y_vel[j] = 0;
  }
}

// Skull Woods: the Moblin goes for a point, the Pikits for him
static void PikitTarget(int j) {
  if (sprite_type[j] == 0x12)
    link_x_coord = 0x78, link_y_coord = 0xc8;
  else
    link_x_coord = Sprite_GetX(4), link_y_coord = Sprite_GetY(4);
}

// Thieves' Town: the thieves go for the point between them (taken before
// any of them moves), the Poes for a point
static uint16 g_fsend_mid_x, g_fsend_mid_y;

static void ThiefTarget(int j) {
  if (sprite_type[j] == 0xc4)
    link_x_coord = g_fsend_mid_x, link_y_coord = g_fsend_mid_y;
  else
    link_x_coord = 0x1f4, link_y_coord = 0x79c;
}

// Turtle Rock: the Lynels go for the first of them, the other for a point
static void LynelTarget(int j) {
  if (sprite_type[j] == 0xd0)
    link_x_coord = Sprite_GetX(1), link_y_coord = Sprite_GetY(1);
  else
    link_x_coord = 0xf08, link_y_coord = 0xf8;
}

// Helmasaur King: over the walls, as the GBA
static void TopPrio(int j) {
  sprite_obj_prio[j] |= 0x30;
}

// Arrghus stays where he is, but when he swims (state 5)
static void RunArrghus(int j) {
  RunStates(j);
  if (sprite_type[j] == 0x8c && sprite_ai_state[j] != 5)
    sprite_x_vel[j] = sprite_y_vel[j] = 0;
}

static void KillWithType(uint8 type, int from) {
  for (int j = 15; j >= from; j--) {
    if (sprite_type[j] == type && sprite_state[j] == 9) {
      sprite_health[j] = 0;
      Sprite_MiniMoldorm_Recoil(j);
    }
  }
}

static void Garnish(bool upper) {
  uint8 sub = submodule_index;
  submodule_index = 0;
  if (upper)
    Garnish_ExecuteUpperSlots();
  else
    Garnish_ExecuteLowerSlots();
  submodule_index = sub;
}

// The scene whose characters are running (-1 none)
static int g_fsend_running = -1;

// As the GBA: full inside its screen (size n), down to 0 at 128 pixels out
int SfxFadeOut(int v, int n) {
  return v < -128 || v > n + 128 ? 0 : v < 0 ? v + 128 : v > n ? n + 128 - v : 128;
}

int FsEnding_SfxVolume(int k) {
  int i = g_fsend_running - kFsEnding_FirstScene;
  if (i < 0)
    return 128;
  // the GBA screen (240x160) in ours: the scroll x as the GBA's, the view
  // FsEndShiftY rows higher outdoors; in the rooms the middle of the quadrant
  int gx = Sprite_GetX(k) - BG2HOFS_copy2, gy = Sprite_GetY(k) - BG2VOFS_copy2;
  if (i < 9)
    gy -= FsEndShiftY(i);
  else
    gx -= 8, gy -= 32;
  return SfxFadeOut(gx, 240) * SfxFadeOut(gy, 160) >> 7;
}

static void RunSceneChars(int k);

void FsEnding_RunScene(int k) {
  g_fsend_running = k;
  HdFx_ClearBigBombs();
  RunSceneChars(k);
  g_fsend_running = -1;
  // As the dungeon loop does every frame: graphics a sprite asked for (a
  // boss explosion sets load_chr_halfslot_even_odd = 11, its tiles and
  // colors) are loaded in two halves through the NMI; without it Trinexx's
  // heads exploded with the tiles that were there
  Graphics_LoadChrHalfSlot();
  // The rooms, as the dungeon loop: Trinexx moves its shell (BG1) through the
  // layer effect, up while it breaks and then out of the view (the GBA shows
  // only the snake); BG1 follows BG2 plus the floor offset. Only Trinexx's
  // effect runs: the others (Agahnim's lightning, Ganon's) would change
  // scenes that already match the GBA
  if (k - kFsEnding_FirstScene >= 9) {
    if (dung_hdr_collision_2 == 4)
      Dungeon_HandleLayerEffect();
    if (dung_hdr_collision_2_mirror) {
      BG1HOFS_copy2 = BG2HOFS_copy2 + dung_floor_x_offs;
      BG1VOFS_copy2 = BG2VOFS_copy2 + dung_floor_y_offs;
    }
  }
}

static void RunSceneChars(int k) {
  uint16 lx = link_x_coord, ly = link_y_coord;
  uint8 dark = is_in_dark_world;
  switch (k) {
  case 0x14: case 0x1c:
    RunAll(k == 0x1c);
    break;
  case 0x15:  // the Zirros turn around the point, 56 pixels away
    link_x_coord = 0x778, link_y_coord = 0xefa;
    RunEach(kTick_Aux1, ZirroCircle, RunAndFree);
    break;
  case 0x16:  // the Moblin goes for a point, the Pikits for him
    RunEach(0, PikitTarget, RunAndFree);
    break;
  case 0x17:  // the thieves go for each other, the Poes for a point
    g_fsend_mid_x = (uint16)(Sprite_GetX(0) + Sprite_GetX(1)) >> 1;
    g_fsend_mid_y = (uint16)(Sprite_GetY(0) + Sprite_GetY(1) - 16) >> 1;
    RunEach(kTick_Aux4, ThiefTarget, Run);
    FreeTaken();
    // as the GBA: no recoil of Link is left, so that the thieves keep on
    // bumping into each other (Sprite_CheckDamageToLink is false while it
    // is set) and spill their items
    link_auxiliary_state = 0;
    break;
  case 0x18:  // the Zoras and the Octoroks shoot at a point
    Garnish(true);
    link_x_coord = 0xcbc, link_y_coord = 0xe20;
    RunEach(0, NULL, RunStates);
    link_x_coord = lx, link_y_coord = ly;
    Garnish(false);
    break;
  case 0x19:
    RunAll(true);
    break;
  case 0x1a:  // the Lynels go for the first of them, the other for a point
    Garnish(true);
    RunEach(kTick_Aux1 | kTick_Aux2, LynelTarget, RunAndFree);
    link_x_coord = lx, link_y_coord = ly;
    Garnish(false);
    break;
  case 0x1b:
    Run(1);
    Run(0);
    break;
  case 0x1d:  // Helmasaur King: down to one point of health at 0x1F4
    RunEach(kTick_Aux1 | kTick_Aux2 | kTick_Aux3, TopPrio, RunAndFree);
    if (R16 == 0x1f4)
      sprite_health[0] = 1;
    break;
  case 0x1e:  // Arrghus: his puffs fall at 0x190
    link_x_coord = 0xc80, link_y_coord = 0x180;
    Garnish(true);
    RunEach(kTick_Aux1, NULL, RunArrghus);
    if (R16 == 0x190)
      KillWithType(0x8d, 0);
    Garnish(false);
    break;
  case 0x1f:  // Mothula
    link_x_coord = 0x1370, link_y_coord = 0x5a0;
    Garnish(true);
    Overlord07_MovingFloor(0);
    RunEach(kTick_Aux1, NULL, RunAndFree);
    Garnish(false);
    break;
  case 0x20:  // Blind: his head comes off at 0x1F4
    Garnish(true);
    RunEach(kTick_Aux1 | kTick_Aux2 | kTick_Aux4, NULL, RunAndFree);
    Garnish(false);
    if (R16 == 0x1f4) {
      sprite_F[0] = 11;
      sprite_z_subpos[0] = 3;
    }
    break;
  case 0x21:  // Kholdstare: the point swings from side to side
    link_x_coord = (kSinusLookupTable[frame_counter] >> 2) + 0x1d50, link_y_coord = 0x1aa0;
    Garnish(true);
    RunAll(true);
    Garnish(false);
    if (R16 == 0x12c) {
      sprite_flags3[0] = 0xc0;
      sprite_ai_state[0] = 1;
    }
    break;
  case 0x22:  // Vitreous: his small eyes fall at 0x12C
    link_x_coord = (kSinusLookupTable[frame_counter] >> 2) + 0x50, link_y_coord = 0x1390;
    Garnish(true);
    RunEach(kTick_Aux4, NULL, RunStates);
    link_x_coord = lx, link_y_coord = ly;
    if (R16 == 0x12c) {
      KillWithType(0xbe, 5);
      sprite_A[0] = 0x10;
    }
    Garnish(false);
    break;
  case 0x23:  // Trinexx: its heads stop at 0x64 and fall at 0x12C
    Garnish(true);
    // (also a slot already freed that still explodes: a head that blew up)
    for (int j = 15; j >= 0; j--) {
      if (!sprite_type[j] && sprite_state[j] != 4)
        continue;
      Tick(&sprite_delay_aux4[j]);
      RunStates(j);
    }
    Garnish(false);
    if (R16 == 0x64) {
      for (int j = 15; j >= 0; j--) {
        if ((sprite_type[j] == 0xcc || sprite_type[j] == 0xcd) && sprite_ai_state[j] != 2) {
          sprite_ai_state[j] = 3;
          sprite_delay_main[j] = 0x7f;
        }
      }
    } else if (R16 == 0x12c) {
      KillWithType(0xcc, 0);
      KillWithType(0xcd, 0);
    }
    break;
  case 0x24:  // Agahnim, in his Dark World colors
    link_x_coord = (kSinusLookupTable[frame_counter] >> 2) + 0x1a50, link_y_coord = 0x180;
    Garnish(true);
    is_in_dark_world = 1;
    RunAll(true);
    Garnish(false);
    break;
  case 0x25:  // Ganon
    link_x_coord = 0x178, link_y_coord = 0x80;
    Garnish(true);
    RunEach(kTick_Aux1 | kTick_Aux2 | kTick_Aux4, NULL, RunAndFree);
    Garnish(false);
    break;
  }
  link_x_coord = lx, link_y_coord = ly;
  is_in_dark_world = dark;
}

// As the GBA after the end of the fight (the screen faded to black): the
// ending's engine from its first scene of the palace
void FsEnding_Start(void) {
  main_module_index = 0x1a;
  submodule_index = kFsEnding_FirstStep;
  subsubmodule_index = 0;
  irq_flag = 255;  // as the SNES on the way from the Triforce room
  flag_is_link_immobilized = 0;
  flag_block_link_menu = 0;
  link_force_hold_sword_up = 0;
  palette_filter_countdown = 0;
  savegame_is_darkworld = 0x40;
}
