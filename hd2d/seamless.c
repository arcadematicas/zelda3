#include <string.h>
#include <stdlib.h>
#include "hd2d/seamless.h"
#include "hd2d/scene.h"
#include "src/variables.h"
#include "src/zelda_rtl.h"
#include "src/features.h"
#include "src/overworld.h"
#include "src/dungeon.h"
#include "src/load_gfx.h"
#include "src/sprite.h"
#include "src/sprite_main.h"
#include "src/tile_detect.h"
#include "src/tagalong.h"
#include "src/nmi.h"
#include "src/assets.h"

bool g_seamless_wanted;

enum { kBlocks = 64 * 64, kWorld = 4096, kMusicFades = 40 };

// The areas Link has just left. As long as he is next to them they stay as he left them.
typedef struct Kept {
  bool on;
  uint8 flags;                // save_ow_event_info when he left
  uint16 blocks[kBlocks];
  uint8 loaded[0x200];        // the sprites that are dead
} Kept;
static Kept g_kept[128];

// All others, unpacked when they are needed.
static struct { bool on; uint8 flags; uint16 blocks[kBlocks]; } g_fresh[128];

// The way of each enemy from where it was born, without its detours. A soldier, or any enemy that has come over a border
// with Link, walks all of it back when it goes too far, or has strayed and lost him.
enum { kWay = 256, kWayStep = 8, kLeash = 160, kStrayed = 96, kNear = 64, kPatience = 180 };
typedef struct Follower {
  bool on, over, back;        // over: it has come over a border
  uint8 type, area;           // where it was born, with the bit of the dark world
  uint16 home;                // its place in the list of sprites there
  int idle;                   // steps it has been far from home with Link not close
  int n, at_x, at_y;          // points of the way. at: where it is on the way back
  int from_x, from_y;         // the leash is fixed here
  int16 x[kWay], y[kWay];     // the way. The first point is where it was born
} Follower;
static Follower g_followers[16];
// Places in the lists whose enemy Link has beaten away from its area: it does not come back while he is close.
static uint8 g_beaten[128][0x200];

static void Mark(uint8 *bits, int home) { bits[home >> 3] |= 0x80 >> (home & 7); }
static bool Marked(const uint8 *bits, int home) { return bits[home >> 3] & 0x80 >> (home & 7); }

bool Seamless_Away(int area, int home) {
  for (int k = 0; k < 16; k++) {
    const Follower *f = &g_followers[k];
    if (f->on && f->over && f->area == area && f->home == home) return true;
  }
  return Marked(g_beaten[area & 127], home);
}

static int HeadOf(int s) {  // big areas consist of four
  static const uint8 kHeads[64] = {
     0,  0,  2,  3,  3,  5,  5,  7,   0,  0, 10,  3,  3,  5,  5, 15,
    16, 17, 18, 19, 20, 21, 22, 23,  24, 24, 26, 27, 27, 29, 30, 30,
    24, 24, 34, 27, 27, 37, 30, 30,  40, 41, 42, 43, 44, 45, 46, 47,
    48, 48, 50, 51, 52, 53, 53, 55,  48, 48, 58, 59, 60, 53, 53, 63,
  };
  return kHeads[s & 63];
}
static int SizeOf(int area) { return kOverworldMapIsSmall[area & 0x3f] ? 512 : 1024; }
static int LeftOf(int area) { return (area & 7) * 512; }
static int TopOf(int area) { return (area >> 3 & 7) * 512; }

static bool Outdoors(void) { return !player_is_indoors && overworld_screen_index < 0x80; }

bool Seamless_On(void) {
  return (enhanced_features0 & kFeatures0_SeamlessWorld) && Outdoors() && main_module_index != 11;
}

int Seamless_AreaAt(int x, int y) {
  return x < 0 || y < 0 || x >= kWorld || y >= kWorld ? -1 : HeadOf((y >> 9) << 3 | x >> 9);
}

bool Seamless_Outside(uint16 x, uint16 y) {
  if (!Seamless_On()) return false;
  const int area = overworld_screen_index, size = SizeOf(area);
  return (uint16)(x - LeftOf(area)) >= size || (uint16)(y - TopOf(area)) >= size;
}

const uint16 *Seamless_Map(int area) {
  const int index = area | (overworld_screen_index & 0x40);
  const uint8 flags = save_ow_event_info[index];
  if (g_kept[index].on && g_kept[index].flags == flags) return g_kept[index].blocks;
  if (!g_fresh[index].on || g_fresh[index].flags != flags) {
    static uint8 ram[0x20000];
    memcpy(ram, g_ram, sizeof(ram));
    overworld_screen_index = index, ow_entrance_value = 0;
    if (SizeOf(area) == 1024) Overworld_DecompressAndDrawAllQuadrants();
    else Overworld_DecompressAndDrawOneQuadrant(dung_bg2, index);
    Overworld_HandleOverlaysAndBombDoors();
    memcpy(g_fresh[index].blocks, dung_bg2, sizeof(g_fresh[index].blocks));
    memcpy(g_ram, ram, sizeof(ram));
    g_fresh[index].on = true, g_fresh[index].flags = flags;
  }
  return g_fresh[index].blocks;
}

uint16 Seamless_BlockAt(uint16 x, uint16 y) {
  const int area = Seamless_AreaAt(x, y);
  if (area < 0) return 0;
  const uint16 *map = area == (overworld_screen_index & 0x3f) ? dung_bg2 : Seamless_Map(area);
  return map[(y - TopOf(area)) / 16 * 64 + (x - LeftOf(area)) / 16];
}

const uint8 *Seamless_Loaded(int area) {
  const int index = area | (overworld_screen_index & 0x40);
  return g_kept[index].on && g_kept[index].flags == save_ow_event_info[index] ? g_kept[index].loaded : NULL;
}

void Seamless_MarkAway(int area) {
  for (int home = 0; home < 0x1000; home++)
    if (Seamless_Away(area, home)) Mark(overworld_sprite_was_loaded, home);
}

void Seamless_Forget(void) {
  memset(g_followers, 0, sizeof(g_followers));
  memset(g_beaten, 0, sizeof(g_beaten));
  for (int i = 0; i < 128; i++) g_kept[i].on = false;
  Hd2dFar_ForgetAreas();
}

void Seamless_ShowLoaded(bool on) {
  Kept *k = &g_kept[overworld_screen_index & 0x7f];
  static int shown;
  if (!on) { g_kept[shown].on = false; return; }
  shown = overworld_screen_index & 0x7f;
  k->on = true, k->flags = save_ow_event_info[shown];
  memcpy(k->blocks, dung_bg2, sizeof(k->blocks));
}

static bool Touch(int a, int b) {
  const int ax = LeftOf(a), ay = TopOf(a), as = SizeOf(a), bx = LeftOf(b), by = TopOf(b), bs = SizeOf(b);
  return ax <= bx + bs && bx <= ax + as && ay <= by + bs && by <= ay + as;
}

// Keeps the loaded area as it is, for when Link turns around.
static void Keep(void) {
  Kept *k = &g_kept[overworld_screen_index & 0x7f];
  k->on = true, k->flags = save_ow_event_info[overworld_screen_index & 0x7f];
  memcpy(k->blocks, dung_bg2, sizeof(k->blocks));
  // Whoever has been started and is not there any more is dead.
  memcpy(k->loaded, overworld_sprite_was_loaded, sizeof(k->loaded));
  for (int i = 0; i < 16; i++) {
    const uint16 home = sprite_N_word[i];
    if (sprite_state[i] >= 8 && home < 0x1000) k->loaded[home >> 3] &= ~(0x80 >> (home & 7));
  }
  Hd2dFar_KeepArea(overworld_screen_index);
}

static bool HasWorldBounds(void) {
  return ow_scroll_vars0.ystart == 0 && ow_scroll_vars0.yend == 0xe00 + 0x11e && ow_scroll_vars0.xstart == 0 && ow_scroll_vars0.xend == 0xe00 + 0x100;
}
static void SetWorldBounds(void) {
  ow_scroll_vars0.ystart = 0, ow_scroll_vars0.yend = 0xe00 + 0x11e, ow_scroll_vars0.xstart = 0, ow_scroll_vars0.xend = 0xe00 + 0x100;
}

static int Clamp(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static void MoveCamera(int dx, int dy) {
  BG2HOFS_copy2 += dx, camera_x_coord_scroll_low += dx, camera_x_coord_scroll_hi += dx;
  BG2VOFS_copy2 += dy, camera_y_coord_scroll_low += dy, camera_y_coord_scroll_hi += dy;
}

// Which part of the area lies in the tilemap of the 2D picture. It goes with the place of the camera.
static void SetMapWindow(void) {
  const int area = overworld_screen_index, most = SizeOf(area) - 256;
  const int x = Clamp((int16)BG2HOFS_copy2 - LeftOf(area), 0, most), y = Clamp((int16)BG2VOFS_copy2 - TopOf(area), 0, most);
  map16_load_src_off = (y >> 4) << 7 | (x >> 4) << 1;
  map16_load_var2 = (map16_load_src_off - 0x400 & 0xf80) >> 7;
  map16_load_dst_off = (map16_load_src_off - 0x10 & 0x3e) >> 1;
  overworld_unk1_neg = y & 15, overworld_unk1 = -(y & 15);
  overworld_unk3_neg = x & 15, overworld_unk3 = -(x & 15);
}

// Back to the original: the camera stops at the borders again, and the 2D picture needs its tilemap.
static void Settle(void) {
  const int area = overworld_screen_index;
  Overworld_SetCameraBoundaries(overworld_area_is_big != 0, area & 0x3f);
  MoveCamera(Clamp((int16)BG2HOFS_copy2, ow_scroll_vars0.xstart, ow_scroll_vars0.xend) - (int16)BG2HOFS_copy2,
             Clamp((int16)BG2VOFS_copy2, ow_scroll_vars0.ystart, ow_scroll_vars0.yend) - (int16)BG2VOFS_copy2);
  SetMapWindow();
  const uint8 sub = submodule_index, light = INIDISP_copy;
  Overworld_LoadAmbientOverlayFalse();
  submodule_index = sub, INIDISP_copy = light;
  Overworld_SetFixedColAndScrollIfNeeded();
}

void Seamless_BeginStep(void) {
  if (!Outdoors()) return;
  const bool on = Seamless_On(), world = HasWorldBounds();
  if (on && !world) SetWorldBounds();
  if (!on && world) Settle();
  // The old music fades out while Link goes on, then the new one begins.
  if (seamless_music_timer && !--seamless_music_timer && music_unk1 == 0xf1)
    music_control = overworld_music[BYTE(overworld_screen_index)] & 0xf;
}

void Seamless_FollowLink(void) {
  if (!Seamless_On()) return;
  // The two limits between which Link can walk while the camera stands still lie around these.
  const int z = allow_scroll_z && link_z_coord != 0xffff ? link_z_coord : 0;
  int dx = 0, dy = 0;
  const int x = (int16)(link_x_coord + 8), y = (int16)(link_y_coord - z + 12);
  if (x < (int16)camera_x_coord_scroll_hi - 2) dx = x - ((int16)camera_x_coord_scroll_hi - 2);
  if (x > (int16)camera_x_coord_scroll_low + 2) dx = x - ((int16)camera_x_coord_scroll_low + 2);
  if (y < (int16)camera_y_coord_scroll_hi - 2) dy = y - ((int16)camera_y_coord_scroll_hi - 2);
  if (y > (int16)camera_y_coord_scroll_low + 2) dy = y - ((int16)camera_y_coord_scroll_low + 2);
  dx = Clamp((int16)BG2HOFS_copy2 + Clamp(dx, -3, 3), ow_scroll_vars0.xstart, ow_scroll_vars0.xend) - (int16)BG2HOFS_copy2;
  dy = Clamp((int16)BG2VOFS_copy2 + Clamp(dy, -3, 3), ow_scroll_vars0.ystart, ow_scroll_vars0.yend) - (int16)BG2VOFS_copy2;
  MoveCamera(dx, dy);
}

// Can Link stand here? Grass, shallow water and what he can lift are no walls. Deep water only counts while he swims.
static bool Walkable(int x, int y) {
  const uint8 t = Overworld_GetTileAttributeAtLocation(x >> 3, y);
  return t == 0 || t == 9 || t == 0x40 || t == 0x48 || (t >= 0x50 && t <= 0x57) || (t == 8 && link_is_in_deep_water);
}

// Is there a way as wide as Link over the border of two areas that lie side by side?
static bool FindPassage(int a, int b) {
  const int ax = LeftOf(a), ay = TopOf(a), as = SizeOf(a), bx = LeftOf(b), by = TopOf(b), bs = SizeOf(b);
  const bool above = ay + as == by || by + bs == ay;  // one above the other, else side by side
  if (!above && ax + as != bx && bx + bs != ax) return false;
  const int edge = above ? (ay < by ? by : ay) : (ax < bx ? bx : ax);
  const int from = above ? (ax > bx ? ax : bx) : (ay > by ? ay : by);
  const int to = above ? (ax + as < bx + bs ? ax + as : bx + bs) : (ay + as < by + bs ? ay + as : by + bs);
  for (int at = from; at + 16 <= to; at += 8) {
    bool way = true;  // some steps to both sides of the border
    for (int past = -20; past <= 20 && way; past += 8)
      for (int across = 4; across <= 12 && way; across += 8)
        way = above ? Walkable(at + across, edge + past) : Walkable(edge + past, at + across);
    if (way) return true;
  }
  return false;
}

// The same, looked up again only every two seconds: it is asked for many times in a step.
static uint32 g_steps;
static bool Passage(int a, int b) {
  static struct { uint32 key; bool way; } made[64][64];
  const uint32 key = (g_steps >> 7) << 2 | (overworld_screen_index & 0x40) >> 5 | (link_is_in_deep_water != 0);
  if (made[a][b].key != key + 1)
    made[a][b].key = key + 1, made[a][b].way = FindPassage(a, b);
  return made[a][b].way;
}

// The areas Link can get to from here over at most three borders, a bit each.
static uint64 Reachable(int from) {
  uint64 reached = (uint64)1 << from, last = reached;
  for (int borders = 0; borders < 3; borders++) {
    uint64 next = 0;
    for (int a = 0; a < 64; a++) {
      if (!(last >> a & 1)) continue;
      for (int b = 0; b < 64; b++)
        if (!((reached | next) >> b & 1) && HeadOf(b) == b && Touch(a, b) && Passage(a, b)) next |= (uint64)1 << b;
    }
    reached |= next, last = next;
  }
  return reached;
}

// The areas around one that no way leads to: straight across, or for the ones at a corner over one of the others.
// Writes left, top, right and bottom of each.
static int Hidden(int a, int boxes[][4], int most) {
  static struct { int key, age, num, box[12][4]; } made[64];
  const int key = ((overworld_screen_index & 0x40) << 1 | (link_is_in_deep_water != 0)) + 1;
  if (made[a].key != key || ++made[a].age >= 30) {  // what Link lifts or cuts may open a way
    made[a].key = key, made[a].age = 0;
    int num = 0;
    for (int b = 0; b < 64 && num < 12; b++) {
      if (b == a || HeadOf(b) != b || !Touch(a, b) || Passage(a, b)) continue;
      const bool corner = (LeftOf(a) + SizeOf(a) == LeftOf(b) || LeftOf(b) + SizeOf(b) == LeftOf(a)) &&
                          (TopOf(a) + SizeOf(a) == TopOf(b) || TopOf(b) + SizeOf(b) == TopOf(a));
      bool reached = false;
      for (int n = 0; n < 64 && corner && !reached; n++)
        reached = n != a && n != b && HeadOf(n) == n && Touch(a, n) && Touch(n, b) && Passage(a, n) && Passage(n, b);
      if (reached) continue;
      int *box = made[a].box[num++];
      box[0] = LeftOf(b), box[1] = TopOf(b), box[2] = LeftOf(b) + SizeOf(b), box[3] = TopOf(b) + SizeOf(b);
    }
    made[a].num = num;
  }
  const int n = made[a].num < most ? made[a].num : most;
  memcpy(boxes, made[a].box, n * sizeof(boxes[0]));
  return n;
}

// The loaded area first, then the ones Link can walk into that are close to him. What the camera shows is a mix of
// what each of them allows, so that nothing jumps when he crosses a border.
int Seamless_Views(int x, int y, SeamlessView *views, int most) {
  const int here = overworld_screen_index & 0x3f;
  g_steps++;
  const uint64 reached = Reachable(here);
  int num = 0;
  for (int i = -1; i < 64 && num < most; i++) {
    const int a = i < 0 ? here : i;
    if (i >= 0) {
      if (a == here || HeadOf(a) != a || !Touch(here, a)) continue;
      const int dx = x < LeftOf(a) ? LeftOf(a) - x : x > LeftOf(a) + SizeOf(a) ? x - LeftOf(a) - SizeOf(a) : 0;
      const int dy = y < TopOf(a) ? TopOf(a) - y : y > TopOf(a) + SizeOf(a) ? y - TopOf(a) - SizeOf(a) : 0;
      if (dx >= kSeamlessBlend || dy >= kSeamlessBlend) continue;
      // Also the ones behind a neighbour: which areas count must not change when he crosses a border.
      if (!(reached >> a & 1)) continue;
    }
    SeamlessView *v = &views[num++];
    v->box[0] = LeftOf(a), v->box[1] = TopOf(a), v->box[2] = LeftOf(a) + SizeOf(a), v->box[3] = TopOf(a) + SizeOf(a);
    v->num_hidden = Hidden(a, v->hidden, 12);
  }
  return num;
}

void Seamless_Pretend(int area) {
  const int index = area | (overworld_screen_index & 0x40);
  const uint16 *map = Seamless_Map(area);
  memcpy(dung_bg2, map, kBlocks * 2);
  overworld_screen_index = overworld_area_index = index;
  Overworld_LoadGFXAndScreenSize();
  overworld_area_is_big &= 0xff;
}

static bool OnMountain(int area) { area &= 0x3f; return area == 3 || area == 5 || area == 7; }

void Seamless_LoadDrawings(int old) {
  const int area = overworld_screen_index;
  if (OnMountain(old) != OnMountain(area)) {  // lava or clouds move there instead of water, and the rock is brown
    DecompressAnimatedOverworldTiles(OnMountain(area) ? 0x58 : 0x5a);
    OverworldLoadScreensPaletteSet();
  }
  InitializeTilesets();
  Overworld_LoadPalettes(kOverworldBgPalettes[area], overworld_sprite_palettes[area]);
}

static void Upload(void) {  // what the game has prepared for the next pause between two pictures
  NMI_DoUpdates();
  nmi_disable_core_updates = 0;
}

// Enemies close to Link come along over the border, if the new area has the same drawings and colours for them.
// It is not there any more, so it is at home again.
static void SendHome(Follower *f) {
  g_kept[f->area & 0x7f].loaded[f->home >> 3] &= ~(0x80 >> (f->home & 7));
  if (f->area == (uint8)overworld_screen_index)
    overworld_sprite_was_loaded[f->home >> 3] &= ~(0x80 >> (f->home & 7));
  f->on = false;
}

static bool IsFollower(int k) {
  return g_followers[k].on && g_followers[k].over && sprite_state[k] && sprite_type[k] == g_followers[k].type && sprite_N_word[k] == 0xffff;
}

// Adds where it is now to its way. Where it comes close to a place it has been, the detour is cut off.
static void Remember(Follower *f, int x, int y) {
  if (abs(x - f->x[f->n - 1]) < kWayStep && abs(y - f->y[f->n - 1]) < kWayStep) return;
  for (int i = 0; i < f->n - 1; i++)
    if (abs(x - f->x[i]) < kWayStep && abs(y - f->y[i]) < kWayStep) { f->n = i + 1; return; }
  if (f->n < kWay) f->x[f->n] = x, f->y[f->n] = y, f->n++;
  else f->back |= f->over;
}

static void TakeAlong(int old, int sp5, int sp6) {
  for (int k = 0; k < 16; k++) {
    if (sprite_state[k] != 9 || !sprite_bump_damage[k] || sprite_room[k] != (uint8)old) continue;
    const int palette = sprite_oam_flags[k] >> 1 & 7;
    if ((palette == 5 && sp5 != palette_sp5l) || (palette == 6 && sp6 != palette_sp6l)) continue;
    const int x = Sprite_GetX(k) - (int16)BG2HOFS_copy2, y = Sprite_GetY(k) - (int16)BG2VOFS_copy2;
    if (x < -32 || x > 288 || y < -32 || y > 256) continue;
    const uint16 home = sprite_N_word[k];
    Follower *f = &g_followers[k];
    if (home < 0x1000) {  // it is gone from there, and no picture of it stays
      if (!f->on || f->home != home || f->type != sprite_type[k])
        f->n = 1, f->x[0] = Sprite_GetX(k), f->y[0] = Sprite_GetY(k), f->home = home, f->type = sprite_type[k];
      f->on = f->over = true, f->back = false, f->idle = 0, f->area = old;
      f->from_x = Sprite_GetX(k), f->from_y = Sprite_GetY(k);
      g_kept[old & 0x7f].loaded[home >> 3] |= 0x80 >> (home & 7);
      Hd2dFar_Drop(old, home);
    }
    sprite_N_word[k] = 0xffff, sprite_room[k] = BYTE(overworld_area_index);
  }
}

// A soldier on his way back looks where he goes, instead of at Link, and walks.
static void WalkTowards(int k, int dx, int dy) {
  if (!dx && !dy) return;
  const int dir = abs(dx) >= abs(dy) ? (dx > 0 ? 0 : 1) : (dy > 0 ? 2 : 3);  // right, left, down, up
  sprite_D[k] = sprite_head_dir[k] = dir;
  sprite_delay_aux1[k] = 0;
  if (sprite_type[k] == 0x44 || sprite_type[k] == 0x45) {  // these have no patrol of their own
    Guard_TickAndUpdateBody(k);
  } else {
    sprite_ai_state[k] = 1, sprite_delay_main[k] = 0x40;  // on patrol: the game moves his legs
  }
}

static void Step(int *v, int to) { *v += *v < to ? 1 : *v > to ? -1 : 0; }

static void SetPlace(int k, int x, int y) {
  sprite_x_lo[k] = x, sprite_x_hi[k] = x >> 8;
  sprite_y_lo[k] = y, sprite_y_hi[k] = y >> 8;
}

// Enemies of the areas around wake up as soon as they are seen, before Link is over the border, if their drawings
// and colours are the loaded ones. From then on they are like the ones that have come with him.
static void WakeNeighbours(void) {
  const int left = (int16)BG2HOFS_copy2 - 32, top = (int16)BG2VOFS_copy2 - 32;
  const int here = overworld_screen_index & 0x3f;
  int free = 0;
  for (int k = 0; k < 16; k++) free += !sprite_state[k];
  for (int area = 0; area < 64; area++) {
    if (area == here || HeadOf(area) != area || !Touch(area, here)) continue;
    const int index = area | (overworld_screen_index & 0x40);
    if (!Gfx_SpritesLoaded(overworld_sprite_gfx[index])) continue;
    const uint8 *dead = Seamless_Loaded(area);
    for (const uint8 *src = Sprite_ListOfArea(index); src[0] != 0xff; src += 3) {
      if (src[2] >= 0xf3 || !Sprite_TypeHurts(src[2])) continue;
      if (!Gfx_SpriteColoursLoaded(overworld_sprite_palettes[index], Sprite_TypePalette(src[2]))) continue;
      const int home = (src[1] & 0xf) | (uint8)(src[0] << 4) | ((src[0] >> 4 << 2) + (src[1] >> 4)) << 8;
      if ((dead && Marked(dead, home)) || Seamless_Away(index, home)) continue;
      int x = LeftOf(area) + ((home & 0xf) << 4 | (home >> 8 & 3) << 8), y = TopOf(area) + ((home & 0xf0) | (home >> 10) << 8);
      Hd2dFar_Where(index, home, &x, &y);  // where Link has left it
      if ((x < left || x > left + 320 || y < top || y > top + 288) && !Hd2dFar_Sees(x, y)) continue;
      if (free <= 3) return;  // some places stay for what the game itself needs
      free--;
      const int k = Overworld_AllocSprite(src[2] + 1);
      if (k < 0) return;
      sprite_type[k] = src[2], sprite_state[k] = 8, sprite_N_word[k] = 0xffff, sprite_room[k] = BYTE(overworld_area_index);
      sprite_floor[k] = sprite_subtype[k] = sprite_die_action[k] = 0;
      SetPlace(k, x, y);
      Follower *f = &g_followers[k];
      f->on = f->over = true, f->back = false, f->idle = 0, f->type = src[2], f->area = index, f->home = home;
      f->n = 1, f->x[0] = x, f->y[0] = y, f->from_x = x, f->from_y = y;
      Hd2dFar_Drop(index, home);
    }
  }
}

// A resident is taken up: its way begins where the list of its area has it.
static void Register(Follower *f, int k) {
  const int home = sprite_N_word[k], area = HeadOf(sprite_room[k] & 0x3f);
  const int x = Sprite_GetX(k), y = Sprite_GetY(k);
  f->on = true, f->over = f->back = false, f->idle = 0, f->home = home, f->type = sprite_type[k];
  f->x[0] = LeftOf(area) + ((home & 0xf) << 4 | (home >> 8 & 3) << 8);
  f->y[0] = TopOf(area) + ((home & 0xf0) | (home >> 10) << 8);
  f->area = sprite_room[k], f->from_x = f->x[0], f->from_y = f->y[0], f->n = 1;
  Remember(f, x, y);  // for a saved state from the middle of a chase
}

void Seamless_Followers(void) {
  if (!Seamless_On()) return;
  WakeNeighbours();
  for (int k = 0; k < 16; k++) {
    Follower *f = &g_followers[k];
    const int x = Sprite_GetX(k), y = Sprite_GetY(k);
    if (f->on && f->over && !IsFollower(k)) f->on = false, Mark(g_beaten[f->area & 127], f->home);  // Link has beaten it
    // Not the ones that patrol along the walls: they may go far from where they begin.
    const bool soldier = sprite_type[k] >= 0x41 && sprite_type[k] <= 0x48 && (sprite_subtype[k] & 7) < 5;
    if (!f->on || !f->over) {  // a resident of the loaded area
      const uint16 home = sprite_N_word[k];
      if (sprite_state[k] != 9 || !sprite_bump_damage[k] || home >= 0x1000) { f->on = false; continue; }
      if (!f->on || f->home != home || f->type != sprite_type[k]) Register(f, k);
      if (!soldier) {  // the others roam as in the original, only their way is kept
        Remember(f, x, y);
        continue;
      }
    } else {
      const int sx = x - (int16)BG2HOFS_copy2, sy = y - (int16)BG2VOFS_copy2;
      if ((sx < -48 || sx > 304 || sy < -48 || sy > 272) && !Hd2dFar_Moves(k)) {  // nobody sees it
        sprite_state[k] = 0;
        SendHome(f);
        continue;
      }
    }
    if (sprite_state[k] != 9 || sprite_F[k]) {  // stunned, carried or pushed back by a blow
      f->at_x = x, f->at_y = y;
      continue;
    }
    if (!f->back) {
      Remember(f, x, y);
      const bool strayed = abs(x - f->x[0]) > kStrayed || abs(y - f->y[0]) > kStrayed;
      const bool alone = abs(x - (int16)link_x_coord) > kNear || abs(y - (int16)link_y_coord) > kNear;
      f->idle = strayed && alone ? f->idle + 1 : 0;
      if (f->idle > kPatience || abs(x - f->from_x) > kLeash || abs(y - f->from_y) > kLeash)
        f->back = true, f->idle = 0, f->at_x = x, f->at_y = y;
      continue;
    }
    if (f->at_x == f->x[f->n - 1] && f->at_y == f->y[f->n - 1]) {
      if (f->n == 1) { f->back = false, f->from_x = x, f->from_y = y; continue; }  // at home: it may try again from there
      f->n--;
    }
    Step(&f->at_x, f->x[f->n - 1]), Step(&f->at_y, f->y[f->n - 1]);
    SetPlace(k, f->at_x, f->at_y);
    sprite_x_vel[k] = sprite_y_vel[k] = 0;
    if (sprite_type[k] >= 0x41 && sprite_type[k] <= 0x48 && sprite_type[k] != 0x47) {
      const int ahead = f->n > 3 ? f->n - 3 : 0;  // further on than the next point, so he does not turn all the time
      WalkTowards(k, f->x[ahead] - f->at_x, f->y[ahead] - f->at_y);
    }
  }
}

static void Enter(int area) {
  const int old = overworld_screen_index, index = area | savegame_is_darkworld;
  const uint32 drawn = sprite_gfx_subset_0 | sprite_gfx_subset_1 << 8 | sprite_gfx_subset_2 << 16 | (uint32)sprite_gfx_subset_3 << 24;
  const int sp5 = palette_sp5l, sp6 = palette_sp6l;
  Keep();
  if (old == 0x2a) sound_effect_ambient = 0x80;  // the flute boy falls silent
  // Places the game resets when Link walks out of an area.
  save_ow_event_info[0x3b] &= ~0x20, save_ow_event_info[0x7b] &= ~0x20;
  save_dung_info[267] &= ~0x80, save_dung_info[40] &= ~0x100;

  Seamless_Pretend(area);  // this time for good
  if (SizeOf(area) == 512)  // a small one is alone
    for (int i = 0; i < kBlocks; i++) if ((i & 63) >= 32 || i >= 32 * 64) dung_bg2[i] = 0;
  for (int i = 0; i < 64; i++) dung_bg1[i] = 0xdc4;
  BYTE(overworld_right_bottom_bound_for_scroll) = 0xe4;
  BYTE(ow_entrance_value) = 0, BYTE(big_rock_starting_address) = 0;
  num_memorized_tiles = 0;
  link_quadrant_x = 0, link_quadrant_y = 2, quadrant_fullsize_x = quadrant_fullsize_y = 2;
  overworld_screen_trans_dir_bits = overworld_screen_trans_dir_bits2 = 0;
  flag_overworld_area_did_change = 1;

  Seamless_LoadDrawings(old);
  Palette_SpecialOw();
  Overworld_CopyPalettesToCache();
  // Only the woods and the rain have a picture of their own that lies over everything.
  const uint8 sub = submodule_index;
  if (!(index & 0x3f)) DecodeAnimatedSpriteTile_variable(0x1e);
  if (!(old & 0x3f) || !(index & 0x3f) || old == 0x70 || index == 0x70) {
    submodule_index = 14;
    Overworld_LoadOverlays2();
    submodule_index = sub;
    Upload();
  }
  if (index & 0x3f) Overworld_SetFixedColAndScrollIfNeeded();
  SetMapWindow();

  if (drawn == (sprite_gfx_subset_0 | sprite_gfx_subset_1 << 8 | sprite_gfx_subset_2 << 16 | (uint32)sprite_gfx_subset_3 << 24))
    TakeAlong(old, sp5, sp6);
  for (int k = 0; k < 16; k++)  // the ones that cannot come further go home
    if (g_followers[k].on && g_followers[k].over && (!IsFollower(k) || sprite_room[k] != BYTE(overworld_area_index))) {
      if (IsFollower(k)) SendHome(&g_followers[k]);
      g_followers[k].on = false;
    }
  Sprite_InitializeSlots();  // the others of the old area go
  Sprite_OverworldReloadAll_justLoad_Seamless(index);
  Follower_Disable();

  // As in the original: a bunny in the Dark World keeps its own music.
  if (!savegame_is_darkworld || link_item_moon_pearl) {
    const uint8 music = overworld_music[index];
    sound_effect_ambient = music & 0xf0 ? music >> 4 : 5;
    if (!ZeldaIsPlayingMusicTrack(music & 0xf) && !seamless_music_timer) music_control = 0xf1, seamless_music_timer = kMusicFades;
  }

  for (int i = 0; i < 128; i++)
    if (i == index || (i ^ index) & 0x40 || !Touch(i & 0x3f, area)) g_kept[i].on = false;
  for (int i = 0; i < 128; i++)
    if ((i ^ index) & 0x40 || !Touch(i & 0x3f, area)) memset(g_beaten[i], 0, sizeof(g_beaten[i]));
  Hd2dFar_ForgetAreas();
}

// Some ways only exist as a change of the picture, like the hollows that lead into the Lost Woods: the ground right
// behind the border is solid, and the original carries Link over it. Is he at such a place, about to leave?
static bool OnlyByTheOldWay(void) {
  if (link_player_handler_state != 0 || link_is_in_deep_water) return false;
  const int here = overworld_screen_index & 0x3f, x = (int16)link_x_coord, y = (int16)link_y_coord;
  const int left = LeftOf(here), top = TopOf(here), size = SizeOf(here);
  int dx = 0, dy = 0;
  if (link_y_vel != 0) {  // where the original begins to change the area
    if ((link_direction & 12) == 8 && y - top < 4) dy = -1;
    else if ((link_direction & 12) == 4 && y - top >= overworld_right_bottom_bound_for_scroll) dy = 1;
  }
  if (!dy && link_x_vel != 0) {
    if ((link_direction & 3) == 2 && x - left < 6) dx = -1;
    else if ((link_direction & 3) == 1 && x - left >= overworld_right_bottom_bound_for_scroll + 4) dx = 1;
  }
  if (!dx && !dy) return false;
  const int edge = dy < 0 ? top : dy > 0 ? top + size : dx < 0 ? left : left + size;
  const int to = dy ? Seamless_AreaAt(x + 8, edge + dy * 8) : Seamless_AreaAt(edge + dx * 8, y + 16);
  if (to < 0 || to == here) return false;
  for (int aside = -8; aside <= 8; aside += 8) {  // a way a bit to the side counts as one
    bool way = true;
    for (int past = -4; past <= 20 && way; past += 8)  // the last row on this side counts as well
      for (int across = 0; across < 2 && way; across++)
        way = dy ? Walkable(x + aside + 4 + across * 8, edge + dy * past - (dy < 0)) : Walkable(edge + dx * past - (dx < 0), y + aside + 12 + across * 8);
    if (way) return false;
  }
  return true;
}

bool Seamless_EndStep(void) {
  if (!Seamless_On()) return false;
  overworld_screen_trans_dir_bits2 = 0;  // nothing scrolls in from the side, the 3D view has all of the map
  if (submodule_index || main_module_index != 9 || trigger_special_entrance) return true;
  if (OnlyByTheOldWay()) {
    Settle();  // the camera and the tilemap as the original expects them
    Seamless_Forget();
    return false;
  }
  // His feet decide, and he has to be over there by some pixels: who walks along a border does not change the area all the time.
  const int x = (int16)(link_x_coord + 8), y = (int16)(link_y_coord + 16), here = overworld_screen_index & 0x3f, kPast = 3;
  const int area = Seamless_AreaAt(x, y);
  if (area < 0 || area == here) return true;
  const int left = LeftOf(here), top = TopOf(here), size = SizeOf(here);
  if (x >= left - kPast && y >= top - kPast && x < left + size + kPast && y < top + size + kPast) return true;
  Enter(area);
  return true;
}
